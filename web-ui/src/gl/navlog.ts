// The navigation's diagnostics (ticket WEBNAV, docs/spec/navigation-touch-checklist.md): what the owner pastes from his phone
// ("Copy diagnostics" in the Performance panel). The pure web build has no host to write a session log, so the page keeps the
// last 60 s in memory and copies them as text on request: no network.
//   - the inputs on the 3D view: pointer events (type, pointer type and id, counts a second; every down, up and cancel
//     listed), touch events (counts and fingers), Safari's gesture events, wheel events (kind, deltaMode), context menus;
//   - the touch gesture's states (one finger, two fingers, re-anchored, lifted, cancelled), long presses, double taps;
//   - the WebGL context lost and restored, the page hidden and shown, the window and visualViewport resized;
//   - each second's frame times (count, median, max) and the zoom lines (each second of zooming, by device: the spec's log);
//   - the device: user agent, dpr, the window, visualViewport, the drawing buffer, touch points.
// Nothing of the model: no names, no ids, no coordinates.
import { onPerfFrame } from "../perf";

const KEEP_MS = 60000, MAX = 6000;
interface Line { t: number; kind: string; text: string }
const lines: Line[] = [];
const counts = new Map<string, number>(); // this second's counted events
let countT = 0;

function push(kind: string, text: string): void {
  const t = performance.now();
  lines.push({ t, kind, text });
  while (lines.length && (lines.length > MAX || t - lines[0]!.t > KEEP_MS)) lines.shift();
}
function flushCounts(now: number): void {
  if (!counts.size) { countT = now; return; }
  push("count", [...counts.entries()].map(([k, n]) => `${k} x${n}`).join(", "));
  counts.clear();
  countT = now;
}

/** One line of the navigation's log (a gesture's state, a zoom second, walk mode, a context loss...). */
export function navLog(kind: string, text: string): void {
  const now = performance.now();
  if (now - countT > 1000) flushCounts(now);
  push(kind, text);
}
/** One event counted in this second's line (moves, wheel steps). */
export function navCount(what: string): void {
  const now = performance.now();
  if (now - countT > 1000) flushCounts(now);
  counts.set(what, (counts.get(what) ?? 0) + 1);
}

let watching = false;
/** Watches the 3D view's canvas and the window (once; listeners passive, capture: they never change what the page does). */
export function watchNavInputs(canvas: HTMLElement): void {
  if (watching) return;
  watching = true;
  const opt = { capture: true, passive: true } as const;
  for (const k of ["pointerdown", "pointerup", "pointercancel", "lostpointercapture"]) {
    canvas.addEventListener(k, (e) => {
      const p = e as PointerEvent;
      navLog("pointer", `${k} ${p.pointerType} id ${p.pointerId}${p.isPrimary ? " primary" : ""} button ${p.button} buttons ${p.buttons}`);
    }, opt);
  }
  canvas.addEventListener("pointermove", (e) => navCount(`pointermove ${e.pointerType}${e.buttons ? " held" : ""}`), opt);
  for (const k of ["touchstart", "touchend", "touchcancel"]) canvas.addEventListener(k, (e) => navLog("touch", `${k} fingers ${(e as TouchEvent).touches.length}, changed ${(e as TouchEvent).changedTouches.length}`), opt);
  canvas.addEventListener("touchmove", (e) => navCount(`touchmove ${(e as TouchEvent).touches.length}`), opt);
  for (const k of ["gesturestart", "gestureend"]) canvas.addEventListener(k, () => navLog("gesture", `safari ${k}`), opt);
  canvas.addEventListener("gesturechange", () => navCount("safari gesturechange"), opt);
  canvas.addEventListener("contextmenu", () => navLog("pointer", "contextmenu"), opt);
  canvas.addEventListener("dblclick", () => navLog("pointer", "dblclick"), opt);
  canvas.addEventListener("webglcontextlost", () => navLog("context", "webglcontextlost"), opt);
  canvas.addEventListener("webglcontextrestored", () => navLog("context", "webglcontextrestored"), opt);
  document.addEventListener("visibilitychange", () => navLog("page", document.hidden ? "hidden" : "shown"), { passive: true });
  addEventListener("resize", () => navLog("page", `window ${innerWidth}x${innerHeight}`), { passive: true });
  addEventListener("pageshow", (e) => navLog("page", `pageshow${(e as PageTransitionEvent).persisted ? " (from the back-forward cache)" : ""}`), { passive: true });
  addEventListener("scroll", () => navCount(`window scroll y ${Math.round(scrollY)}`), { passive: true });
  visualViewport?.addEventListener("resize", () => navLog("page", `visualViewport ${vv()}`), { passive: true });
  visualViewport?.addEventListener("scroll", () => navCount("visualViewport scroll"), { passive: true });
  // each second's frames: count, median, max (ms)
  let sec: number[] = [], secAt = performance.now();
  onPerfFrame((f) => {
    sec.push(f.ms);
    if (f.at - secAt >= 1000) {
      const s = [...sec].sort((a, b) => a - b);
      push("frames", `${s.length} frames: median ${(s[Math.floor(s.length / 2)] ?? 0).toFixed(1)} ms, max ${(s[s.length - 1] ?? 0).toFixed(1)} ms`);
      sec = [], secAt = f.at;
    }
  });
}
const vv = (): string => {
  const v = typeof visualViewport !== "undefined" ? visualViewport : null;
  return v ? `${Math.round(v.width)}x${Math.round(v.height)} scale ${v.scale.toFixed(2)} offset ${Math.round(v.offsetLeft)},${Math.round(v.offsetTop)}` : "none";
};

/** The text "Copy diagnostics" copies: the device, then the last 60 s, oldest first. */
export function diagnosticsText(extra: string[] = []): string {
  const now = performance.now();
  flushCounts(now);
  const c = document.getElementById("bimble") as HTMLCanvasElement | null;
  const head = [
    "Bimble lab: navigation diagnostics (the last 60 s; no model content)",
    `user agent: ${navigator.userAgent}`,
    `dpr ${devicePixelRatio}, window ${innerWidth}x${innerHeight}, visualViewport ${vv()}, screen ${screen.width}x${screen.height}`,
    `touch points ${navigator.maxTouchPoints}, pointer coarse ${matchMedia("(pointer: coarse)").matches}, hover ${matchMedia("(hover: hover)").matches}`,
    `canvas ${c ? `${c.width}x${c.height} buffer, ${c.clientWidth}x${c.clientHeight} css px` : "none"}, scrollY ${scrollY}`,
    ...extra,
    "",
  ];
  return [...head, ...lines.filter((l) => now - l.t <= KEEP_MS).map((l) => `${((l.t - now) / 1000).toFixed(2).padStart(7)} s  ${l.kind.padEnd(8)} ${l.text}`)].join("\n");
}
/** The lines kept (a test hook). */
export const navLines = (): readonly Line[] => lines;
