// The native app's view cube and 3D navigation against the lab's (ticket NAVCUBE, ADR 0084 amendment): node
// ccore/test/native_viewcube_test.mjs after `ccore/build.sh native-app` (out/app/bimble; NATIVE_BIN another binary).
//   1. parity, no GPU: ccore/native/ui/viewcube.c built alone with a small main, and the lab's own web-ui/src/viewcube.ts
//      and gl/nav.ts (types stripped by Node, viewcube.ts's one runtime import stubbed: project north 0), on ONE table of
//      inputs: the 26 directions' orientation, the camera's axes, the visible cells (polygons, directions, depths, order)
//      and hit-testing on a grid of points over the cube at many camera angles, the turn (shortest way, smoothstep), the
//      orbit about a pivot, the zoom about a pivot, the target plane, the wheel's factor: equal (1e-9), so the two ports
//      cannot drift;
//   2. the app (offscreen, scripted): a click on each of the 26 targets (found by projecting its cell's centre) ends at
//      orientation(d); a click on the cube never picks; a drag on the cube orbits by 0.008 rad/px; a drag on the ring
//      turns about the vertical (pitch kept); the hovered target is filled with the control accent (ink), never pink; a
//      plan view has no cube (Fit all alone); Home; the wheel about the point under the cursor keeps that world point under
//      the cursor (+-1 px); an orbit keeps its pivot (picked under the press) on the same pixel (+-1 px); a pan keeps the
//      grabbed point under the cursor (+-1 px); a pinch about the pointer; a touchpad's two-finger scroll zooms and Shift +
//      scroll pans (the owner's rule, 30 Nov); the zoom's clamps: 10 notches in 300 ms x0.37, a touchpad flick of 30 x 3.7 at
//      most x3 a second (x0.33), 10 notches out at most x3, one event of 3 notches at most 12 % of the distance; the keys
//      (arrows orbit 15 deg, Shift + arrows pan, + - Page Up zoom, Home); walk mode (G, the button: W D A E S held move the
//      eye at its speed +-5 %, a drag looks from the eye, letter shortcuts suspended, Esc and G leave);
//      the orbit's pivot is the selection's centre off geometry, else the target; Fit selection; a double-click fits; at scale 1 and 2, after a resize, with the
//      properties panel open; the cube click's frame started within 33 ms (inputs.csv start_ms);
//   3. the pictures: each case of results/native/viewcube/cases.json drawn by the native app (the navigation's column
//      cropped from its shot) against the lab's drawing of it (tools/viewcube_ref.mjs, committed PNGs): the same within a
//      tolerance that lets font rasterisation and anti-aliasing differ only (share of pixels off by more than 64 levels,
//      and the mean difference).
// Without the binary or a GPU device, parts 2 and 3 are "skipped: <why>" (CCORE_NATIVE_REQUIRED=1: a failure).
// NAVCUBE_WRITE_NATIVE=dir writes the native crops there (the side-by-side pictures).
import { execFileSync, spawnSync } from "node:child_process";
import { copyFileSync, existsSync, mkdirSync, mkdtempSync, readFileSync, rmSync, writeFileSync } from "node:fs";
import { stripTypeScriptTypes } from "node:module";
import { tmpdir } from "node:os";
import { dirname, join, resolve } from "node:path";
import { fileURLToPath, pathToFileURL } from "node:url";
import { deflateSync } from "node:zlib";
import { readPng } from "./lib/png.mjs";

const CCORE = resolve(dirname(fileURLToPath(import.meta.url)), "..");
const SRC = resolve(CCORE, "../web-ui/src");
const BIN = process.env.NATIVE_BIN ?? join(CCORE, process.platform === "win32" ? "out/app/bimble.exe" : "out/app/bimble");
const REQUIRED = process.env.CCORE_NATIVE_REQUIRED === "1";
const REFS = join(CCORE, "results/native/viewcube");
const tmp = mkdtempSync(join(process.env.NATIVE_TMP ?? tmpdir(), "navcube-test-"));
let passed = 0, failed = 0;
const check = (name, ok, detail = "") => {
  if (ok) passed++;
  else failed++;
  console.log(`${ok ? "ok  " : "FAIL"} ${name}${detail ? `: ${detail}` : ""}`);
};
const D = Math.PI / 180;

// ---------------------------------------------------------------- 1. parity ----------------------------------------------------------------
async function labModules() {
  const ts = readFileSync(join(SRC, "viewcube.ts"), "utf8");
  const line = 'import { northInfo } from "./bimble"; // G2: project north';
  if (!ts.includes(line)) throw new Error("viewcube.ts: its import of ./bimble changed (update the stub here and in tools/viewcube_ref.mjs)");
  const strip = (s) => stripTypeScriptTypes(s);
  writeFileSync(join(tmp, "viewcube.mjs"), strip(ts.replace(line, "const northInfo = { value: null };")));
  writeFileSync(join(tmp, "nav.mjs"), strip(readFileSync(join(SRC, "gl/nav.ts"), "utf8")));
  return { vc: await import(pathToFileURL(join(tmp, "viewcube.mjs")).href), nav: await import(pathToFileURL(join(tmp, "nav.mjs")).href) };
}

