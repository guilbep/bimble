# NAVFEEL: the navigation's cadence and latency on a simulated display (committed, synthetic)

`ccore/test/native_feel_test.mjs`, 30 Nov 2026. Apple M1 Pro (Asahi Linux, Mesa Honeykrisp), on mains, power profile
"performance", offscreen at 968 x 668 logical px, scale 2 (1936 x 1336 px). The display is simulated (`--display-hz`):
vblanks at the rate, FIFO with 3 images (acquire waits until frame j - 2 is shown) or mailbox (the newest finished frame at
each vblank), a buffer due 1 ms before its vblank. A frame's end is its fence seen passed (`app_fence_peek`, to about a
millisecond). Events at 125 Hz with their own time stamps (`feel_drag`): a view-cube drag of 24 x 12 logical px over 2 s,
then an orbit of 300 x 60 px over 2 s. Scene: 17 links of `native/bench/make_links.mjs` (17 x 160 unique closed meshes of
about 600 triangles; 0.6-1.0 M triangles drawn while moving).

"Off" is NUI4's loop: `nav_cadence=0 nav_late_input=0 budget_window=1 nav_smoothing_ms=0`, FIFO (the window's vsync).

| Run | Gesture | Frames (3D / UI alone / stale / still) | Interval median, range | Input -> present median / p95 |
|---|---|---|---|---|
| Off, FIFO 120 Hz | cube drag | 217 / 4 / 0 / 0 | 8.3, 8.3-16.7 ms | 25.1 / 29.1 ms (3.49 refreshes) |
| Off, FIFO 120 Hz | orbit | 252 / 2 / 0 / 0 | 8.3, 8.3-16.7 ms | 24.3 / 28.6 ms (3.44) |
| Defaults, FIFO 120 Hz (`present_mode=vsync`) | cube drag | 205 / 0 / 0 / 0 | 8.3, 8.3-8.3 ms | 22.1 / 25.4 ms (3.05) |
| Defaults, FIFO 120 Hz | orbit | 237 / 0 / 0 / 0 | 8.3, 8.3-16.7 ms | 21.6 / 25.3 ms (3.03) |
| **Defaults, mailbox 120 Hz** | cube drag | 213 / 0 / 0 / 0 | 8.3, 8.3-16.7 ms | 14.8 / 18.8 ms (2.26) |
| **Defaults, mailbox 120 Hz** | orbit | 248 / 0 / 0 / 0 | 8.3, 8.3-16.7 ms | 15.6 / 20.3 ms (2.43) |
| Defaults, mailbox 60 Hz | cube drag | 213 / 0 / 0 / 0 | 16.7, 16.7-16.7 ms | 18.7 / 26.7 ms (1.60) |
| Defaults, mailbox 60 Hz | orbit | 245 / 0 / 0 / 0 | 16.7, 16.7-33.3 ms | 19.9 / 27.9 ms (1.67) |

The light fixture scene (17 copies of the test's IFC fixtures), mailbox 120 Hz: 8.9 / 12.9 ms (1.55 refreshes); off: 18
frames of the UI alone a gesture, 26.7 / 30.4 ms (3.65).

**The wheel**: one notch eased over 27 frames (`nav_smoothing_ms` 100; 0: 1 frame); the end equal to the unsmoothed
notch's to the last digit (largest relative difference 0); the point under the cursor within 1 px at every frame.
**Inertia**: off (the default), 0 rad after the release; on (200 ms), 0.89 rad.

## The open goal at 120 Hz

120 Hz goal: input -> present p95 <= 2 refreshes (16.7 ms): measured 18.8-20.3 ms (2.26-2.43 refreshes) on this scene, needs
a moving frame under ~7.7 ms (today ~8.4 ms: start -> submit 3.4 ms, of which the 3D record 2.1 ms; GPU 5.0 ms). With one
shown frame a refresh and an event at a random phase, p95 >= the frame's cost + 0.95 refresh + the compositor's 1 ms.
Skipping the 3D draw (`bench_skip=2`) gives 15.4 ms (1.85 refreshes): the draw is the part to make cheaper while moving.
The owner's line (60 fps, input -> frame under 33 ms) is met at every simulated rate (the test's check).
