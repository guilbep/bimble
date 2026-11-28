# NUI4: the owner's real session, the input instrument, the fit, the defaults: synthetic A/B (committed)

Offscreen, `bimble --offscreen --size 1492x790 --scale 2` (2984x1580; the 3D view 2392x1084), Apple M1 Pro (Asahi, Mesa
Honeykrisp), 28 Nov 2026. Power: **mains, power profile "performance"** for every run below (battery against mains moves
the numbers by tens of percent, and `--compare` now warns when runs differ). Other builders were running (load 6-9).

"Old" is `next` 5583804 (NUI3 + MACAPP). "NUI4" is this branch, with its defaults:
- the cross-link shell off (`shell_mode`), and no shell baked (`BIMBLE_TILES` shell=0);
- `still_ramp` on;
- `pick_quick`, `anim_ms` 250, `section_cull`, `input_quiet_ms` 200.

Each binary uses its own warm cache folder. The owner's project's tables are in the ticket's report (private data).

## 17 synthetic links (`native/bench/make_links.mjs`: 17 x 400 unique closed meshes)

The script: link the folder; an orbit and four wheel steps; two picks; Top; Fit all; a pick; a drag. Two runs of each,
alternating old and NUI4.

| | old | NUI4 | old | NUI4 |
|---|---|---|---|---|
| first picture (process start) | 54 ms | 54 ms | 57 ms | 55 ms |
| complete | 12,441 ms | 6,565 ms | 11,768 ms | 6,759 ms |
| moving frame median / p95 | 9.9 / 21.6 ms | 9.0 / 12.8 ms | 10.9 / 15.1 ms | 9.2 / 12.5 ms |
| still frame median / p95 | 10.5 / 18.0 ms | 9.4 / 19.4 ms | 10.5 / 17.9 ms | 9.9 / 17.8 ms |
| input -> frame median / p95 / max | 10.3 / 21.9 / 50.4 ms | 9.0 / 11.9 / 15.8 ms | 11.4 / 15.7 / 19.9 ms | 8.8 / 13.7 / 16.6 ms |
| input -> app work done median / p95 / max (old: to the next frame's UI) | 2.1 / 8.0 / 43.5 ms | 0.4 / 0.5 / 1.0 ms | 5.1 / 8.0 / 13.5 ms | 0.4 / 0.7 / 1.1 ms |
| input -> its frame started median / p95 / max | - | 0.1 / 0.1 / 0.2 ms | - | 0.1 / 0.1 / 0.2 ms |
| memory peak | 426 MB | 138 MB | 492 MB | 137 MB |
| triangles moving / still (median) | 3.58 M / 2.92 M | 3.45 M / 2.92 M | 3.47 M / 2.92 M | 3.44 M / 2.92 M |

- "Complete" and the peak memory fall because the old build computed the cross-link shell beside the loaders (its
  default, priority).
- The still p95 is the same within the noise. On these small sets the ramp of the still frames (`still_ramp`) does not
  pay. On the owner's project it lowered the still p95 in both orders.
- The old "app work" ran to the next frame's UI, so it included that frame's wait for the GPU. NUI4 measures the input's
  own frame.

## Indexing with and without the shell bake (`BIMBLE_TILES` shell=0)

| set | with the shell (the old default) | without (NUI4's default) |
|---|---|---|
| 17 synthetic links, a fresh cache (convert + index), two runs | 16.5 / 13.8 s | 12.7 / 11.7 s |
| the owner's 17 links, re-indexing only | 95 s | 55 s |

## The checks

- **The truth test** (each 3D frame with and without occlusion, the ids compared), the owner's project, the orbit-zoom
  gesture: 1,960 frames, 0 missing.
- **`section_cull`**, the owner's project: a box set by numbers, the same camera (`look_box`), no GPU budget, cull off
  against on. 0 of 2,592,928 view pixels differ at the settled view, with 5.88 M triangles against 18.29 M.
- **`native_pick_test`**: every quick pick equals the full frame's.
  - Strict: the fixture with the defaults, and the fixture and six links with occlusion off, at scale 1 and 2.
  - No pick in a moving frame used the id target.
  - The six links overlap at one origin, so with occlusion the full path's own answer at a coplanar tie depends on the
    frame before it. That agreement is reported, not asserted.
- **`native_geo_test` geo-fit**: the first section box is 18.3 m around the building, not 2,600 km. The local link is left
  out, then fitted alone. With one of its elements selected, the building is left out.
- **Memory**: 10 minutes of scripted section boxes, handle drags, orbits, wheels, view-cube clicks and picks on the owner's
  project. The heap went from 264 to 267 MB over 8 minutes. The ASan build (detect_leaks on; Mesa, SDL and Vulkan
  suppressed) ran 25 cycles of it: no error and no leak report.