const HARNESS = `#include <stdio.h>
#include <string.h>
#include "viewcube.h"
static void num(double v) { printf("%.17g", v); }
int main(void) {
  char op[8];
  while (scanf("%7s", op) == 1) {
    if (!strcmp(op, "o")) { int d[3]; double y, p; scanf("%d %d %d", &d[0], &d[1], &d[2]); vc_orientation(d, &y, &p); printf("["), num(y), printf(","), num(p), printf("]\\n"); }
    else if (!strcmp(op, "l")) { int d[3]; scanf("%d %d %d", &d[0], &d[1], &d[2]); const char *s = vc_label(d); printf(s ? "\\"%s\\"\\n" : "null\\n", s); }
    else if (!strcmp(op, "a")) { double y, p, r[3], u[3], b[3]; scanf("%lf %lf", &y, &p); vc_axes(y, p, r, u, b); printf("[");
      for (int i = 0; i < 9; i++) num(i < 3 ? r[i] : i < 6 ? u[i - 3] : b[i - 6]), printf(i < 8 ? "," : "]\\n"); }
    else if (!strcmp(op, "c")) { double y, p, cx, cy, r; vc_cell cs[27]; scanf("%lf %lf %lf %lf %lf", &y, &p, &cx, &cy, &r); int n = vc_cells(y, p, cx, cy, r, cs); printf("[");
      for (int i = 0; i < n; i++) { printf("%s[[%d,%d,%d],", i ? "," : "", cs[i].dir[0], cs[i].dir[1], cs[i].dir[2]); num(cs[i].depth);
        for (int k = 0; k < 4; k++) printf(","), num(cs[i].poly[k].x), printf(","), num(cs[i].poly[k].y); printf("]"); } printf("]\\n"); }
    else if (!strcmp(op, "h")) { double y, p, cx, cy, r, x0, y0, step; int nx; vc_cell cs[27]; scanf("%lf %lf %lf %lf %lf %lf %lf %lf %d", &y, &p, &cx, &cy, &r, &x0, &y0, &step, &nx);
      int n = vc_cells(y, p, cx, cy, r, cs); printf("\\"");
      for (int j = 0; j < nx; j++) for (int i = 0; i < nx; i++) { int d[3]; if (vc_hit(cs, n, x0 + i * step, y0 + j * step, d)) printf("%d%d%d;", d[0] + 1, d[1] + 1, d[2] + 1); else printf("-;"); }
      printf("\\"\\n"); }
    else if (!strcmp(op, "t")) { double y, ty; scanf("%lf %lf", &y, &ty); num(vc_turn_end_yaw(y, ty)), printf("\\n"); }
    else if (!strcmp(op, "k")) { double f[2], t[2], k, o[2]; scanf("%lf %lf %lf %lf %lf", &f[0], &f[1], &t[0], &t[1], &k); int done = vc_turn_at(f, t, k, o); printf("["), num(o[0]), printf(","), num(o[1]), printf(",%d]\\n", done); }
    else if (!strcmp(op, "ob")) { double t[3], y, p, dx, dy, pv[3]; int has; scanf("%lf %lf %lf %lf %lf %lf %lf %d %lf %lf %lf", &t[0], &t[1], &t[2], &y, &p, &dx, &dy, &has, &pv[0], &pv[1], &pv[2]);
      vc_orbit_about(t, &y, &p, dx, dy, has ? pv : NULL); printf("["), num(y), printf(","), num(p); for (int i = 0; i < 3; i++) printf(","), num(t[i]); printf("]\\n"); }
    else if (!strcmp(op, "z")) { double t[3], d, f, pv[3]; scanf("%lf %lf %lf %lf %lf %lf %lf %lf", &t[0], &t[1], &t[2], &d, &f, &pv[0], &pv[1], &pv[2]);
      vc_zoom_at(t, &d, f, pv); printf("["), num(d); for (int i = 0; i < 3; i++) printf(","), num(t[i]); printf("]\\n"); }
    else if (!strcmp(op, "p")) { double t[3], y, p, d, o[3], r[3], out[3]; scanf("%lf %lf %lf %lf %lf %lf %lf %lf %lf %lf %lf %lf", &t[0], &t[1], &t[2], &y, &p, &d, &o[0], &o[1], &o[2], &r[0], &r[1], &r[2]);
      vc_on_target_plane(t, y, p, d, o, r, out); printf("["), num(out[0]), printf(","), num(out[1]), printf(","), num(out[2]), printf("]\\n"); }
    else if (!strcmp(op, "w")) { double px; scanf("%lf", &px); num(vc_wheel_factor(px)), printf("\\n"); }
    else if (!strcmp(op, "zs")) { /* NAVFEEL: a sequence of zoom steps on one state: n, then steps kind speed max rate t each */
      int n; vc_zoom_state st; memset(&st, 0, sizeof st); scanf("%d", &n); printf("[");
      for (int i = 0; i < n; i++) { double steps, sp, mx, rate, t; int kind; scanf("%lf %d %lf %lf %lf %lf", &steps, &kind, &sp, &mx, &rate, &t);
        vc_zoom_out o = vc_zoom_step(&st, steps, kind, sp, mx, rate, t); printf("%s[", i ? "," : ""), num(o.lf), printf(",%d]", o.clamped); }
      printf("]\\n"); }
    else if (!strcmp(op, "cd")) { /* NAVFEEL2: the cube drag's rule: mode, pressed on the cube, now on it, dx, dy */
      int m, pr, now; double dx, dy, tx, ty; scanf("%d %d %d %lf %lf", &m, &pr, &now, &dx, &dy); int ring = vc_cube_drag_ring(m, pr, now);
      vc_cube_drag_turn(ring, dx, dy, &tx, &ty); printf("[%d,", ring), num(tx), printf(","), num(ty), printf("]\\n"); }
    else if (!strcmp(op, "zd")) { double dp, f, dm, ds; scanf("%lf %lf %lf %lf", &dp, &f, &dm, &ds); num(vc_zoom_dolly(dp, f, dm, ds)), printf("\\n"); }
    fflush(stdout);
  }
  return 0;
}
`;

/** Deep equality, numbers within 1e-9 (relative above 1). */
function same(a, b, path = "") {
  if (typeof a === "number" && typeof b === "number") return Math.abs(a - b) <= 1e-9 * Math.max(1, Math.abs(a), Math.abs(b)) ? null : `${path}: ${a} != ${b}`;
  if (Array.isArray(a) && Array.isArray(b)) {
    if (a.length !== b.length) return `${path}: length ${a.length} != ${b.length}`;
    for (let i = 0; i < a.length; i++) { const e = same(a[i], b[i], `${path}[${i}]`); if (e) return e; }
    return null;
  }
  return a === b ? null : `${path}: ${JSON.stringify(a)} != ${JSON.stringify(b)}`;
}

/* NAVFEEL: the zoom step as docs/spec/navigation.md says it (the reference while gl/nav.ts has no zoomStep): the log of the factor
 * -steps x 0.1 x speed (speed 0.25..4), capped at -ln(1 - max) (max 0.01..0.9, else 0.12), the same direction's sum over the last
 * second within ln(rate) (rate > 1.01, else 3) */
let zoomFrom = "";
function specZoomStep(st, steps, kind, sp, mx, rate, t) {
  if (!(sp >= 0.25)) sp = 0.25;
  if (sp > 4) sp = 4;
  if (!(mx > 0.01 && mx < 0.9)) mx = 0.12;
  if (!(rate > 1.01)) rate = 3;
  let lf = -steps * 100 * 0.001 * sp, clamped = 0;
  const cap = -Math.log(1 - mx);
  if (lf > cap) lf = cap, clamped = 1;
  if (lf < -cap) lf = -cap, clamped = 1;
  let used = 0;
  for (let i = 0; i < 256 && i < st.n; i++) if (t - st.t[i] < 1000 && (st.lf[i] < 0) === (lf < 0)) used += Math.abs(st.lf[i]);
  const room = Math.log(rate) - used;
  if (room <= 0) lf = 0, clamped = 2;
  else if (Math.abs(lf) > room) lf = lf < 0 ? -room : room, clamped = 2;
  st.t[st.n % 256] = t, st.lf[st.n % 256] = lf, st.n++;
  return [lf, clamped];
}

