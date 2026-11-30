// 3D navigation of the lab's WebGL viewport (ticket NAV1), ported from the Rust desktop:
// bimble-render `Camera` (zoom_at, orbit_about, on_target_plane, view_proj's clip planes) and
// bimble-viewer lib.rs (`wheel_pivot`, `orbit_pivot_at`, `handle_view_input`). Pure functions on the
// camera's numbers; glviewport.ts keeps the state and the picking.
//   wheel: zooms about the geometry under the cursor, else about the plane through the orbit target
//     facing the viewer; the pivot is kept while only the wheel moves the camera (same pointer, same
//     camera as after the last zoom), so a big model is not picked again at every notch;
//   orbit drag: turns rigidly about the geometry under the press, else the selection's centre, else
//     (no pivot) about the orbit target; 0.008 rad per pixel, pitch within ±1.57;
//   distance: 10 mm .. 1e8 mm; at the clamp the target does not keep sliding.
export type V3 = [number, number, number];

/** The orbit camera's numbers (bimble-render Camera: target, yaw, pitch, distance; z up). */
export interface OrbitCam {
  yaw: number;
  pitch: number;
  distance: number;
  target: V3;
}

/** lib.rs handle_view_input: a drag turns the view by 0.008 rad per pixel. */
export const ORBIT_RAD_PER_PX = 0.008;
/** Camera::orbit: the pitch stays within ±1.57 rad. */
export const PITCH_MAX = 1.57;
/** Camera::zoom_at: the distance stays within 10 mm .. 1e8 mm. */
export const DISTANCE_MIN = 10;
export const DISTANCE_MAX = 1e8;

const sub = (a: V3, b: V3): V3 => [a[0] - b[0], a[1] - b[1], a[2] - b[2]];
const add = (a: V3, b: V3): V3 => [a[0] + b[0], a[1] + b[1], a[2] + b[2]];
const scale = (a: V3, k: number): V3 => [a[0] * k, a[1] * k, a[2] * k];
const dot = (a: V3, b: V3) => a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
const cross = (a: V3, b: V3): V3 => [a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]];

/** `v` turned by `angle` radians about the unit axis `k` (Rodrigues). */
function rotate(v: V3, k: V3, angle: number): V3 {
  const c = Math.cos(angle), s = Math.sin(angle);
  return add(add(scale(v, c), scale(cross(k, v), s)), scale(k, dot(k, v) * (1 - c)));
}

export function eyeOf(c: OrbitCam): V3 {
  const cp = Math.cos(c.pitch);
  return add(c.target, scale([cp * Math.cos(c.yaw), cp * Math.sin(c.yaw), Math.sin(c.pitch)], c.distance));
}

/** Camera::zoom_at: the camera scaled about `pivot` (scene mm), so the pivot stays where it is on
 *  screen. The factor actually applied is the clamped one. */
export function zoomAt(c: OrbitCam, factor: number, pivot: V3): OrbitCam {
  const d = Math.min(DISTANCE_MAX, Math.max(DISTANCE_MIN, c.distance * factor));
  const f = d / c.distance;
  return { ...c, distance: d, target: add(pivot, scale(sub(c.target, pivot), f)) };
}

/** Camera::orbit, then (with a pivot) Camera::orbit_about: the camera turns rigidly about the pivot,
 *  by the turn actually made (the pitch is clamped): about Z, then about the horizontal axis the pitch
 *  turns about (right of the view, before the yaw). */
export function orbitAbout(c: OrbitCam, dx: number, dy: number, pivot: V3 | null): OrbitCam {
  const yaw = c.yaw - dx;
  const pitch = Math.min(PITCH_MAX, Math.max(-PITCH_MAX, c.pitch + dy));
  if (!pivot) return { ...c, yaw, pitch };
  const h: V3 = [-Math.sin(c.yaw), Math.cos(c.yaw), 0];
  const v = rotate(rotate(sub(c.target, pivot), h, -(pitch - c.pitch)), [0, 0, 1], yaw - c.yaw);
  return { ...c, yaw, pitch, target: add(pivot, v) };
}

