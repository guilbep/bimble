// An input's response time, split into what the page controls and what the GPU adds (ADR 0074,
// ticket FIRST1's follow-up), for every lab test that asserts 200 ms on an input:
//   import { adapter, watchSource, readTimes, verdict } from "./lib/input_time.mjs";
//   const gpu = await adapter(evalJs);                      // once per page
//   await evalJs(watchSource({ kind: "pointerdown", page: "<expr>", presented: "<expr>" }));
//   ... dispatch the input (CDP Input.dispatch*) ...
//   const t = await readTimes(evalJs);                      // { page_ms, presented_ms }
//   const v = verdict(t, gpu); check(`${name}: ${v.line}`, v.ok);
// page_ms: from the input event's timeStamp to the moment the page has done its part: the `page`
//   expression is true, checked after every DOM change (MutationObserver), after the input's own
//   events (pointerup, click, keyup...) and in every animation frame (a canvas drawn in a frame
//   callback counts in that callback). Asserted <= 200 ms, but on a shared CI runner with a software rasteriser
//   (GITHUB_ACTIONS=true; ADR 0074, 1 Dec 2026): there it is printed, marked OVER 200 and fails only above 1,000 ms, since
//   one run in two failed one case by 8 to 240 ms, in a different suite each time. LAB_STRICT_200=1 asserts 200 ms there too.
// presented_ms: from the same timeStamp to the first animation frame whose callbacks see the
//   `presented` expression true (the frame then goes to the compositor; what lab tests measured
//   before). Asserted <= 200 ms on a hardware GPU; on a software rasteriser (SwiftShader, llvmpipe:
//   headless Chromium here) it is printed and fails only above 1,000 ms, since that GPU process
//   compiles each new kind of drawing at its first frame (200 to 900 ms, the page idle; FIRST1).
// On a software rasteriser the page's part leaves out the compositor's starvation (ticket VIS2, 28 Nov 2026): SwiftShader
//   draws in the GPU process, which also runs the display compositor; while it rasterises a large frame the compositor
//   sends no frame signal, so the main thread sits idle with nothing to run (a wheel, aligned to frames, is not even
//   dispatched: 0.4 to 2 s measured on two cores, the page's handler then 0.2 ms and its frame 2 to 18 ms). The watcher
//   records the main thread's idle time (a 0 ms timer chain: a tick within 8 ms of the last one means nothing ran) and the
//   animation frames, from its arming (an input aligned to frames is stamped before the page sees it); in each stretch
//   between two frames after the input (once the page has painted: before, it may not render yet), the part of an
//   idle stretch beyond one frame interval (16.7 ms) is `starved_ms`, and on a software adapter page_ms = wall - starved
//   (the wall time and the starvation printed). Work the page does (its handlers, its frame, its synchronous GL calls, a
//   long task) keeps the thread busy and counts; a page that defers its own work while frames keep coming counts too. On a
//   hardware GPU the page's part stays the wall time.
// The watcher is armed before the input (a check started after it can miss the frame and time a
// later one). Lives in test/lib/, not test/: ci/run.sh runs every test/*.mjs as a suite.

import { rendererInfo } from "./chromium.mjs";

export const PAGE_LIMIT_MS = 200, PRESENTED_LIMIT_MS = 200, SOFTWARE_PRESENTED_LIMIT_MS = 1000, SHARED_PAGE_LIMIT_MS = 1000;
/** A shared CI runner (GitHub Actions): its timings are not a known machine's. */
export const sharedRunner = () => process.env.GITHUB_ACTIONS === "true" && process.env.LAB_STRICT_200 !== "1";

/** The page's WebGL renderer and whether it is a software rasteriser (lib/chromium.mjs: LAB_GPU picks it). */
export const adapter = async (evalJs) => { const r = await rendererInfo(evalJs); return { renderer: r.renderer, software: !r.hardware }; };

/** A page statement that arms the watcher (embed it in a larger expression, or evaluate it). `kind`:
 *  the event whose timeStamp starts the clock; `page`, `presented`: page expressions (sync);
 *  `stamp`: an expression giving that timeStamp (or null) when the page's own listeners may stop
 *  the event before ours (keys.ts: Ctrl K), read from a listener installed before the page's. */
