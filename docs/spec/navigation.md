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
| One finger drag | Orbit (a plan: pan) |
| Two fingers | Pan by their midpoint, and pinch zoom about their midpoint, in one gesture |
| Tap | Pick |
| Double-tap | Fit all |
| Long press (500 ms, moved under 8 px) | Context menu |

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

Measured in the native app (`native_viewcube_test`): 10 notches in 300 ms give ×0.37 of the distance (bounds 0.33 to
0.40). A touchpad flick of 30 events of 3.7 in 500 ms gives at most ×3 in 1 s (bound ≥ 0.33; it gave ×0.0005 before
the clamps).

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
- a click turns the camera there in 300 ms (`anim_ms`), with smoothstep;
- a drag on the cube orbits (0.008 rad/px), a drag on the ring turns about the vertical (0.01 rad/px);
- the hovered target is filled in ink, never pink;
- project north turns the cube and its ring (N in red).

Under the cube: Home, Fit all, Fit sel. (while something is selected), and Walk (G). A plan or a section has no cube
and no Home: Fit all stays.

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
