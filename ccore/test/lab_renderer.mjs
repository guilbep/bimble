// <bimble-renderer> in a page (renderer/, ADR 0090): node ccore/test/lab_renderer.mjs
// Builds renderer/dist/bimble-renderer.js (renderer/build.mjs: the type check, the size budget), serves
// it with the committed view files (golden/view/) from a small static server and drives headless
// Chromium over raw CDP with real mouse, wheel and key events. No host, no wasm, no Vite: what a
// page that installed the package runs.
//   The file: `load` tells 72 elements and 864 triangles; the picture has the concrete's colour and
//     the edges' colour on the background's; no frame is drawn while nothing changes.
//   The box: the drawing buffer is the element's box in device pixels (800 x 500), follows a new
//     size (400 x 300) in the same frame, is capped at 2 buffer pixels per CSS px (a pixel ratio of
//     3), and a hidden (zero-sized) element draws nothing and throws nothing.
//   The pointer: a click on an isolated element's centre gives `pick` with its GlobalId, its IFC
//     class and a point inside its box, and selects it (the selection colour is in the picture); a
//     cancelled `pick` selects nothing; a click on empty space gives a null GlobalId; `hover` tells
//     the element under the pointer once; a drag turns the camera (`camera-change`), a drag shorter
//     than the click distance turns nothing; project() follows the element after the turn.
//   The wheel: without the focus the camera stays and the page's default is kept; after a click in
//     the viewer the wheel zooms about the pointer; wheel="none" never.
//   Keys: an arrow turns, F fits, Escape clears the selection.
//   Touch (emulated): one finger turns by its move past the tap distance; two fingers spreading from 100
//     to 200 px halve the distance; a tap picks.
//   Errors: a missing file, an IFC (the text says to convert it) and a damaged file each give `error`
//     and a text in the element; a second viewer in the same page loads another file.
//   A lost WebGL context restored draws the model again, the camera and the selection kept.
// Before ADR 0090 there was no component: the page's import fails and every check with it.
// No uncaught page error, no console error but the failed fetches the test asks for.
// Prints "N passed, M failed"; exits non-zero on a failure. Kills all it starts.
import { spawn } from "node:child_process";
import { existsSync, mkdtempSync, readFileSync, rmSync, writeFileSync } from "node:fs";
import { createServer } from "node:http";
import { tmpdir } from "node:os";
import { dirname, join, resolve } from "node:path";
import { fileURLToPath, pathToFileURL } from "node:url";
import { inflateSync } from "node:zlib";
import { port } from "./ports.mjs";
import { CHROMIUM, chromiumEnv, gpuFlags } from "./lib/chromium.mjs";

const CCORE = resolve(dirname(fileURLToPath(import.meta.url)), "..");
const RENDERER = resolve(CCORE, "../renderer");
if (!existsSync(resolve(CCORE, "../web-ui/node_modules"))) { console.log("FAIL no web-ui/node_modules: run npm ci in web-ui/"); process.exit(1); }
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
let passed = 0, failed = 0;
const check = (ok, what) => { if (ok) passed++; else { failed++; console.log(`FAIL ${what}`); } };

// ---- the build: the type check and the size budget are the suite's first checks ----
const { build, BUDGET } = await import(pathToFileURL(join(RENDERER, "build.mjs")).href);
const tsc = spawn(process.execPath, [resolve(CCORE, "../web-ui/node_modules/typescript/bin/tsc"), "-p", RENDERER], { stdio: ["ignore", "pipe", "pipe"] });
let tscOut = "";
tsc.stdout.on("data", (d) => (tscOut += d)), tsc.stderr.on("data", (d) => (tscOut += d));
const tscCode = await new Promise((r) => tsc.on("exit", r));
check(tscCode === 0, `the type check of renderer/: ${tscOut.trim().split("\n").slice(0, 5).join(" | ")}`);
const built = await build();
console.log(`bimble-renderer.js: ${built.bytes} bytes, gzip -9 ${built.gzip} bytes (budget ${BUDGET})`);
check(built.gzip <= BUDGET, `bimble-renderer.js is ${built.gzip} bytes gzipped (budget ${BUDGET})`);
const JS = readFileSync(built.file);
check(!/WebAssembly|\.wasm/.test(JS.toString()), "the component holds no wasm");