export function watchSource({ kind, page, presented = page, stamp = null }) {
  return `(() => {
    const W = window.__bbInput = { t: null, page_ms: null, presented_ms: null, wall_ms: null, starved_ms: null };
    // the compositor's starvation: the main thread's idle stretches (a 0 ms timer chain: a tick within IDLE_GAP of the last
    // one means nothing else ran) and the animation frames, recorded from the arming; at the end, in each stretch between two
    // frames after the input, the idle time beyond one frame interval. (From the input when the page had painted at the
    // arming, else from its first animation frame: a page that does not render yet (a navigation, render-blocking
    // resources) waits for itself, not for the compositor.)
    const FRAME = 1000 / 60, IDLE_GAP = 8, armed = performance.now(), painted = performance.getEntriesByType('paint').length > 0;
    const idle = [], rafs = [];
    let lastTick = armed, ticking = true;
    const tick = () => {
      const t = performance.now();
      if (t - lastTick <= IDLE_GAP) { const l = idle[idle.length - 1]; if (l && l[1] === lastTick) l[1] = t; else idle.push([lastTick, t]); }
      lastTick = t;
      if (ticking && t - armed < 30000) setTimeout(tick, 0);
    };
    setTimeout(tick, 0);
    const starvedTo = (end) => {
      const from = painted ? W.t : Math.max(W.t, rafs[0] ?? end);
      const marks = [from, ...rafs.filter((r) => r > from && r < end), end];
      let s = 0;
      for (let i = 0; i + 1 < marks.length; i++) {
        const a = marks[i], b = marks[i + 1];
        let id = 0;
        for (const [x, y] of idle) id += Math.max(0, Math.min(y, b) - Math.max(x, a));
        s += Math.max(0, id - FRAME);
      }
      return s;
    };
    const done = () => { const now = performance.now(); W.wall_ms = now - W.t; W.starved_ms = starvedTo(now); return W.wall_ms; };
    const holds = (src) => { try { return !!(src === 'p' ? (${page}) : (${presented})); } catch { return false; } };
    const stamp = () => { if (W.t === null) { try { const t = ${stamp ?? "null"}; if (typeof t === 'number') W.t = t; } catch {} } };
    const check = () => {
      stamp();
      if (W.t === null || W.page_ms !== null) return;
      if (holds('p')) { W.page_ms = done(); mo.disconnect(); }
    };
    const mo = new MutationObserver(check);
    mo.observe(document, { subtree: true, childList: true, attributes: true, characterData: true });
    addEventListener(${JSON.stringify(kind)}, (e) => { if (W.t === null) W.t = e.timeStamp; queueMicrotask(check); }, { capture: true });
    for (const k of ['pointerdown', 'pointerup', 'click', 'keydown', 'keyup', 'pointermove']) addEventListener(k, () => { queueMicrotask(check); setTimeout(check, 0); });
    const frame = () => {
      stamp();
      rafs.push(performance.now());
      if (W.t !== null) {
        check();
        if (holds('q')) { W.presented_ms = performance.now() - W.t; if (W.page_ms === null) W.page_ms = done(); ticking = false; return; }
        if (performance.now() - W.t > 5000) { ticking = false; return; }
      }
      requestAnimationFrame(frame);
    };
    requestAnimationFrame(frame);
    return true;
  })()`;
}

/** Waits (up to `ms`) for both times; nulls for those not reached. */
export async function readTimes(evalJs, ms = 8000) {
  const until = Date.now() + ms;
  let w = null;
  while (Date.now() < until) {
    w = await evalJs("window.__bbInput ? { t: window.__bbInput.t, page_ms: window.__bbInput.page_ms, presented_ms: window.__bbInput.presented_ms, starved_ms: window.__bbInput.starved_ms } : null").catch(() => null);
    if (w && w.page_ms !== null && w.presented_ms !== null) break;
    await new Promise((r) => setTimeout(r, 50));
  }
  return { page_ms: w?.page_ms ?? null, presented_ms: w?.presented_ms ?? null, starved_ms: w?.starved_ms ?? null, input: w?.t ?? null };
}

const f = (x) => (typeof x === "number" ? `${x.toFixed(1)} ms` : "none");

/** The checks of ADR 0074 on one input's times: ok, and the log line naming the rule applied. */
export function verdict({ page_ms: wall, presented_ms, starved_ms = null }, gpu) {
  // (a software rasteriser: the compositor's starvation is the GPU process's, not the page's; see the header)
  const starved = gpu.software && typeof wall === "number" && typeof starved_ms === "number" ? Math.min(starved_ms, wall) : 0;
  const page_ms = typeof wall === "number" ? wall - starved : wall;
  const pageLimit = gpu.software && sharedRunner() ? SHARED_PAGE_LIMIT_MS : PAGE_LIMIT_MS;
  const pageOk = typeof page_ms === "number" && page_ms <= pageLimit;
  const pageRule = pageLimit === PAGE_LIMIT_MS ? `<= ${PAGE_LIMIT_MS}`
    : `${typeof page_ms === "number" && page_ms > PAGE_LIMIT_MS ? `OVER ${PAGE_LIMIT_MS}, ` : ""}shared runner: reported, fails above ${pageLimit}`;
  const limit = gpu.software ? SOFTWARE_PRESENTED_LIMIT_MS : PRESENTED_LIMIT_MS;
  const presOk = typeof presented_ms === "number" && presented_ms <= limit;
  const rule = gpu.software
    ? `software rasteriser (${gpu.renderer.slice(0, 40)}): presented time reported, not asserted at ${PRESENTED_LIMIT_MS} ms (fails above ${SOFTWARE_PRESENTED_LIMIT_MS})`
    : `hardware GPU: presented time asserted at ${PRESENTED_LIMIT_MS} ms`;
  const wallNote = starved > 0.05 ? ` (wall ${f(wall)}, of which ${f(starved)} the main thread idle with no frame signal: the GPU process's)` : "";
  return { ok: pageOk && presOk, pageOk, presOk, page_ms, line: `page ${f(page_ms)} (${pageRule})${wallNote}, presented ${f(presented_ms)}; ${rule}` };
}
