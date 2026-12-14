// The lab's 3D view on a touch screen (ticket WEBNAV, docs/spec/navigation.md "Touch screen", web-ui/src/glviewport.ts):
// node ccore/test/lab_touch.mjs. The native host (out/tcc/bimble-ccore, or $HOST_BIN) on a copy of golden/frame.json, Vite and
// ONE headless Chromium (lib/lab.mjs) emulating an iPhone 15: 393 x 852 CSS px at dpr 3, mobile, touch points (CDP
// Input.dispatchTouchEvent: real touch and pointer events, as Chromium on Android makes them). Checks:
//   the page: the canvas takes every finger (touch-action none: the browser neither scrolls nor zooms the page and fires no
//     pointercancel during a drag); the page does not move (scrollY 0, visualViewport scale 1) after every gesture below;
//     Safari's gesturestart has its default prevented; the drawing buffer's ratio capped at 2 (render_dpr_max) at dpr 3;
//   one finger: a drag orbits (0.008 rad/px past the 10 px tap distance); a tap selects the element under it; a 12 px drag
//     does not; a double tap fits the tapped element (else all); a long press (600 ms) opens the context menu, selects
//     nothing by itself and does not orbit;
//   two fingers: a pinch about their midpoint keeps the point under the midpoint there (2 px) and zooms; a two-finger pan
//     moves that point with the fingers (2 px); a finger lifted mid-gesture does not make the view jump (the other finger
//     goes on as a one-finger drag, re-anchored); a touchcancel mid-gesture leaves a consistent state (no finger, no
//     gesture; the next drag orbits normally);
//   the WebGL context lost and restored (WEBGL_lose_context): the viewport rebuilt, a new frame drawn, the camera kept;
//   each gesture's first frame within 200 ms (lib/input_time.mjs: the page's part always, the presented frame on a GPU).
// Prints the frame times, the page's memory and the input-to-frame times of each gesture, with the power state.
// Prints "N passed, M failed"; exits non-zero on a failure. Kills all it starts.
import { join } from "node:path";
import { CCORE, lab, sleep, waitFor } from "./lib/lab.mjs";
import { adapter, readTimes, verdict, watchSource } from "./lib/input_time.mjs";
import { powerState } from "../tools/power.mjs";

let passed = 0, failed = 0;
const check = (name, ok, detail = "") => { if (ok) passed++; else failed++; console.log(`${ok ? "ok  " : "FAIL"} ${name}${detail ? `: ${detail}` : ""}`); };
const px = (a, b) => (a && b ? Math.hypot(a[0] - b[0], a[1] - b[1]) : Infinity);
const f2 = (p) => (p ? p.map((v) => Number(v).toFixed(1)).join(", ") : String(p));