// ---- the page's files ----
const tmp = mkdtempSync(join(tmpdir(), "ccore-lab_renderer-"));
const view = (n) => readFileSync(join(CCORE, "golden/view", n));
const raw = view("frame.bimbleview.raw"), damaged = Buffer.from(raw);
damaged[40] ^= 0xff, damaged[41] ^= 0xff;
const FILES = {
  "/bimble-renderer.js": [JS, "text/javascript"],
  "/frame.bimbleview": [view("frame.bimbleview"), "application/octet-stream"],
  "/frame2.bimbleview": [view("frame2.bimbleview"), "application/octet-stream"],
  "/damaged.bimbleview": [damaged.subarray(0, 300), "application/octet-stream"],
  "/model.ifc": [Buffer.from("ISO-10303-21;\nHEADER;\nENDSEC;\nDATA;\nENDSEC;\nEND-ISO-10303-21;\n"), "text/plain"],
  "/": [Buffer.from(`<!doctype html><meta charset="utf-8"><title>bimble-renderer</title>
<style>body{margin:0;height:3000px} #v{width:800px;height:500px} #w{width:300px;height:200px;margin-top:20px}</style>
<bimble-renderer id="v" src="frame.bimbleview"></bimble-renderer>
<script type="module">
  import "./bimble-renderer.js";
  const v = document.getElementById("v");
  window.ev = { load: [], error: [], pick: [], hover: [], camera: 0, progress: 0 };
  v.addEventListener("load", (e) => ev.load.push(e.detail));
  v.addEventListener("error", (e) => ev.error.push(e.detail.message));
  v.addEventListener("pick", (e) => { ev.pick.push(e.detail); if (window.cancelPick) e.preventDefault(); });
  v.addEventListener("hover", (e) => ev.hover.push(e.detail.globalId));
  v.addEventListener("camera-change", () => ev.camera++);
  v.addEventListener("progress", () => ev.progress++);
  window.ready = true;
</script>`), "text/html"],
};
const PORT = port("lab_renderer");
const server = createServer((req, res) => {
  const f = FILES[new URL(req.url, "http://x").pathname];
  if (!f) { res.writeHead(404).end("not found"); return; }
  res.writeHead(200, { "content-type": f[1], "content-length": f[0].length, "cache-control": "no-store" }).end(f[0]);
});
await new Promise((r) => server.listen(PORT, "127.0.0.1", r));

// ---- Chromium over CDP ----
const chrome = spawn(CHROMIUM, ["--headless=new", ...gpuFlags(), "--remote-debugging-port=0", `--user-data-dir=${join(tmp, "chromium")}`,
  "--no-first-run", "--no-default-browser-check", "--use-mock-keychain", "about:blank"], { stdio: ["ignore", "pipe", "pipe"], detached: true, env: chromiumEnv({ ...process.env, HOME: tmp }) });