/** Camera::on_target_plane: where the ray (origin, unit direction) meets the plane through the
 *  target facing the viewer; the target when the ray runs along it. */
export function onTargetPlane(c: OrbitCam, origin: V3, dir: V3): V3 {
  const f = sub(c.target, eyeOf(c));
  const n = scale(f, 1 / (Math.hypot(f[0], f[1], f[2]) || 1));
  const den = dot(dir, n);
  if (Math.abs(den) < 1e-6) return [...c.target];
  return add(origin, scale(dir, dot(sub(c.target, origin), n) / den));
}

/** Camera::view_proj (perspective): the near and far planes from the scene's bounding sphere seen
 *  from the eye, not from the orbit target, so zooming or orbiting about a pivot away from the
 *  target never clips the model. Far/near under ~1e4, 1 mm minimum. */
export function clipPlanes(c: OrbitCam, center: V3, radius: number): { near: number; far: number } {
  const eye = eyeOf(c);
  const f = sub(c.target, eye);
  const len = Math.hypot(f[0], f[1], f[2]);
  const fwd: V3 = len > 0 ? scale(f, 1 / len) : [0, 0, -1];
  const r = Math.max(1, radius) * 1.01;
  const d = dot(sub(center, eye), fwd);
  const far = Math.max(1, d + r);
  const near = Math.max(1, d - r, far * 1e-4);
  return { near, far: Math.max(far, 2 * near) };
}

/** The wheel's zoom factor (< 1 zooms in). Pixel deltas as before (e^(0.001 px)); line and page
 *  deltas (Firefox with some settings) counted as 40 and 800 px. */
export function wheelFactor(e: { deltaY: number; deltaMode: number }): number {
  const px = e.deltaMode === 1 ? 40 * e.deltaY : e.deltaMode === 2 ? 800 * e.deltaY : e.deltaY;
  return Math.exp(px * 0.001);
}

// ---- WEBNAV (docs/spec/navigation.md, the owner's rules of 30 Nov 2026, the native app's tools.c nav_zoom_step / nav_zoom /
// nav_walk_tick / nav_walk_look and desktop.c desk_wheel): the zoom step, the wheel's devices, the dolly, walk mode. Pure, on
// numbers, so the parity table (ccore/test/native_viewcube_test.mjs) runs them against the app's. ----

/** One notch is 100 lab px (a CSS px). */
export const NOTCH_PX = 100;
/** One event moves the camera at most this share of its distance to the pivot (`zoom_step_max`). */
export const ZOOM_STEP_MAX = 0.12;
/** At most x3 a second each way (`zoom_rate_max`). */
export const ZOOM_RATE_MAX = 3;
/** Within this distance of the pivot a zoom-in dollies through (`zoom_dolly_mm`), by at least `zoom_dolly_step_mm` x speed. */
export const ZOOM_DOLLY_MM = 400;
export const ZOOM_DOLLY_STEP_MM = 100;
export const ZOOM_SPEED_MIN = 0.25, ZOOM_SPEED_MAX = 4;

/** The last zoom steps (time ms, log of the factor), 256 at most, as the app's ring (viewcube.c's state). */
export interface ZoomRing { t: number[]; lf: number[]; n: number }
export const zoomRing = (): ZoomRing => ({ t: [], lf: [], n: 0 });

/** viewcube.c vc_zoom_step (the spec's "Zoom step", the same arguments in the same order): `steps` notches (> 0 zooms in; a
 *  touchpad's fractions of one) of device `kind` (1 a wheel, 2 a high-resolution wheel, 3 a touchpad, 4 a pinch, 5 keys: for
 *  the log only) at `now` ms, as the log of the factor applied (< 0 zooms in; 0: nothing), clamped to `stepMax` of the
 *  distance an event and `rateMax` a second each way. clamped: 0 none, 1 the step's cap, 2 the rate. The state is updated
 *  (one entry each call, 256 kept). */