async function parity() {
  const { vc, nav } = await labModules();
  const cc = process.env.CC ?? "cc";
  writeFileSync(join(tmp, "main.c"), HARNESS);
  execFileSync(cc, ["-std=c11", "-O2", "-ffp-contract=off", "-I", join(CCORE, "native/ui"), join(CCORE, "native/ui/viewcube.c"), join(tmp, "main.c"), "-lm", "-o", join(tmp, "vc")], { stdio: "inherit" });
  const DIRS = [];
  for (let x = -1; x <= 1; x++) for (let y = -1; y <= 1; y++) for (let z = -1; z <= 1; z++) if (x || y || z) DIRS.push([x, y, z]);
  // the camera angles: the 26 directions' own, the cases' (Home, near the poles, either side of the 1.55 switch), a sweep
  const angles = DIRS.map((d) => { const o = vc.orientation(d); return [o.yaw, o.pitch]; });
  for (const [y, p] of [[-55, 28], [-90, 89.95], [130, -20], [10, 88.9], [10, 89], [-170, -89.5], [45, 1e-7], [0, 0], [180, 0], [-180, 45], [359, 30], [-721, -12]]) angles.push([y * D, p * D]);
  for (let k = 0; k < 24; k++) angles.push([(-180 + k * 15.7) * D, (-88 + k * 7.6) * D]);
  const ops = [], want = [];
  for (const d of DIRS) { ops.push(`o ${d.join(" ")}`); const o = vc.orientation(d); want.push([o.yaw, o.pitch]); }
  for (const d of DIRS) { ops.push(`l ${d.join(" ")}`); want.push(vc.label(d)); }
  for (const [y, p] of angles) { ops.push(`a ${y} ${p}`); want.push(vc.cameraAxes(y, p).flat()); }
  for (const [y, p] of angles) {
    ops.push(`c ${y} ${p} 60 50.4 22.8`);
    want.push(vc.cells(y, p, 60, 50.4, 22.8).map((c) => [c.dir, c.depth, ...c.poly.flat()]));
  }
  const grid = (y, p) => { // every 1.5 px over the cube's 120 px square
    const cs = vc.cells(y, p, 60, 50.4, 22.8);
    let s = "";
    for (let j = 0; j < 80; j++) for (let i = 0; i < 80; i++) { const h = vc.hit(cs, 0.25 + i * 1.5, 0.25 + j * 1.5); s += h ? `${h[0] + 1}${h[1] + 1}${h[2] + 1};` : "-;"; }
    return s;
  };
  for (const [y, p] of angles) { ops.push(`h ${y} ${p} 60 50.4 22.8 0.25 0.25 1.5 80`); want.push(grid(y, p)); }
  for (const [y, ty] of [[0, 3], [3, -3], [-55 * D, 170 * D], [10, -10], [Math.PI, -Math.PI], [-2.5, 2.5], [7, 0.1]]) { ops.push(`t ${y} ${ty}`); want.push(vc.startTurn(y, 0, ty, 0, 0).to[0]); }
  for (const k of [-0.1, 0, 0.1, 0.25, 0.5, 0.77, 1, 1.2]) {
    ops.push(`k 0.3 0.2 -1.2 1.57 ${k}`);
    const t = vc.turnAt({ from: [0.3, 0.2], to: [-1.2, 1.57], start: 0 }, k * vc.TURN_MS);
    want.push([t.yaw, t.pitch, t.done ? 1 : 0]);
  }
  const cams = [[[100, -200, 3000], -55 * D, 28 * D], [[0, 0, 0], 1.2, 1.5], [[5e5, 2e6, -40], -3, -1.4]];
  const pivots = [null, [400, 900, -200], [1e5, -3e4, 2500]];
  for (const [t, y, p] of cams) for (const pv of pivots) for (const [dx, dy] of [[0.08, 0.04], [-0.8, 0.3], [2, -1], [0.001, 3]]) {
    ops.push(`ob ${t.join(" ")} ${y} ${p} ${dx} ${dy} ${pv ? 1 : 0} ${(pv ?? [0, 0, 0]).join(" ")}`);
    const c = nav.orbitAbout({ yaw: y, pitch: p, distance: 1000, target: t }, dx, dy, pv);
    want.push([c.yaw, c.pitch, ...c.target]);
  }
  for (const [t] of cams) for (const pv of pivots.slice(1)) for (const [d, f] of [[10000, 0.9], [10000, 1.105], [12, 0.5], [9e7, 2], [5000, 1]]) {
    ops.push(`z ${t.join(" ")} ${d} ${f} ${pv.join(" ")}`);
    const c = nav.zoomAt({ yaw: 0, pitch: 0, distance: d, target: t }, f, pv);
    want.push([c.distance, ...c.target]);
  }
  for (const [t, y, p] of cams) for (const [o, r] of [[[0, -9000, 2000], [0.1, 0.99, -0.05]], [[1, 2, 3], [0, 0, 1]], [[-5000, 0, 0], [1, 0, 0]]]) {
    const n = Math.hypot(...r), rd = r.map((v) => v / n);
    ops.push(`p ${t.join(" ")} ${y} ${p} 7000 ${o.join(" ")} ${rd.join(" ")}`);
    want.push(nav.onTargetPlane({ yaw: y, pitch: p, distance: 7000, target: t }, o, rd));
  }
  for (const px of [-300, -120, -53, -1, 0, 0.37, 40, 100, 120, 800]) { ops.push(`w ${px}`); want.push(nav.wheelFactor({ deltaY: px, deltaMode: 0 })); }
  // NAVFEEL: the zoom step (docs/spec/navigation.md "Zoom step"): gl/nav.ts zoomStep when the lab exports it (ticket WEBNAV), else
  // the spec's own arithmetic written here once; a sequence on one state (the per-second rate) each
  const zoomStep = typeof nav.zoomStep === "function" ? (st, steps, kind, sp, mx, rate, t) => { const o = nav.zoomStep(st, steps, kind, sp, mx, rate, t); return [o.lf, o.clamped]; } : specZoomStep;
  zoomFrom = typeof nav.zoomStep === "function" ? "gl/nav.ts zoomStep" : "the spec's formula (gl/nav.ts has no zoomStep yet)";
  const seqs = [
    Array.from({ length: 10 }, (_, i) => [1, 1, 1, 0.12, 3, i * 30]),         // 10 notches in 300 ms
    Array.from({ length: 30 }, (_, i) => [3.7, 3, 1, 0.12, 3, i * 17]),       // a touchpad flick: the rate limit
    Array.from({ length: 10 }, (_, i) => [-1, 1, 1, 0.12, 3, i * 100]),       // out
    [[3, 1, 1, 0.12, 3, 0], [0.3, 2, 4, 0.12, 3, 5], [-0.5, 4, 0.1, 0.5, 2, 1200], [1, 5, 9, 0, 0, 2400]], // clamps of the settings
  ];
  for (const q of seqs) {
    ops.push(`zs ${q.length} ${q.map((e) => e.join(" ")).join(" ")}`);
    const st = { t: [], lf: [], n: 0 };
    want.push(q.map(([steps, kind, sp, mx, rate, t]) => zoomStep(st, steps, kind, sp, mx, rate, t)));
  }
  // NAVFEEL2: the cube drag's rule (docs/spec/navigation.md "The view cube"): press mode keeps what the press was on, pointer mode
  // (viewcube.ts today) where the pointer is now; the ring turns about the vertical at 0.01 rad/px, the cube orbits at 0.008
  for (const m of [0, 1]) for (const pr of [0, 1]) for (const now of [0, 1]) for (const [dx, dy] of [[12, -8], [-0.37, 3.1]]) {
    ops.push(`cd ${m} ${pr} ${now} ${dx} ${dy}`);
    const ring = m ? !now : !pr;
    want.push([ring ? 1 : 0, dx * (ring ? 0.01 : 0.008), ring ? 0 : dy * 0.008]);
  }
  for (const [dp, f, dm, ds] of [[300, 0.9, 400, 100], [50, 0.9, 400, 100], [500, 0.9, 400, 100], [300, 1.1, 400, 100], [300, 0.9, 0, 100], [399, 0.5, 400, 25]]) {
    ops.push(`zd ${dp} ${f} ${dm} ${ds}`);
    want.push(typeof nav.zoomDolly === "function" ? nav.zoomDolly(dp, f, dm, ds) : f < 1 && dm > 0 && dp < dm ? Math.max(dp * (1 - f), ds) : 0); // (WEBNAV: gl/nav.ts zoomDolly)
  }
  // cells of equal depth (two faces' cells along their common edge) are in the order the last bit of sin and cos gives them
  // (V8's fdlibm and the C library's differ by an ulp): within a depth (1e-9) they are compared as a set, by direction and place; the
  // order by depth is checked on the C side alone (no cell nearer the viewer before a farther one)
  const norm = (cs) => [...cs].sort((a, b) => Math.round(a[1] * 1e9) - Math.round(b[1] * 1e9) || a[0].join().localeCompare(b[0].join()) ||
    a.slice(2).map((v) => Math.round(v * 1e6)).join().localeCompare(b.slice(2).map((v) => Math.round(v * 1e6)).join()));
  const sorted = (cs) => cs.every((c, i) => i === 0 || c[1] >= cs[i - 1][1] - 1e-12);
  ops.forEach((op, i) => { if (op.startsWith("c ")) want[i] = norm(want[i]); });
  const out = execFileSync(join(tmp, "vc"), { input: ops.join("\n") + "\n", encoding: "utf8", maxBuffer: 1 << 28 }).trim().split("\n").map((l) => JSON.parse(l));
  const groups = new Map();
  ops.forEach((op, i) => {
    const k = op.split(" ")[0];
    const g = groups.get(k) ?? { n: 0, bad: [] };
    g.n++;
    if (k === "c" && out[i] !== undefined) {
      if (!sorted(out[i])) { g.bad.push(`${op.slice(0, 60)} -> not back to front`); groups.set(k, g); return; }
      out[i] = norm(out[i]);
    }
    const e = out[i] === undefined ? "no answer" : same(out[i], want[i]);
    if (e) g.bad.push(`${op.slice(0, 60)} -> ${e}`);
    groups.set(k, g);
  });
  const NAME = { o: "orientation (26 directions)", l: "label (26 directions)", a: "cameraAxes", c: "cells (polygons, directions, depths, order)", h: "hit (80 x 80 points each)",
    t: "startTurn (the shortest way)", k: "turnAt (smoothstep)", ob: "orbitAbout (nav.ts)", z: "zoomAt (nav.ts)", p: "onTargetPlane (nav.ts)", w: "wheelFactor (nav.ts)",
    zs: `zoomStep (sequences on one state), against ${zoomFrom}`, zd: `the zoom's dolly step, against ${typeof nav.zoomDolly === "function" ? "gl/nav.ts zoomDolly" : "the spec"}`, cd: "the cube drag's rule, press and pointer (the spec)" };
  for (const [k, g] of groups) check(`parity: viewcube.c = ${k === "ob" || k === "z" || k === "p" || k === "w" ? "gl/nav.ts" : k === "zs" || k === "zd" ? "the zoom step" : k === "cd" ? "the spec" : "viewcube.ts"} ${NAME[k]}, ${g.n} inputs`, g.bad.length === 0, g.bad.slice(0, 3).join(" | "));
  // the Rust references' own tests (viewcube.rs), value for value
  const close = (a, b) => Math.abs(a - b) < 1e-3;
  const o = (d) => JSON.parse(execFileSync(join(tmp, "vc"), { input: `o ${d.join(" ")}\n`, encoding: "utf8" }));
  check("viewcube.rs tests: Front (-90 deg, 0), Right (0, 0), Top (-90 deg, > 1.55), front-top edge (-90, 45), corner (-45, 35.26)",
    close(o([0, -1, 0])[0], -Math.PI / 2) && close(o([0, -1, 0])[1], 0) && close(o([1, 0, 0])[0], 0) && close(o([0, 0, 1])[0], -Math.PI / 2) && o([0, 0, 1])[1] > 1.55 &&
    close(o([0, -1, 1])[1], Math.PI / 4) && close(o([1, -1, 1])[0], -Math.PI / 4) && close(o([1, -1, 1])[1], Math.asin(1 / Math.sqrt(3))));
  zoomTable(nav);
  return { vc, nav };
}

