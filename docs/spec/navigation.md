# 3D navigation: one rule for the native app and the web lab

The rule is the same in the native app (`bimble`) and the web lab. Its decisions are in ADR 0084's NAVCUBE amendment
(decisions 34-39). The owner (Pierre) decided four rules on 30 Nov 2026: the touchpad's scroll, the zoom step, the keys and walk mode. The native app implements
this file (`ccore/native/ui/tools.c` nav_*, `desktop.c`, `viewcube.c`). The web lab follows in its own ticket:

- `web-ui/src/viewcube.ts`, `gl/nav.ts` and `glviewport.ts` (the lab's 3D view);
- the lab's key table `web-ui/src/shell/keys.ts` (it is exported to `ccore/native/ui/data/keys.json`).

Units: a "lab px" is a CSS pixel (a logical pixel in the app). A notch is one detent of a mouse wheel.

## The point under the pointer

The orbit, zoom and pan act about the point under the pointer. That point is the geometry under the pointer in the
last complete picture:
- the app reads it from the last 3D frame's depth target (one pixel, read back asynchronously);
- the lab reads its pointer readout, or one pixel while the GPU is idle.

A press is never held back for this read. When no point is known:

| What | Point used when none is known |
|---|---|
| Orbit | the selection's centre, else the orbit target |
| Zoom | the last pivot's depth along the cursor's ray, else the plane through the target. Never a point at infinity: a zoom over empty sky does not jump |
| Pan | the target's depth |

## Mouse

| Gesture | 3D view | Plan or section (2D) |
|---|---|---|
| Left drag | Orbit about the point under the press, 0.008 rad/px, pitch within ±1.57 rad. A marker shows the pivot | Pan |
| Shift + left drag, right drag, middle drag | Pan: the grabbed point stays under the cursor | Pan |
| Click | Pick (Ctrl / Cmd: add to the selection) | Pick |
| Double-click | Fit all, animated | Fit the plan |
| Right click | Context menu (the element under it is picked first) | Context menu |
| Wheel | Zoom about the point under the cursor (see "Zoom step") | Zoom about the pointer |
| Shift + wheel | Pan (both axes) | Pan |
| Ctrl + wheel | Zoom | Zoom |

A press becomes a drag after 4 lab px.

## Touchpad

| Gesture | Action |
|---|---|
| Two-finger scroll | **Zoom**, as the wheel (the owner, 30 Nov: "scroll on touch pad should not vertically pan but zoom in/out") |
| Shift + two-finger scroll | Pan |
| Pinch | Zoom about the pointer |
| Click / tap-to-click | As the mouse |

The `wheel_mode` setting selects what a scroll does:

| Value | Every scroll | Notes |
|---|---|---|
| `zoom` | Zooms | The default |
| `pan` | A fractional (touchpad) scroll pans | |
| `auto` | A touchpad pans, a wheel zooms | NUI3's old rule |

A setting that a user made is kept.

## Touch screen (phones, tablets)

| Gesture | Action |
|---|---|
| One finger drag | Orbit (a plan: pan). It starts after 10 lab px (a finger's tap moves more than a mouse's click) |
| Two fingers | Pan by their midpoint, and pinch zoom about their midpoint, in one gesture. The pivot is the point under the midpoint when the second finger lands |
| A finger lifted or added | The gesture is anchored again where the fingers are: the view never jumps. One finger left goes on as a one-finger drag |
| Tap (moved under 10 lab px) | Pick |
| Double-tap (within 350 ms and 30 lab px) | Fit the tapped element, else fit all (a plan: fit the plan) |
| Long press (500 ms, moved under 8 px) | Context menu |
| The system takes the gesture (`pointercancel`) | The gesture ends as a lift, never as a tap |

A touch-screen pinch is direct manipulation: the model follows the fingers. So the zoom's per-event and per-second
clamps ("Zoom step") do not apply to it; the distance limits do. A touch screen has no kinetic stream to tame.

On a touch screen (a coarse pointer), the view cube is 150 px and its buttons 44 px high. A tap on the cube takes the
whole face under the finger (its edge and corner cells too): a face is at least 45 px, an edge band 8 px.

The lab draws at most `render_dpr_max` (default 2) device pixels per lab px (a phone at dpr 3 draws 2.25 times the
pixels of dpr 2). It is a lab setting (Performance › Optimisations), not the app's.

## Zoom step

The owner, 30 Nov: "zoom speed is like light speed, it should feel a bit relative to the distance to elements".

- **The step is a fraction of the distance.** The camera is scaled about the pivot: it moves the same fraction of its
  distance to the point under the cursor at each step. A step therefore never passes through the pivot.
- **One notch is 100 lab px**, factor e^(0.001 px · zoom_speed): ×0.905 in, ×1.105 out. A touchpad's fractions count by
  their share of a notch. A pinch of scale s counts as ln(s) / 0.1 notches.
- **At most 12 % per event** (`zoom_step_max`): one event moves the camera at most 12 % of its distance to the pivot.
- **At most ×3 a second** (`zoom_rate_max`), each way, over the last second. A touchpad's kinetic stream after the
  fingers lift (SDL and browsers do not flag it) cannot fly.
- **Dolly through.** Within 400 mm of the pivot (`zoom_dolly_mm`), a zoom-in moves the camera along the cursor's ray by
  max(the step, 100 mm × zoom_speed) (`zoom_dolly_step_mm`), and the pivot is read again at the next step. One can
  enter a building, a room and a wall's far side.
- **The orbit distance stays within 10 mm and 1e8 mm.** An orthographic camera's height follows the distance, so the
  switch keeps the framed size.
- **`zoom_speed`** (0.25× to 4×, default 1×) is in Settings › Navigation.
- **The session log**: each second of zooming is logged with its device, its events, its factor and how many were
  clamped.

The arithmetic is one pure function in each product, compared on one table by `native_viewcube_test` (NAVFEEL): the
native app's `viewcube.c` `vc_zoom_step(state, steps, kind, zoom_speed, step_max, rate_max, now_ms)` returns the log of the
factor and whether it was clamped (1 the step's cap, 2 the rate), and `vc_zoom_dolly(dist_pivot, factor, dolly_mm,
dolly_step_mm)` the dolly's move (0: none). The lab's `gl/nav.ts zoomStep` takes the same arguments in the same order, with a
state `{ t: [], lf: [], n: 0 }`, and returns `{ lf, clamped }`.

Measured in the native app (`native_viewcube_test`): 10 notches in 300 ms give ×0.37 of the distance (bounds 0.33 to
0.40). A touchpad flick of 30 events of 3.7 in 500 ms gives at most ×3 in 1 s (bound ≥ 0.33; it gave ×0.0005 before
the clamps).

## Motion (NAVFEEL, 30 Nov 2026)

The owner, 30 Nov: "the view cube doesn't feel very responsive? … acceleration? inertia?". The sources are in
`docs/research/2026-11-30-navigation-feel.md`; the native app's measurements in ADR 0084's NAVFEEL amendment.

| What | Rule | Setting, default (off value) |
|---|---|---|
| Drags (orbit, pan, the cube, the ring, walk look) | Direct: the camera is the pointer's at every frame. No smoothing, no acceleration | none |
| A wheel notch, a zoom key (`+ - Page Up Page Down`) | Eased toward its exact end about the same pivot: each frame applies the share k = 1 - e^(-dt / tau) of the log of the factor left, tau = ms / 3 (dt in ms, so the motion is the same at any frame rate). The end is snapped when 0.02 % of the distance is left, so the final camera is exactly the unsmoothed one. A new notch at the same pointer adds to the end; a notch elsewhere first jumps to the end. A dolly step (within `zoom_dolly_mm`) moves along the ray the same way and snaps within 0.5 mm. A touchpad's scroll and a pinch are not eased (their events are fine already) | `nav_smoothing_ms` 100 (0) |
| After a drag's release | Inertia: the speed over the last 60 ms goes on and decays as e^(-t / tau) (the distance over dt: v tau (1 - e^(-dt / tau))); stops under 10 px/s, at a press or a wheel. No throw when the pointer stopped before the release | `nav_inertia_ms` 0, off (200 when on) |
| The cube's click, Home, Fit | Turns in `anim_ms` with smoothstep (unchanged) | `anim_ms` 300 (0: a jump) |
| A gesture | Ends at the button's release (a wheel's or a turn's last move) plus a hold; while it runs, every frame drawn is a moving frame and the picture is not drawn whole | `nav_hold_ms` 150 |

The web lab's equivalent of the cadence is its `requestAnimationFrame` loop: it draws a frame only when the camera or the
overlay changed, never a still (full detail) frame while a button is held.

## Keys

All keys go through the key table (`web-ui/src/shell/keys.ts` KEYS, exported to `keys.json`). They are never active
while a text field has focus, and they are shown in Keyboard shortcuts.

| Key | Action | Context |
|---|---|---|
| F | Fit all | view |
| O | Orthographic on and off | 3D |
| T | Top: pitch 1.5 rad, north up, the projection kept | 3D |
| Arrow left / right | Orbit the yaw by 15° about the target | 3D |
| Arrow up / down | Orbit the pitch by 15° about the target | 3D |
| Shift + arrows | Pan by 10 % of the view's height | view |
| `+` (`=`), `-`, Page Up, Page Down | Zoom about the view's centre by one notch | view |
| Home | Home view: yaw −55° + project north, pitch 28°, fit all | 3D |
| G | Walk mode on and off | 3D |
| Escape | Leaves walk mode first, then the layers it already had | anywhere |

## The view cube

The cube is viewcube.ts and viewcube.rs:
- 120 px at the view's top right, 26 targets (faces, edges and corners);
- a click turns the camera there in 300 ms (`anim_ms`), with smoothstep (the ViewCube paper animates in 0.5 s, Blender in
  200 ms: 300 ms is kept);
- a drag on the cube orbits (0.008 rad/px), a drag on the ring turns about the vertical (0.01 rad/px). **What the press was
  on decides for the whole drag** (`cube_drag_mode` press, the default since NAVFEEL2; `pointer` is the old rule of
  viewcube.ts and viewcube.rs `show`: where the pointer is now decides at each move). The old rule switched a drag that
  started on the cube to a yaw-only turn, 25 % faster, whenever the pointer crossed the cube's outline (the cube turns under
  the pointer), and back: pulled 100 px down from the front face, out of the cube, the camera's pitch turned 0.16 rad
  instead of 0.8. The rule is one pure function in the native app (`viewcube.c` `vc_cube_drag_ring`, `vc_cube_drag_turn`)
  on `native_viewcube_test`'s parity table;
- the hovered target is filled in ink, never pink;
- project north turns the cube and its ring (N in red).

Under the cube: Home, Fit all, Fit sel. (while something is selected), and Walk (G). A plan or a section has no cube
and no Home: Fit all stays.
In the lab, Fit sel. fits the selected elements' boxes from the page's mesh (the same boxes the core reads; the app calls
`cc_session_selection_bounds`).

## Walk mode (G; Escape leaves)

The mode is first person: the eye is the pivot. While the mode is on, the letter shortcuts are suspended and the
status bar says "Walk · 1.4 m/s".

| Input | Action |
|---|---|
| W / S | Forward and back along the view's horizontal direction. With `walk_fly` on, along the true view direction |
| A / D | Strafe left and right |
| Q / E | Down and up (the only way the eye height changes) |
| Left drag | Look around from the eye: yaw and pitch, 0.004 rad/px, the eye position unchanged |
| Wheel | The walk speed ×1.25 or ÷1.25 per notch (not a zoom) |
| Shift / Ctrl | ×4 faster / ×¼ slower while held |
| Escape or G | Back to orbit, with the target in front of the eye at the walk's look distance |

The walk speed is in mm per second:
- The default is 1.4 m/s at a building's scale: the scene's box diagonal / 60, within 0.5 m/s and 20 m/s.
- Movement is time-based (it uses dt). It starts and stops over a 150 ms ramp.
- The near plane is 10 mm, so the eye can stand in a room. There is no collision: one walks through walls.
- In the lab, Alt also slows to ×¼: a browser closes its tab on Ctrl + W and a page cannot stop it.
- On a touch screen there is no walk control yet. It would be a joystick on the screen's left for W A S D and a drag on
  the right for the look.
