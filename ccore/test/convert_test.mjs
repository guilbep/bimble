// `bimble-ccore convert` and the converter wasm (ticket CONVERT; src/ifc_view.h, src/wasm_convert.c,
// tools/convert_wasm.mjs):
//   node ccore/test/convert_test.mjs     (after ccore/build.sh tcc and ccore/build.sh wasm-convert;
//                                         HOST_BIN and BIMBLE_CONVERT_WASM override the two programs)
// - the wasm exports memory, cc_alloc, cc_free and convert, and imports nothing;
// - the command: its report line, the default output name, its exit codes and error texts;
// - native against wasm on the synthetic fixtures: a fixture with no opening and no boolean result
//   gives the same bytes (raw, and gzipped after inflating); one with an opening gives the same bytes
//   only when the native build has no kernel (the report line says "openings uncut"); with the kernel
//   the native file has the same elements and GlobalIds, other geometry bytes and fewer warnings, and
//   the measured counts are asserted (an opening: more triangles when cut; a boolean result that takes
//   nothing away: the same geometry, the files differ by the warning only);
// - the existing readers on a converted file: the lab's module (out/wasm/ccore.wasm, host_open then
//   host_mesh) opens the gzipped and the raw file to the same picture as the IFC itself; the native
//   host links the raw file and answers an element's property sets from its PRPZ section, and for
//   the gzipped file answers none ("none read");
// - the node tool writes what the module answers; cut and damaged input is an error text, not a trap.
// Prints "N passed, M failed"; exits non-zero on a failure.
import { spawn, spawnSync } from "node:child_process";
import { copyFileSync, existsSync, mkdtempSync, readFileSync, rmSync, symlinkSync, writeFileSync } from "node:fs";
import { tmpdir } from "node:os";
import { dirname, join, resolve } from "node:path";
import { fileURLToPath } from "node:url";
import { gunzipSync } from "node:zlib";
import { convert, defaultOut, wasmPath } from "../tools/convert_wasm.mjs";
import { hostEnv } from "./lib/host_env.mjs";
import { port } from "./ports.mjs";

const CCORE = resolve(dirname(fileURLToPath(import.meta.url)), "..");
const BIN = process.env.HOST_BIN ?? join(CCORE, "out/tcc/bimble-ccore");
const TOOL = join(CCORE, "tools/convert_wasm.mjs");
let passed = 0, failed = 0;
const check = (name, ok, detail = "") => { if (ok) passed++; else failed++; console.log(`${ok ? "ok  " : "FAIL"} ${name}${detail ? `: ${detail}` : ""}`); };
if (!existsSync(BIN)) { console.log(`FAIL no host program at ${BIN}: ccore/build.sh tcc`); process.exit(1); }
let WASM;
try { WASM = wasmPath(); } catch (e) { console.log(`FAIL ${e.message}`); process.exit(1); }

const work = mkdtempSync(join(tmpdir(), "bimble-convert-"));
const native = (...args) => spawnSync(BIN, ["convert", ...args], { encoding: "utf8" });
const LINE = /^convert: bytes (\d+) out_bytes (\d+) ms (\d+) elements (\d+) shapes (\d+) triangles (\d+)( openings uncut)?\n$/;
const same = (a, b) => a.length === b.length && Buffer.compare(a, b) === 0;

