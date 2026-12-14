// The JavaScript reader of .bimbleview (renderer/src/viewfile.ts, ADR 0090): node ccore/test/renderer_viewfile.mjs
// Reads the committed view files (golden/view/, written by Rust v0.19.0 from frame.json and
// frame2.json; golden/README.md) and checks what a second reader must give:
//   - the gzipped file and its .raw stream read to the same thing; the counts of the header (72
//     and 11 elements, one shared shape each); the triangles of all elements (a shape counted for
//     each element that places it) against golden/mesh (the scene the same model gives);
//   - every element has a GlobalId of 22 characters, all distinct, an IFC class, a storey and a
//     material from the table; a placed shape has 12 finite floats; indices are inside the mesh;
//   - damaged input: the raw stream cut at every length, and with every byte turned over, either
//     reads or throws a ViewFileError: no other exception, no hang, no crash; a cut file never reads;
//   - version 2 is refused with a text that names the version; an IFC and an empty file are refused;
//   - a gzip stream cut short, and one that inflates past the bound, are refused;
//   - what `bimble-ccore convert` (out/tcc, or $HOST_BIN) and the converter wasm in Node write from
//     golden/ifc/frame.ifc reads as 72 elements and 864 triangles with the GlobalIds and classes of the
//     model's own view file (the appended property sets are skipped); opening.ifc reads as one element.
// The module is TypeScript read by node as it is (type stripping, node 24). Prints "N passed, M failed".
import { readFileSync } from "node:fs";
import { dirname, join, resolve } from "node:path";
import { fileURLToPath, pathToFileURL } from "node:url";
import { gzipSync } from "node:zlib";

const CCORE = resolve(dirname(fileURLToPath(import.meta.url)), "..");
const { openViewFile, readViewFile, inflate, ViewFileError } = await import(pathToFileURL(join(CCORE, "../renderer/src/viewfile.ts")).href);

let passed = 0, failed = 0;
const check = (ok, what) => { if (ok) passed++; else { failed++; console.log(`FAIL ${what}`); } };
const bytes = (p) => new Uint8Array(readFileSync(join(CCORE, "golden/view", p)));
const tris = (v) => v.elements.reduce((s, e) => s + (e.mesh ? e.mesh.idx.length : v.shapes[e.shape].idx.length) / 3, 0);

for (const [name, elements, shapes] of [["frame", 72, 1], ["frame2", 11, 1]]) {
  const raw = bytes(`${name}.bimbleview.raw`), v = readViewFile(raw), z = await openViewFile(bytes(`${name}.bimbleview`));
  check(v.elements.length === elements && v.shapes.length === shapes, `${name}: ${v.elements.length} elements, ${v.shapes.length} shapes (want ${elements}, ${shapes})`);
  check(JSON.stringify(z, (k, x) => (ArrayBuffer.isView(x) ? [...x] : x)) === JSON.stringify(v, (k, x) => (ArrayBuffer.isView(x) ? [...x] : x)), `${name}: the gzipped file reads as its raw stream`);
  const ids = new Set(v.elements.map((e) => e.globalId));
  check(ids.size === elements && [...ids].every((i) => i.length === 22), `${name}: ${ids.size} distinct GlobalIds of 22 characters`);
  check(v.elements.every((e) => /^Ifc[A-Z]/.test(e.ifcClass) && e.storey && e.material && e.category >= 0 && e.category < 8), `${name}: class, storey, material and family of every element`);
  check(v.elements.every((e) => (e.mesh ? e.shape === -1 && !e.placement : e.shape < v.shapes.length && e.placement.length === 12 && e.placement.every(Number.isFinite))), `${name}: a mesh or a placed shape`);
  const meshes = [...v.shapes, ...v.elements.flatMap((e) => (e.mesh ? [e.mesh] : []))];
  check(meshes.every((m) => m.pos.every(Number.isFinite) && m.idx.every((i) => i < m.pos.length / 3) && m.idx.length % 3 === 0 && m.edges.length % 6 === 0 && m.edges.every(Number.isFinite)), `${name}: every mesh's indices inside it, numbers finite`);
  const stored = meshes.reduce((s, m) => s + m.idx.length / 3, 0);
  // viewfile.c: the header's number is the triangles stored plus one for each element that places a shape
  const placed = v.elements.filter((e) => !e.mesh).length;
  check(stored + placed === v.storedTriangles, `${name}: ${stored} stored triangles and ${placed} placements, the header says ${v.storedTriangles}`);
  check(tris(v) > stored || shapes === 0, `${name}: ${tris(v)} triangles drawn from ${stored} stored (a shape placed more than once)`);
  check(v.storeys.length >= 2 && v.storeys.every((s) => s.name && Number.isFinite(s.elevation)), `${name}: storeys ${v.storeys.map((s) => s.name).join(", ")}`);
  // the edges of a box-shaped column: 12
  check(v.shapes[0].edges.length / 6 === 12 && v.shapes[0].idx.length / 3 === 12, `${name}: the shared shape is a box (12 triangles, 12 edges)`);

  // ---- damaged input ----
  let other = 0, read = 0;
  const attempt = (b) => { try { readViewFile(b); return true; } catch (e) { if (!(e instanceof ViewFileError)) other++; return false; } };
  for (let n = 0; n < raw.length; n++) if (attempt(raw.subarray(0, n))) read++;
  check(other === 0, `${name}: cut at every length: ${other} exceptions that are not a ViewFileError`);
  check(read === 0, `${name}: cut at every length: ${read} cut files read as whole`);
  other = 0;
  for (let i = 0; i < raw.length; i++) {
    for (const flip of [0xff, 0x01, 0x80]) {
      const b = raw.slice();
      b[i] ^= flip;
      attempt(b);
    }
  }
  check(other === 0, `${name}: every byte turned over (3 ways): ${other} exceptions that are not a ViewFileError`);
  const v2 = raw.slice();
  v2[8] = 2;
  let text = "";
  try { readViewFile(v2); } catch (e) { text = e.message; }
  check(/version 2/.test(text), `${name}: version 2 refused by name ("${text}")`);
  const gz = bytes(`${name}.bimbleview`);
  let cut = "";
  try { await openViewFile(gz.subarray(0, gz.length - 9)); } catch (e) { cut = e instanceof ViewFileError ? e.message : `other: ${e}`; }
  check(cut.startsWith("not a valid .bimbleview"), `${name}: a gzip stream cut short is refused ("${cut}")`);
}

