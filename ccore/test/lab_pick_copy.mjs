// A click's pick from the element attachment's copy gives the exact pick's element (ticket VIS2, ADR 0078 decision 77):
//   CCORE_PORT_BASE=auto node ccore/test/lab_pick_copy.mjs        (software by default: LAB_GPU)
// Three synthetic buildings (bench/buildings_synth.mjs) placed 2,600 km away (drive.mjs --georef), linked into a project on
// the native host, one headless Chromium (tools/drive.mjs's Drive), at device pixel ratio 1 then 2. On a grid of pixels
// over the canvas, the click's element with the setting pick_copy on (__bbGl.pickClickAt(x, y, true): from the copy when
// it may be used) and off (the exact pick: a pixel read and the ray, or the scan of every element) must be the same
// element; on a joint between two elements either is right (the copy's element is then one of the exact pick's at the
// pixel and its four neighbours). States: settled (the copy used), right after a camera change (the copy not used until
// the new picture is complete), during a moving frame (not used: proxies, the budget), right after the front element is
// hidden (not used: the hidden element is never answered) and settled again, far from the scene (the copy's picture has no
// proxies: one with proxies is not complete), with pick_copy off (nothing from the copy). Prints "N passed, M failed".
import { mkdtempSync, rmSync } from "node:fs";
import { tmpdir } from "node:os";
import { join } from "node:path";
import { Drive } from "../tools/drive.mjs";
import { LAB_GPU } from "./lib/chromium.mjs";
import { CCORE } from "./lib/lab.mjs";
import { powerState } from "../tools/power.mjs";

let passed = 0, failed = 0;
const check = (name, ok, detail = "") => { if (ok) passed++; else failed++; console.log(`${ok ? "ok  " : "FAIL"} ${name}${detail ? `: ${detail}` : ""}`); };
console.log(`  ${powerState().line}`);

// one page call: the grid compared (copy on against the exact pick), the elements' count, how many came from the copy
// (scan: against the ray scan of every element instead, the geometric pick, not the attachment: __bbGl.idPick = false)
const COMPARE = (step, only = null, scan = false) => `(() => {
  const g = window.__bbGl, c = document.getElementById('bimble').getBoundingClientRect(), out = { n: 0, copy: 0, bad: [], joint: 0, hidden: 0 };
  const exact = (x, y) => { if (${scan}) g.idPick = false; try { return g.pickClickAt(x, y, false); } finally { g.idPick = true; } };
  const pts = ${only ? JSON.stringify(only) : "[]"};
  if (!pts.length) for (let y = c.top + 8; y < c.bottom - 8; y += ${step}) for (let x = c.left + 8; x < c.right - 8; x += ${step}) pts.push([x, y]);
  for (const [x, y] of pts) {
    const a = g.pickClickAt(x, y, true), b = exact(x, y);
    out.n++;
    if (a.from === 'copy' || a.from === 'copy-background') out.copy++;
    if (window.__hiddenId && a.id === window.__hiddenId) out.hidden++;
    if (a.id === b.id) continue;
    const near = [[1, 0], [-1, 0], [0, 1], [0, -1]].map(([dx, dy]) => exact(x + dx, y + dy).id);
    if (near.includes(a.id)) { out.joint++; continue; }
    if (out.bad.length < 3) out.bad.push({ x: Math.round(x), y: Math.round(y), copy: a.id, exact: b.id, from: a.from });
  }
  return out;
})()`;
const line = (r) => `${r.n} pixels, ${r.copy} from the copy, ${r.joint} on a joint (either side), ${r.bad.length ? `different: ${JSON.stringify(r.bad)}` : "none different"}`;