export function zoomStep(ring: ZoomRing, steps: number, kind: number, speed: number, stepMax: number, rateMax: number, now: number): { lf: number; clamped: 0 | 1 | 2 } {
  void kind;
  let sp = speed, mx = stepMax, rate = rateMax;
  if (!(sp >= ZOOM_SPEED_MIN)) sp = ZOOM_SPEED_MIN;
  if (sp > ZOOM_SPEED_MAX) sp = ZOOM_SPEED_MAX;
  if (!(mx > 0.01 && mx < 0.9)) mx = ZOOM_STEP_MAX;
  if (!(rate > 1.01)) rate = ZOOM_RATE_MAX;
  let lf = -steps * NOTCH_PX * 0.001 * sp;
  const cap = -Math.log(1 - mx);
  let clamped: 0 | 1 | 2 = 0;
  if (lf > cap) lf = cap, clamped = 1;
  if (lf < -cap) lf = -cap, clamped = 1;
  let used = 0;
  for (let i = 0; i < 256 && i < ring.n; i++) if (now - ring.t[i]! < 1000 && (ring.lf[i]! < 0) === (lf < 0)) used += Math.abs(ring.lf[i]!);
  const room = Math.log(rate) - used;
  if (room <= 0) lf = 0, clamped = 2;
  else if (Math.abs(lf) > room) lf = lf < 0 ? -room : room, clamped = 2;
  ring.t[ring.n % 256] = now, ring.lf[ring.n % 256] = lf, ring.n++;
  return { lf, clamped };
}

/** viewcube.c vc_zoom_dolly: within `dollyMm` of the pivot a zoom-in (factor < 1) moves the camera along the cursor's ray by
 *  max(the step, `dollyStepMm`) mm (the caller scales it by zoom_speed); 0: no dolly. */
export function zoomDolly(distPivot: number, factor: number, dollyMm = ZOOM_DOLLY_MM, dollyStepMm = ZOOM_DOLLY_STEP_MM): number {
  if (!(factor < 1) || !(distPivot < dollyMm) || !(dollyMm > 0)) return 0;
  const st = distPivot * (1 - factor);
  return st > dollyStepMm ? st : dollyStepMm;
}

/** nav_zoom's dolly: within `dollyMm` of the pivot a zoom-in (factor < 1) in perspective moves the camera along the cursor's
 *  ray by max(the step, stepMm x speed) mm instead of scaling about the pivot; 0: no dolly (scale about the pivot). */
export function dollyStep(distToPivot: number, factor: number, speed: number, perspective3d: boolean, dollyMm = ZOOM_DOLLY_MM, stepMm = ZOOM_DOLLY_STEP_MM): number {
  if (!perspective3d) return 0;
  return zoomDolly(distToPivot, factor, dollyMm, stepMm * Math.min(ZOOM_SPEED_MAX, Math.max(ZOOM_SPEED_MIN, speed || 1)));
}

/** nav_zoom over the sky: the point on the ray (origin, unit dir) at the last pivot's depth along the view (unit fwd); null
 *  when there is no depth yet or the ray runs away from the view (then the target plane). */
export function skyPoint(origin: V3, dir: V3, fwd: V3, depth: number): V3 | null {
  const df = dot(dir, fwd);
  if (!(depth > 0) || !(df > 1e-6)) return null;
  return add(origin, scale(dir, depth / df));
}

/** A point's depth along the view (unit fwd) from the eye. */
export const depthAlong = (p: V3, eye: V3, fwd: V3): number => dot(sub(p, eye), fwd);

/** What a scroll is (desk_wheel): 1 a mouse wheel's whole notches, 3 a touchpad (continuous), 4 a pinch (Chromium's
 *  Ctrl + wheel with small deltas), and what it does under `mode` (wheel_mode). steps: notches (> 0 zooms in); pan: CSS px to
 *  move the picture by (as a drag). `lastPadAt`: the last touchpad event (ms; a stream stays a touchpad for 400 ms). */
