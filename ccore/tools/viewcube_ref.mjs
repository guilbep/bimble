// The lab's view cube drawn by the lab's own code (web-ui/src/viewcube.ts, unchanged), for the native app's picture test
// (ticket NAVCUBE, test/native_viewcube_test.mjs):
//   node ccore/tools/viewcube_ref.mjs [outdir]      (default: ccore/results/native/viewcube)
// viewcube.ts's types are stripped by Node (node:module stripTypeScriptTypes) and its one runtime import (./bimble's
// northInfo: project north, 0 here) is replaced by a stub; the page holds the viewport's canvas, the brand fonts and the
// theme's tokens, and viewCube() makes its own canvas and its Home and Fit all buttons over it, as in the lab. Each case of
// cases.json (the cube's yaw and pitch, the target under the pointer, the theme, the display scale, a plan view) is
// screenshot over the 3D view's ground (themes.json; the default theme's ground #F7F7F5, glviewport.ts), clipped to the
// navigation's column (120 x 172 px at scale 1). One headless Chromium (test/lib/chromium.mjs), killed at the end.
import { spawn } from "node:child_process";
import { copyFileSync, mkdirSync, mkdtempSync, readFileSync, rmSync, writeFileSync } from "node:fs";
import { stripTypeScriptTypes } from "node:module";
import { tmpdir } from "node:os";
import { dirname, join, resolve } from "node:path";
import { fileURLToPath } from "node:url";
import { CHROMIUM, chromiumEnv } from "../test/lib/chromium.mjs";

const CCORE = resolve(dirname(fileURLToPath(import.meta.url)), "..");
const SRC = resolve(CCORE, "../web-ui/src");
const OUT = resolve(process.argv[2] ?? join(CCORE, "results/native/viewcube"));
const cases = JSON.parse(readFileSync(join(CCORE, "results/native/viewcube/cases.json"), "utf8")).cases;
const themes = JSON.parse(readFileSync(join(CCORE, "native/ui/data/themes.json"), "utf8"));
const tmp = mkdtempSync(join(tmpdir(), "navcube-ref-"));
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));

/** viewcube.ts as plain JS, its one runtime import a stub (project north 0). */
export function viewcubeJs() {
  const ts = readFileSync(join(SRC, "viewcube.ts"), "utf8");
  const line = 'import { northInfo } from "./bimble"; // G2: project north';
  if (!ts.includes(line)) throw new Error("viewcube.ts: its import of ./bimble changed (update the stub)");
  return stripTypeScriptTypes(ts.replace(line, "const northInfo = { value: null }; // (stub: viewcube_ref.mjs)"));
}

/** A theme's tokens (themes.json: base, then the theme's own). */
export function tokens(name) {
  return { ...themes.base, ...(themes.themes[name] ?? {}) };
}
/** The 3D view's ground under the cube (theme.c theme_set: the default theme's #F7F7F5, else the theme's sheet). */
export function ground(name) {
  return name === "grey" ? "#F7F7F5" : tokens(name).sheet;
}

async function cdpConnect(wsUrl) {
  const ws = new WebSocket(wsUrl);
  await new Promise((res, rej) => { ws.onopen = res; ws.onerror = () => rej(new Error("CDP connect failed")); });
  let id = 0;
  const pending = new Map();
  ws.onmessage = (ev) => {
    const msg = JSON.parse(ev.data);
    if (msg.id !== undefined && pending.has(msg.id)) {
      const { resolve: ok, reject } = pending.get(msg.id);
      pending.delete(msg.id);
      if (msg.error) reject(new Error(msg.error.message));
      else ok(msg.result);
    }
  };
  const send = (method, params = {}, sessionId) => new Promise((ok, reject) => {
    const m = ++id;
    pending.set(m, { resolve: ok, reject });
    ws.send(JSON.stringify({ id: m, method, params, ...(sessionId ? { sessionId } : {}) }));
  });
  return { send, close: () => ws.close() };
}