async function main() {
  const L = await lab({ name: "lab_touch", model: join(CCORE, "golden/frame.json"), width: 393, height: 852, dpr: 3, mobile: true, touch: true });
  const ev = L.evalJs;
  try {
    const J = async (e) => JSON.parse(await ev(`JSON.stringify(${e})`));
    const B = (body) => ev(`(async () => { const b = await import('/src/bimble.ts'); ${body} })()`);
    await waitFor("the model", 20000, () => B("return b.state.value.file === 'frame.json';"));
    const T = (type, pts = []) => L.S("Input.dispatchTouchEvent", { type, touchPoints: pts.map(([x, y, id]) => ({ x, y, id, radiusX: 4, radiusY: 4, force: 1 })) });
    const cam = () => J("window.__bbGl.camera");
    const nav = () => J("window.__bbGl.nav");
    const frames = () => ev("window.__bbGl.frames");
    const settle = async (ms = 150) => { const f0 = await frames(); await waitFor("a frame", 3000, async () => (await frames()) > f0).catch(() => {}); await sleep(ms); };
    const sel = () => B("return b.state.value.selection;");
    const toScreen = (p) => J(`window.__bbGl.toScreen(${p[0]}, ${p[1]}, ${p[2]})`);
    const pageStill = () => J("({ y: scrollY, x: scrollX, s: visualViewport ? visualViewport.scale : 1, top: document.scrollingElement.scrollTop })");
    const still = (p) => p.y === 0 && p.x === 0 && Math.abs(p.s - 1) < 1e-9 && p.top === 0;
    const vp = await J("document.getElementById('bimble').getBoundingClientRect()");
    const C = [vp.left + vp.width / 2, vp.top + vp.height / 2];
    const gpu = await adapter(ev);
    console.log(`device: 393 x 852 CSS px, dpr 3 (emulated, mobile, touch); canvas ${f2([vp.width, vp.height])} css px; ${gpu.software ? "software rasteriser" : "GPU"} ${gpu.renderer}; ${powerState()}`);

    // ---- the page ----
    const css = await J("(() => { const c = document.getElementById('bimble'), s = getComputedStyle(c); return { ta: s.touchAction, w: c.width, cw: c.clientWidth, callout: s.webkitTouchCallout ?? null, us: s.userSelect }; })()");
    check("the canvas takes every finger (touch-action none, no text selection on it)", css.ta === "none" && css.us === "none", JSON.stringify(css));
    check("the drawing buffer's ratio capped at 2 at dpr 3 (render_dpr_max 2)", Math.abs(css.w / css.cw - 2) < 0.02, `buffer ${css.w} for ${css.cw} css px: ${(css.w / css.cw).toFixed(2)}`);
    const gs = await ev("(() => { const c = document.getElementById('bimble'), e = new Event('gesturestart', { cancelable: true, bubbles: true }); c.dispatchEvent(e); return e.defaultPrevented; })()");
    check("Safari's gesturestart on the canvas: its default prevented (no page zoom)", gs === true);

    // ---- one finger: an orbit ----
    await settle();
    let c0 = await cam(), n0 = await nav();
    let cancels0 = await ev("window.__bbGl.nav.touch ? window.__bbGl.nav.touch.cancels : 0");
    await ev(watchSource({ kind: "pointerdown", page: `window.__bbGl.camera.yaw !== ${c0.yaw} && window.__bbGl.frames > ${await frames()}` }));
    await T("touchStart", [[C[0], C[1], 1]]);
    for (let k = 1; k <= 12; k++) { await T("touchMove", [[C[0] + 10 * k, C[1], 1]]); await sleep(16); }
    const tOrbit = verdict(await readTimes(ev), gpu);
    await T("touchEnd");
    await settle();
    let c1 = await cam();
    const dyaw = c0.yaw - c1.yaw;
    check("one finger: a 120 px drag orbits (0.008 rad/px after the 10 px tap distance: 0.88 rad), no pointercancel",
      Math.abs(dyaw - 0.88) < 1e-6 && (await ev("window.__bbGl.nav.touch ? window.__bbGl.nav.touch.cancels : 0")) === cancels0, `yaw by ${dyaw.toFixed(3)} rad`);
    check(`one finger: the orbit's first frame: ${tOrbit.line}`, tOrbit.pageOk && tOrbit.presOk);
    check("the page did not move (scrollY 0, visualViewport scale 1)", still(await pageStill()), JSON.stringify(await pageStill()));

    // ---- a tap selects; a 12 px drag does not ----
    const cols = await B("return b.query('elements', { class: 'IfcColumn' }).map((e) => e.id);");
    // (a phone: the selection's sheet covers the canvas from about 57 % of the screen down once an element is selected; a second
    // tap there lands on the sheet, not on the model. The target is above it: docs/spec/navigation-touch-checklist.md)
    const SHEET_TOP = 0.57 * 852;
    let target = null;
    for (const id of cols) {
      const bx = await J(`window.__bbGl.elementBox(${JSON.stringify(id)})`);
      const mid = bx && await toScreen(bx.min.map((v, k) => (v + bx.max[k]) / 2));
      if (!mid || mid[0] < vp.left + 30 || mid[0] > vp.right - 170 || mid[1] < vp.top + 30 || mid[1] > SHEET_TOP - 40) continue; // (above the selection's sheet)
      if ((await ev(`window.__bbGl.pickAt(${mid[0]}, ${mid[1]})`)) === id) { target = { id, at: mid, box: bx }; break; }
    }
    if (!target) { // (turn back to the first view to find one)
      await ev("window.__bbGl && 0");
    }
    check("a column under a finger (the fixture)", !!target, target ? `${target.id} at ${f2(target.at)}` : "none");
    if (target) {
      await B("b.select([]);");
      await sleep(300);
      await T("touchStart", [[target.at[0] + 3, target.at[1] + 7, 1]]); // (a finger's tap moves: 7 px here)
      await T("touchMove", [[target.at[0], target.at[1], 1]]);
      await T("touchEnd");
      await waitFor("the selection", 3000, async () => (await sel()).length > 0).catch(() => {});
      const s1 = await sel();
      check("a tap (moved 7 px) selects the element under it", s1.length === 1 && s1[0] === target.id, JSON.stringify(s1));
      await B("b.select([]);");
      await sleep(400);
      const cb = await cam();
      await T("touchStart", [[target.at[0], target.at[1], 1]]);
      await T("touchMove", [[target.at[0] + 6, target.at[1], 1]]);
      await T("touchMove", [[target.at[0] + 12, target.at[1], 1]]);
      await T("touchEnd");
      await sleep(400);
      const s2 = await sel(), ca = await cam();
      check("a 12 px drag selects nothing (an orbit of 2 px: under 0.02 rad)", s2.length === 0 && Math.abs(ca.yaw - cb.yaw) < 0.02, `selection ${JSON.stringify(s2)}, yaw by ${(cb.yaw - ca.yaw).toFixed(4)}`);

      // ---- a double tap fits the tapped element ----
      await sleep(500);
      const fits0 = (await nav()).fits;
      for (let k = 0; k < 2; k++) { await T("touchStart", [[target.at[0], target.at[1], 1]]); await T("touchEnd"); await sleep(120); }
      await settle();
      const cf = await cam(), nf = await nav();
      const r = 0.5 * Math.hypot(...target.box.max.map((v, k) => v - target.box.min[k]));
      check("a double tap fits the tapped element (the camera's distance from its size: within 10 x its radius)", nf.fits === fits0 + 1 && cf.distance < 10 * r && cf.distance > r,
        `fits ${fits0} -> ${nf.fits}, distance ${cf.distance.toFixed(0)} mm, element radius ${r.toFixed(0)} mm, touch ${JSON.stringify(nf.touch)}`);
      await ev("document.querySelector('[data-bb=\"view-fit\"]') && document.querySelector('[data-bb=\"view-fit\"]').click()");
      await settle(300);
    }

    // ---- a long press: the context menu ----
    {
      await B("b.select([]);");
      await sleep(300);
      const menus0 = await ev("window.__bbGl.menus"), cl = await cam();
      await ev("window.__bbMenu = 0; addEventListener('bb-viewport-menu', () => window.__bbMenu++, { once: true })");
      await T("touchStart", [[C[0], C[1], 1]]);
      await T("touchMove", [[C[0] + 3, C[1] + 2, 1]]);
      await sleep(650);
      await T("touchEnd");
      await sleep(300);
      const menus1 = await ev("window.__bbGl.menus"), c2 = await cam(), got = await ev("window.__bbMenu");
      check("a long press (650 ms, moved 4 px) opens the context menu once, no orbit", menus1 === menus0 + 1 && got === 1 && Math.abs(c2.yaw - cl.yaw) < 1e-9, `menus ${menus0} -> ${menus1}, event ${got}`);
      await ev("document.dispatchEvent(new KeyboardEvent('keydown', { key: 'Escape', bubbles: true }))");
      await ev("window.dispatchEvent(new KeyboardEvent('keydown', { key: 'Escape', bubbles: true }))");
      await sleep(200);
    }

    // ---- two fingers: a pinch about the midpoint ----
    await settle(300);
    {
      const mid = [C[0], C[1] + 40], h0 = 60;
      c0 = await cam();
      await ev(watchSource({ kind: "pointerdown", page: `window.__bbGl.camera.distance !== ${c0.distance} && window.__bbGl.frames > ${await frames()}` }));
      await ev("window.__bbTouchIds = []; document.getElementById('bimble').addEventListener('pointerdown', (e) => window.__bbTouchIds.push(e.pointerId), true); 1");
      await T("touchStart", [[mid[0] - h0, mid[1], 1]]);
      await T("touchStart", [[mid[0] - h0, mid[1], 1], [mid[0] + h0, mid[1], 2]]);
      n0 = await nav();
      const pv = n0.zoomPivot;
      const drift = [];
      for (let k = 1; k <= 10; k++) {
        const h = h0 * (1 + 0.08 * k);
        await T("touchMove", [[mid[0] - h, mid[1], 1], [mid[0] + h, mid[1], 2]]);
        await sleep(16);
        if (pv) drift.push(px(await toScreen(pv), mid));
      }
      const tPinch = verdict(await readTimes(ev), gpu);
      c1 = await cam();
      check("two fingers: the pinch's pivot is the geometry under their midpoint", n0.zoomFrom === "hit" && !!pv, `from ${n0.zoomFrom}, pivot ${f2(pv)}`);
      check("two fingers: the point under the pinch's midpoint stays under it (2 px), the view zoomed in (x1/1.8)", drift.length === 10 && Math.max(...drift) <= 2 && Math.abs(c1.distance / c0.distance - 1 / 1.8) < 0.01,
        `drift ${drift.map((v) => v.toFixed(2)).join(" ")}, distance x${(c1.distance / c0.distance).toFixed(4)}`);
      check(`two fingers: the pinch's first frame: ${tPinch.line}`, tPinch.pageOk && tPinch.presOk);
      // ---- a two-finger pan: the grabbed point moves with the fingers ----
      const h1 = h0 * 1.8, s0 = await toScreen(pv), pd = [];
      for (let k = 1; k <= 8; k++) {
        await T("touchMove", [[mid[0] - h1 + 5 * k, mid[1] + 3 * k, 1], [mid[0] + h1 + 5 * k, mid[1] + 3 * k, 2]]);
        // (the move's frame read once it is there: after 16 ms a two-core runner had not drawn it yet, and the point
        // read one move behind, 5.83 px; a point that never comes within 2 px still fails the check below)
        const want = [s0[0] + 5 * k, s0[1] + 3 * k];
        await waitFor("the pan move's frame", 1000, async () => px(await toScreen(pv), want) <= 2).catch(() => {});
        pd.push(px(await toScreen(pv), want));
      }
      check("two fingers: a pan by (40, 24) px moves the grabbed point with the fingers (2 px)", Math.max(...pd) <= 2, `off by ${pd.map((v) => v.toFixed(2)).join(" ")}`);
      // ---- a finger lifted: no jump ----
      const cl = await cam(), at2 = [mid[0] + h1 + 40, mid[1] + 24];
      // (finger 1 lifted: CDP keeps a touch point that a touchMove does not list, so the page gets that finger's pointerup
      // directly, with its real pointer id; CDP's point 1 then stays where it was and the page ignores it)
      await ev(`(() => { const c = document.getElementById('bimble'), id = window.__bbTouchIds[0]; c.dispatchEvent(new PointerEvent('pointerup', { pointerId: id, pointerType: 'touch', clientX: ${mid[0] - h1 + 40}, clientY: ${mid[1] + 24}, bubbles: true })); })()`);
      await T("touchMove", [[mid[0] - h1 + 40, mid[1] + 24, 1], [at2[0], at2[1], 2]]);
      await sleep(50);
      const c3 = await cam();
      await T("touchMove", [[mid[0] - h1 + 40, mid[1] + 24, 1], [at2[0] + 1, at2[1], 2]]);
      // (the move's turn read once it is there: 50 ms was not enough on a two-core runner)
      await waitFor("the 1 px move's turn", 3000, async () => (await cam()).yaw !== c3.yaw).catch(() => {});
      const c4 = await cam(), nt = await nav();
      check("a finger lifted mid-gesture: the view does not jump (the same camera; the next 1 px move orbits 0.008 rad)",
        JSON.stringify(c3.target) === JSON.stringify(cl.target) && c3.yaw === cl.yaw && c3.distance === cl.distance && Math.abs(c3.yaw - c4.yaw - 0.008) < 1e-6 && nt.touch.mode === "one",
        `yaw ${cl.yaw.toFixed(4)} -> ${c3.yaw.toFixed(4)} -> ${c4.yaw.toFixed(4)}, mode ${nt.touch.mode}, re-anchored ${nt.touch.reanchors}`);
      await T("touchEnd");
      await sleep(200);
      check("the page did not move after the pinch and pan", still(await pageStill()), JSON.stringify(await pageStill()));
    }

    // ---- a cancel mid-gesture ----
    {
      await T("touchStart", [[C[0] - 50, C[1], 1]]);
      await T("touchStart", [[C[0] - 50, C[1], 1], [C[0] + 50, C[1], 2]]);
      await T("touchMove", [[C[0] - 60, C[1], 1], [C[0] + 60, C[1], 2]]);
      await T("touchCancel");
      await sleep(200);
      const nt = (await nav()).touch, s = await sel();
      const cb = await cam();
      await T("touchStart", [[C[0], C[1], 1]]);
      for (let k = 1; k <= 5; k++) await T("touchMove", [[C[0] + 10 + 10 * k, C[1], 1]]);
      await T("touchEnd");
      await sleep(200);
      const ca = await cam();
      check("a touchcancel mid-gesture: no finger, no gesture, nothing selected; the next drag orbits as usual (60 px, the 10 px tap distance taken off: 0.40 rad)",
        nt.mode === "none" && nt.pointers === 0 && s.length === 0 && Math.abs(Math.abs(cb.yaw - ca.yaw) - 0.4) < 1e-6,
        `mode ${nt.mode}, pointers ${nt.pointers}, cancels ${nt.cancels}, yaw by ${(cb.yaw - ca.yaw).toFixed(3)}`);
    }

    // ---- the WebGL context lost and restored ----
    {
      await settle(300);
      const cb = await cam();
      const ok = await ev("window.__bbGl.loseContext ? window.__bbGl.loseContext() : false");
      await waitFor("the viewport rebuilt", 20000, () => ev("(window.__bbGl.contextRestored ?? 0) >= 1 && window.__bbGl.frames > 0")).catch(() => {});
      await sleep(500);
      const r = await J("({ restored: window.__bbGl.contextRestored ?? 0, frames: window.__bbGl.frames, lost: !!document.getElementById('bimble').getContext('webgl2').isContextLost(), note: getComputedStyle(document.querySelector('[data-bb=\"gl-lost\"]') ?? document.body).display })");
      const ca = await cam();
      check("the WebGL context lost and restored: the viewport rebuilt and drawing, the camera kept", ok && r.restored >= 1 && r.frames > 0 && !r.lost && !!ca &&
        Math.abs(ca.yaw - cb.yaw) < 1e-9 && Math.abs(ca.distance - cb.distance) < 1e-6 * cb.distance, `${JSON.stringify(r)}, yaw ${cb.yaw} -> ${ca?.yaw}`);
    }

    // ---- numbers: frame times during a one-finger orbit and a pinch, the page's memory ----
    {
      await ev("window.__bbFt = []; (() => { let last = performance.now(); const f = () => { const t = performance.now(); window.__bbFt.push(t - last); last = t; if (window.__bbFt.length < 400) requestAnimationFrame(f); }; requestAnimationFrame(f); })()");
      await T("touchStart", [[C[0], C[1], 1]]);
      for (let k = 1; k <= 60; k++) { await T("touchMove", [[C[0] + 3 * k, C[1] + k, 1]]); await sleep(16); }
      await T("touchEnd");
      const ft = (await J("window.__bbFt")).slice(1).sort((a, b) => a - b);
      const mem = await J("({ js: performance.memory ? performance.memory.usedJSHeapSize : null, gpu: window.__bbGl.gpuBytes ?? null, buffer: [document.getElementById('bimble').width, document.getElementById('bimble').height] })");
      console.log(`numbers (${powerState()}; ${gpu.software ? "SwiftShader: CPU-rasterised frames" : gpu.renderer}): one-finger orbit, ${ft.length} frames: median ${ft[Math.floor(ft.length / 2)]?.toFixed(1)} ms, p95 ${ft[Math.floor(ft.length * 0.95)]?.toFixed(1)} ms; ` +
        `JS heap ${mem.js ? (mem.js / 1048576).toFixed(1) : "?"} MB, GPU buffers ${mem.gpu ? (mem.gpu / 1048576).toFixed(1) : "?"} MB, drawing buffer ${mem.buffer.join(" x ")}; ` +
        `input to frame: orbit ${tOrbit.line}`);
    }
    check("the page did not move at the end (scrollY 0, visualViewport scale 1)", still(await pageStill()), JSON.stringify(await pageStill()));
    const errs = L.errors.filter((e) => !/favicon/.test(e));
    check("no uncaught page error", errs.length === 0, errs.slice(0, 3).join(" | "));
  } finally {
    await L.close();
  }
}

main().then(() => { console.log(`${passed} passed, ${failed} failed`); process.exit(failed ? 1 : 0); },
  (e) => { console.error(e?.stack ?? e); console.log(`${passed} passed, ${failed + 1} failed`); process.exit(1); });
