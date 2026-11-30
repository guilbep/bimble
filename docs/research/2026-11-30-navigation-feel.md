# How good 3D viewers make navigation feel right, and what Bimble adopts (ticket NAVFEEL, 30 Nov 2026)

The owner (Pierre), 30 Nov 2026, minutes after the new view cube: "the view cube doesn't feel very responsive? maybe look
how to properly code it by searching the web? acceleration? inertia?" This page keeps what the sources say, with the page
opened for each fact. "Unverified" means the fact came from a search snippet or memory, not from a page that was read.
What was measured in Bimble is in the journal `docs/journal/2026-11-30-navfeel.md` and ADR 0084's NAVFEEL amendment.

## 1. The ViewCube itself

Khan, Mordatch, Fitzmaurice, Matejka, Kurtenbach, "ViewCube: a 3D orientation indicator and controller", I3D 2008
([PDF, Autodesk Research](https://research.autodesk.com/app/uploads/2023/03/viewcube-a-3d-orientation.pdf_recsg8BsEjf1BeIbZ.pdf)):

- A click on a face, an edge or a corner animates the camera there "over 0.5 seconds". The paper names no easing curve.
  It uses the local up vector for the top and bottom faces and the global up vector elsewhere, so the model does not roll.
- A fit to the view is applied during the transition.
- A drag on the cube is a free "arcball-style direct manipulation of the camera position". Within 10° of one of the 26
  views the camera snaps to it ("snap-and-go"); the cube's outline turns from dashed to solid on an exact view.
- The hit zones on the cube's border are "more than twice as large as they appear to be".
- The study (18 subjects, 4,320 trials): the drag with snapping was 2.1 times faster than choosing from a list, and
  subjects preferred it strongly. The click was not significantly faster than the list; the authors suggest the time lost
  was "perhaps due to the cost of the animated transitions". "The quick model rotation is visually jarring but gives
  better performance."

Autodesk's products keep the same options, as settings: "Snap to Closest View" (when dragging), "Zoom to Extents After
View Change", "Use View Transitions When Switching Views", "Keep Scene Upright"
([AutoCAD 2018](https://help.autodesk.com/cloudhelp/2018/ENU/AutoCAD-Core/files/GUID-78043EE2-114B-4F08-BFD7-7E5E429708A9.htm),
[Revit](https://help.autodesk.com/cloudhelp/2020/ENU/Revit-Customize/files/GUID-514BB275-00F6-424A-AA94-1C5A4DBB9234.htm),
[Navisworks 2024](https://help.autodesk.com/cloudhelp/2024/ENU/Navisworks/files/GUID-FDEFE27F-0A36-466F-9F0A-A21626030062.htm),
[Inventor 2026](https://help.autodesk.com/cloudhelp/2026/ENU/Inventor-Help/files/GUID-F91783E5-41BC-46BC-B0CF-9D07FE75C574.htm)).
Navisworks and Inventor warn that large scenes "may reduce frame rate and make animation less smooth". The pages do not
give the defaults (unverified).

**For Bimble.** The cube's drag must follow the pointer directly (the fast, preferred mode). The click's turn may stay
short: the paper's own data say the animation costs time. Bimble's turn is 300 ms (lib.rs `TURN_SECONDS`); Blender's
smooth view is 200 ms (below). Snapping within 10° on release is the paper's; it changes the rule both products share, so
it is proposed in the spec, not done here.

## 2. Camera smoothing and inertia

- **Frame-rate-independent smoothing.** Exponential smoothing toward a target with x += (target - x) (1 - e^(-dt / tau))
  gives the same motion at any frame rate. A per-frame factor does not: "if we change the framerate … we get different
  behavior" (Daniel Holden, [spring-roll-call](https://theorangeduck.com/page/spring-roll-call), with the half-life form
  1 - e^(-ln 2 dt / halflife) and the critically damped spring). Ryan Juckett: a critically damped spring "will reach
  equilibrium as fast as possible without oscillating", solved in closed form
  ([damped springs](https://www.ryanjuckett.com/damped-springs/)).
- **three.js OrbitControls**: `enableDamping` is `false` by default, `dampingFactor` 0.05, applied per `update()` call
  ([docs](https://threejs.org/docs/pages/OrbitControls.html)). The factor has no time argument, so the damping depends on
  the frame rate (our inference). `zoomToCursor` is `false` by default.
- **camera-controls** (the library many web BIM viewers use): `smoothTime` 0.25 s, `draggingSmoothTime` 0.125 s,
  `update(delta)` takes the time ([README](https://github.com/yomotsu/camera-controls)).
- **Blender**: `smooth_viewtx = 200` ms ([userdef_default.c, v4.2.0](https://raw.githubusercontent.com/blender/blender/v4.2.0/release/datafiles/userdef/userdef_default.c)):
  the "Time (in milliseconds) the animation takes when changing views … Reduce to zero to remove the animation"
  ([manual](https://sources.debian.org/src/blender-doc/4.3-1/manual/editors/preferences/navigation.rst)). Zoom to mouse
  position and Auto Depth are off by default (absent from the default flags). Blender has no orbit inertia.
- **Unity's Scene view**: Camera Easing ("ease in and out of motion") and Acceleration
  ([manual 2022.1](https://docs.unity3d.com/2022.1/Documentation/Manual/SceneViewCamera.html)); easing 0.1 to 2 s
  ([script reference](https://docs.unity.com/en-us/engine/current/script-reference/unityeditor/sceneview/camerasettings)).
  Defaults unverified.
- **Inertia defaults.** Cesium: on (`inertiaSpin` 0.9, `inertiaTranslate` 0.9, `inertiaZoom` 0.8; 0 is none)
  ([ScreenSpaceCameraController](https://cesium.com/learn/cesiumjs/ref-doc/ScreenSpaceCameraController.html)), a globe.
  xeokit (a BIM viewer): `rotationInertia` 0, `dollyInertia` 0, `panInertia` 0.5
  ([CameraControl](https://xeokit.github.io/xeokit-sdk/typedocs/classes/CameraControl.html)). iTwin.js: on, 500 ms
  ([ViewingInertia](https://www.itwinjs.org/v1/reference/imodeljs-frontend/tools/toolsettings/viewinginertia)). The
  Autodesk Viewer lists no inertia setting
  ([settings](https://help.autodesk.com/cloudhelp/ENU/ADSKVIEWER-Help/files/AutodeskViewerTools/ADSKVIEWER_Help_AutodeskViewerTools_ViewerSettings_html.html)).
  SolidWorks, Fusion 360, Revit, FreeCAD, Rhino: unverified (pages not read). No source read says inertia hurts
  precision; the CAD products read have none on rotation.
- **Touchpads.** libinput does no kinetic scrolling: the program decides, "upon finger release start a kinetic scrolling
  motion", and cancels it on a key press or when the pointer leaves
  ([libinput: scrolling](https://wayland.freedesktop.org/libinput/doc/latest/scrolling.html)).

**For Bimble.** Drags stay direct, with no smoothing (the cube, the orbit, the pan). Inertia is a setting, off by default
(the BIM viewers' and Blender's choice; Cesium's globe is not CAD). Discrete inputs (a wheel's notch, a zoom key) are eased
toward their exact end with the frame-rate-independent form, over about 100 ms (camera-controls' dragging smooth time is
125 ms, Blender's view change 200 ms). The end is snapped, so the final camera is exactly what the input asked.

## 3. Input latency

- **Queued frames.** A queue of finished frames waiting for the display costs a refresh each. Microsoft: with the default
  queue, "the game is always waiting almost a full extra frame between the time it renders and the time it presents"; the
  fix is to wait first, then read the input, update, render and present
  ([DXGI 1.3 swap chains](https://learn.microsoft.com/en-us/windows/uwp/gaming/reduce-latency-with-dxgi-1-3-swap-chains)).
  Android: queue-stuffing "introduces an extra frame of latency"; "if the game samples input before the frame, input
  latency gets worse" ([frame pacing](https://developer.android.com/games/sdk/frame-pacing)). Meta's late latching removes
  "up to 1 additional frame worth of latency" ([late latching](https://developers.meta.com/horizon/documentation/unity/enable-late-latching/)).
- **Present modes.** Vulkan's FIFO waits for the vblank and is always there; MAILBOX keeps one waiting image that a newer
  one replaces, without tearing; IMMEDIATE tears
  ([VkPresentModeKHR](https://docs.vulkan.org/refpages/latest/refpages/source/VkPresentModeKHR.html)). SDL3:
  VSYNC "disallows tearing at the cost of visual latency", MAILBOX is "similar to VSYNC, but with reduced visual latency"
  ([SDL_GPUPresentMode](https://wiki.libsdl.org/SDL3/SDL_GPUPresentMode)); frames in flight default 2, from 1 to 3,
  "lower values decrease visual latency at the expense of throughput"
  ([SDL_SetGPUAllowedFramesInFlight](https://wiki.libsdl.org/SDL3/SDL_SetGPUAllowedFramesInFlight));
  `SDL_AcquireGPUSwapchainTexture` "may block on vblank" in VSYNC
  ([wiki](https://wiki.libsdl.org/SDL3/SDL_AcquireGPUSwapchainTexture)).
- **Wayland.** fifo-v1 makes a display refresh a condition of the next commit
  ([fifo-v1](https://wayland.app/protocols/fifo-v1)); commit-timing-v1 presents "as closely as possible to, but not
  before, a specified time" ([commit-timing-v1](https://wayland.app/protocols/commit-timing-v1)); presentation-time gives
  the real display time of each frame ([presentation-time](https://wayland.app/protocols/presentation-time)). SDL 3.4
  exposes none of them to the program. SDL's Wayland backend sends the pointer's motion of a Wayland frame together
  ([SDL commit 9ff0438](https://discourse.libsdl.org/t/sdl-wayland-send-motion-events-in-a-frame/60228)). Hyprland:
  tearing only for a fullscreen window with `allow_tearing` and a rule; `render:direct_scanout` 0 by default
  ([tearing](https://wiki.hypr.land/0.54.0/Configuring/Tearing/), [variables](https://wiki.hypr.land/0.54.0/Configuring/Variables/)).
  No measured Hyprland latency was found.
- **What is felt.** MacKenzie and Ware: at 75 ms of lag "the effect is easily measured"; at 225 ms movement time rose
  64 % and errors 214 % ([CHI 93](https://www.yorku.ca/mack/CHI93b.html)). With a mouse, latency is perceived from about
  60 ms ([Forch et al. 2017](https://research.uni-luebeck.de/en/publications/are-100-ms-fast-enough-characterizing-latency-perception-threshol/)).
  The just noticeable difference for dragging is 55 ms on a touchpad and 11 ms on a touch screen, and an improvement of
  8.3 ms can be noticed (Deber et al. 2015, cited in [arXiv 2408.02525](https://arxiv.org/pdf/2408.02525); the original
  was not read). 0.1 s is the limit of "instantaneous" ([Nielsen](https://www.nngroup.com/articles/response-times-3-important-limits/)).

## 4. Frame pacing and adaptive detail

- "Short frames followed by long frames are perceived by the player as stuttering"; the steady rates on a 60 Hz display
  are 60, 30 and 20 fps (Android, [frame pacing](https://developer.android.com/games/sdk/frame-pacing)).
- Unreal's dynamic resolution holds a frame-time budget with hysteresis: a headroom under the budget, a change threshold
  ("if the value is too small, it may end up constantly changing the resolution"), a minimum number of frames between
  changes, and a history ([dynamic resolution](https://dev.epicgames.com/documentation/en-us/unreal-engine/dynamic-resolution-in-unreal-engine)).

## 5. What Bimble adopts, ranked, and the measurement that proves each

Each is a setting with a good default and an off value (the owner's rule).

1. **No frame of the UI alone in the middle of a gesture, and no still frame in it** (`nav_cadence`, on). A gesture ends
   at the button's release plus `nav_hold_ms` (150), not when one event interval passes without motion. *Proof:* the
   timeline of a scripted 2 s cube drag on a simulated 120 Hz display: every frame a 3D moving frame, none of the UI
   alone, no still frame inside.
2. **The present mode** (`present_mode`, mailbox when the window offers it; vsync the off value), a frame with input
   started at most every min(refresh / 2, 4 ms). FIFO keeps up to the swapchain's depth of finished frames waiting for the
   display. *Proof:* input -> present, median and p95, on the simulated display in both modes; on the owner's machine, the
   session log's per-gesture line. Measured (synthetic, 120 Hz): p95 25.4 ms with FIFO, 18.8 ms with mailbox
   (`ccore/results/native/navfeel.md`).
3. **The input read after the swapchain's wait** (`nav_late_input`, on): the camera is the latest event's.
   *Proof:* the same timeline, input -> present.
4. **The moving budget on the GPU's own time, with hysteresis** (`budget_window`, 6 frames, cut above 85 % of the
   target, give back below 50 % twice): no oscillation. *Proof:* the number of detail changes per gesture.
5. **Drags direct; the wheel eased** (`nav_smoothing_ms`, 100; 0 off), frame-rate independent, the end exact, the pivot
   kept. *Proof:* the final camera equal to the unsmoothed run's, the pivot within 1 px at every frame.
6. **Inertia a setting, off** (`nav_inertia_ms`, 0). *Proof:* off, the camera does not move after the release.
7. **The cube's turn stays 300 ms** (`anim_ms`; the paper's 0.5 s and Blender's 200 ms on either side). Snapping a cube
   drag within 10° of a view on release (the paper) is proposed for the shared spec.

Not adopted, with the reason:
- **The cube drawn ahead of a late 3D frame** (the cube "leads"): the cube is drawn in the same command buffer, on the one
  GPU queue SDL gives, after the 3D frame, and the 3D frame is recorded on the main thread. A frame of the cube alone
  cannot overtake a late 3D frame; it would only add a frame with a stale picture. Holding the 3D frame within the
  cadence (2, 4) is the fix.
- **Frames in flight 1 during a gesture**: on the simulated display it changed nothing (the waiting frames are the
  swapchain's, not SDL's); kept at 2.
- **Acceleration**: no CAD product read accelerates the orbit; the drag stays 0.008 rad per px.