async function scene(dpr) {
  const root = mkdtempSync(join(process.env.VIS1_SCRATCH ?? tmpdir(), "ccore-lab-pickcopy-"));
  const d = new Drive({ links: 3, storeys: 2, georef: true, gpu: LAB_GPU, size: "1280x800", dpr, profile: false, quiet: true, scratchRoot: root, lock: process.env.LAB_LOCK === "1", needGb: Number(process.env.LAB_NEED_GB ?? 0), waitMin: 2,
    hostBin: process.env.HOST_BIN ?? join(CCORE, "out/tcc/bimble-ccore") });
  d.dir = join(root, "out");
  const still = ["wait idle", "sleep 400", "wait idle", "wait gpu"];
  // the copy made for the picture on screen (asked while idle, read once the GPU has it): a pixel answered from it
  const copyReady = async () => {
    for (let i = 0; i < 60; i++) {
      const r = await d.ev(COMPARE(97));
      if (r.copy > 0) return true;
      await d.gesture(["sleep 250"]);
    }
    return false;
  };
  try {
    await d.open();
    await d.gesture(["wait ready", ...still]);
    const at = `dpr ${dpr}`;
    // settled
    check(`${at}, settled: the copy made for the picture on screen`, await copyReady());
    let r = await d.ev(COMPARE(41));
    check(`${at}, settled: the copy's element is the exact pick's at every pixel`, r.bad.length === 0 && r.copy > 0, line(r));
    r = await d.ev(COMPARE(53, null, true));
    check(`${at}, settled: the copy's element is the ray scan's (the geometric pick; on a joint either side)`, r.bad.length === 0 && r.copy > 0, line(r));
    // right after a camera change: the picture on screen is not the copy's
    await d.gesture(["camera close"]);
    r = await d.ev(COMPARE(61));
    check(`${at}, right after a camera change: the copy not used, the exact pick`, r.copy === 0 && r.bad.length === 0, line(r));
    await d.gesture(still);
    check(`${at}, the new picture: a new copy`, await copyReady());
    r = await d.ev(COMPARE(41));
    check(`${at}, the new picture: the copy's element is the exact pick's`, r.bad.length === 0 && r.copy > 0, line(r));
    // during a moving frame (a held orbit drag)
    const b = await d.canvasBox(), cx = b.x + b.w / 2, cy = b.y + b.h / 2;
    await d.mouse("mouseMoved", cx, cy), await d.mouse("mousePressed", cx, cy, "left", 1);
    for (let i = 1; i <= 6; i++) await d.mouse("mouseMoved", cx + 12 * i, cy, "left", 1);
    await d.gesture(["sleep 60"]);
    r = await d.ev(COMPARE(61));
    await d.mouse("mouseReleased", cx + 72, cy, "left", 0);
    check(`${at}, during a moving frame: the copy not used, the exact pick`, r.copy === 0 && r.bad.length === 0, line(r));
    await d.gesture(["fit", ...still]);
    await copyReady();
    // the front element hidden: never answered from the old picture
    const front = await d.ev(`(() => { const g = window.__bbGl, c = document.getElementById('bimble').getBoundingClientRect(); for (let y = c.top + c.height * 0.3; y < c.bottom - 20; y += 13) for (let x = c.left + c.width * 0.3; x < c.right - 20; x += 13) { const h = g.pickClickAt(x, y, true); if (h.id && h.link && h.from === 'copy') return { x, y, id: h.id, link: h.link }; } return null; })()`);
    check(`${at}: an element of a link answered from the copy`, !!front, JSON.stringify(front));
    if (front) {
      await d.ev(`(async () => { const b = await import('/src/bimble.ts'); window.__hiddenId = ${JSON.stringify(front.id)}; b.viewRule('hide', { element: ${JSON.stringify(front.id)} }); return 1; })()`);
      r = await d.ev(COMPARE(0, [[front.x, front.y], [front.x + 1, front.y], [front.x, front.y + 1]]));
      check(`${at}, right after the front element is hidden: not answered (the copy not used)`, r.hidden === 0 && r.copy === 0, line(r));
      await d.gesture(still);
      await copyReady();
      r = await d.ev(COMPARE(41));
      check(`${at}, after the hide, settled: the copy's element is the exact pick's, the hidden one never`, r.bad.length === 0 && r.hidden === 0 && r.copy > 0, line(r));
      await d.ev("(async () => { const b = await import('/src/bimble.ts'); window.__hiddenId = null; b.runAction('show_all'); return 1; })()");
      await d.gesture(still);
    }
    // proxies: a picture with proxies drawn (cells, links at their stand-ins) is not complete, so no copy is made of it; far
    // from the scene (camera far) the complete picture the copy is of has none, and the copy agrees with the exact pick
    // (a proxy's pixel in a copy would answer nothing from it: gl/target.ts elementAtCopy)
    await d.gesture(["camera far", ...still, "sleep 1000", ...still]);
    await copyReady();
    const pr = await d.ev("window.__bbGl.frameRecs?.slice(-1)[0]?.proxied ?? null");
    r = await d.ev(COMPARE(23));
    check(`${at}, far: the copy's picture has no proxies, its element is the exact pick's`, pr === 0 && r.bad.length === 0 && r.copy > 0, `${line(r)}; proxies in the last frame: ${pr}`);
    await d.gesture(["fit", ...still]);
    // pick_copy off: nothing from the copy, the copy let go
    await d.ev("(async () => { const b = await import('/src/bimble.ts'); return b.setSettings({ pick_copy: false }); })()");
    await d.gesture(["fit", ...still, "sleep 500"]);
    r = await d.ev(`(() => { const g = window.__bbGl, c = document.getElementById('bimble').getBoundingClientRect(); let copy = 0; for (let y = c.top + 20; y < c.bottom - 20; y += 97) for (let x = c.left + 20; x < c.right - 20; x += 97) { const h = g.pickClickAt(x, y, true); if (h.from === 'copy' || h.from === 'copy-background') copy++; } return { copy }; })()`);
    check(`${at}, pick_copy off: no pick from the copy`, r.copy === 0, JSON.stringify(r));
    await d.ev("(async () => { const b = await import('/src/bimble.ts'); return b.setSettings({ pick_copy: true }); })()");
  } finally {
    await d.close();
    rmSync(root, { recursive: true, force: true });
  }
}

try {
  for (const dpr of [1, 2]) await scene(dpr);
} catch (e) {
  console.error(e);
  failed++;
}
console.log(`lab_pick_copy: ${passed} passed, ${failed} failed (LAB_GPU=${LAB_GPU})`);
process.exit(failed ? 1 : 0);