/** A raw view file's sections and the elements' GlobalIds (docs/spec/bimbleview.md), enough to compare two files. */
function parse(raw) {
  const v = new DataView(raw.buffer, raw.byteOffset, raw.length);
  let at = 12;
  const varint = () => { let x = 0, s = 1; for (;;) { const b = raw[at++]; x += (b & 0x7f) * s; if (b < 0x80) return x; s *= 128; } };
  const skip = () => { const n = varint(); at += n; }; // (not `at += varint()`: the left side is read first)
  const str = () => { const n = varint(); const t = Buffer.from(raw.subarray(at, at + n)).toString("utf8"); at += n; return t; };
  const out = { kinds: [], ids: [], warnings: [], elem: [], elements: 0, shapes: 0 };
  if (Buffer.from(raw.subarray(0, 8)).toString("latin1") !== "BIMBLEVW" || v.getUint32(8, true) !== 1) throw new Error("not a view file of version 1");
  while (at < raw.length) {
    const kind = Buffer.from(raw.subarray(at, at + 4)).toString("latin1"), len = Number(v.getBigUint64(at + 4, true));
    at += 12;
    const end = at + len;
    out.kinds.push(kind);
    if (kind === "HEAD") out.elements = varint(), out.shapes = varint();
    else if (kind === "META") {
      for (let n = varint(); n > 0; n--) str();
      for (let n = varint(); n > 0; n--) str(), at += 8, str();
      for (let n = varint(); n > 0; n--) str(), at += 32;
      for (let n = varint(); n > 0; n--) str(), at += 8;
      for (let n = varint(); n > 0; n--) out.warnings.push(str());
    } else if (kind === "ELEM") {
      out.elem.push(Buffer.from(raw.subarray(at, end)));
      for (let n = varint(); n > 0; n--) skip();
      for (let n = varint(); n > 0; n--) {
        out.ids.push(str()), str();
        for (let k = 0; k < 4; k++) varint();
        if (raw[at++] === 0) skip(); else varint(), at += 48;
      }
    }
    at = end;
  }
  return out;
}


/** The property sets the IFC gives the product with this GlobalId, as the core's JSON text: read from the STEP
 *  text here (single values only: enough for golden/ifc/frame.ifc), not by the core. */
