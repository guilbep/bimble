// <bimble-renderer src="model.bimbleview">: a model in a page (ADR 0090). JavaScript and WebGL2 only:
// the IFC was converted before (`bimble-ccore convert model.ifc`), nothing is parsed from IFC here.
//
//   import "bimble-renderer";
//   <bimble-renderer src="building.bimbleview" style="height: 60vh"></bimble-renderer>
//   el.addEventListener("pick", (e) => console.log(e.detail.globalId, e.detail.ifcClass));
//
// Attributes: `src` (a .bimbleview, same site or with CORS), `wheel` ("focus", the default: the
// wheel zooms once the viewer has the focus, so a page scrolls past it; "always"; "none"), `label`.
// Events (bubbling, composed): `load`, `error`, `progress`, `pick` (a click; cancel it to keep the
// selection as it is), `hover` (the element under the pointer changed), `camera-change`.
// Methods: select, hide, show, isolate, fit, project, element, screenshot; properties: elements,
// selection, camera.
// Style: the element is a block 400 px high until the page sizes it; the colours are the custom
// properties --bimble-background, --bimble-edge, --bimble-selection.
//
// It draws only when something changed (the camera, the size, the selection, the file): no frame
// loop at rest, none off screen. The drawing buffer follows the box (a ResizeObserver, device
// pixels, a pixel ratio of 2 at most). A lost WebGL context is restored from the file's bytes.
import { eyeOf, onTargetPlane, orbitAbout, wheelFactor, zoomAt, KEY_ORBIT_RAD, ORBIT_RAD_PER_PX, twoFingers } from "../../web-ui/src/gl/nav.ts";
import type { OrbitCam, V3 } from "./types.ts";
import { BACKGROUND_SRGB, EDGE_SRGB, HOME_PITCH, HOME_YAW, Renderer, SELECTION_SRGB, type Box, type Rgb } from "./draw.ts";
import { openViewFile, type ViewFile } from "./viewfile.ts";

export interface ElementInfo { globalId: string; name: string; ifcClass: string; storey: string; material: string; family: string }
export interface PickDetail {
  /** Null: the pointer is on no element. */
  globalId: string | null;
  element: ElementInfo | null;
  /** Where the pointer is, CSS px from the viewer's top left corner; clientX and clientY as a mouse event's. */
  x: number; y: number; clientX: number; clientY: number;
  /** Where the ray meets the element, mm in the model's coordinates (`pick` only). */
  point: V3 | null;
}
export interface LoadDetail { elements: number; triangles: number; bytes: number; ms: number }
export interface BimbleRendererEventMap {
  load: CustomEvent<LoadDetail>;
  error: CustomEvent<{ message: string }>;
  progress: CustomEvent<{ loaded: number; total: number | null }>;
  pick: CustomEvent<PickDetail>;
  hover: CustomEvent<PickDetail>;
  "camera-change": CustomEvent<OrbitCam>;
}

const DPR_MAX = 2; // the lab's render_dpr_max (WEBNAV D)
const CLICK_PX = 4; // glviewport.ts CLICK_PX
const TAP_PX = 10; // a finger's tap distance (docs/spec/navigation.md)
const CSS = `:host{display:block;position:relative;height:400px;overflow:hidden;background:var(--bimble-background,rgb(247,247,245))}
:host([hidden]){display:none}
canvas{display:block;width:100%;height:100%;touch-action:none;outline:none;cursor:grab}
canvas:focus-visible{outline:2px solid Highlight;outline-offset:-2px}
p{position:absolute;inset:auto 0 0 0;margin:0;padding:.5em .75em;font:13px/1.4 system-ui,sans-serif;color:#1a1a1c;pointer-events:none}
p:empty{display:none}`;

// On a server (no DOM) the module still loads: the class extends an empty one and is not defined.
const Base = (globalThis.HTMLElement ?? class {}) as typeof HTMLElement;