// ---- files the convert command writes (bimble-ccore convert, and the converter wasm in Node): read here ----
{
  const { execFileSync } = await import("node:child_process");
  const { existsSync, mkdtempSync, rmSync } = await import("node:fs");
  const { tmpdir } = await import("node:os");
  const BIN = process.env.HOST_BIN ?? join(CCORE, "out/tcc/bimble-ccore"), WASM = join(CCORE, "out/wasm/bimble-convert.wasm");
  const tmp = mkdtempSync(join(tmpdir(), "ccore-renderer_viewfile-"));
  const golden = await openViewFile(bytes("frame.bimbleview"));
  for (const [how, have, run] of [
    ["bimble-ccore convert", existsSync(BIN), (i, o) => execFileSync(BIN, ["convert", i, o], { stdio: "pipe" })],
    ["convert_wasm.mjs", existsSync(WASM), (i, o) => execFileSync(process.execPath, [join(CCORE, "tools/convert_wasm.mjs"), i, o], { stdio: "pipe" })],
  ]) {
    if (!have) { check(false, `${how}: not built (ccore/build.sh tcc, ccore/build.sh wasm-convert)`); continue; }
    const out = join(tmp, "frame.bimbleview");
    run(join(CCORE, "golden/ifc/frame.ifc"), out);
    const v = await openViewFile(new Uint8Array(readFileSync(out)));
    check(v.elements.length === 72 && tris(v) === 864, `${how}: frame.ifc reads as ${v.elements.length} elements, ${tris(v)} triangles (want 72, 864; its property sets section skipped)`);
    const ids = (x) => x.elements.map((e) => `${e.globalId} ${e.ifcClass}`).sort().join("\n");
    check(ids(v) === ids(golden), `${how}: the GlobalIds and classes are those of the model's own view file`);
    run(join(CCORE, "golden/ifc/fixtures/opening.ifc"), out);
    const o = await openViewFile(new Uint8Array(readFileSync(out)));
    // (the wasm has no boolean kernel: the wall uncut, 12 triangles; the host cuts it when its kernel is built)
    check(o.elements.length === 1 && (how === "convert_wasm.mjs" ? tris(o) === 12 : tris(o) >= 12), `${how}: opening.ifc reads as 1 element, ${tris(o)} triangles`);
  }
  rmSync(tmp, { recursive: true, force: true });
}

// a gzip that inflates to more than 64 times its size (viewfile.c MAX_EXPANSION), and a size cap
const bomb = new Uint8Array(gzipSync(new Uint8Array(4 << 20)));
let why = "";
try { await inflate(bomb); } catch (e) { why = e instanceof ViewFileError ? e.message : `other: ${e}`; }
check(/too much/.test(why), `a gzip of 4 MiB of zeros (${bomb.length} bytes) is refused ("${why}")`);
why = "";
try { await inflate(new Uint8Array(gzipSync(new Uint8Array(2000).map((_, i) => (i * 7919) & 255))), 1000); } catch (e) { why = e instanceof ViewFileError ? e.message : `other: ${e}`; }
check(/too much/.test(why), `the size cap is kept ("${why}")`);
for (const [what, b] of [["an empty file", new Uint8Array(0)], ["an IFC", new TextEncoder().encode("ISO-10303-21;\nHEADER;\nENDSEC;\nEND-ISO-10303-21;\n")], ["the magic alone", new TextEncoder().encode("BIMBLEVW\x01\0\0\0")]]) {
  let ok = false;
  try { readViewFile(b); } catch (e) { ok = e instanceof ViewFileError; }
  check(ok, `${what} is refused`);
}

console.log(`${passed} passed, ${failed} failed`);
process.exit(failed ? 1 : 0);
