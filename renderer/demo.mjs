// A page to try <bimble-renderer> by hand: node renderer/demo.mjs [port] [file.bimbleview]
// Builds the component, then serves one page on 127.0.0.1 (port 5180 by default) with the sample
// frame (ccore/golden/view/frame.bimbleview) or the file given. The page shows the picked element
// in a tooltip that follows it, and takes another .bimbleview dropped on it.
import { readFileSync } from "node:fs";
import { createServer } from "node:http";
import { dirname, resolve } from "node:path";
import { fileURLToPath } from "node:url";
import { build } from "./build.mjs";

const HERE = dirname(fileURLToPath(import.meta.url));
const PORT = Number(process.argv[2]) || 5180;
const MODEL = resolve(process.argv[3] ?? resolve(HERE, "../ccore/golden/view/frame.bimbleview"));
const built = await build();
console.log(`bimble-renderer.js: ${built.bytes} bytes, gzip -9 ${built.gzip} bytes`);
const PAGE = `<!doctype html><meta charset="utf-8"><meta name="viewport" content="width=device-width, initial-scale=1">
<title>bimble-renderer</title>
<style>
  body { margin: 0; font: 14px/1.4 system-ui, sans-serif; color: #1a1a1c; }
  main { max-width: 960px; margin: 0 auto; padding: 16px; }
  .box { position: relative; }
  bimble-renderer { height: 60vh; border: 1px solid #c8c8c4; resize: both; }
  #tip { position: absolute; left: 0; top: 0; margin: 8px 0 0 8px; padding: 2px 6px; background: #1a1a1c; color: #fff; border-radius: 3px; pointer-events: none; white-space: nowrap; }
  code { font-family: ui-monospace, monospace; }
</style>
<main>
  <h1>bimble-renderer</h1>
  <p>Drag to turn, Shift + drag to pan, click in the viewer then use the wheel to zoom. Click an element. Drop another <code>.bimbleview</code> on the page.</p>
  <div class="box"><bimble-renderer id="v" src="model.bimbleview"></bimble-renderer><div id="tip" hidden></div></div>
  <p id="out"></p>
</main>
<script type="module">
  import "./bimble-renderer.js";
  const v = document.getElementById("v"), tip = document.getElementById("tip"), out = document.getElementById("out");
  let shown = null;
  const place = () => { const at = shown && v.project(shown); tip.hidden = !at?.visible; if (at) tip.style.transform = \`translate(\${at.x}px, \${at.y}px)\`; };
  v.addEventListener("load", (e) => (out.textContent = \`\${e.detail.elements} elements, \${e.detail.triangles} triangles, \${e.detail.bytes} bytes, \${e.detail.ms.toFixed(0)} ms\`));
  v.addEventListener("error", (e) => (out.textContent = e.detail.message));
  v.addEventListener("pick", (e) => { shown = e.detail.globalId; const x = e.detail.element; tip.textContent = x ? \`\${x.ifcClass} \${x.name} · \${x.storey} · \${x.material}\` : ""; place(); });
  v.addEventListener("camera-change", place);
  addEventListener("dragover", (e) => e.preventDefault());
  addEventListener("drop", (e) => { e.preventDefault(); const f = e.dataTransfer.files[0]; if (f) { shown = null; place(); v.src = URL.createObjectURL(f); } });
</script>`;
createServer((req, res) => {
  const p = new URL(req.url, "http://x").pathname;
  const f = p === "/" ? [Buffer.from(PAGE), "text/html"] : p === "/bimble-renderer.js" ? [readFileSync(built.file), "text/javascript"] : p === "/model.bimbleview" ? [readFileSync(MODEL), "application/octet-stream"] : null;
  if (!f) { res.writeHead(404).end("not found"); return; }
  res.writeHead(200, { "content-type": f[1], "content-length": f[0].length, "cache-control": "no-store" }).end(f[0]);
}).listen(PORT, "127.0.0.1", () => console.log(`http://127.0.0.1:${PORT}/  (${MODEL})`));
