# bimble-renderer

A web component that shows a building model in 3D in a page. You convert the IFC file once, before,
to a `.bimbleview` file. The component reads that file with JavaScript and WebGL2. It loads no wasm
and has no dependency. Its one file is about 12 kB gzipped.

## Use it

```
npm install bimble-renderer
```

```html
<script type="module">
  import "bimble-renderer";
</script>

<bimble-renderer src="building.bimbleview" style="height: 60vh"></bimble-renderer>

<script type="module">
  const viewer = document.querySelector("bimble-renderer");
  viewer.addEventListener("pick", (e) => {
    // e.detail: { globalId, element: { name, ifcClass, storey, material, family }, x, y, clientX, clientY, point }
    console.log(e.detail.globalId, e.detail.element?.ifcClass);
  });
</script>
```

A custom element needs its closing tag: `<bimble-renderer />` does not work in HTML.

## Convert an IFC file

The component does not read IFC. Convert the file once, on your computer or in your build. The
package brings the converter of Bimble as a wasm that Node runs:

```
npx bimble-convert building.ifc building.bimbleview
```

That is the command in a project where `bimble-renderer` is installed. Anywhere else:
`npx -p bimble-renderer bimble-convert building.ifc building.bimbleview`.

The native command line of Bimble does the same, `bimble-ccore convert building.ifc
building.bimbleview`. It is in the source of [Bimble](https://github.com/guilbep/bimble) (`DEV.md`
says how to build it), not yet in a release archive. The format is specified in
`docs/spec/bimbleview.md` of that repository.

The two differ in one thing. `bimble-ccore` cuts openings out of walls and slabs. The Node converter
has no boolean kernel: it draws those elements uncut and says so in its report line. No page
downloads this wasm.

## Size and resize

The element is a block, 400 px high until your CSS gives it a size. The picture follows the box: a
new width or height redraws in the same frame. The drawing uses the screen's pixels, with at most 2
pixels for each CSS pixel.

## Attributes

| Attribute | Value |
|---|---|
| `src` | The `.bimbleview` file. On another site, that site must allow your page (CORS). |
| `wheel` | `focus` (default): the wheel zooms after a click in the viewer, so the page scrolls past it. `always`. `none`. |
| `label` | The text a screen reader says for the viewer. |

## Navigation

| Input | Action |
|---|---|
| Drag | Turn about the point under the pointer |
| Shift + drag, or right or middle button | Pan |
| Wheel, or pinch | Zoom about the pointer |
| Click | Select (Ctrl or Shift: add or remove) |
| Double click | Fit the element |
| One finger, two fingers | Turn, pan and pinch |
| Arrow keys, `+`, `-`, `F`, `Escape` | Turn, zoom, fit, clear the selection |

## Events

All events bubble and cross the shadow root. The data is in `event.detail`.

| Event | When | `detail` |
|---|---|---|
| `load` | The file is drawn | `elements`, `triangles`, `bytes`, `ms` |
| `error` | The file did not load | `message` |
| `progress` | Bytes arrived | `loaded`, `total` |
| `pick` | A click. Call `preventDefault()` to keep the selection as it is. | `globalId` (null on empty space), `element`, `x`, `y`, `clientX`, `clientY`, `point` |
| `hover` | The element under the pointer changed | As `pick`, without `point` |
| `camera-change` | The camera moved | `yaw`, `pitch`, `distance`, `target` |

## Methods and properties

| Member | Use |
|---|---|
| `elements` | All elements: `globalId`, `name`, `ifcClass`, `storey`, `material`, `family` |
| `element(globalId)` | One element, or null |
| `selection` | The selected GlobalIds |
| `select(ids)` | Select a GlobalId, a list, or null for none |
| `hide(ids)`, `show(ids?)`, `isolate(ids)` | Hide, show again, show only these |
| `fit(ids?)` | Frame these elements, or the whole model |
| `camera` | Read or set `{ yaw, pitch, distance, target }` (radians, mm) |
| `project(globalIdOrPoint)` | `{ x, y, visible }` in CSS px from the viewer's corner |
| `screenshot()` | A promise of a PNG `Blob` |

## A tooltip that follows its element

```js
const tip = document.querySelector("#tip");
let shown = null;
viewer.addEventListener("pick", (e) => {
  shown = e.detail.globalId;
  tip.textContent = e.detail.element ? `${e.detail.element.ifcClass} ${e.detail.element.name}` : "";
  place();
});
viewer.addEventListener("camera-change", place);
function place() {
  const at = shown && viewer.project(shown);
  tip.hidden = !at?.visible;
  if (at) tip.style.transform = `translate(${at.x}px, ${at.y}px)`;
}
```

## Colours

```css
bimble-renderer {
  --bimble-background: #f7f7f5;
  --bimble-edge: #1a1a1c;
  --bimble-selection: #d7acb6;
}
```

The values are hex colours or `rgb()`.

## Limits of this version

- One file is read whole before the first picture. A very large model needs tiles and levels of
  detail, which format version 1 does not hold.
- Property sets are not read. The element data is the name, the IFC class, the storey and the material.
- No section box, no measurements, no plans. The Bimble lab and the native app have them.
- WebGL2 only.