async function main() {
  mkdirSync(OUT, { recursive: true });
  writeFileSync(join(tmp, "viewcube.js"), viewcubeJs());
  for (const f of ["source-sans-3-latin-400-normal.woff2", "source-sans-3-latin-ext-400-normal.woff2"]) copyFileSync(join(SRC, "brand", f), join(tmp, f));
  writeFileSync(join(tmp, "index.html"), `<!doctype html><meta charset="utf-8"><style>
@font-face { font-family: 'Source Sans 3'; font-weight: 400; src: url('./source-sans-3-latin-ext-400-normal.woff2') format('woff2'); unicode-range: U+0100-02BA, U+1E00-1EFF, U+2020, U+20A0-20AB, U+20AD-20C0, U+2113, U+2C60-2C7F, U+A720-A7FF; }
@font-face { font-family: 'Source Sans 3'; font-weight: 400; src: url('./source-sans-3-latin-400-normal.woff2') format('woff2'); }
html, body { margin: 0; }
#vp { position: relative; width: 400px; height: 300px; }
#vp > canvas { position: absolute; inset: 0; width: 400px; height: 300px; }
</style><div id="vp"><canvas id="gl"></canvas></div>
<script type="module">
import { viewCube } from "./viewcube.js";
window.make = (tok, groundCss) => {
  for (const [k, v] of Object.entries(tok)) document.documentElement.style.setProperty("--bb-" + k, v);
  document.documentElement.style.setProperty("--bb-font-text", "'Source Sans 3', 'Helvetica Neue', Arial, sans-serif");
  document.documentElement.style.setProperty("--bb-radius-sm", "8px");
  document.body.style.background = groundCss;
  document.querySelector("[data-bb=view-nav]")?.remove();
  window.cube = viewCube(document.getElementById("gl"), { look() {}, orbit() {}, home() {}, fitAll() {}, wheel() {} });
};
window.ready = true;
</script>`);
  const chrome = spawn(CHROMIUM, ["--headless=new", "--use-angle=swiftshader", "--enable-unsafe-swiftshader", "--remote-debugging-port=0", "--allow-file-access-from-files",
    `--user-data-dir=${join(tmp, "chromium")}`, "--no-first-run", "--no-default-browser-check", "--hide-scrollbars", "about:blank"], { stdio: ["ignore", "pipe", "pipe"], env: chromiumEnv() });
  let log = "";
  chrome.stderr.on("data", (d) => (log += d));
  try {
    let ws = null;
    for (let i = 0; i < 600 && !ws; i++) ws = log.match(/DevTools listening on (ws:\/\/\S+)/)?.[1] ?? (await sleep(100), null);
    if (!ws) throw new Error(`Chromium did not start: ${log.slice(-400)}`);
    const cdp = await cdpConnect(ws);
    const { targetId } = await cdp.send("Target.createTarget", { url: "about:blank" });
    const { sessionId } = await cdp.send("Target.attachToTarget", { targetId, flatten: true });
    const S = (m, p) => cdp.send(m, p, sessionId);
    const ev = async (expr) => {
      const r = await S("Runtime.evaluate", { expression: expr, awaitPromise: true, returnByValue: true });
      if (r.exceptionDetails) throw new Error(`${expr}: ${r.exceptionDetails.exception?.description ?? r.exceptionDetails.text}`);
      return r.result.value;
    };
    let scaleNow = 0;
    for (const c of cases) {
      const scale = c.scale ?? 1;
      if (scale !== scaleNow) {
        scaleNow = scale;
        await S("Emulation.setDeviceMetricsOverride", { width: 400, height: 300, deviceScaleFactor: scale, mobile: false });
        await S("Page.navigate", { url: `file://${join(tmp, "index.html")}` });
        for (let i = 0; i < 100 && !(await ev("window.ready === true && document.fonts.status === 'loaded'").catch(() => false)); i++) await sleep(50);
        await ev("document.fonts.load(\"9px 'Source Sans 3'\").then(() => document.fonts.load(\"13px 'Source Sans 3'\")).then(() => 1)");
      }
      const theme = c.theme ?? "grey";
      await ev(`make(${JSON.stringify(tokens(theme))}, ${JSON.stringify(ground(theme))}), 1`);
      const D = Math.PI / 180;
      await ev(`cube.update(${c.yaw * D}, ${c.pitch * D}, true, ${c.flat ? "true" : "false"}), 1`);
      if (c.hover) {
        await ev(`(() => { const p = cube.cellAt(${JSON.stringify(c.hover)}); const cv = document.querySelector("[data-bb=viewcube]");
          cv.dispatchEvent(new PointerEvent("pointermove", { clientX: p[0], clientY: p[1], bubbles: true })); return 1; })()`);
        const got = await ev(`cube.stats.hover && cube.stats.hover.join()`);
        if (got !== c.hover.join()) throw new Error(`${c.name}: hover ${got}, wanted ${c.hover}`);
      }
      // the navigation's column: 120 px wide, from the cube's top to under Fit all (172 px; a plan: Fit all alone, the same clip)
      const box = await ev(`(() => { const r = document.querySelector("[data-bb=view-nav]").getBoundingClientRect(); return [r.left, r.top]; })()`);
      const shot = await S("Page.captureScreenshot", { format: "png", clip: { x: box[0], y: box[1], width: 120, height: 172, scale: 1 }, captureBeyondViewport: false });
      writeFileSync(join(OUT, `${c.name}.png`), Buffer.from(shot.data, "base64"));
      console.log(`${c.name}.png (yaw ${c.yaw}, pitch ${c.pitch}${c.hover ? `, hover ${c.hover}` : ""}, ${theme}, scale ${scale}${c.flat ? ", plan" : ""})`);
    }
    cdp.close();
  } finally {
    try { process.kill(chrome.pid, "SIGKILL"); } catch { /* gone */ }
    await sleep(200);
    rmSync(tmp, { recursive: true, force: true });
  }
}

if (process.argv[1] && resolve(process.argv[1]) === fileURLToPath(import.meta.url)) main().catch((e) => { console.error(e); process.exit(1); });