let chromeOut = "";
chrome.stdout.on("data", (d) => (chromeOut += d)), chrome.stderr.on("data", (d) => (chromeOut += d));
const stop = async () => {
  server.close();
  for (const sig of ["SIGTERM", "SIGKILL"]) { if (chrome.exitCode === null && chrome.signalCode === null) try { process.kill(-chrome.pid, sig); } catch {} await sleep(300); }
  rmSync(tmp, { recursive: true, force: true });
};
async function waitFor(what, ms, fn) {
  const until = Date.now() + ms;
  let last;
  while (Date.now() < until) {
    try { const v = await fn(); if (v) return v; } catch (e) { last = e; }
    await sleep(50);
  }
  throw new Error(`timeout waiting for ${what}${last ? `: ${last.message ?? last}` : ""}`);
}
const errors = [], consoleLines = [];
try {
  const wsUrl = await waitFor("DevTools line", 60000, () => chromeOut.match(/DevTools listening on (ws:\/\/\S+)/)?.[1]);
  const ws = new WebSocket(wsUrl);
  await new Promise((res, rej) => { ws.onopen = res; ws.onerror = () => rej(new Error("CDP connect failed")); });
  let id = 0;
  const pending = new Map(), listeners = [];
  ws.onmessage = (m) => {
    const msg = JSON.parse(m.data);
    if (msg.id !== undefined && pending.has(msg.id)) { const p = pending.get(msg.id); pending.delete(msg.id); msg.error ? p.no(new Error(msg.error.message)) : p.ok(msg.result); }
    else if (msg.method) for (const fn of listeners) fn(msg);
  };
  const send = (method, params = {}, sessionId) => new Promise((ok, no) => { pending.set(++id, { ok, no }); ws.send(JSON.stringify({ id, method, params, ...(sessionId ? { sessionId } : {}) })); });
  const { targetId } = await send("Target.createTarget", { url: "about:blank" });
  const { sessionId } = await send("Target.attachToTarget", { targetId, flatten: true });
  const S = (m, p) => send(m, p, sessionId);
  listeners.push((msg) => {
    if (msg.sessionId !== sessionId) return;
    if (msg.method === "Runtime.exceptionThrown") { const d = msg.params.exceptionDetails; errors.push(d.exception?.description ?? d.text); }
    else if (msg.method === "Runtime.consoleAPICalled") consoleLines.push(`${msg.params.type}: ${msg.params.args.map((a) => a.value ?? a.description ?? a.type).join(" ")}`);
  });
  await S("Runtime.enable"), await S("Page.enable");
  const metrics = (dpr) => S("Emulation.setDeviceMetricsOverride", { width: 1000, height: 700, deviceScaleFactor: dpr, mobile: false });
  await metrics(1);
  const js = async (expr) => {
    const r = await S("Runtime.evaluate", { expression: expr, returnByValue: true, awaitPromise: true });
    if (r.exceptionDetails) throw new Error(r.exceptionDetails.exception?.description ?? r.exceptionDetails.text);
    return r.result.value;
  };
  /** Two of the page's frames: what an event changed is drawn, and a hover's pick (once a frame) is made. A fixed
   *  wait read the state too early on a slow runner (lab_touch, 14 Dec 2026). */
  const frame = () => js("new Promise((r) => requestAnimationFrame(() => requestAnimationFrame(() => r(true))))");
  const mouse = (type, x, y, o = {}) => S("Input.dispatchMouseEvent", { type, x, y, button: "left", buttons: type === "mouseMoved" && !o.held ? 0 : 1, clickCount: type === "mouseMoved" ? 0 : 1, ...o });
  const click = async (x, y) => { await mouse("mouseMoved", x, y); await mouse("mousePressed", x, y); await mouse("mouseReleased", x, y, { buttons: 0 }); await frame(); };
  const drag = async (x, y, dx, dy, steps = 8) => {
    await mouse("mouseMoved", x, y); await mouse("mousePressed", x, y);
    for (let i = 1; i <= steps; i++) { await mouse("mouseMoved", x + (dx * i) / steps, y + (dy * i) / steps, { held: true, buttons: 1 }); await sleep(16); }
    await mouse("mouseReleased", x + dx, y + dy, { buttons: 0 }); await frame();
  };
  const wheel = async (x, y, deltaY) => { await S("Input.dispatchMouseEvent", { type: "mouseWheel", x, y, deltaX: 0, deltaY }); await frame(); };
  const key = async (k, code, vk) => { for (const type of ["rawKeyDown", "keyUp"]) await S("Input.dispatchKeyEvent", { type, key: k, code, windowsVirtualKeyCode: vk }); await frame(); };
  /** The page's picture: { width, height, at(x, y) -> [r, g, b] } (an 8-bit RGB or RGBA PNG, not interlaced). */
  const shot = async (save) => {
    const b = Buffer.from((await S("Page.captureScreenshot", { format: "png" })).data, "base64");
    if (save) writeFileSync(save, b);
    let at = 8, width = 0, height = 0, type = 0;
    const idat = [];
    while (at < b.length) {
      const n = b.readUInt32BE(at), t = b.toString("latin1", at + 4, at + 8);
      if (t === "IHDR") width = b.readUInt32BE(at + 8), height = b.readUInt32BE(at + 12), type = b[at + 17];
      else if (t === "IDAT") idat.push(b.subarray(at + 8, at + 8 + n));
      at += 12 + n;
    }
    const bpp = type === 6 ? 4 : 3, line = width * bpp, d = inflateSync(Buffer.concat(idat)), px = Buffer.alloc(line * height);
    for (let y = 0; y < height; y++) {
      const f = d[y * (line + 1)], src = y * (line + 1) + 1, dst = y * line;
      for (let x = 0; x < line; x++) {
        const a = x >= bpp ? px[dst + x - bpp] : 0, up = y ? px[dst - line + x] : 0, c = y && x >= bpp ? px[dst - line + x - bpp] : 0;
        const p = a + up - c, pa = Math.abs(p - a), pb = Math.abs(p - up), pc = Math.abs(p - c);
        px[dst + x] = (d[src + x] + (f === 1 ? a : f === 2 ? up : f === 3 ? (a + up) >> 1 : f === 4 ? (pa <= pb && pa <= pc ? a : pb <= pc ? up : c) : 0)) & 255;
      }
    }
    return { width, height, at: (x, y) => [px[(y * width + x) * bpp], px[(y * width + x) * bpp + 1], px[(y * width + x) * bpp + 2]] };
  };
  /** The share of the pixels of [x0, x1) x [y0, y1) within `tol` of a colour. */
  const share = (img, rgb, x0, y0, x1, y1, tol = 12) => {
    let n = 0;
    for (let y = y0; y < y1; y++) for (let x = x0; x < x1; x++) { const p = img.at(x, y); if (Math.abs(p[0] - rgb[0]) <= tol && Math.abs(p[1] - rgb[1]) <= tol && Math.abs(p[2] - rgb[2]) <= tol) n++; }
    return n / ((x1 - x0) * (y1 - y0));
  };
  const V = "document.getElementById('v')";

  await S("Page.navigate", { url: `http://127.0.0.1:${PORT}/` });
  await waitFor("the load event", 30000, () => js("window.ready && ev.load.length + ev.error.length > 0"));

  // ---- the file ----
  const load = await js("ev.load[0]");
  check(load?.elements === 72 && load?.triangles === 864, `load: ${JSON.stringify(load)} (want 72 elements, 864 triangles)`);
  check(await js("ev.progress") > 0, "progress events while the file arrives");
  check(await js(`${V}.elements.length === 72 && ${V}.elements[0].globalId.length === 22 && /^Ifc/.test(${V}.elements[0].ifcClass)`), "elements: 72, each with its GlobalId and IFC class");
  await frame();
  const first = await shot(process.env.RENDERER_SHOT);
  const bg = share(first, [247, 247, 245], 0, 0, 800, 500), ink = share(first, [26, 26, 28], 0, 0, 800, 500, 40);
  const faces = 1 - bg - ink;
  check(bg > 0.3 && bg < 0.95, `the background's colour on ${(100 * bg).toFixed(1)} % of the picture (a model on its ground: 30 to 95 %)`);
  check(ink > 0.002, `the edges' colour on ${(100 * ink).toFixed(2)} % of the picture`);
  check(faces > 0.03, `shaded faces on ${(100 * faces).toFixed(1)} % of the picture`);
  const f0 = await js(`${V}.stats.frames`);
  await sleep(500);
  check(await js(`${V}.stats.frames`) === f0, `no frame while nothing changes (${f0} frames, then ${await js(`${V}.stats.frames`)})`);

  // ---- the box ----
  check(await js(`${V}.stats.width === 800 && ${V}.stats.height === 500`), `the drawing buffer is the box: ${await js(`${V}.stats.width + ' x ' + ${V}.stats.height`)} (want 800 x 500)`);
  await js(`${V}.style.width = '400px', ${V}.style.height = '300px'`);
  await waitFor("the new size", 5000, () => js(`${V}.stats.width === 400 && ${V}.stats.height === 300`));
  await frame();
  const small = await shot();
  check(share(small, [247, 247, 245], 0, 0, 400, 300) < 0.95 && share(small, [255, 255, 255], 410, 0, 800, 300) > 0.99, "after the resize the model is drawn in the new box, the page's white beside it");
  await metrics(3);
  await js(`${V}.select(null)`); // (an emulated ratio tells no observer: the next frame sizes the buffer)
  await waitFor("the buffer at a pixel ratio of 3", 5000, () => js(`${V}.stats.width === 800 && ${V}.stats.height === 600`));
  check(true, "a pixel ratio of 3: 2 buffer pixels per CSS px (800 x 600 for 400 x 300)");
  await metrics(1);
  await js(`${V}.style.width = '800px', ${V}.style.height = '500px'`);
  await waitFor("the first size again", 5000, () => js(`${V}.stats.width === 800 && ${V}.stats.height === 500`));
  await js(`${V}.style.display = 'none'`);
  await frame();
  const fh = await js(`${V}.stats.frames`);
  await js(`${V}.select(${V}.elements[0].globalId), ${V}.fit()`);
  await frame();
  check(await js(`${V}.stats.frames`) === fh, "a hidden element (no box) draws nothing");
  await js(`${V}.style.display = '', ${V}.select(null)`);
  await waitFor("a frame once shown again", 5000, async () => (await js(`${V}.stats.frames`)) > fh);

  // ---- the pointer ----
  const column = await js(`${V}.elements.find((e) => e.ifcClass === 'IfcColumn').globalId`);
  await js(`${V}.isolate(${JSON.stringify(column)}), ${V}.fit(${JSON.stringify(column)})`);
  await frame();
  const at = await js(`${V}.project(${JSON.stringify(column)})`);
  check(at?.visible && Math.abs(at.x - 400) < 3 && Math.abs(at.y - 250) < 3, `project(): the fitted element's centre is the box's centre (${JSON.stringify(at)})`);
  await js("ev.pick = []");
  await click(at.x, at.y);
  let pick = await js("ev.pick[0]");
  check(pick?.globalId === column && pick?.element?.ifcClass === "IfcColumn" && Array.isArray(pick?.point), `pick on the isolated column: ${JSON.stringify(pick)?.slice(0, 200)}`);
  check(Math.abs(pick?.x - at.x) < 1 && Math.abs(pick?.y - at.y) < 1 && pick?.clientX === at.x, "pick tells where the pointer is in the viewer");
  check(JSON.stringify(await js(`${V}.selection`)) === JSON.stringify([column]), "the click selects the element");
  await frame();
  const sel = await shot();
  check(share(sel, [215, 172, 182], 300, 150, 500, 350, 40) > 0.05, `the selection colour is in the picture (${(100 * share(sel, [215, 172, 182], 300, 150, 500, 350, 40)).toFixed(1)} % of the middle)`);
  await js("ev.pick = []");
  await click(20, 20);
  pick = await js("ev.pick[0]");
  check(pick && pick.globalId === null && (await js(`${V}.selection.length`)) === 0, "a click on empty space: a null GlobalId, the selection cleared");
  await js("window.cancelPick = true, ev.pick = []");
  await click(at.x, at.y);
  check((await js("ev.pick.length")) === 1 && (await js(`${V}.selection.length`)) === 0, "a cancelled pick selects nothing");
  await js("window.cancelPick = false, ev.hover = []");
  await mouse("mouseMoved", 30, 30), await frame();
  await mouse("mouseMoved", at.x, at.y), await frame();
  await mouse("mouseMoved", at.x + 1, at.y + 1), await frame();
  await mouse("mouseMoved", 30, 30), await frame();
  const hover = await js("ev.hover");
  check(JSON.stringify(hover) === JSON.stringify([null, column, null]), `hover: off the element, once on it, off it again (${JSON.stringify(hover)})`);
  await js(`${V}.show()`);
  let cam = await js(`${V}.camera`);
  await js("ev.camera = 0");
  await drag(400, 250, 3, 0, 3);
  check(JSON.stringify(await js(`${V}.camera`)) === JSON.stringify(cam), "a drag of 3 px (a click) turns nothing");
  await drag(400, 250, 104, 0);
  let now = await js(`${V}.camera`);
  check(Math.abs(now.yaw - cam.yaw + 0.8) < 0.02 && (await js("ev.camera")) > 0, `a drag of 104 px turns the view by 100 px of yaw (0.8 rad): ${(cam.yaw - now.yaw).toFixed(3)}`);
  const moved = await js(`${V}.project(${JSON.stringify(column)})`);
  check(moved && (Math.abs(moved.x - at.x) > 5 || Math.abs(moved.y - at.y) > 5), "project() follows the element after the turn");
  await js(`${V}.isolate(${JSON.stringify(column)})`);
  await js("ev.pick = []");
  await click(moved.x, moved.y);
  check((await js("ev.pick[0]?.globalId")) === column, "a click where project() says the element is picks it");
  await js(`${V}.show(), ${V}.select(null)`);

  // ---- the wheel ----
  await js(`${V}.fit(); document.activeElement?.blur?.(); ${V}.shadowRoot.activeElement?.blur(); window.wheels = []; addEventListener('wheel', (e) => wheels.push(e.defaultPrevented))`);
  cam = await js(`${V}.camera`);
  await wheel(400, 250, -300);
  check(JSON.stringify(await js(`${V}.camera`)) === JSON.stringify(cam), "the wheel without the focus leaves the camera");
  check(JSON.stringify(await js("wheels")) === "[false]", `and the wheel's default is kept: the page scrolls (${JSON.stringify(await js("wheels"))})`);
  await js("wheels = []");
  await click(20, 20); // the focus, on empty space
  await wheel(400, 250, -300);
  now = await js(`${V}.camera`);
  check(now.distance < cam.distance * 0.8 && JSON.stringify(await js("wheels")) === "[true]", `with the focus the wheel zooms in (distance ${cam.distance.toFixed(0)} to ${now.distance.toFixed(0)}), its default prevented: the page stays`);
  await js(`${V}.setAttribute('wheel', 'none')`);
  cam = now;
  await wheel(400, 250, -300);
  check(JSON.stringify(await js(`${V}.camera`)) === JSON.stringify(cam), "wheel=\"none\": the wheel never zooms");
  await js(`${V}.removeAttribute('wheel')`);

  // ---- keys ----
  await key("ArrowLeft", "ArrowLeft", 37);
  now = await js(`${V}.camera`);
  check(Math.abs(now.yaw - cam.yaw + Math.PI / 12) < 1e-9, `the left arrow turns by 15 degrees (${(now.yaw - cam.yaw).toFixed(4)} rad)`);
  await key("f", "KeyF", 70);
  check((await js(`${V}.camera.distance`)) > now.distance, "F fits the model again");
  await js(`${V}.select(${JSON.stringify(column)})`);
  await key("Escape", "Escape", 27);
  check((await js(`${V}.selection.length`)) === 0, "Escape clears the selection");

  // ---- touch ----
  await S("Emulation.setTouchEmulationEnabled", { enabled: true, maxTouchPoints: 2 });
  const T = (type, pts = []) => S("Input.dispatchTouchEvent", { type, touchPoints: pts.map(([x, y, id]) => ({ x, y, id })) });
  await js(`${V}.fit()`);
  cam = await js(`${V}.camera`);
  await T("touchStart", [[400, 250, 1]]);
  for (let k = 1; k <= 6; k++) await T("touchMove", [[400 + 5 * k, 250, 1]]);
  await T("touchEnd");
  await frame();
  now = await js(`${V}.camera`);
  check(Math.abs(cam.yaw - now.yaw - 0.16) < 0.005, `one finger: a drag of 30 px turns by the 20 px past the tap distance (0.16 rad): ${(cam.yaw - now.yaw).toFixed(4)}`);
  cam = now;
  await T("touchStart", [[350, 250, 1], [450, 250, 2]]);
  for (let k = 1; k <= 5; k++) await T("touchMove", [[350 - 10 * k, 250, 1], [450 + 10 * k, 250, 2]]);
  await T("touchEnd");
  await frame();
  now = await js(`${V}.camera`);
  check(Math.abs(now.distance / cam.distance - 0.5) < 0.02 && now.yaw === cam.yaw && now.pitch === cam.pitch, `two fingers: a pinch from 100 to 200 px halves the distance, the angles kept (x${(now.distance / cam.distance).toFixed(3)})`);
  await js(`${V}.isolate(${JSON.stringify(column)}), ${V}.fit(${JSON.stringify(column)}), ev.pick = []`);
  await frame();
  await T("touchStart", [[400, 250, 1]]);
  await T("touchEnd");
  await frame();
  check((await js("ev.pick[0]?.globalId")) === column, "a tap picks the element under the finger");
  await js(`${V}.show(), ${V}.select(null), ${V}.fit()`);
  await S("Emulation.setTouchEmulationEnabled", { enabled: false });

  // ---- a lost context ----
  await js(`${V}.select(${JSON.stringify(column)})`);
  cam = await js(`${V}.camera`);
  await js(`window.lose = ${V}.shadowRoot.querySelector('canvas').getContext('webgl2').getExtension('WEBGL_lose_context'); lose.loseContext()`);
  await frame();
  await js("lose.restoreContext()");
  await waitFor("the restored picture", 10000, async () => { await frame(); const s = await shot(); return share(s, [247, 247, 245], 0, 0, 800, 500) < 0.95; });
  check(JSON.stringify(await js(`${V}.camera`)) === JSON.stringify(cam) && JSON.stringify(await js(`${V}.selection`)) === JSON.stringify([column]), "a restored context: the model drawn again, the camera and the selection kept");

  // ---- errors, and a second viewer ----
  for (const [src, want] of [["missing.bimbleview", /HTTP 404/], ["model.ifc", /npx bimble-convert model\.ifc/], ["damaged.bimbleview", /not a valid \.bimbleview/]]) {
    await js(`ev.error = [], ${V}.src = ${JSON.stringify(src)}`);
    await waitFor(`the error of ${src}`, 10000, () => js("ev.error.length"));
    const text = await js("ev.error[0]"), shown = await js(`${V}.shadowRoot.querySelector('p').textContent`);
    check(want.test(text) && shown === text && (await js(`${V}.elements.length`)) === 0, `${src}: "${text}" (the event and the element's text)`);
  }
  await js(`ev.load = [], ${V}.src = 'frame2.bimbleview'`);
  await waitFor("frame2", 10000, () => js("ev.load.length"));
  check((await js("ev.load[0].elements")) === 11, "another src after an error loads (11 elements)");
  await js(`(() => { const w = document.createElement('bimble-renderer'); w.id = 'w'; w.addEventListener('load', (e) => (window.second = e.detail)); w.src = 'frame.bimbleview'; document.body.append(w); })()`);
  await waitFor("the second viewer", 10000, () => js("window.second"));
  check((await js("second.elements")) === 72 && (await js(`${V}.elements.length`)) === 11 && (await js("document.getElementById('w').stats.width")) === 300, "a second viewer in the page holds its own file and its own size");
  await js("document.getElementById('w').remove()");
  await frame();

  const bad = consoleLines.filter((l) => /^(error|warning)/.test(l));
  check(errors.length === 0, `no uncaught page error (${errors.slice(0, 3).join(" | ")})`);
  check(bad.length === 0, `no console error or warning (${bad.slice(0, 3).join(" | ")})`);
  ws.close();
} catch (e) {
  failed++;
  console.log(`FAIL ${e.stack ?? e}`);
  if (errors.length) console.log(`page errors: ${errors.slice(0, 5).join(" | ")}`);
} finally {
  await stop();
}
console.log(`${passed} passed, ${failed} failed`);
process.exit(failed ? 1 : 0);