function convertSets(ifcBytes, gid) {
  const text = Buffer.from(ifcBytes).toString("latin1");
  const ent = new Map([...text.matchAll(/^#(\d+)\s*=\s*([A-Z0-9]+)\((.*)\);\s*$/gm)].map((m) => [m[1], { type: m[2], args: m[3] }]));
  const prod = [...ent].find(([, e]) => e.args.startsWith(`'${gid}'`))?.[0];
  const sets = [];
  for (const [, e] of ent) {
    if (e.type !== "IFCRELDEFINESBYPROPERTIES") continue;
    const m = /\(([#\d,\s]*)\),\s*#(\d+)$/.exec(e.args);
    if (!m || !m[1].split(",").map((s) => s.trim().slice(1)).includes(prod)) continue;
    const ps = ent.get(m[2]);
    if (!ps || ps.type !== "IFCPROPERTYSET") throw new Error(`convertSets: ${ps?.type}`);
    const pm = /^'[^']*',[^,]*,'([^']*)',[^,]*,\(([#\d,\s]*)\)$/.exec(ps.args);
    const properties = pm[2].split(",").map((s) => {
      const p = ent.get(s.trim().slice(1));
      const q = /^'([^']*)',[^,]*,([A-Z]+)\((.*)\),/.exec(p.args);
      let value = q[3];
      if (value.startsWith("'")) value = value.slice(1, -1);
      else if (q[2] === "IFCBOOLEAN") value = value === ".T." ? "true" : value === ".F." ? "false" : "unknown";
      else value = Number.isInteger(Number(value)) ? `${Number(value)}.0` : String(Number(value)); // a number as serde_json prints an f64 (ifc_psets.h)
      return { name: q[1], value };
    });
    sets.push({ name: pm[1], properties, type: "IfcPropertySet" });
  }
  return JSON.stringify(sets);
}

try {
  // ---- the module ----
  const mod = new WebAssembly.Module(readFileSync(WASM));
  check("the wasm imports nothing", WebAssembly.Module.imports(mod).length === 0, JSON.stringify(WebAssembly.Module.imports(mod)));
  const exp = WebAssembly.Module.exports(mod).map((e) => e.name).sort().join(" ");
  check("the wasm exports cc_alloc, cc_free, convert and its memory only", exp === "cc_alloc cc_free convert memory", exp);

  // ---- the command ----
  const frame = join(CCORE, "golden/ifc/frame.ifc");
  copyFileSync(frame, join(work, "model.ifc"));
  let r = native(join(work, "model.ifc"));
  const m = LINE.exec(r.stdout);
  check("convert IN: exit 0, one report line", r.status === 0 && !!m && r.stderr === "", r.stdout + r.stderr);
  const outDefault = join(work, "model.bimbleview");
  check("convert IN: the output is IN with its extension replaced", existsSync(outDefault));
  const nativeKernel = !!m && !m[7];
  console.log(`note: the native build ${nativeKernel ? "has the boolean kernel (openings cut)" : "has no boolean kernel (openings uncut)"}`);
  if (m && existsSync(outDefault)) {
    const bytes = readFileSync(outDefault);
    check("the line's bytes are the files'", Number(m[1]) === readFileSync(frame).length && Number(m[2]) === bytes.length, r.stdout);
    check("gzipped by default", bytes[0] === 0x1f && bytes[1] === 0x8b);
    const p = parse(gunzipSync(bytes));
    check("the line's elements and shapes are HEAD's", Number(m[4]) === p.elements && Number(m[5]) === p.shapes && p.ids.length === p.elements, `${r.stdout.trim()} / ${p.elements} ${p.shapes}`);
    check("72 elements, 1 shared shape, 864 triangles (golden/ifc/frame.ifc)", m[4] === "72" && m[5] === "1" && m[6] === "864", r.stdout);
    check("sections HEAD META ELEM PRPZ", p.kinds.join(" ") === "HEAD META ELEM PRPZ", p.kinds.join(" "));
  }
  check("defaultOut: the tool's rule is the command's", defaultOut(join(work, "model.ifc")) === outDefault && defaultOut("a.b/c") === "a.b/c.bimbleview" && defaultOut(".ifc") === ".ifc.bimbleview");
  r = native("--no-psets", "--raw", frame, join(work, "bare.raw"));
  check("--no-psets --raw: no PRPZ, not gzipped", r.status === 0 && parse(readFileSync(join(work, "bare.raw"))).kinds.join(" ") === "HEAD META ELEM", r.stdout + r.stderr);
  r = native(join(work, "nope.ifc"));
  check("a missing file: exit 1, cannot open", r.status === 1 && /nope\.ifc: cannot open\n$/.test(r.stderr) && r.stdout === "", r.stderr);
  writeFileSync(join(work, "junk.ifc"), "this is not STEP\n");
  r = native(join(work, "junk.ifc"));
  check("not an IFC: exit 1, the core's text, no file written", r.status === 1 && /junk\.ifc: parse: line 1: /.test(r.stderr) && !existsSync(join(work, "junk.bimbleview")), r.stderr);
  r = native(join(work, "model.ifc"), join(work, "model.ifc"));
  check("OUT = IN: refused, the input kept", r.status === 1 && /would replace the input/.test(r.stderr) && same(readFileSync(join(work, "model.ifc")), readFileSync(frame)), r.stderr);
  r = native(outDefault);
  check("IN already a .bimbleview and no OUT: refused", r.status === 1 && /would replace the input/.test(r.stderr), r.stderr);
  r = native("--bogus", frame);
  check("an unknown flag: exit 2, usage", r.status === 2 && /^usage: bimble-ccore convert/.test(r.stderr), r.stderr);
  r = native();
  check("no file: exit 2, usage", r.status === 2 && /^usage: bimble-ccore convert/.test(r.stderr), r.stderr);
  r = native(frame, join(work, "no-such-folder", "x.bimbleview"));
  check("an output that cannot be written: exit 1", r.status === 1 && /cannot write/.test(r.stderr), r.stderr);

  // ---- native against wasm ----
  // no opening, no boolean result in these: the same bytes whatever the kernel
  const PLAIN = ["golden/ifc/frame.ifc", "golden/ifc/frame2.ifc", "golden/ifc/frame.ifc2x3.ifc", "golden/ifc/fixtures/mapped_item.ifc",
    "golden/ifc/fixtures/faceted_brep.ifc", "golden/ifc/fixtures/circle_column.ifc", "golden/ifc_c/fixtures/revolved.ifc"];
  // an IfcRelVoidsElement or an IfcBooleanResult in these: [file, elements, triangles cut (native, kernel), triangles uncut (wasm)], measured 14 Dec 2026
  const CUT = [["golden/ifc/fixtures/opening.ifc", 1, 32, 12], ["golden/ifc_c/fixtures/opening_beside.ifc", 2, 44, 24],
    // boolean results that take nothing away (TESS1: the operand kept as given): the same geometry bytes both ways; the
    // files differ only by the wasm's warning in META
    ["golden/ifc_c/fixtures/deep_nesting.ifc", 1, 12, 12]];
  const both = (rel, flags) => {
    const src = join(CCORE, rel), out = join(work, "n.out");
    const n = native(...flags, src, out);
    if (n.status !== 0) throw new Error(`${rel}: native: ${n.stderr}`);
    const ifc = readFileSync(src);
    return { line: LINE.exec(n.stdout), nat: readFileSync(out), w: convert(ifc, { raw: flags.includes("--raw"), psets: !flags.includes("--no-psets"), wasm: WASM }), ifc };
  };
  for (const rel of PLAIN) {
    const name = rel.replace(/.*\//, "");
    const a = both(rel, ["--raw"]);
    check(`${name}: native raw = wasm raw (${a.nat.length} bytes)`, same(a.nat, a.w.bytes), `${a.nat.length} / ${a.w.bytes.length}`);
    check(`${name}: the same counts`, !!a.line && Number(a.line[4]) === a.w.elements && Number(a.line[5]) === a.w.shapes && Number(a.line[6]) === a.w.triangles, `${a.line?.[0].trim()} / ${JSON.stringify({ ...a.w, bytes: 0 })}`);
    const g = both(rel, []);
    check(`${name}: gzipped, both inflate to the raw stream`, same(gunzipSync(g.nat), a.nat) && same(gunzipSync(g.w.bytes), a.nat));
    check(`${name}: the wasm twice: the same bytes`, same(convert(a.ifc, { wasm: WASM }).bytes, g.w.bytes));
    console.log(`note: ${name}: ifc ${a.ifc.length} bytes, .bimbleview ${g.nat.length} bytes (raw ${a.nat.length}), native ${a.line?.[3]} ms`);
  }
  for (const [rel, elements, cut, uncut] of CUT) {
    const name = rel.replace(/.*\//, "");
    const a = both(rel, ["--raw"]);
    const pn = parse(a.nat), pw = parse(a.w.bytes);
    const natTris = Number(a.line?.[6]);
    console.log(`note: ${name}: native ${pn.elements} elements ${natTris} triangles; wasm ${pw.elements} elements ${a.w.triangles} triangles`);
    check(`${name}: the same elements and GlobalIds, native and wasm`, pn.elements === pw.elements && pn.ids.join() === pw.ids.join() && pn.ids.length > 0, `${pn.ids} / ${pw.ids}`);
    check(`${name}: the wasm's file says what is not cut (a warning)`, pw.warnings.length > 0, JSON.stringify(pw.warnings));
    check(`${name}: wasm: ${elements} element(s), ${uncut} triangles (uncut)`, pw.elements === elements && a.w.triangles === uncut, `${pw.elements} ${a.w.triangles}`);
    if (!nativeKernel) {
      check(`${name}: no kernel in the native build: the same bytes as the wasm`, same(a.nat, a.w.bytes));
    } else {
      check(`${name}: the kernel cuts: the native bytes differ from the wasm's`, !same(a.nat, a.w.bytes));
      const ne = (x) => Buffer.concat(x.elem);
      check(`${name}: the geometry bytes (ELEM) ${cut === uncut ? "are the same: the files differ by the warning only" : "differ"}`, same(ne(pn), ne(pw)) === (cut === uncut));
      check(`${name}: native: ${cut} triangles (cut)`, natTris === cut, String(natTris));
      check(`${name}: the native file has fewer warnings`, pn.warnings.length < pw.warnings.length, JSON.stringify(pn.warnings));
    }
  }


  // ---- the existing readers on a converted file ----
  {
    const ifc = readFileSync(frame);
    const gz = convert(ifc, { wasm: WASM }).bytes, raw = convert(ifc, { raw: true, wasm: WASM }).bytes;
    writeFileSync(join(work, "linkraw.bimbleview"), raw), writeFileSync(join(work, "linkgz.bimbleview"), gz);
    // the lab's module: `action open` on the page's bytes (wasm_api.h host_open), then the mesh the viewport draws
    const lab = join(CCORE, "out/wasm/ccore.wasm");
    if (!existsSync(lab)) check("the lab's module is built (ccore/build.sh wasm)", false, lab);
    else {
      const X = new WebAssembly.Instance(new WebAssembly.Module(readFileSync(lab)), {}).exports;
      const res = X.cc_alloc(12);
      const put = (b) => { const q = X.cc_alloc(b.length || 1); new Uint8Array(X.memory.buffer).set(b, q); return [q, b.length]; };
      const answer = (status) => {
        const dv = new DataView(X.memory.buffer), ptr = dv.getUint32(res, true), len = dv.getUint32(res + 4, true);
        const bytes = new Uint8Array(X.memory.buffer).slice(ptr, ptr + len);
        X.cc_free(ptr);
        return { status, bytes, text: Buffer.from(bytes).toString("utf8") };
      };
      const norev = (b) => { const c = Buffer.from(b); c.writeUInt32LE(0, 8); return c; }; // BMSH: the rev at byte 8 (links_test.mjs)
      const open = (name, bytes) => answer(X.host_open(1, ...put(Buffer.from(name)), ...put(bytes), res));
      const mesh = () => answer(X.host_mesh(0, res));
      const state = () => JSON.parse(answer(X.call(...put(Buffer.from("query")), ...put(Buffer.from("state")), ...put(Buffer.from("")), res)).text);
      const oi = open("frame.ifc", ifc), mi = mesh();
      const og = open("frame.bimbleview", gz), mg = mesh(), sg = state();
      const or = open("frameraw.bimbleview", raw), mr = mesh();
      check("the lab's module opens the gzipped file, read-only", og.status === 200 && sg.file === "frame.bimbleview" && sg.editable === false, `${og.status} ${og.text} ${JSON.stringify(sg)}`);
      check("the lab's module opens the raw file", or.status === 200, `${or.status} ${or.text}`);
      check("its mesh of the gzipped file = of the raw file (the rev field aside), not empty", mg.status === 200 && mr.status === 200 && mg.bytes.length > 1000 && same(norev(mg.bytes), norev(mr.bytes)), `${mg.bytes.length} / ${mr.bytes.length}`);
      check("its mesh has the size of the mesh of the IFC opened as it is", oi.status === 200 && mi.bytes.length === mg.bytes.length, `${mi.bytes.length} / ${mg.bytes.length}`);
      const bad = open("cut.bimbleview", gz.subarray(0, gz.length - 9));
      check("a cut converted file: refused with the reader's text", bad.status === 400 && /bimbleview/.test(bad.text), `${bad.status} ${bad.text}`);
    }
    // the native host: the raw file linked, an element's sets read from its PRPZ section in the file
    const P = port("convert_test"), TOKEN = "convert-test-token";
    const h = spawn(BIN, [String(P), join(CCORE, "golden/frame.json")], { env: hostEnv({ BIMBLE_TOKEN: TOKEN, CCORE_SEED: "1" }), stdio: ["ignore", "ignore", "pipe"] });
    let log = "";
    h.stderr.on("data", (d) => (log += d));
    try {
      for (let i = 0; i < 400 && !log.includes("listening") && h.exitCode === null; i++) await new Promise((r) => setTimeout(r, 10));
      if (!log.includes("listening")) throw new Error(`the host did not start: ${log}`);
      const call = async (op, name, body) => { const r = await fetch(`http://127.0.0.1:${P}/${op}/${name}?t=${TOKEN}`, { method: "POST", body: JSON.stringify(body) }); return { status: r.status, text: await r.text() }; };
      const id = parse(raw).ids[0];
      const want = convertSets(ifc, id);
      for (const [file, served] of [["linkraw.bimbleview", true], ["linkgz.bimbleview", false]]) {
        const l = await call("action", "link_model", { path: join(work, file) });
        let e = { status: 0, text: "" };
        for (let i = 0; i < 200; i++) { // (a link is read by a job: asked until it answers)
          e = await call("query", "element", { link: file, id });
          if (e.status === 200) break;
          await new Promise((r) => setTimeout(r, 25));
        }
        const j = e.status === 200 ? JSON.parse(e.text) : {};
        check(`the host links ${file} and answers its element ${id}`, l.status === 200 && e.status === 200, `${l.status} ${l.text} / ${e.status} ${e.text.slice(0, 200)}`);
        if (served) check("raw: the element's property sets are served from PRPZ, the IFC's", JSON.stringify(j.property_sets) === want && want.length > 2 && j.property_sets_note === null, `${JSON.stringify(j.property_sets)} / ${want} / ${j.property_sets_note}`);
        else check("gzipped: no property sets served (the reader's rule), and it says so", JSON.stringify(j.property_sets) === "[]" && j.property_sets_note === "none read", `${JSON.stringify(j.property_sets)} / ${j.property_sets_note}`);
      }
    } finally {
      h.kill("SIGTERM");
      await new Promise((r) => (h.exitCode !== null ? r() : h.on("exit", r)));
    }
  }

  // ---- the node tool ----
  r = spawnSync(process.execPath, [TOOL, frame, join(work, "tool.bimbleview")], { encoding: "utf8", env: { ...process.env, BIMBLE_CONVERT_WASM: WASM } });
  const tm = LINE.exec(r.stdout);
  check("convert_wasm.mjs: exit 0, the command's line, openings uncut", r.status === 0 && !!tm && tm[7] === " openings uncut", r.stdout + r.stderr);
  check("convert_wasm.mjs: the file is the module's answer", existsSync(join(work, "tool.bimbleview")) && same(readFileSync(join(work, "tool.bimbleview")), convert(readFileSync(frame), { wasm: WASM }).bytes));
  // As npm installs the command: a link to the script (bimble-renderer 0.1.0 did nothing through it, exit 0).
  if (process.platform !== "win32") {
    const link = join(work, "bimble-convert");
    symlinkSync(TOOL, link);
    r = spawnSync(process.execPath, [link, frame, join(work, "link.bimbleview")], { encoding: "utf8", env: { ...process.env, BIMBLE_CONVERT_WASM: WASM } });
    check("the tool runs through a link (node_modules/.bin)", r.status === 0 && LINE.test(r.stdout) && existsSync(join(work, "link.bimbleview")), `status ${r.status} "${r.stdout.trim()}"`);
  }
  r = spawnSync(process.execPath, [TOOL, join(work, "junk.ifc"), join(work, "junk.out")], { encoding: "utf8", env: { ...process.env, BIMBLE_CONVERT_WASM: WASM } });
  check("convert_wasm.mjs, not an IFC: exit 1, the core's text, no file", r.status === 1 && /junk\.ifc: parse: line 1: /.test(r.stderr) && !existsSync(join(work, "junk.out")), r.stderr);
  r = spawnSync(process.execPath, [TOOL, join(work, "nope.ifc")], { encoding: "utf8" });
  check("convert_wasm.mjs, a missing file: exit 1", r.status === 1 && /nope\.ifc: cannot open/.test(r.stderr), r.stderr);
  r = spawnSync(process.execPath, [TOOL], { encoding: "utf8" });
  check("convert_wasm.mjs, no file: exit 2, usage", r.status === 2 && /^usage: /.test(r.stderr), r.stderr);

  // ---- cut and damaged input through the wasm: an Error with a text, or a file that parses; never a trap ----
  const ifc = readFileSync(join(CCORE, "golden/ifc/fixtures/opening.ifc"));
  let traps = 0, refused = 0, converted = 0, texts = new Set();
  const attempt = (bytes) => {
    try { const x = convert(bytes, { raw: true, wasm: WASM }); if (parse(x.bytes).elements !== x.elements) traps++; converted++; } catch (e) {
      if (e instanceof WebAssembly.RuntimeError || !e.message) traps++; else refused++, texts.add(e.message.replace(/\d+/g, "N").slice(0, 40));
    }
  };
  for (let k = 0; k < ifc.length; k += 7) attempt(ifc.subarray(0, k));
  for (let k = 0; k < ifc.length; k += 11) { const d = Buffer.from(ifc); d[k] = [0, 40, 39][k % 3]; attempt(d); }
  attempt(new Uint8Array(0));
  attempt(Buffer.from("ISO-10303-21;\nHEADER;\nFILE_SCHEMA(('AUTOMOTIVE_DESIGN'));\nENDSEC;\nDATA;\nENDSEC;\nEND-ISO-10303-21;\n"));
  check("cut and damaged input in the wasm: no trap, an error text or a file that parses", traps === 0 && refused > 0 && converted > 0, `${traps} traps, ${refused} refused, ${converted} converted`);
  check("the error texts are the core's", [...texts].some((t) => t.startsWith("parse: ")) && [...texts].some((t) => t.startsWith("not an IFC file")), [...texts].join(" | "));
  console.log(`note: wasm, opening.ifc cut or damaged: ${refused} refused, ${converted} converted`);
} catch (e) {
  check("the run", false, e?.stack ?? String(e));
} finally {
  rmSync(work, { recursive: true, force: true });
}
console.log(`${passed} passed, ${failed} failed`);
process.exit(failed ? 1 : 0);