export interface WheelLike { deltaX: number; deltaY: number; deltaMode: number; ctrlKey: boolean; shiftKey: boolean; metaKey?: boolean }
export function wheelInput(e: WheelLike, mode: string | undefined, now: number, lastPadAt: number): { kind: 1 | 3 | 4; steps: number; pan: [number, number] | null } {
  const k = e.deltaMode === 1 ? 40 : e.deltaMode === 2 ? 800 : 1;
  const dx = e.deltaX * k, dy = e.deltaY * k;
  let kind: 1 | 3 | 4;
  if (e.deltaMode === 0 && e.ctrlKey && Math.abs(dy) < 50) kind = 4; // Chromium's pinch: Ctrl + wheel, deltaY = -100 ln(scale)
  else if (e.deltaMode !== 0 || (dx === 0 && Math.abs(dy) >= 50 && Number.isInteger(dy))) kind = 1;
  else kind = 3;
  if (kind === 1 && e.deltaMode === 0 && now - lastPadAt < 400) kind = 3;
  if (kind === 4) return { kind, steps: -dy / 10, pan: null }; // a pinch of scale s: ln(s) / 0.1 notches
  const m = mode === "pan" || mode === "auto" ? mode : "zoom";
  const pan = !e.ctrlKey && (e.shiftKey || (kind === 3 && (m === "auto" || m === "pan")));
  if (pan) {
    // (Shift + a mouse wheel: Chromium and Firefox give the vertical wheel as deltaX on some systems; it pans sideways then)
    return { kind, steps: 0, pan: [-dx, -dy] };
  }
  return { kind, steps: -dy / NOTCH_PX, pan: null };
}

/** Walk mode's speed at first (mm/s): the scene's box diagonal / 60, within 0.5 and 20 m/s (84 m: 1.4 m/s). */
export const walkSpeedFor = (diagonal: number | null): number => Math.min(20000, Math.max(500, (diagonal && diagonal > 0 ? diagonal : 84000) / 60));
/** The wheel in walk mode: the speed x1.25 a notch (a mouse wheel's event is one notch whatever its size), 0.1 .. 50 m/s. */
export const walkSpeedWheel = (speed: number, kind: number, steps: number): number =>
  Math.min(50000, Math.max(100, speed * Math.pow(1.25, kind === 1 ? Math.sign(steps) : steps)));

/** Held walk keys: bits W 1, S 2, A 4, D 8, Q 16, E 32. */
export const WALK_BITS: Record<string, number> = { w: 1, s: 2, a: 4, d: 8, q: 16, e: 32 };

/** nav_walk_tick: one step of `dt` s (at most 0.1: a stall is not a jump) with the keys `held`; the velocity ramps to the
 *  wanted one in 150 ms (linear), the eye moves with the target (the angles and the distance kept). Shift x4, Ctrl x1/4;
 *  `fly`: W S along the true view direction. Returns the new camera and velocity (mm/s). */
export function walkTick(c: OrbitCam, v: V3, held: number, dt: number, speed: number, shift: boolean, ctrl: boolean, fly = false): { cam: OrbitCam; v: V3; moved: boolean } {
  if (dt > 0.1) dt = 0.1;
  if (!(dt > 0)) return { cam: c, v, moved: false };
  const sp = speed * (shift ? 4 : 1) * (ctrl ? 0.25 : 1);
  const cy = Math.cos(c.yaw), sy = Math.sin(c.yaw), cp = Math.cos(c.pitch), spt = Math.sin(c.pitch);
  const fw: V3 = [-cy * (fly ? cp : 1), -sy * (fly ? cp : 1), fly ? -spt : 0], rt: V3 = [-sy, cy, 0], up: V3 = [0, 0, 1];
  const kf = (held & 1 ? 1 : 0) - (held & 2 ? 1 : 0), kr = (held & 8 ? 1 : 0) - (held & 4 ? 1 : 0), ku = (held & 32 ? 1 : 0) - (held & 16 ? 1 : 0);
  const want: V3 = [0, 0, 0], dv: V3 = [0, 0, 0];
  let n = 0;
  for (let i = 0; i < 3; i++) want[i] = (fw[i]! * kf + rt[i]! * kr + up[i]! * ku) * sp, dv[i] = want[i]! - v[i]!, n += dv[i]! * dv[i]!;
  n = Math.sqrt(n);
  const acc = speed * (shift ? 4 : 1) / 0.15 * dt;
  const k = n > acc ? acc / n : 1;
  const nv: V3 = [0, 0, 0], t: V3 = [...c.target];
  let moved = 0;
  for (let i = 0; i < 3; i++) {
    nv[i] = v[i]! + dv[i]! * k;
    t[i] = t[i]! + (v[i]! + nv[i]!) / 2 * dt;
    moved += Math.abs(nv[i]!) + Math.abs(v[i]!);
  }
  return { cam: { ...c, target: t }, v: nv, moved: moved > 0 };
}

