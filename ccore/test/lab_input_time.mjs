// A wheel answered within 200 ms while the GPU process is busy, and lib/input_time.mjs counting what the page does itself
// (ticket VIS2, 28 Nov 2026):   CCORE_PORT_BASE=auto node ccore/test/lab_input_time.mjs   (software by default: LAB_GPU)
// The native host on golden/frame.json (72 elements), one headless Chromium. Wheel steps on the viewport, each timed by
// lib/input_time.mjs to the viewport's frame drawn for it:
// 1. a second WebGL2 canvas in the page keeps the GPU process busy (a heavy fragment shader over 1280 x 800, calibrated to
//    about 1.5 s of a CPU rasteriser's work, drawn in an animation frame just before the wheel). The pointer rested at the
//    wheel's place first, as a user's: the wheel's pivot is the pointer's readout, no read on the wheel's path, answered
//    within 200 ms. (Before this ticket the wheel read the pixel under it then, with the page's own last frame done: that
//    read waited behind the other canvas's work, 0.9 to 2 s: this check fails on that code.)
//    Then the pointer moved just before the wheel (no readout yet): the viewport reads the pixel at the wheel; that read
//    waits behind the GPU process and is the page's own wait: counted (over 200 ms) when it happened.
// 2. the page busy: a wheel listener that runs 250 ms of script. The page's part counts it (>= 250 ms, over the limit) on
//    any adapter: lib/input_time.mjs leaves out only the main thread's idle wait for a frame signal on a software
//    rasteriser (the compositor starved by the GPU process), never what the page runs.
// On a hardware GPU the first case is skipped, said so (the canvas's work takes milliseconds there). Prints "N passed, M
// failed".
import { join } from "node:path";
import { CCORE, lab, sleep } from "./lib/lab.mjs";
import { adapter, readTimes, verdict, watchSource, PAGE_LIMIT_MS } from "./lib/input_time.mjs";
import { GPU_DONE } from "../tools/drive.mjs";
import { powerState } from "../tools/power.mjs";