function cssRgb(style: CSSStyleDeclaration, name: string, def: Rgb): Rgb {
  const v = style.getPropertyValue(name).trim();
  if (!v) return def;
  const hex = /^#([0-9a-f]{3}|[0-9a-f]{6})$/i.exec(v)?.[1];
  if (hex) {
    const f = hex.length === 3 ? [...hex].map((c) => c + c).join("") : hex;
    return [parseInt(f.slice(0, 2), 16), parseInt(f.slice(2, 4), 16), parseInt(f.slice(4, 6), 16)];
  }
  const m = /^rgba?\(\s*(\d+)[\s,]+(\d+)[\s,]+(\d+)/.exec(v);
  return m ? [Number(m[1]), Number(m[2]), Number(m[3])] : def;
}

export class BimbleRenderer extends Base {
  static observedAttributes = ["src", "label"];
  #canvas!: HTMLCanvasElement;
  #status!: HTMLParagraphElement;
  #r: Renderer | null = null;
  #file: Uint8Array | null = null; // the file as fetched: a restored context is filled from it
  #infos: ElementInfo[] = [];
  #index = new Map<string, number>();
  #origin: V3 = [0, 0, 0];
  #selected = new Set<number>();
  #hidden = new Set<number>();
  #abort: AbortController | null = null;
  #raf = 0;
  #hoverRaf = 0;
  #hoverAt: PointerEvent | null = null;
  #hovered = -1;
  #onScreen = true;
  #ro: ResizeObserver | null = null;
  #io: IntersectionObserver | null = null;
  #ratio: AbortController | null = null;
  #lostCam: OrbitCam | null = null; // the camera of a lost context, for the restored one
  #sizedAt = 0; // the pixel ratio the drawing buffer was sized for
  #pointers = new Map<number, { x: number; y: number }>();
  #drag: { x: number; y: number; moved: number; pan: boolean; pivot: V3 | null; touch: boolean } | null = null;
  #pinch: { span: number; mid: [number, number] } | null = null;

  constructor() {
    super();
    const root = this.attachShadow({ mode: "open" });
    const style = document.createElement("style");
    style.textContent = CSS;
    this.#canvas = document.createElement("canvas");
    this.#canvas.tabIndex = 0;
    this.#canvas.setAttribute("role", "application");
    this.#status = document.createElement("p");
    this.#status.setAttribute("role", "status");
    root.append(style, this.#canvas, this.#status);
    const c = this.#canvas;
    c.addEventListener("pointerdown", (e) => this.#down(e));
    c.addEventListener("pointermove", (e) => this.#move(e));
    c.addEventListener("pointerup", (e) => this.#up(e));
    c.addEventListener("pointercancel", (e) => this.#up(e, true));
    c.addEventListener("pointerleave", () => { this.#hoverAt = null; this.#setHover(-1, null); });
    c.addEventListener("wheel", (e) => this.#wheel(e), { passive: false });
    c.addEventListener("dblclick", (e) => { const k = this.#pickAt(e, false).element; if (k >= 0) this.fit(this.#infos[k]!.globalId); });
    c.addEventListener("keydown", (e) => this.#key(e));
    c.addEventListener("contextmenu", (e) => e.preventDefault());
    c.addEventListener("gesturestart", (e) => e.preventDefault()); // Safari's own pinch
    c.addEventListener("webglcontextlost", (e) => { e.preventDefault(); this.#lostCam = this.#r?.cam ?? this.#lostCam; this.#r = null; });
    c.addEventListener("webglcontextrestored", () => { void this.#show(); });
  }

  connectedCallback() {
    this.#label();
    this.#ro = new ResizeObserver((entries) => this.#resize(entries[entries.length - 1]!));
    try { this.#ro.observe(this.#canvas, { box: "device-pixel-content-box" }); } catch { this.#ro.observe(this.#canvas); }
    this.#io = new IntersectionObserver((e) => { this.#onScreen = e[e.length - 1]!.isIntersecting; if (this.#onScreen) this.#invalidate(); });
    this.#io.observe(this);
    this.#watchRatio();
    if (this.#file) void this.#show();
    else if (this.getAttribute("src")) void this.#load(this.getAttribute("src")!);
  }

  /** A new pixel ratio (a browser zoom, another screen) with the same CSS box: not every browser tells
   *  the ResizeObserver, so the media query of the current ratio is watched and set again after each change. */
  #watchRatio() {
    this.#ratio?.abort();
    const a = (this.#ratio = new AbortController());
    matchMedia(`(resolution: ${devicePixelRatio}dppx)`).addEventListener("change", () => {
      if (a.signal.aborted) return;
      this.#watchRatio();
      if (this.#size(this.#canvas.clientWidth * devicePixelRatio, this.#canvas.clientHeight * devicePixelRatio)) this.#draw();
    }, { signal: a.signal });
  }

  disconnectedCallback() {
    this.#ro?.disconnect(), this.#io?.disconnect(), this.#ratio?.abort();
    this.#abort?.abort();
    cancelAnimationFrame(this.#raf), cancelAnimationFrame(this.#hoverRaf);
    this.#raf = this.#hoverRaf = 0;
    this.#r?.dispose();
    this.#r = null;
  }

  attributeChangedCallback(name: string, old: string | null, value: string | null) {
    if (name === "label") this.#label();
    else if (name === "src" && old !== value && this.isConnected) {
      if (value) void this.#load(value);
      else this.#clear();
    }
  }

  get src(): string { return this.getAttribute("src") ?? ""; }
  set src(v: string) { this.setAttribute("src", v); }

  /** Every element of the file, in the file's order. */
  get elements(): readonly ElementInfo[] { return this.#infos; }
  /** One element's data, or null. */
  element(globalId: string): ElementInfo | null { const k = this.#index.get(globalId); return k === undefined ? null : this.#infos[k]!; }
  /** The GlobalIds drawn in the selection colour. */
  get selection(): string[] { return [...this.#selected].map((k) => this.#infos[k]!.globalId); }

  /** Selects these elements (a GlobalId, a list, or null for none). */
  select(ids: string | Iterable<string> | null) { this.#selected = this.#set(ids); this.#state(); }
  /** Hides these elements: not drawn, not picked. */
  hide(ids: string | Iterable<string>) { for (const k of this.#set(ids)) this.#hidden.add(k); this.#state(); }
  /** Shows these elements again, or all of them. */
  show(ids?: string | Iterable<string>) { if (ids === undefined) this.#hidden.clear(); else for (const k of this.#set(ids)) this.#hidden.delete(k); this.#state(); }
  /** Shows these elements only. */
  isolate(ids: string | Iterable<string>) {
    const keep = this.#set(ids);
    this.#hidden = new Set(this.#infos.map((_, k) => k).filter((k) => !keep.has(k)));
    this.#state();
  }

  /** Frames these elements, or the whole model. */
  fit(ids?: string | Iterable<string>) {
    const r = this.#r;
    if (!r) return;
    let box: Box = r.box;
    if (ids !== undefined) {
      const b: Box = { lo: [Infinity, Infinity, Infinity], hi: [-Infinity, -Infinity, -Infinity] };
      for (const k of this.#set(ids)) {
        const q = r.boxes.subarray(6 * k, 6 * k + 6);
        if (Number.isNaN(q[0]!)) continue;
        for (let a = 0; a < 3; a++) b.lo[a] = Math.min(b.lo[a]!, q[a]!), b.hi[a] = Math.max(b.hi[a]!, q[3 + a]!);
      }
      if (b.lo[0] > b.hi[0]) return;
      box = b;
    }
    this.#setCam(r.fit(box, this.#canvas.width, this.#canvas.height));
  }

  /** The camera: yaw and pitch (radians), distance (mm) and target (mm, the model's coordinates). */
  get camera(): OrbitCam {
    const c = this.#r?.cam ?? { yaw: HOME_YAW, pitch: HOME_PITCH, distance: 10000, target: [0, 0, 0] as V3 }, o = this.#origin;
    return { yaw: c.yaw, pitch: c.pitch, distance: c.distance, target: [c.target[0] + o[0], c.target[1] + o[1], c.target[2] + o[2]] };
  }
  set camera(c: OrbitCam) {
    const o = this.#origin;
    this.#setCam({ yaw: c.yaw, pitch: c.pitch, distance: c.distance, target: [c.target[0] - o[0], c.target[1] - o[1], c.target[2] - o[2]] });
  }

  /** Where an element's centre (or a point, mm in the model's coordinates) is in the viewer, CSS px
   *  from its top left corner; `visible`: in front of the camera and inside the box. For a tooltip
   *  that follows its element: call it on `camera-change`. */
  project(at: string | V3): { x: number; y: number; visible: boolean } | null {
    const r = this.#r;
    if (!r) return null;
    let p: V3;
    if (typeof at === "string") {
      const k = this.#index.get(at);
      if (k === undefined || Number.isNaN(r.boxes[6 * k]!)) return null;
      const b = r.boxes;
      p = [(b[6 * k]! + b[6 * k + 3]!) / 2, (b[6 * k + 1]! + b[6 * k + 4]!) / 2, (b[6 * k + 2]! + b[6 * k + 5]!) / 2];
    } else p = [at[0] - this.#origin[0], at[1] - this.#origin[1], at[2] - this.#origin[2]];
    const q = r.project(p), s = this.#scale(), x = q.x / s, y = q.y / s;
    return { x, y, visible: q.front && x >= 0 && y >= 0 && x <= this.clientWidth && y <= this.clientHeight };
  }

  /** The picture as a PNG. */
  screenshot(): Promise<Blob> {
    return new Promise((ok, no) => {
      this.#r?.draw(); // the drawing buffer is kept only until the browser shows it
      this.#canvas.toBlob((b) => (b ? ok(b) : no(new Error("no picture"))), "image/png");
    });
  }

  /** Counters a test reads. */
  get stats(): { frames: number; picks: number; width: number; height: number; triangles: number } {
    return { frames: this.#r?.frames ?? 0, picks: this.#r?.picks ?? 0, width: this.#canvas.width, height: this.#canvas.height, triangles: this.#r?.triangles ?? 0 };
  }

  // ---- loading ----

  #emit<K extends keyof BimbleRendererEventMap>(type: K, detail: BimbleRendererEventMap[K]["detail"], cancelable = false): boolean {
    return this.dispatchEvent(new CustomEvent(type, { detail, bubbles: true, composed: true, cancelable }));
  }

  #label() {
    const n = this.#infos.length;
    this.#canvas.setAttribute("aria-label", this.getAttribute("label") ?? (n ? `3D model, ${n} elements. Drag to turn, arrow keys to turn, plus and minus to zoom, F to fit.` : "3D model"));
  }

  #clear() {
    this.#abort?.abort();
    this.#file = null, this.#infos = [], this.#index.clear(), this.#selected.clear(), this.#hidden.clear(), this.#hovered = -1;
    this.#r?.dispose();
    this.#r = null;
    this.#status.textContent = "";
    this.#label();
  }

  async #load(src: string) {
    this.#abort?.abort();
    const abort = (this.#abort = new AbortController()), t0 = performance.now();
    this.#status.textContent = "Loading…";
    try {
      const res = await fetch(new URL(src, this.baseURI), { signal: abort.signal });
      if (!res.ok) throw new Error(`${src}: HTTP ${res.status}`);
      const total = Number(res.headers.get("content-length")) || null, parts: Uint8Array[] = [];
      let loaded = 0;
      const reader = res.body!.getReader();
      for (;;) {
        const { done, value } = await reader.read();
        if (done) break;
        parts.push(value), loaded += value.length;
        this.#emit("progress", { loaded, total });
      }
      const bytes = new Uint8Array(loaded);
      let o = 0;
      for (const p of parts) bytes.set(p, o), o += p.length;
      if (abort.signal.aborted) return;
      // "ISO-10303-21": an IFC as it is. This component does not read IFC (ADR 0090).
      if (bytes[0] === 0x49 && bytes[1] === 0x53 && bytes[2] === 0x4f && bytes[3] === 0x2d) throw new Error(`${src} is an IFC file. Convert it first: bimble-ccore convert model.ifc model.bimbleview`);
      this.#file = bytes;
      this.#selected.clear(), this.#hidden.clear(), this.#hovered = -1;
      const f = await this.#show(true);
      if (abort.signal.aborted || !f) return;
      this.#status.textContent = "";
      this.#emit("load", { elements: f.elements.length, triangles: this.#r?.triangles ?? 0, bytes: loaded, ms: performance.now() - t0 });
    } catch (e) {
      if (abort.signal.aborted) return;
      const message = e instanceof TypeError ? `${src}: not loaded (the network, or the other site does not allow this page: CORS)` : e instanceof Error ? e.message : String(e);
      this.#clear();
      this.#status.textContent = message;
      this.#emit("error", { message });
    }
  }

  /** The file's bytes onto the GPU (again after a restored context); `home`: the first view. */
  async #show(home = false): Promise<ViewFile | null> {
    const bytes = this.#file;
    if (!bytes || !this.isConnected) return null;
    const f = await openViewFile(bytes);
    if (bytes !== this.#file || !this.isConnected) return null;
    const keep = this.#r?.cam ?? this.#lostCam;
    this.#lostCam = null;
    this.#r ??= new Renderer(this.#canvas);
    const r = this.#r;
    r.load(f);
    this.#origin = f.origin;
    this.#infos = f.elements.map((e) => ({ globalId: e.globalId, name: e.name, ifcClass: e.ifcClass, storey: e.storey, material: e.material, family: e.family }));
    this.#index = new Map(this.#infos.map((e, k) => [e.globalId, k]));
    this.#size(this.#canvas.clientWidth * devicePixelRatio, this.#canvas.clientHeight * devicePixelRatio);
    if (home || !keep) r.cam = r.fit(r.box, this.#canvas.width, this.#canvas.height);
    else r.cam = keep;
    this.#label();
    this.#state();
    return f;
  }

  // ---- drawing ----

  #invalidate() {
    if (this.#raf || !this.#r || !this.#onScreen) return;
    this.#raf = requestAnimationFrame(() => { this.#raf = 0; this.#draw(); });
  }
  #draw() {
    const r = this.#r;
    // a pixel ratio that changed with no word from the observers (seen under an emulated screen): sized here
    if (devicePixelRatio !== this.#sizedAt) this.#size(this.#canvas.clientWidth * devicePixelRatio, this.#canvas.clientHeight * devicePixelRatio);
    if (!r || !this.#canvas.width || !this.#canvas.height) return;
    const style = getComputedStyle(this);
    r.background = cssRgb(style, "--bimble-background", BACKGROUND_SRGB);
    r.edge = cssRgb(style, "--bimble-edge", EDGE_SRGB);
    const sel = cssRgb(style, "--bimble-selection", SELECTION_SRGB);
    if (sel.join() !== r.selection.join()) r.selection = sel, r.setState(this.#selected, this.#hidden);
    r.draw();
  }
  #state() { this.#r?.setState(this.#selected, this.#hidden); this.#invalidate(); }
  #setCam(c: OrbitCam) {
    if (!this.#r) return;
    this.#r.cam = c;
    this.#invalidate();
    this.#emit("camera-change", this.camera);
  }
  #set(ids: string | Iterable<string> | null): Set<number> {
    const out = new Set<number>();
    for (const id of ids === null ? [] : typeof ids === "string" ? [ids] : ids) { const k = this.#index.get(id); if (k !== undefined) out.add(k); }
    return out;
  }

  /** Drawing buffer pixels per CSS px. */
  #scale(): number { return this.#canvas.clientWidth ? this.#canvas.width / this.#canvas.clientWidth : 1; }

  #size(w: number, h: number): boolean {
    // at most DPR_MAX buffer pixels per CSS px, and never a zero-sized buffer
    const k = Math.min(1, DPR_MAX / (devicePixelRatio || 1));
    this.#sizedAt = devicePixelRatio;
    w = Math.max(0, Math.round(w * k)), h = Math.max(0, Math.round(h * k));
    if (!w || !h || (this.#canvas.width === w && this.#canvas.height === h)) return false;
    this.#canvas.width = w, this.#canvas.height = h;
    return true;
  }
  #resize(e: ResizeObserverEntry) {
    const d = e.devicePixelContentBoxSize?.[0];
    const changed = d ? this.#size(d.inlineSize, d.blockSize) : this.#size(e.contentRect.width * devicePixelRatio, e.contentRect.height * devicePixelRatio);
    // drawn here, in the same frame as the new size: a resized canvas is cleared, a later draw would flash
    if (changed) { cancelAnimationFrame(this.#raf); this.#raf = 0; this.#draw(); }
  }

  // ---- the pointer ----

  #px(e: { clientX: number; clientY: number }): [number, number] {
    const b = this.#canvas.getBoundingClientRect(), s = this.#scale();
    return [(e.clientX - b.left) * s, (e.clientY - b.top) * s];
  }
  #pickAt(e: { clientX: number; clientY: number }, point: boolean): { element: number; point: V3 | null } {
    const r = this.#r;
    if (!r) return { element: -1, point: null };
    const [x, y] = this.#px(e);
    return r.pick(x, y, point);
  }
  #detail(e: { clientX: number; clientY: number }, k: number, point: V3 | null): PickDetail {
    const b = this.getBoundingClientRect(), o = this.#origin, info = k >= 0 ? this.#infos[k]! : null;
    return { globalId: info?.globalId ?? null, element: info, x: e.clientX - b.left, y: e.clientY - b.top, clientX: e.clientX, clientY: e.clientY, point: point ? [point[0] + o[0], point[1] + o[1], point[2] + o[2]] : null };
  }
  #setHover(k: number, e: PointerEvent | null) {
    if (k === this.#hovered) return;
    this.#hovered = k;
    this.#canvas.style.cursor = k >= 0 ? "pointer" : "";
    this.#emit("hover", this.#detail(e ?? { clientX: 0, clientY: 0 }, k, null));
  }

  #down(e: PointerEvent) {
    if (!this.#r) return;
    this.#canvas.setPointerCapture(e.pointerId);
    this.#pointers.set(e.pointerId, { x: e.clientX, y: e.clientY });
    if (this.#pointers.size === 2) {
      const [a, b] = [...this.#pointers.values()];
      this.#pinch = twoFingers([a!.x, a!.y], [b!.x, b!.y]);
      this.#drag = null;
      return;
    }
    if (this.#pointers.size > 2) return;
    const pan = e.button === 1 || e.button === 2 || e.shiftKey;
    // an orbit turns about the point pressed (the lab's rule), or about the target on empty space
    this.#drag = { x: e.clientX, y: e.clientY, moved: 0, pan, pivot: pan ? null : this.#pickAt(e, true).point, touch: e.pointerType === "touch" };
  }

  #panBy(from: { x: number; y: number }, to: { clientX: number; clientY: number }) {
    const r = this.#r!, c = r.cam, [x0, y0] = this.#px({ clientX: from.x, clientY: from.y }), [x1, y1] = this.#px(to);
    const a = r.ray(x0, y0), b = r.ray(x1, y1), p = onTargetPlane(c, a.origin, a.dir), q = onTargetPlane(c, b.origin, b.dir);
    return { ...c, target: [c.target[0] + p[0] - q[0], c.target[1] + p[1] - q[1], c.target[2] + p[2] - q[2]] as V3 };
  }

  #move(e: PointerEvent) {
    const r = this.#r;
    if (!r) return;
    const was = this.#pointers.get(e.pointerId);
    if (!was) { // no button: the element under the pointer, once a frame at most
      if (e.pointerType === "touch") return;
      this.#hoverAt = e;
      this.#hoverRaf ||= requestAnimationFrame(() => {
        this.#hoverRaf = 0;
        const at = this.#hoverAt;
        if (at && !this.#drag) this.#setHover(this.#pickAt(at, false).element, at);
      });
      return;
    }
    if (this.#pinch && this.#pointers.size === 2) {
      this.#pointers.set(e.pointerId, { x: e.clientX, y: e.clientY });
      const [a, b] = [...this.#pointers.values()], now = twoFingers([a!.x, a!.y], [b!.x, b!.y]), old = this.#pinch;
      // two fingers: the view follows their midpoint, and scales about it by their spacing
      let c = this.#panBy({ x: old.mid[0], y: old.mid[1] }, { clientX: now.mid[0], clientY: now.mid[1] });
      r.cam = c;
      if (old.span > 0 && now.span > 0) {
        const [mx, my] = this.#px({ clientX: now.mid[0], clientY: now.mid[1] }), ray = r.ray(mx, my);
        c = zoomAt(c, old.span / now.span, onTargetPlane(c, ray.origin, ray.dir));
      }
      this.#pinch = now;
      this.#setCam(c);
      return;
    }
    const d = this.#drag;
    if (!d) return;
    let dx = e.clientX - was.x, dy = e.clientY - was.y;
    const click = d.touch ? TAP_PX : CLICK_PX, before = d.moved;
    d.moved = Math.max(d.moved, Math.hypot(e.clientX - d.x, e.clientY - d.y));
    this.#pointers.set(e.pointerId, { x: e.clientX, y: e.clientY });
    if (d.moved <= click) return; // still a click
    if (before <= click) { // the move that leaves the click distance counts for its part past it (docs/spec/navigation.md)
      const f = Math.min(1, (d.moved - click) / (Math.hypot(dx, dy) || 1));
      dx *= f, dy *= f;
    }
    this.#canvas.style.cursor = "grabbing";
    if (d.pan) this.#setCam(this.#panBy({ x: e.clientX - dx, y: e.clientY - dy }, e));
    else this.#setCam(orbitAbout(r.cam, dx * ORBIT_RAD_PER_PX, dy * ORBIT_RAD_PER_PX, d.pivot));
  }

  #up(e: PointerEvent, cancelled = false) {
    const d = this.#drag, had = this.#pointers.delete(e.pointerId);
    if (this.#pointers.size < 2) this.#pinch = null;
    if (this.#pointers.size === 1) { // a finger lifted from a pinch: the other one starts a new drag where it is
      const [p] = [...this.#pointers.values()];
      this.#drag = { x: p!.x, y: p!.y, moved: Infinity, pan: false, pivot: null, touch: true };
      return;
    }
    this.#drag = null;
    this.#canvas.style.cursor = this.#hovered >= 0 ? "pointer" : "";
    if (!had || !d || cancelled || !this.#r || d.pan || d.moved > (d.touch ? TAP_PX : CLICK_PX) || d.moved === Infinity) return;
    // a click: the element, told to the page, then selected unless the page cancelled the event
    const hit = this.#pickAt(e, true);
    if (this.#emit("pick", this.#detail(e, hit.element, hit.point), true)) {
      const k = hit.element;
      if (e.ctrlKey || e.metaKey || e.shiftKey) { if (k >= 0) this.#selected.has(k) ? this.#selected.delete(k) : this.#selected.add(k); }
      else this.#selected = new Set(k >= 0 ? [k] : []);
      this.#state();
    }
  }

  #wheel(e: WheelEvent) {
    const r = this.#r, mode = this.getAttribute("wheel") ?? "focus";
    if (!r || mode === "none") return;
    // "focus": a page scrolls past the viewer until the user clicked in it (or holds Ctrl: a pinch on a touchpad)
    if (mode !== "always" && !e.ctrlKey && this.shadowRoot!.activeElement !== this.#canvas) return;
    e.preventDefault();
    const [x, y] = this.#px(e), ray = r.ray(x, y);
    const pivot = r.pick(x, y, true).point ?? onTargetPlane(r.cam, ray.origin, ray.dir);
    this.#setCam(zoomAt(r.cam, wheelFactor(e) ** (e.ctrlKey ? 4 : 1), pivot));
  }

  #key(e: KeyboardEvent) {
    const r = this.#r;
    if (!r || e.ctrlKey || e.metaKey || e.altKey) return;
    const c = r.cam, k = e.key;
    let to: OrbitCam | null = null;
    if (k === "ArrowLeft") to = orbitAbout(c, KEY_ORBIT_RAD, 0, null);
    else if (k === "ArrowRight") to = orbitAbout(c, -KEY_ORBIT_RAD, 0, null);
    else if (k === "ArrowUp") to = orbitAbout(c, 0, KEY_ORBIT_RAD, null);
    else if (k === "ArrowDown") to = orbitAbout(c, 0, -KEY_ORBIT_RAD, null);
    else if (k === "+" || k === "=") to = zoomAt(c, 0.8, c.target);
    else if (k === "-") to = zoomAt(c, 1.25, c.target);
    else if (k === "f" || k === "F" || k === "Home") { e.preventDefault(); this.fit(this.#selected.size ? this.selection : undefined); return; }
    else if (k === "Escape" && this.#selected.size) { e.preventDefault(); this.select(null); return; }
    if (!to) return;
    e.preventDefault();
    this.#setCam(to);
  }

  /** The eye's place, mm in the model's coordinates (a test reads it). */
  get eye(): V3 { const r = this.#r, o = this.#origin; if (!r) return [0, 0, 0]; const e = eyeOf(r.cam); return [e[0] + o[0], e[1] + o[1], e[2] + o[2]]; }

  addEventListener<K extends keyof BimbleRendererEventMap>(type: K, listener: (e: BimbleRendererEventMap[K]) => void, options?: boolean | AddEventListenerOptions): void;
  addEventListener(type: string, listener: EventListenerOrEventListenerObject | null, options?: boolean | AddEventListenerOptions): void;
  addEventListener(type: string, listener: unknown, options?: boolean | AddEventListenerOptions): void { super.addEventListener(type, listener as EventListener, options); }
}

if (globalThis.customElements && !customElements.get("bimble-renderer")) customElements.define("bimble-renderer", BimbleRenderer);

declare global {
  interface HTMLElementTagNameMap { "bimble-renderer": BimbleRenderer }
}
