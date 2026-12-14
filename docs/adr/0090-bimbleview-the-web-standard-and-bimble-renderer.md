# ADR 0090 — `.bimbleview` is the standard file for 3D on the web; `bimble-renderer`, a component that reads it without wasm

- Status: Accepted, 14 Dec 2026
- Decided by: Pierre on 14 Dec 2026. His colleagues asked for "something super simple": `npm install`, one tag, a
  click callback. He set the direction: the developer converts the IFC with the Bimble command line, the page shows the
  converted file; "our end goal is to have a standardized and optimized way of showing 3D rendering". He kept the
  extension `.bimbleview`, and asked for the work on `main` without a pull request. The design below is Claude's, agreed
  by him point by point in the session.
- Concerns: ADR 0040 (the viewer file), ADR 0069 (the viewer wasm and its budget), ADR 0078 (3D speed in the lab), ADR
  0068 (layers).
- Reversal cost: low for the component (a new directory, `renderer/`, nothing else depends on it); medium for the
  promise on the format, once other people's files exist.

## Context

The lab already shows an IFC in a browser, with two parts (numbers from `ccore/results/weight.md`, gzip -9):

| Part | gzip bytes | Job |
|---|---:|---|
| `ccore-view.wasm` | 301,196 | Reads IFC, builds triangles; also the session, views and links |
| `glviewport-*.js` | 64,934 | The WebGL renderer, tied to the lab's store (about 40 imports from `bimble.ts`, which uses Vue) |

The wasm is not the renderer: it is the IFC reader and the triangulation. A renderer rewritten in WebGL removes nothing
while the browser reads IFC. The bytes go away when the browser does not read IFC.

A `.bimbleview` already holds what a display needs: for each element its GlobalId, name, IFC class, storey, material
and family, its triangles and its edges; shared shapes stored once; positions in 1/16 mm steps; gzip. The browser
inflates gzip itself (`DecompressionStream`).

## Decision

1. **`.bimbleview` is the file a web page shows.** IFC stays the data model and the exchange format; `.bimbleview` is
   its prepared form for display, written by Bimble. Its specification is `docs/spec/bimbleview.md`, written from the C
   reader and writer for an outside implementer.
2. **The conversion is a command**, `bimble-ccore convert model.ifc [model.bimbleview]`: a pure function of the core
   (IFC text in, view file bytes out) behind the host's file reading. The same function is built as a small wasm that
   Node runs (`ccore/build.sh wasm-convert`, `ccore/tools/convert_wasm.mjs`), for a developer who has npm and no
   release archive; the npm package carries it as the command `bimble-convert`. That wasm is a build tool: no page
   downloads it.
3. **`bimble-renderer` (`renderer/`) is a custom element that reads only `.bimbleview`**, with JavaScript and WebGL2:
   no wasm, no dependency at run time, no Vue, no global state (several viewers in a page). An IFC given as `src` is
   refused with a text that names the convert command.
4. **A second reader.** `renderer/src/viewfile.ts` reads the format in JavaScript with the C reader's checks (lengths
   against the bytes left, indices, finite floats, UTF-8, a bound on the inflated size). Two readers of one
   specification are the test that the specification is complete.
5. **A second renderer, kept small on purpose.** `renderer/src/draw.ts` draws what the lab draws for a model alone:
   flat shading from the face's derivative normal, the palette by material family, the edges, the light that follows
   the eye, the 35 degree field of view, the home view (the constants are copied from `glviewport.ts` with their
   source named). The camera's maths is the lab's own module (`web-ui/src/gl/nav.ts`, imported, not copied). It leaves
   out links, tiles, proxies, the section box, plans, tools and WebGPU. A pick is drawn, not computed: the element's
   index into one pixel of an off-screen target.
6. **A size budget of 30,000 bytes gzipped** for the one file a page downloads, checked by `renderer/build.mjs --check`
   and by the suite `lab_renderer`.
7. **The element's contract**: `src`, `wheel`, `label`; events `load`, `error`, `progress`, `pick` (cancelable),
   `hover`, `camera-change`; methods `select`, `hide`, `show`, `isolate`, `fit`, `project`, `element`, `screenshot`;
   properties `elements`, `selection`, `camera`. It is a block 400 px high until the page sizes it; the drawing buffer
   follows its box (a ResizeObserver, device pixels, at most 2 per CSS px) and is redrawn in the same frame. It draws
   only when something changed, and not while off screen. The wheel zooms only once the viewer has the focus (so a page
   scrolls past it), unless `wheel="always"`. A lost WebGL context is restored from the file's bytes.

## Measured (14 Dec 2026, this repository's fixtures)

- `bimble-renderer.js`: 32,148 bytes, 12,114 gzipped (rolldown, minified). Against the lab's viewer path above
  (366,130 gzipped for the wasm and the viewport chunk, without Vue and the store): 30 times fewer bytes. The two do
  not do the same work: the lab's path reads IFC and has the lab's tools.
- `golden/ifc/frame.ifc`: 68,059 bytes, 14,224 gzipped. `bimble-ccore convert` writes 3,439 bytes from it (2,828 with
  `--no-psets`) in 3 ms (clang -O2); the converter wasm in Node writes the same bytes in 16 ms, the module's compile
  included. Seven fixtures are in ticket CONVERT's table (`docs/journal/2026-12-14-renderer.md`).
- `bimble-convert.wasm`: 177,585 bytes, 92,154 gzipped (22 C files, no session, no verbs, no drawings; it imports
  nothing). The estimate made before it was built, from `weight.md`'s rows, was about 125,000 gzipped.
- Native and wasm conversions give the same bytes on a model with no opening and no boolean result. The wasm has no
  boolean kernel: it draws those elements uncut and its report line says "openings uncut" (`opening.ifc`: 32 triangles
  native, 12 in wasm). A native build without the kernel equals the wasm byte for byte.
- `lab_renderer` (headless Chrome, SwiftShader): 41 checks; `renderer_viewfile` (node): 41 checks; `convert_test`
  (node): 83 checks; `ifc_view` (C, tcc and ASan with UBSan): 353 checks.

## Not measured, not done

- The owner's real folder (17 files, over 100 million triangles): file bytes, conversion time, time to the first
  picture. The component reads one file whole before its first picture; no claim is made for a large model.
- No pixel comparison of the component's picture against the lab's on the same model. The constants are the same by
  copy; a drift between the two renderers is not yet caught by a test.
- No real phone and no real GPU ran the component: the suite runs on a CPU rasteriser.
- Format version 1 holds no tiles and no levels of detail. A model too large for one buffer needs a version 2.
- Property sets: a converted file carries them in an appended section (`PRPZ`). The component skips it. The C reader
  serves them from a raw file (`convert --raw`) through a link, and not from a gzipped one.
- A truncated IFC is not always refused: the IFC reader is lenient, so a file cut inside its DATA section converts
  with what is whole (2,522 of 2,753 cuts of `opening.ifc`), as an open of the same file does. Refusing an IFC with no
  `END-ISO-10303-21;` would be a new rule: not decided.
- `ccore/results/weight.md` is not regenerated with the new objects: the tool needs the Linux release link map.
- The package is not published to npm.

## Consequences

- A page that shows a model downloads the component and the file, nothing else. A site's content security policy
  needs no `wasm-unsafe-eval`.
- The format is now a promise: a version 1 file must stay readable. A reader refuses an unknown version by name and
  skips a section it does not know, so a later addition does not break an old reader.
- There are two renderers to keep alike. The shared camera module and the copied constants limit the drift; the pixel
  comparison above is the missing guard.
- The lab and the native app are unchanged.
