# Architecture decision records

Short records of decisions: the problem, what we chose, what we rejected, evidence, and when to revisit.
Humans and agents read these before changing anything structural (see `CLAUDE.md`). New decision → new file;
a decision that changes an old one says which one it supersedes.

| # | Decision | Status |
|---|---|---|





```
| [0001](0001-iteration-1-stack.md) | Rust core, own wgpu renderer, IFC-typed native format | Accepted |
| [0002](0002-pure-rust-ifc-reader-for-display.md) | Pure-Rust IFC reader for display; IfcOpenShell as reference | Accepted |
| [0003](0003-scope-and-data-model.md) | Structural scope; IFC as the model; `.bimble` as a superset; `.b3d` cache | Accepted |
| [0004](0004-versioning-model.md) | Stable ids, canonical form, hashes, semantic diff ("GitHub for building models") | Accepted; store in 0017 |
| [0005](0005-commands-undo-transactions.md) | All changes are Commands; undo via inverses; atomic groups | Accepted |
| [0006](0006-rendering.md) | Drawing-style rendering, offscreen target, redraw on change | Accepted |
| [0007](0007-units-precision-tolerances.md) | Units, precision, tolerances | Accepted |
| [0008](0008-untrusted-input-and-client-data.md) | Untrusted-input limits; client data stays out of the repo | Accepted |
| [0009](0009-testing-ci-releases.md) | IfcOpenShell oracle, CI with software GPU, release workflow | Accepted |
| [0010](0010-geometry-kernel.md) | Geometry kernel: manifold3d for mesh booleans; exact B-rep later; solids a hair from closed are sewn (0.1 mm) on refusal, unclosed half-space boundaries cut by the plane (amended 11 Nov) | Accepted |
| [0011](0011-performance-regressions.md) | Performance: geometry budgets fail the build, timing trend warns | Accepted |
| [0012](0012-parallel-loading.md) | Parallel loading: chunked parse, per-element geometry on all cores, mimalloc | Accepted |
| [0013](0013-graphic-style.md) | Graphic style: every colour, hatch and light value is data (JSON, `--style`, live editor) | Accepted |
| [0014](0014-section-box.md) | Section box: GPU clipping, back faces as cut surfaces, back edges hidden | Accepted |
| [0015](0015-drawings-plans-at-scale.md) | Drawings on paper: one sheet model (SVG, PDF); plans as exact sections at scale | Accepted |
| [0016](0016-linked-models-and-comparison.md) | Linked models (layers) and comparison by geometry, not by id | Accepted |
| [0017](0017-history-store.md) | History next to the model: content-addressed objects, branches, field-level merge | Accepted |
| [0018](0018-plan-templates-and-conventions.md) | Plans like the office's: templates, seen fills, grid axes, dimension chains | Accepted |
| [0019](0019-editing-in-the-viewer.md) | Editing .bimble models in the viewer through Commands; rebuild; history | Accepted |
| [0020](0020-web-version.md) | Bimble in a browser: the same Rust as WebAssembly; WebGPU or WebGL2; manifold's own wasm | Accepted |
| [0021](0021-views-and-reference-plans.md) | Views: 3D, plans looking down/up with a view range, sections; reference plans (DXF, PDF) as dead geometry; navigator layout | Accepted |
| [0022](0022-one-button-release.md) | Releases from one button: the workflow sets the version, commits, tags, builds | Accepted |
| [0023](0023-paper-drawings-of-views.md) | Paper drawings of any view (turned scene); seen from above = upward faces; own hidden edges dropped | Accepted |
| [0024](0024-sheets.md) | Sheets: views placed at their own scales, one title block; dimensions and texts belong to views | Accepted |
| [0025](0025-layouts-in-the-main-view.md) | Layouts in the main view: the sheet rendered from its own drawing; tools in paper mm | Accepted |
| [0026](0026-office-standards-on-paper.md) | Office standards on paper: pens per scale, line, text, dimension and hatch types, all in the style | Accepted |
| [0027](0027-main-window-ribbon-palette-standards.md) | Main window: ribbon, command palette (Ctrl+K), standards in a side panel | Accepted |
| [0028](0028-explicit-state.md) | Explicit state: status bar chips, unsaved work in words, confirm before close and reset | Accepted |
| [0029](0029-schedules.md) | Schedules: element tables measured from the geometry, grouped by level, CSV | Accepted |
| [0030](0030-project-information.md) | Project information: one map in the model, for every title block | Accepted |
| [0031](0031-material-library.md) | Material library (EN/SIA grades with values), material browser, mass in schedules | Accepted |
| [0032](0032-ifc-import-for-editing.md) | IFC import for editing: extend the own reader, convert to generators; openings reported, not cut | Accepted |
| [0033](0033-models-too-large-for-the-machine.md) | Models too large for the machine: an 80 % memory budget, estimate, census, choose storeys/classes/materials before a cut | Accepted |
| [0034](0034-shapes-once-and-a-box-tree.md) | Shapes meshed once and placed many times (instancing of mapped items); a box tree over elements for picking, culling and clashes | Accepted |
| [0035](0035-simplify-while-the-view-moves.md) | While the view moves, leave out what is smallest on screen; a frame-rate target (setting, 30 fps) decides how much; stills whole | Accepted |
| [0036](0036-detail-levels-when-the-numbers-ask.md) | Detail levels (Nanite-like clusters): not adopted; cheaper steps and ten further optimizations done or tried, measured; what would make them worth it | Accepted |
| [0037](0037-one-top-row-file-menu-project-tab.md) | One top row: File menu, tabs, quick access as icons; a Project tab first (#51) | Accepted |
| [0038](0038-collaborate-like-git.md) | Collaborate like git: a shared-folder remote, Synchronize = fetch, merge, push; elements borrowed until sync; conflicts kept mine/theirs per element; viewer/modeller/owner | Accepted (server remote, chat proposed) |
| [0039](0039-open-5-gb-ifc-files.md) | Open 5 GB IFC files: cap 2 → 64 GiB with a 1 GiB statement cap, parse freed on all cores, synthetic repeated test files; 5 and 7 GB open natively; browser needs streaming + a prepared format | Accepted (desktop), browser proposed |
| [0040](0040-prepared-viewing-format.md) | A prepared viewing format, `.bimbleview`: the scene (codec meshes, shapes once) in gzipped chunks; File → Share for viewing, `bimble pack`; property sets and proxies left out (measured) | Accepted |
| [0041](0041-themes-and-roboto.md) | Interface themes (Grey default per issue #53, Dark, Light, Solarized, High contrast; all text ≥ 4.5:1, tested), Roboto shipped for the interface and embedded in PDFs; sheet font in the graphic style | Accepted |
| [0042](0042-every-element-and-a-binary-bimble.md) | Convert every element (others as `IfcBuildingElementProxy` keeping their class name, meshes relative to their first point); each shape once (mapped copies share a mesh in memory, file, scene and history; history objects gzipped); `.bimble` v2 = gzip of CBOR, JSON v1 still read | Accepted |
| [0043](0043-installers-unsigned-for-now.md) | Installers on every system (.dmg, .msi, .deb, .rpm, AppImage) with cargo-packager, unsigned for now (macOS ad hoc); a Homebrew tap in this repository | Accepted |
| [0044](0044-hide-isolate-and-home.md) | Hide and isolate for now or in a view (by GlobalId), Reveal hidden, Ctrl/Cmd+click selection, right-click menu; Home with recent files; who you are in Settings until a server; tabs: close others or all (then Home); a family split by material, moves saved in the standards (amended 11 Nov) | Accepted |
| [0045](0045-project-north-and-swiss-coordinates.md) | Project north by default (view Orientation: true north), from the IFC building's turn; coordinates in LV95 the Swiss way or WGS84; turned section boxes; 2D camera up and panning from the yaw | Accepted |
| [0046](0046-model-and-on-paper-in-one-view.md) | One view, two pictures in its tab: Model (GPU, editing) and On paper (the PDF's items), selection on paper by a ray on the model; scale is the view's | Accepted |
| [0047](0047-ifc2x3-export-and-schema-shown.md) | IFC2x3 export as Bimble's IFC4 written down (owner history, attributes, left out: material values, map conversion), both validated by IfcOpenShell; the schema shown next to the file name | Accepted |
| [0048](0048-one-api-for-ui-cli-and-agents.md) | One API (`bimble-api`) for the UI, the CLI, wasm and MCP; Vue in the browser as the UI prototyping lab around the egui canvas, egui lags and is redone from stable screens | Accepted (direction) |
| [0049](0049-brand-two-discs.md) | Brand: two discs (direction C), one job per colour (clay do, pink choose, moss done, ochre look, slate other), Sora, Source Sans 3, DM Mono for the Vue lab | Accepted |
| [0050](0050-two-web-builds.md) | Two web builds: a small viewer (IFC, .bimble, .bimbleview; no DXF/PDF reference plans) and the full editor; no name section, size profile if it measures smaller | Accepted |
| [0051](0051-window-frame-two-rows-trade-tabs.md) | Vue lab window frame: two top rows (quick access, then 14 tabs in three groups with trade tabs), from the wireframes v01; amends 0027 and 0037 for the lab | Accepted |
| [0052](0052-changes-apply-at-once.md) | Changes apply at once: no OK and no Cancel, undo instead; irreversible actions still ask | Accepted |
| [0053](0053-sub-projects.md) | Sub-projects: one per element, visibility and loading, never a lock (borrowing still decides who edits); replaces a bullet of 0038 | Proposed |
| [0054](0054-project-phases.md) | Project phases: three fixed phases, free phase filters per view; IFC Status plus a Bimble pset | Proposed |
| [0055](0055-team-members.md) | Team members in the project information (IfcActor), title blocks read them; no OK/Cancel (0052) | Proposed |
| [0056](0056-levels-and-grids.md) | Levels that are not storeys, project zero, grids editable in the model | Accepted |
| [0057](0057-site-terrain.md) | Site: one terrain surface from survey points or contours, excavations with cut and fill | Proposed |
| [0058](0058-rebar.md) | Rebar sets in concrete elements, bar schedule; the rebar code (SIA 262 / EC2) stays open | Proposed |
| [0059](0059-steel-and-timber-members.md) | Steel and timber members from a section catalogue in the standards | Proposed |
| [0060](0060-synchronize-with-per-element-conflicts.md) | Synchronize with per-element conflicts, keep mine or theirs, undoable choices | Proposed |
| [0061](0061-users-and-rights.md) | Users and rights (View, Edit, Admin) in the shared history, advisory without a server | Proposed |
| [0062](0062-print-and-export-dialog.md) | Print and export dialog: one Export action, no OK/Cancel, background job | Proposed |
| [0063](0063-carbon-balance-lca.md) | Carbon balance from the Swiss KBOB list, A1-A3 first, cited on every report | Proposed |
| [0064](0064-small-screens-viewer-with-light-edits.md) | Small screens: viewer with light edits below 1 024 px; bottom bar and sheets on a phone; a note is a property (`SetProperty`) | Accepted |
| [0065](0065-fast-dev-builds.md) | Fast dev builds: line tables only, dependencies at opt-level "s", `npm run wasm:dev` for the lab (≈ 40 s → 3.3–4.4 s per edit) | Accepted |
| [0066](0066-headless-native-twin-for-the-dev-loop.md) | A headless native twin behind `bimble.ts` for the dev loop (p95 2 ms; edit → value 1.72 s against 3.75 s for wasm); mold for native dev builds | Accepted |
| [0067](0067-c-core-for-the-lab-loop.md) | Bimble moves to a C core (tcc in dev, clang for release; lab edit → pixels 233 ms median); one final Rust release becomes the frozen oracle; a feature enters C only with its golden | Accepted |
| [0068](0068-c-core-architecture-verbs-first.md) | The C core's architecture: verbs first, one call function with several carriers (wasm, HTTP, MCP, CLI), a command journal beside the `.bimble` snapshot (OPFS/IndexedDB on the web), layers L0–L6, full IFC compatibility as the goal | Accepted |
| [0069](0069-port-order-shell-and-builds.md) | Port order (IFC in/out first, editing second, 2D view third, paper later), browser + local C server first, three builds from one C codebase, keep manifold; supersedes ADR 0001's Rust core | Accepted |
| [0070](0070-relations-as-model-objects.md) | Relations as model objects: one table of IFC relationships with GlobalIds (`IfcRelAggregates`, `IfcRelConnectsElements`, `IfcRelConnectsWithRealizingElements`; `IfcRelDefinesByType` reserved), `IfcElementAssembly` without a generator, file key `relations` left out when empty | Accepted |
| [0071](0071-helvetica-default-and-weight-table.md) | The C core's PDF export is Helvetica by default (nothing embedded), Roboto optional and not shipped; a generated weight table per feature and file (`ccore/results/weight.md`); the release link drops unused code (`--gc-sections`: 3.67 → 2.23 MB) | Accepted |
| [0072](0072-main-is-the-c-core.md) | `main` is the C core: no Rust on `main` (one revertible commit); Rust v0.19.0 stays on its tag and on the branch `oracle/rust` with the golden dumpers; the committed references are checked without Rust; CI on `main` is `ccore.yml`; Pages keeps the v0.19.0 lab at the root, the C lab from `main` under `/c/` | Accepted |
| [0073](0073-pages-previews.md) | Pull request previews of `pages.yml` are served from the production origin and share its storage with the published labs: the risk and five options recorded, the choice left to the owner | Proposed |
| [0074](0074-response-time-200-ms.md) | Every interaction of the lab answers within 200 ms (input event → first frame after the effect, wasm and native, 72 and 20,000 elements); what cannot shows progress within 200 ms and stays cancellable; the record is `ccore/results/ux.md` (`ccore/tools/ux.mjs`) | Accepted |
| [0075](0075-setting-out-data.md) | Setting out: the base point is the world origin, a survey point in the georeference, project zero its height, one true north for views, box and tab; markers as session state; reference planes not served yet | Accepted |
| [0076](0076-views-and-sheets-from-the-ribbon.md) | Views and sheets from the ribbon: New view… a dialog over `view_add` (scale in it, one step), Section a two-click tool in a plan snapped to four facings, Place view… a list placed at the sheet's centre, Revision… the sheet's one index (Rust's), text and dimension types as selects of the standards | Accepted |
| [0077](0077-concrete-openings-and-foundations.md) | Concrete from the ribbon: pad footing under a column or free, strip footing along a wall, raft (IfcSlab BASESLAB) from the slab outline, openings and sleeves cut through walls and slabs (`set_openings`, refused outside the host or over another), PredefinedType as a property, delegated by Pierre | Accepted |
| [0078](0078-3d-speed-in-the-c-lab.md) | 3D speed in the C lab: BMSH version 3 sends each shared shape once, copies of 4 or more drawn instanced, spatial batches culled against the view, Rust's moving budget (`moving_fps`); box tree, HLOD proxies and GPU occlusion left for later; amended (NUI4): the exterior shell not baked by default (measured cost, no consumer yet); amended (WEBNAV): the lab's navigation is `docs/spec/navigation.md` with the app (one zoom step, shared `zoom_speed`/`wheel_mode`, touch by Pointer Events, a lost context rebuilt) | Accepted |
| [0079](0079-link-ifc-and-link-a-folder.md) | Link IFC and link a folder: a limit per format and "too large for this machine" from the free memory; a `.bimbleview` cache and a text report beside each IFC (its source checked by size, time and a hash of its ends); conversions one at a time, the smallest first, on the carrier's thread; `link_folder` in one undo step; positioning, pin, colour, unload stored (not yet drawn) | Accepted |
| [0080](0080-saved-quantity-lists.md) | Saved quantity lists: Rust's schedules with properties, filter, sort and grouping by material (left out when empty), count / type / gross volume columns, three C verbs, New quantities and Columns dialogs, By material as a preset, the CSV under the table's headers, paging; delegated by Pierre | Accepted |
| [0081](0081-mission-1-across-links.md) | Mission 1 across linked models: levels from links (merged within 200 mm, read only) with a floor plan each; the box and clips fit the links; hide and isolate of linked elements as view rules, dropped from the `/mesh` trailer; property and quantity sets parsed apart, a cache section `PROP` read lazily; notes kept in the link entry | Accepted |
| [0082](0082-dxf-export.md) | DXF export: what the paper draws, AC1015 ASCII; a view in model space at 1:1 (the view's mm), a sheet in paper mm; layers per IFC class and role (`IfcColumn-cut`, `Hatch-Concrete`, `<link>-…`), ACI + true colour, lineweights; dimensions exploded; deterministic and streamed; not in the viewer-only wasm; delegated by Pierre | Accepted |
| [0083](0083-webgpu-renderer.md) | A WebGPU renderer beside WebGL2 (`web-ui/src/gpu/`, one seam in `glviewport.ts`): a real-adapter check (no fallback adapter, a test render read back; WebGL2 kept with the reason), ADR 0078's frame reused, GPU culling of copies (`gpu_cull`) by compute and one `drawIndexedIndirect` per group; setting `renderer` (automatic = WebGL2 until Pierre compares); a performance panel (`?perf=1`, Copy report); delegated by Pierre | Accepted |
| [0084](0084-a-native-app-beside-the-web-lab.md) | A native Linux app (`bimble`) beside the web lab: Dear ImGui through cimgui on SDL3's GPU API, the shell in C from the lab's exported data (ribbon, keys, strings, themes; the shell machine ported and checked row by row), the 3D as parts loaded off the UI thread (proxies first, detail largest on screen first, within the links' GPU budget), in the Linux release; the web lab stays the reference UI; delegated by Pierre; amended (NUI2): the 3D by tiles in shared pages, exact two-pass occlusion down to groups of elements (truth-tested), the window sized from its swapchain, a local session log; amended (NUI3): each element tested by its own box, large meshes in clusters, the scene origin where the triangles are, the desktop (portal dialogs, drops, app id, touchpad, box by numbers, palette, desktop files), CI on lavapipe; amended (NUI4): inputs measured by their split, camera moves animated, exact quick picks, the fit's link group, the section box culling tiles, native shell off, settings holding what the user set, the wheel by its values; amended (NAVCUBE): the view cube and the navigation ported from the lab (viewcube.c tested against viewcube.ts and nav.ts on one table, the pictures against the lab's), pivots from the last frame's depth; the owner's rules (a touchpad's scroll zooms, a clamped and rate-limited zoom step, navigation keys, walk mode), one spec for both products (docs/spec/navigation.md); amended (NAVFEEL): a gesture holds to its release (no frame of the UI alone, no still frame inside), the input read after the swapchain's wait, mailbox, the moving budget on the GPU's own time, the wheel eased, inertia off, per-gesture logs and a simulated display for tests | Accepted |
| [0085](0085-tessellation-by-deflection.md) | Tessellation by deflection: the IFC reader's detail (exact = Rust; standard, the default for links and read-only opens: chords within 2 mm and 18°; light: 10 mm, 30°), a boolean or opening that takes nothing keeps its operand, kernel results cleaned of repeated points and coplanar splits; the link cache names its detail (`link_detail` setting); the import stays exact; delegated by Pierre | Accepted |
| [0086](0086-open-a-model-from-a-url.md) | Open a model from a link in the web viewer: `#open=<url>` canonical (`?open=` too), fetched by the page (credentials omitted, no referrer, https only, streamed, cancellable, 100 MB), the bytes decide the format, one message per failure with Try again; another site asks first (per origin, per session); a built page runs no `action=`/`edit=` from a link; File → Copy link, Home's field and list; the native build fetches in the page and stages; delegated by Pierre | Accepted |
| [0087](0087-tools-exact-at-national-coordinates.md) | The core's tools exact at national coordinates: positions crossing the API in f64 scene mm, every f32 structure in a local frame; measure in each link's frame; the section box f32 relative to a base (`cc_vis.base`, set only beyond 1 km, JSON additive: `base`, `min`/`max` still scene coordinates in f64); paper through links in the first far link's frame; delegated by Pierre | Accepted |
| [0088](0088-bimble-on-macos.md) | Bimble on macOS: the native app as a `.dmg` per architecture (arm64, x86_64; ULMO, two images not universal: 2.40 vs 6.39 MB), macOS 11+, signed ad hoc (Developer ID and notarisation prepared behind secrets); MSL committed beside the SPIR-V (SDL_shadercross, pinned, checked); SDL 3 / FreeType / brotli static; offscreen on Cocoa with a hidden window; ~/Library places shared with bimble-ccore; delegated by Pierre | Accepted |
| [0089](0089-bimble-on-windows.md) | Bimble on Windows: the core, its host and the native app in one zip (x86_64, Windows 10 1903+, unsigned; Authenticode or Artifact Signing prepared behind secrets); MSYS2 CLANG64 for everything (llvm-mingw cross-checks on Linux); every `cc_platform` hook ported (mapped files set aside before a replace, POSIX rename, `\\?\` long paths); `POST /quit` for tests only; DXIL committed beside SPIR-V and MSL (shadercross + pinned DXC on x86_64 Linux, checked); Direct3D 12 first, Vulkan as the fallback; offscreen on a hidden Win32 window; SEH crash handler with a `.pdb` per build; delegated by Pierre | Accepted |
| [0090](0090-bimbleview-the-web-standard-and-bimble-renderer.md) | `.bimbleview` is the standard file for 3D on the web: `bimble-ccore convert` writes it from an IFC, `bimble-renderer` (a custom element, JavaScript and WebGL2, no wasm, 12 kB gzipped against a 30 kB budget) reads it; a second reader in JavaScript; the format specified in `docs/spec/bimbleview.md` | Accepted |
## Alternatives considered
## Context / Problem
# ADR NNNN — Title
## Decision
## Evidence
## Revisit when
## Template
- Decided by: who, and on what basis
- Reversal cost: low | medium | high
```markdown
Session journals (what happened, in order, with measurements) are in [`docs/journal`](../journal).
- Status: Proposed | Accepted | Superseded by NNNN (date)