let passed = 0, failed = 0;
const check = (name, ok, detail = "") => { if (ok) passed++; else failed++; console.log(`${ok ? "ok  " : "FAIL"} ${name}${detail ? `: ${detail}` : ""}`); };
const L = await lab({ name: "lab_input_time", model: join(CCORE, "golden/frame.json") });
try {
  const gpu = await adapter(L.evalJs);
  console.log(`  adapter: ${gpu.renderer} (${gpu.software ? "a software rasteriser" : "a hardware GPU"})`);
  console.log(`  ${powerState().line}`);
  const [cx, cy] = await L.evalJs("(() => { const b = document.getElementById('bimble').getBoundingClientRect(); return [Math.round(b.left + b.width / 2), Math.round(b.top + b.height / 2)]; })()");
  const settle = async () => { for (let i = 0; i < 40; i++) { const f = await L.evalJs("window.__bbGl.frames"); await sleep(600); if ((await L.evalJs("window.__bbGl.frames")) === f) break; } await L.evalJs(GPU_DONE); };
  // the pointer rests at the wheel's place, as a user's: the viewport's readout made there (the wheel's pivot, no read then)
  const rest = async () => {
    const q0 = await L.evalJs("window.__bbGl.pointerQueries");
    await L.S("Input.dispatchMouseEvent", { type: "mouseMoved", x: cx, y: cy });
    for (let i = 0; i < 100 && (await L.evalJs("window.__bbGl.pointerQueries")) === q0; i++) await sleep(50);
  };
  const wheel = (dy) => L.S("Input.dispatchMouseEvent", { type: "mouseWheel", x: cx, y: cy, deltaX: 0, deltaY: dy });
  const arm = async () => { const n0 = await L.evalJs("window.__bbGl.frames"); await L.evalJs(watchSource({ kind: "wheel", page: `window.__bbGl.frames > ${n0}` })); };
  // the busy canvas: its own context, a full-screen triangle, a fragment loop; `draws` passes, flushed
  await L.evalJs(`(() => {
    const c = document.createElement('canvas'); c.width = 1280; c.height = 800;
    c.style.cssText = 'position:fixed;left:0;bottom:0;width:64px;height:40px;pointer-events:none;z-index:10';
    document.body.appendChild(c);
    const g = c.getContext('webgl2', { preserveDrawingBuffer: false });
    const sh = (t, src) => { const s = g.createShader(t); g.shaderSource(s, src); g.compileShader(s); return s; };
    const p = g.createProgram();
    g.attachShader(p, sh(g.VERTEX_SHADER, '#version 300 es\\nvoid main(){ vec2 v = vec2(float((gl_VertexID << 1) & 2), float(gl_VertexID & 2)); gl_Position = vec4(v * 2.0 - 1.0, 0.0, 1.0); }'));
    g.attachShader(p, sh(g.FRAGMENT_SHADER, '#version 300 es\\nprecision highp float; uniform float u; out vec4 o; void main(){ float a = gl_FragCoord.x * 0.001 + u; for (int i = 0; i < 400; i++) a = sin(a) * 1.0001 + 0.37; o = vec4(a, 0.0, 0.0, 1.0); }'));
    g.linkProgram(p); g.useProgram(p);
    const u = g.getUniformLocation(p, 'u');
    const passes = (draws) => { for (let i = 0; i < draws; i++) { g.uniform1f(u, i * 0.1); g.drawArrays(g.TRIANGLES, 0, 3); } };
    window.__starve = (draws) => { passes(draws); g.flush(); };
    // (drawn in an animation frame, as a page draws: that frame's picture is what the compositor shows next)
    window.__starveFrame = (draws) => new Promise((res) => requestAnimationFrame(() => { passes(draws); res(1); }));
    // (WebGL's finish() is a flush in Chromium; a 1-pixel read waits for the drawing)
    window.__starveFinish = () => { const t = performance.now(); g.readPixels(0, 0, 1, 1, g.RGBA, g.UNSIGNED_BYTE, new Uint8Array(4)); return performance.now() - t; };
    return 1;
  })()`);
  if (gpu.software) {
    // calibration: one pass, finished (its first one compiles the shader: twice)
    await L.evalJs("(window.__starve(1), window.__starveFinish())");
    const one = await L.evalJs("(() => { const t = performance.now(); window.__starve(1); window.__starveFinish(); return performance.now() - t; })()");
    const draws = Math.max(1, Math.min(200, Math.ceil(1500 / Math.max(1, one))));
    console.log(`  one pass of the busy canvas: ${one.toFixed(1)} ms of the GPU process; ${draws} passes before the wheel`);
    await settle();
    await rest();
    await settle();
    await arm();
    await L.evalJs(`window.__starveFrame(${draws})`);
    await wheel(-100);
    const t = await readTimes(L.evalJs);
    const v = verdict(t, gpu), nav = await L.evalJs("window.__bbGl.nav");
    await L.evalJs("window.__starveFinish()");
    check(`a wheel while another canvas keeps the GPU process busy: within 200 ms, its pivot the pointer's readout (${nav.pivotPick}): ${v.line}`, v.pageOk && nav.pivotPick === "readout");
    // the same with a read on the wheel's path (the pointer did not rest: the viewport reads the pixel at the wheel): that
    // read waits behind the GPU process and is the page's own wait, counted
    // (a wheel first: the viewport's pointer readout waits 200 ms after an input, so the moved pointer has none at the next)
    await settle();
    await wheel(100);
    await L.evalJs("new Promise((r) => requestAnimationFrame(() => requestAnimationFrame(r)))");
    await arm();
    await L.S("Input.dispatchMouseEvent", { type: "mouseMoved", x: cx + 3, y: cy });
    await L.evalJs(`window.__starveFrame(${draws})`);
    await L.S("Input.dispatchMouseEvent", { type: "mouseWheel", x: cx + 3, y: cy, deltaX: 0, deltaY: -100 });
    const t3 = await readTimes(L.evalJs);
    const v3 = verdict(t3, gpu), nav3 = await L.evalJs("window.__bbGl.nav");
    await L.evalJs("window.__starveFinish()");
    // (WEBNAV, ADR 0078 decision 74: the wheel's pivot never waits on the GPU. With no readout for the moved pointer it is the
    // one-pixel read only while the GPU is idle ("readout read now"), else no read at all ("gpu busy"). Before, that read
    // waited behind the busy GPU process: 1.1 s measured on main, counted in the page's part. Either way: within 200 ms)
    check(`a wheel with no readout for its pointer, the GPU process busy: no wait on the wheel's path (${nav3.pivotPick}): ${v3.line}`,
      v3.pageOk && (nav3.pivotPick === "gpu busy" || nav3.pivotPick === "readout read now"));
  } else console.log("skipped: the busy GPU process case (a CPU rasteriser's: LAB_GPU=software); the other canvas's work takes milliseconds on a hardware GPU");
  // 2. the page busy 250 ms in its own wheel listener: counted
  await settle();
  await L.evalJs("(addEventListener('wheel', () => { const t = performance.now(); while (performance.now() - t < 250); }, { once: true, capture: true }), 1)");
  await arm();
  await wheel(100);
  const t2 = await readTimes(L.evalJs);
  const v2 = verdict(t2, gpu);
  check(`the page's own 250 ms of script counted in its part (over the limit, as it must be): ${v2.line}`, typeof v2.page_ms === "number" && v2.page_ms >= 250 && v2.page_ms > PAGE_LIMIT_MS); // (the number, not pageOk: a shared runner's limit is wider)
} catch (e) {
  console.error(e);
  failed++;
} finally {
  await L.close();
}
console.log(`lab_input_time: ${passed} passed, ${failed} failed`);
process.exit(failed ? 1 : 0);