// WEBNAV (docs/spec/navigation.md "Zoom step"): the lab's zoom step (gl/nav.ts zoomStep, dollyStep, skyPoint, wheelInput, walkTick)
// on the spec's table, the numbers the app measured with its driver below (zoom_flick: x0.368, x0.333, x2.72, x0.880). The
// app's nav_zoom_step is not a pure function yet (tools.c, App state): when viewcube.c has it (vc_zoom_step, ticket NAVFEEL),
// the same rows run through both here, as the other groups.
function zoomTable(nav) {
  const flick = (n, steps, ms, speed = 1, t0 = 0) => {
    const ring = nav.zoomRing();
    let lf = 0, clamped = 0;
    for (let i = 0; i < n; i++) { const r = nav.zoomStep(ring, steps, 1, speed, 0.12, 3, t0 + (n > 1 ? (i * ms) / (n - 1) : 0)); lf += r.lf; clamped += r.clamped ? 1 : 0; }
    return { f: Math.exp(lf), clamped };
  };
  const rows = [
    ["10 notches in 300 ms: x0.368 (the app: x0.368; bounds 0.33 to 0.40)", flick(10, 1, 300), (r) => Math.abs(r.f - Math.exp(-1)) < 1e-12 && r.clamped === 0],
    ["a touchpad flick of 30 x 3.7 in 500 ms: x1/3, the rate limit (the app: x0.333; x0.0005 without the clamps)", flick(30, 3.7, 500), (r) => Math.abs(r.f - 1 / 3) < 1e-12 && r.clamped === 30],
    ["10 notches out in 300 ms: x2.72 (the app: x2.72)", flick(10, -1, 300), (r) => Math.abs(r.f - Math.E) < 1e-12],
    ["one event of 3 notches: x0.88, 12 % of the distance (the app: x0.880)", flick(1, 3, 0), (r) => Math.abs(r.f - 0.88) < 1e-12 && r.clamped === 1],
    ["zoom_speed x4: one notch is x0.67, clamped to x0.88", flick(1, 1, 0, 4), (r) => Math.abs(r.f - 0.88) < 1e-12],
    ["zoom_speed x0.25: 10 notches x0.779", flick(10, 1, 300, 0.25), (r) => Math.abs(r.f - Math.exp(-0.25)) < 1e-12],
    ["zoom_speed out of range (9, NaN): 4 and 0.25", { a: flick(1, 0.1, 0, 9).f, b: flick(1, 1, 0, NaN).f }, (r) => Math.abs(r.a - Math.exp(-0.04)) < 1e-12 && Math.abs(r.b - Math.exp(-0.025)) < 1e-12],
  ];
  for (const [name, r, ok] of rows) check(`zoom step (gl/nav.ts, the spec's table): ${name}`, ok(r), JSON.stringify(r));
  { // step_max outside 0.01..0.9 is 0.12; rate_max at most 1.01 is 3 (the spec's "Details")
    const a = nav.zoomStep(nav.zoomRing(), 3, 1, 1, 0.95, 3, 0), b = nav.zoomStep(nav.zoomRing(), 3, 1, 1, 0.005, 3, 0), r = nav.zoomRing();
    for (let i = 0; i < 30; i++) nav.zoomStep(r, 3.7, 3, 1, 0.12, 1, i * 10);
    const c = r.lf.reduce((x, y) => x + y, 0);
    check("zoom step: step_max 0.95 and 0.005 are 0.12; rate_max 1 is 3 (the state a plain { t: [], lf: [], n })",
      Math.abs(a.lf - Math.log(0.88)) < 1e-12 && Math.abs(b.lf - Math.log(0.88)) < 1e-12 && Math.abs(Math.exp(c) - 1 / 3) < 1e-12 && r.n === 30, JSON.stringify({ a, b, c }));
  }
  { // the rate: the last second only, each way apart
    const ring = nav.zoomRing();
    for (let i = 0; i < 30; i++) nav.zoomStep(ring, 3.7, 3, 1, 0.12, 3, i * 10);
    const out = nav.zoomStep(ring, -1, 1, 1, 0.12, 3, 300), later = nav.zoomStep(ring, 1, 1, 1, 0.12, 3, 1400);
    check("zoom step: the rate counts each way apart (out after a full x3 in) and frees after a second", Math.abs(out.lf - 0.1) < 1e-12 && Math.abs(later.lf + 0.1) < 1e-12, JSON.stringify({ out, later }));
  }
  check("dolly (zoomDolly, vc_zoom_dolly's arguments): within 400 mm a zoom-in moves max(the step, 100 mm); none beyond or out",
    nav.zoomDolly(300, 0.905, 400, 100) === 100 && Math.abs(nav.zoomDolly(399, 0.5, 400, 100) - 199.5) < 1e-9 && nav.zoomDolly(401, 0.905, 400, 100) === 0 && nav.zoomDolly(300, 1.1, 400, 100) === 0);
  check("dolly: within 400 mm a zoom-in steps max(the step, 100 mm x speed); not beyond, not out, not orthographic",
    nav.dollyStep(300, 0.905, 1, true) === 100 && Math.abs(nav.dollyStep(399, 0.5, 1, true) - 199.5) < 1e-9 && nav.dollyStep(300, 0.905, 2, true) === 200 &&
    nav.dollyStep(401, 0.905, 1, true) === 0 && nav.dollyStep(300, 1.1, 1, true) === 0 && nav.dollyStep(300, 0.905, 1, false) === 0);
  {
    const d = [0.6, 0.8, 0], fwd = [0, 1, 0], p = nav.skyPoint([0, 0, 0], d, fwd, 32000);
    check("sky: the point at the last pivot's depth along the view on the cursor's ray (never infinity); none away from the view",
      !!p && Math.abs(p[1] - 32000) < 1e-9 && Math.abs(p[0] - 24000) < 1e-9 && nav.skyPoint([0, 0, 0], [0, -1, 0], fwd, 32000) === null && nav.skyPoint([0, 0, 0], d, fwd, 0) === null);
  }
  const W = (e, mode = "zoom", lastPad = -1e9) => nav.wheelInput({ deltaX: 0, deltaY: 0, deltaMode: 0, ctrlKey: false, shiftKey: false, ...e }, mode, 0, lastPad);
  const w1 = W({ deltaY: 100 }), w2 = W({ deltaY: -3.7 }), w3 = W({ deltaY: -5, ctrlKey: true }), w4 = W({ deltaY: 3, deltaMode: 1 }), w5 = W({ deltaY: 100, shiftKey: true }),
    w6 = W({ deltaY: -3.7 }, "auto"), w7 = W({ deltaY: 100 }, "auto"), w8 = W({ deltaY: 100 }, "zoom", -100), w9 = W({ deltaX: 12, deltaY: 4 }, "pan");
  check("wheel: a mouse notch (100 px) zooms out one notch; a touchpad's 3.7 px zooms in 0.037 (the owner's rule: every scroll zooms)",
    w1.kind === 1 && w1.steps === -1 && !w1.pan && w2.kind === 3 && Math.abs(w2.steps - 0.037) < 1e-12 && !w2.pan, JSON.stringify([w1, w2]));
  check("wheel: Chromium's pinch (Ctrl, deltaY -5) is ln(s)/0.1 = 0.5 notches; Firefox's 3 lines 1.2 notches; Shift pans",
    w3.kind === 4 && Math.abs(w3.steps - 0.5) < 1e-12 && w4.kind === 1 && Math.abs(w4.steps + 1.2) < 1e-12 && !!w5.pan && w5.pan[1] === -100, JSON.stringify([w3, w4, w5]));
  check("wheel_mode auto: a touchpad pans, a wheel zooms; a 100 px step within 400 ms of a touchpad's stays the touchpad; pan: both axes",
    !!w6.pan && !w7.pan && w8.kind === 3 && !!w9.pan && w9.pan[0] === -12 && w9.pan[1] === -4, JSON.stringify([w6, w7, w8, w9]));
  { // walk: the app's numbers (0.5 m/s, W for 1 s: 500 mm; the ramps cancel), frame-rate independent
    const walkFor = (bits, secs, fps, speed = 500, shift = false, ctrl = false) => {
      let cam = { yaw: 0.3, pitch: 0.2, distance: 5000, target: [0, 0, 0] }, v = [0, 0, 0];
      const e0 = nav.eyeOf(cam), dt = 1 / fps, n = Math.round(secs * fps);
      for (let i = 0; i < n; i++) ({ cam, v } = nav.walkTick(cam, v, bits, dt, speed, shift, ctrl));
      for (let i = 0; i < fps; i++) ({ cam, v } = nav.walkTick(cam, v, 0, dt, speed, shift, ctrl)); // let go: the ramp down
      const e1 = nav.eyeOf(cam);
      return [e1[0] - e0[0], e1[1] - e0[1], e1[2] - e0[2]];
    };
    const a = walkFor(1, 1, 60), b = walkFor(1, 1, 144), c = walkFor(32, 0.8, 30), d = walkFor(8, 0.5, 60, 500, true), e = walkFor(1, 1, 60, 500, false, true);
    const len = (p) => Math.hypot(...p);
    check("walk: W for 1 s at 0.5 m/s: 500 mm along the view's horizontal (+-1 mm), the same at 60 and 144 fps; E 0.8 s: 400 mm up; Shift x4, Ctrl x1/4",
      Math.abs(len(a) - 500) < 1 && Math.abs(a[2]) < 1e-9 && Math.abs(len(b) - 500) < 1 && Math.abs(c[2] - 400) < 1 && Math.abs(len(d) - 1000) < 1 && Math.abs(len(e) - 125) < 1,
      [a, b, c, d, e].map((p) => len(p).toFixed(2)).join(", "));
    const cam = { yaw: 0.3, pitch: 0.2, distance: 5000, target: [100, 200, 300] }, l = nav.walkLook(cam, 50, -20), e0 = nav.eyeOf(cam), e1 = nav.eyeOf(l);
    check("walk: a look drag leaves the eye in place (0.000 mm) and turns 0.004 rad/px", Math.hypot(e1[0] - e0[0], e1[1] - e0[1], e1[2] - e0[2]) < 1e-6 && Math.abs(l.yaw - (0.3 - 0.2)) < 1e-12 && Math.abs(l.pitch - (0.2 - 0.08)) < 1e-12);
  }
}