/** nav_walk_look: a drag of (dx, dy) CSS px looks around from the eye (0.004 rad/px; right looks right, up looks up), the eye
 *  where it is, the pitch within ±1.57. */
export function walkLook(c: OrbitCam, dx: number, dy: number): OrbitCam {
  const e = eyeOf(c);
  const yaw = c.yaw - dx * 0.004, pitch = Math.min(PITCH_MAX, Math.max(-PITCH_MAX, c.pitch + dy * 0.004));
  const cp = Math.cos(pitch);
  return { ...c, yaw, pitch, target: [e[0] - c.distance * cp * Math.cos(yaw), e[1] - c.distance * cp * Math.sin(yaw), e[2] - c.distance * Math.sin(pitch)] };
}

/** The navigation keys' steps (docs/spec/navigation.md): arrows orbit 15 degrees, Shift + arrows pan 10 % of the view's height. */
export const KEY_ORBIT_RAD = (15 * Math.PI) / 180;
export const KEY_PAN_SHARE = 0.1;

// ---- the spec's "Motion" (NAVFEEL): a wheel notch or a zoom key eases to its exact end; inertia after a drag ----
/** The share of what is left applied in a frame of `dt` ms with the time constant ms / 3 (the same motion at any rate). */
export const easeShare = (dt: number, smoothingMs: number): number => (smoothingMs > 0 ? 1 - Math.exp(-Math.max(0, dt) / (smoothingMs / 3)) : 1);
/** An eased zoom's end is snapped when 0.02 % of the distance is left (a scale), or 0.5 mm (a dolly). */
export const EASE_SNAP_LF = 0.0002, EASE_SNAP_MM = 0.5;
/** Inertia after a release: the distance (px) for a frame of `dt` ms at speed v (px/ms) with the time constant tau (ms):
 *  v tau (1 - e^(-dt/tau)); the speed then decays by e^(-dt/tau). It stops under 10 px/s. */
export const inertiaStep = (v: number, dt: number, tau: number): { d: number; v: number } =>
  tau > 0 ? { d: v * tau * (1 - Math.exp(-dt / tau)), v: v * Math.exp(-dt / tau) } : { d: 0, v: 0 };
export const INERTIA_STOP_PX_S = 10, INERTIA_WINDOW_MS = 60;

/** Two fingers (touch screen): their midpoint, their spacing. */
export function twoFingers(a: [number, number], b: [number, number]): { mid: [number, number]; span: number } {
  return { mid: [(a[0] + b[0]) / 2, (a[1] + b[1]) / 2], span: Math.hypot(a[0] - b[0], a[1] - b[1]) };
}

/** The same camera (exactly): the wheel's pivot is kept only while nothing else moved it. */
export function sameCam(a: OrbitCam & { half?: number }, b: OrbitCam & { half?: number }): boolean {
  return a.yaw === b.yaw && a.pitch === b.pitch && a.distance === b.distance && a.half === b.half &&
    a.target[0] === b.target[0] && a.target[1] === b.target[1] && a.target[2] === b.target[2];
}