// ---------------------------------------------------------------- 2. and 3. the app ----------------------------------------------------------------
function run(name, script, file, extra = [], envx = {}) {
  const out = join(tmp, name);
  mkdirSync(out, { recursive: true });
  const sp = join(tmp, `${name}.txt`);
  writeFileSync(sp, script.trim() + "\n");
  const args = ["--offscreen", "--size", "1280x720", "--scale", "1", "--script", sp, "--out", out, ...extra];
  if (file) args.push(file);
  const conf = join(tmp, "conf");
  const r = spawnSync(BIN, args, { env: { ...process.env, BIMBLE_CONFIG_DIR: conf, BIMBLE_CACHE_DIR: join(tmp, "cache"), LANG: "en_GB.UTF-8", ...envx }, encoding: "utf8", timeout: 180000 });
  return { code: r.status, signal: r.signal, err: (r.stderr ?? "") + (r.error ? String(r.error) : ""), out };
}
const expectations = (name, r) => {
  for (const l of r.err.split("\n")) if (/^drive: (ok|FAIL) /.test(l)) check(`${name}: ${l.slice(7).replace(/^(ok|FAIL) /, "")}`, l.startsWith("drive: ok"));
};

/** The crop (x, y, w, h device px) of an RGBA image. */
function crop(img, x, y, w, h) {
  const out = Buffer.alloc(w * h * 4);
  for (let j = 0; j < h; j++) img.rgba.copy(out, j * w * 4, ((y + j) * img.width + x) * 4, ((y + j) * img.width + x + w) * 4);
  return { width: w, height: h, rgba: out };
}
/** The share of pixels off by more than `tol` (max over RGB) and the mean difference (0..255). */
function compare(a, b, tol = 64) {
  if (a.width !== b.width || a.height !== b.height) return { share: 1, mean: 255 };
  let bad = 0, sum = 0;
  for (let i = 0; i < a.width * a.height; i++) {
    const d = Math.max(Math.abs(a.rgba[i * 4] - b.rgba[i * 4]), Math.abs(a.rgba[i * 4 + 1] - b.rgba[i * 4 + 1]), Math.abs(a.rgba[i * 4 + 2] - b.rgba[i * 4 + 2]));
    if (d > tol) bad++;
    sum += d;
  }
  return { share: bad / (a.width * a.height), mean: sum / (a.width * a.height) };
}
/** A PNG writer (RGBA, filter none), for the side-by-side pictures. */
function writePng(path, img) {
  const crcT = new Int32Array(256).map((_, n) => { let c = n; for (let k = 0; k < 8; k++) c = c & 1 ? 0xedb88320 ^ (c >>> 1) : c >>> 1; return c; });
  const crc = (b) => { let c = -1; for (const x of b) c = crcT[(c ^ x) & 255] ^ (c >>> 8); return (c ^ -1) >>> 0; };
  const chunk = (t, d) => { const l = Buffer.alloc(4); l.writeUInt32BE(d.length); const td = Buffer.concat([Buffer.from(t), d]); const c = Buffer.alloc(4); c.writeUInt32BE(crc(td)); return Buffer.concat([l, td, c]); };
  const ih = Buffer.alloc(13); ih.writeUInt32BE(img.width, 0); ih.writeUInt32BE(img.height, 4); ih[8] = 8; ih[9] = 6;
  const raw = Buffer.alloc((img.width * 4 + 1) * img.height);
  for (let y = 0; y < img.height; y++) img.rgba.copy(raw, y * (img.width * 4 + 1) + 1, y * img.width * 4, (y + 1) * img.width * 4);
  writeFileSync(path, Buffer.concat([Buffer.from([0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a]), chunk("IHDR", ih), chunk("IDAT", deflateSync(raw)), chunk("IEND", Buffer.alloc(0))]));
}

async function app(vc) {
  if (!existsSync(BIN)) return `${BIN} not built (ccore/build.sh native-app)`;
  const fixture = join(tmp, "frame.json");
  copyFileSync(join(CCORE, "golden/frame.json"), fixture);
  const probe = spawnSync(BIN, ["--offscreen", "--quit-after", "1", "--config-dir", join(tmp, "conf"), fixture], { encoding: "utf8", timeout: 60000 });
  if (probe.status === 3) return `no GPU device: ${(probe.stderr ?? "").split("\n")[0]}`;

  // ---- 2a. the 26 targets clicked, at scale 1 and 2, after a resize, with the properties panel open ----
  const DIRS = [];
  for (let x = -1; x <= 1; x++) for (let y = -1; y <= 1; y++) for (let z = -1; z <= 1; z++) if (x || y || z) DIRS.push([x, y, z]);
  // each target clicked from a view where it shows, not square on (the direction a little turned: the faces it touches face the
  // viewer), so that every click turns the camera
  const near = (d) => { const v = [d[0] + 0.31, d[1] + 0.23, d[2] + 0.17], l = Math.hypot(...v); return [Math.atan2(v[1], v[0]), Math.asin(v[2] / l)]; };
  const clicks = DIRS.map((d) => `cam ${near(d).join(" ")}\nframes 2\ncube_click ${d.join(" ")}\nwait_anim\nexpect_cube_view ${d.join(" ")}\nexpect_no_pick`).join("\n");
  for (const [name, extra, pre] of [["targets-s1", [], ""], ["targets-s2", ["--scale", "2", "--size", "1400x900"], ""],
    ["targets-resized", ["--resize-script", "1280x720,1600x900,1100x700"], "frames 12\n"], ["targets-panel", [], "click_world 9000 7000 5780\nframes 3\nexpect_some_selected\n"]]) {
    const r = run(name, `wait complete\nwait 200\n${pre}${clicks}\nquit\n`, fixture, extra);
    check(`${name}: exits 0, no signal`, r.code === 0 && !r.signal, `${r.code} ${r.signal ?? ""} ${r.err.trim().split("\n").slice(-2).join(" | ")}`);
    expectations(name, r);
    if (name === "targets-s1") { // the cube click's own frame started within 33 ms (inputs.csv start_ms)
      let rows = [];
      try { rows = readFileSync(join(r.out, "inputs.csv"), "utf8").trim().split("\n"); } catch { /* none */ }
      const head = (rows[0] ?? "").split(","), si = head.indexOf("start_ms"), wi = head.indexOf("what");
      const cube = rows.slice(1).map((l) => l.split(",")).filter((x) => /view cube/.test(x[wi] ?? ""));
      const st = cube.map((x) => Number(x[si])).sort((a, b) => a - b);
      check(`${name}: ${cube.length} cube clicks, each one's frame started within 33 ms of the event (median ${(st[st.length >> 1] ?? NaN).toFixed(1)}, max ${(st[st.length - 1] ?? NaN).toFixed(1)} ms)`,
        cube.length >= 26 && st.every((v) => v <= 33));
    }
  }
  // ---- 2b. drags, hover, plan, Home, the wheel, the orbit's pivot, the pan, the double-click ----
  const r2 = run("nav", `
wait complete
wait 200
cam 0.9599 0.4887
frames 3
cube_drag 0 0 1 12 -8 0
expect_cam_delta -0.096 -0.064 1e-9
cam 0.9599 0.4887
frames 3
ring_drag S 60 0 0
expect_cam_delta -0.6 0 1e-9
cam -0.9599 0.4887
frames 3
hover_cube 0 0 1
frames 3
expect_cube_hover 0 0 1
cube_cell 0 0 1
shot hover.png
hover 0.5 0.5
frames 3
expect_cube_hover none
cube_button home
wait_anim
expect_home
wheel_keep 0.55 0.5 3
wheel_keep 0.52 0.47 -2
wheel_keep 0.47 0.53 4
cube_button home
wait_anim
orbit_keep 0.5 0.5 0.7 0.4 600
cube_button home
wait_anim
orbit_keep 0.52 0.48 0.3 0.6 600
cube_button home
wait_anim
pan_keep 0.5 0.5 0.65 0.45 500
cube_button home
wait_anim
pan_keep 0.48 0.52 0.3 0.6 500
action orthographic
frames 3
cube_button home
wait_anim
wheel_keep 0.55 0.5 3
cube_button home
wait_anim
orbit_keep 0.5 0.5 0.7 0.4 600
cube_button home
wait_anim
pan_keep 0.5 0.5 0.65 0.45 500
action orthographic
frames 3
dblclick 0.1 0.1
wait_anim
expect_fitted
cube_button home
wait_anim
orbit_keep 0.5 0.5 0.7 0.4 600
expect_orbit_from geometry
cube_button home
wait_anim
click_world 9000 7000 5780
frames 3
expect_some_selected
drag 0.04 0.96 0.2 0.9 400
frames 2
expect_orbit_from selection
cube_button fit_selection
wait_anim
expect_fit_selection
key escape
frames 3
expect_none
drag 0.04 0.96 0.2 0.9 400
frames 2
expect_orbit_from target
cube_button home
wait_anim
swheel 0.5 0.5 0.37 0.21 shift
frames 3
expect_cam panned
cube_button home
wait_anim
swheel 0.5 0.5 0 0.37
frames 3
expect_cam zoomed
wait 1100
pinch_keep 0.5 0.5 1.3
pinch_keep 0.52 0.48 0.8
wheel_keep 0.5 0.5 1
cube_button home
wait_anim
wait 1100
zoom_flick 0.5 0.5 10 1 300 0.33 0.40
cube_button home
wait_anim
wait 1100
zoom_flick 0.5 0.5 30 3.7 500 0.33 0.95
cube_button home
wait_anim
wait 1100
zoom_flick 0.5 0.5 10 -1 300 2.5 3.01
cube_button home
wait_anim
wait 1100
zoom_flick 0.5 0.5 1 3 0 0.879 0.881
cube_button home
wait_anim
wait 1100
zoom_flick 0.5 0.5 3 1 300 0.7 0.76
zoom_sky 0.04 0.06
cube_button home
wait_anim
wait 1100
zoom_flick 0.5 0.5 80 1 8000 0 100
expect_through
cube_button home
wait_anim
cam -0.9599 0.4887
frames 2
cam_mark
key left
wait_anim
expect_cam_delta 0.2618 0 1e-4
cam_mark
key up
wait_anim
expect_cam_delta 0 0.2618 1e-4
cam_mark
key right
wait_anim
key down
wait_anim
expect_cam_delta -0.2618 -0.2618 1e-4
cam_mark
key left shift
frames 2
expect_cam panned
cam_mark
key plus
frames 2
expect_cam zoomed
cam_mark
key minus
frames 2
expect_cam zoomed
cam_mark
key pageup
frames 2
expect_cam zoomed
key home
wait_anim
expect_home
key g
frames 2
expect_walk on
walk_hold w 1000
walk_hold d 1000
walk_hold a 500
walk_hold e 800
walk_hold s 1000
walk_look 50 -20
cam_mark
key f
key t
key o
frames 3
expect_walk_suspended 3
key escape
frames 2
expect_walk off
cube_button walk
frames 2
expect_walk on
key g
frames 2
expect_walk off
view Plan Niveau 1
frames 5
expect_no_cube
cube_button fit
wait_anim
expect_fitted
view
frames 5
expect_cube
quit
`, fixture);
  check("nav: exits 0, no signal", r2.code === 0 && !r2.signal, `${r2.code} ${r2.signal ?? ""} ${r2.err.trim().split("\n").slice(-2).join(" | ")}`);
  expectations("nav", r2);
  { // the hovered target's fill: the control accent (the theme's ink), never the selection's pink (ADR 0049)
    const at = r2.err.split("\n").find((l) => l.startsWith("drive: cube_cell 0 0 1 "))?.split(" ").slice(5).map(Number);
    let px = null;
    try { const img = readPng(join(r2.out, "hover.png")); if (at) { const i = (Math.round(at[1]) * img.width + Math.round(at[0])) * 4; px = [img.rgba[i], img.rgba[i + 1], img.rgba[i + 2]]; } } catch { /* none */ }
    const near = (c, h) => c && Math.max(...[0, 1, 2].map((k) => Math.abs(c[k] - parseInt(h.slice(1 + 2 * k, 3 + 2 * k), 16)))) <= 6;
    const themes = JSON.parse(readFileSync(join(CCORE, "native/ui/data/themes.json"), "utf8"));
    check(`nav: the hovered TOP is filled with ink ${themes.base.ink} (got rgb ${px}), not pink ${themes.base.pink}`, near(px, themes.base.ink) && !near(px, themes.base.pink));
  }

  // ---- 3. the pictures against the lab's ----
  const cases = JSON.parse(readFileSync(join(REFS, "cases.json"), "utf8")).cases;
  const keep = process.env.NAVCUBE_WRITE_NATIVE;
  if (keep) mkdirSync(keep, { recursive: true });
  for (const scale of [1, 2]) {
    const cs = cases.filter((c) => (c.scale ?? 1) === scale);
    const steps = cs.map((c) => `theme ${c.theme ?? "grey"}\n${c.flat ? "flat on" : "flat off"}\ncam ${c.yaw * D} ${c.pitch * D}\n${c.hover ? `hover_cube ${c.hover.join(" ")}` : "hover 0.3 0.6"}\nframes 4\ncube_rect\nshot ${c.name}.png`).join("\n");
    const r = run(`pictures-s${scale}`, `open :new\nwait 300\nframes 5\n${steps}\nquit\n`, null, scale === 2 ? ["--scale", "2", "--size", "1400x900"] : []);
    check(`pictures at scale ${scale}: exits 0`, r.code === 0 && !r.signal, `${r.code} ${r.signal ?? ""} ${r.err.trim().split("\n").slice(-2).join(" | ")}`);
    const rects = r.err.split("\n").filter((l) => l.startsWith("drive: cube_rect ")).map((l) => l.split(" ").slice(2).map(Number));
    cs.forEach((c, i) => {
      const rc = rects[i];
      let shot = null, ref = null;
      try { shot = readPng(join(r.out, `${c.name}.png`)); ref = readPng(join(REFS, `${c.name}.png`)); } catch (e) { check(`picture ${c.name}`, false, String(e)); return; }
      if (!rc) { check(`picture ${c.name}`, false, "no cube_rect"); return; }
      const nat = crop(shot, rc[0], rc[1], ref.width, ref.height);
      if (keep) writePng(join(keep, `${c.name}.png`), nat);
      const { share, mean } = compare(nat, ref);
      // the bound: font rasterisation and anti-aliasing (ImGui's FreeType-less atlas vs Chromium's, ImGui's 1 px AA fringe):
      // measured 0.6-2.9 % off by > 64 and a mean of 1.1-5.2 levels on the 19 cases; the old cube: 12.9 % and 24.3 (home)
      check(`picture ${c.name} (scale ${scale}${c.theme ? `, ${c.theme}` : ""}${c.hover ? `, hover ${c.hover}` : ""}): native = lab within font/AA tolerance (${(share * 100).toFixed(2)} % of pixels off by > 64, mean ${mean.toFixed(2)})`,
        share <= 0.05 && mean <= 9);
    });
  }
  return null;
}

try {
  const { vc } = await parity();
  const why = await app(vc);
  if (why) {
    if (REQUIRED) check(`the native app: ${why} (CCORE_NATIVE_REQUIRED=1)`, false);
    else console.log(`skipped (the app): ${why}`);
  }
} catch (e) {
  check("no exception", false, e.stack ?? String(e));
} finally {
  rmSync(tmp, { recursive: true, force: true });
}
console.log(`${passed} passed, ${failed} failed`);
process.exit(failed ? 1 : 0);
