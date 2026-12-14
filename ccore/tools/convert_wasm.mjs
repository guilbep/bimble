#!/usr/bin/env node
// IFC to .bimbleview by the converter wasm, in Node, with no dependency (ticket CONVERT):
//   node ccore/tools/convert_wasm.mjs [--no-psets] [--raw] IN.ifc [OUT.bimbleview]
// OUT defaults to IN with its extension replaced by .bimbleview. One report line, as
// `bimble-ccore convert` prints it. Exit 1 with the core's error text on a failure, 2 on bad arguments.
// The wasm is ccore/out/wasm/bimble-convert.wasm (ccore/build.sh wasm-convert), or the file named by
// BIMBLE_CONVERT_WASM, or bimble-convert.wasm beside this script (a package). It has no boolean
// kernel: openings and boolean results are drawn uncut (the report line ends with "openings uncut");
// the native command cuts them. A file over 1 GiB is refused (wasm32, ifc_read.h).
import { existsSync, readFileSync, realpathSync, statSync, writeFileSync } from "node:fs";
import { dirname, join, resolve } from "node:path";
import { fileURLToPath } from "node:url";

const HERE = dirname(fileURLToPath(import.meta.url));
const MAX_IFC = 2 ** 30; // CC_IFC_MAX_FILE_BYTES in a 32-bit build

/** The module's path: BIMBLE_CONVERT_WASM, beside this script, or the build's. */
export function wasmPath() {
  const tries = [process.env.BIMBLE_CONVERT_WASM, join(HERE, "bimble-convert.wasm"), join(HERE, "../out/wasm/bimble-convert.wasm")];
  const found = tries.find((p) => p && existsSync(p));
  if (!found) throw new Error("bimble-convert.wasm not found: run ccore/build.sh wasm-convert, or set BIMBLE_CONVERT_WASM");
  return found;
}

/** Converts IFC bytes (a Uint8Array). Returns {bytes, elements, shapes, triangles, warnings, psetsBytes}
 *  or throws an Error whose message is the core's text. A new instance per call: its memory goes
 *  with it. */
export function convert(ifc, { raw = false, psets = true, wasm = wasmPath() } = {}) {
  if (ifc.length > MAX_IFC) throw new Error("too large for the wasm converter (1 GiB): use bimble-ccore convert");
  const { exports: x } = new WebAssembly.Instance(new WebAssembly.Module(readFileSync(wasm)), {});
  const input = x.cc_alloc(ifc.length), res = x.cc_alloc(32);
  if (!input || !res) throw new Error("out of memory");
  new Uint8Array(x.memory.buffer, input, ifc.length).set(ifc);
  const status = x.convert(input, ifc.length, (raw ? 1 : 0) | (psets ? 0 : 2), res);
  // the memory grew during the call: a view made before it is detached
  const v = new DataView(x.memory.buffer, res, 32);
  const ptr = v.getUint32(0, true), len = v.getUint32(4, true);
  const answer = new Uint8Array(x.memory.buffer, ptr, len).slice();
  if (status !== 200) throw new Error(len ? new TextDecoder().decode(answer) : "out of memory");
  return {
    bytes: answer,
    elements: v.getUint32(8, true),
    shapes: v.getUint32(12, true),
    triangles: Number(v.getBigUint64(16, true)),
    warnings: v.getUint32(24, true),
    psetsBytes: v.getUint32(28, true),
  };
}

/** IN with its extension replaced by .bimbleview (main.c convert_main's rule). */
export function defaultOut(input) {
  const cut = Math.max(input.lastIndexOf("/"), input.lastIndexOf("\\"));
  const dot = input.lastIndexOf(".");
  return (dot > cut + 1 ? input.slice(0, dot) : input) + ".bimbleview";
}

function main(argv) {
  const usage = "usage: convert_wasm.mjs [--no-psets] [--raw] IN.ifc [OUT.bimbleview]";
  let raw = false, psets = true, i = 0;
  for (; i < argv.length && argv[i].startsWith("--"); i++) {
    if (argv[i] === "--no-psets") psets = false;
    else if (argv[i] === "--raw") raw = true;
    else return console.error(usage), 2;
  }
  const rest = argv.slice(i);
  if (rest.length < 1 || rest.length > 2) return console.error(usage), 2;
  const input = rest[0], out = rest[1] ?? defaultOut(input);
  if (resolve(input) === resolve(out)) return console.error(`${out}: the output would replace the input`), 1;
  try {
    if (statSync(input).size > MAX_IFC) throw new Error("too large for the wasm converter (1 GiB): use bimble-ccore convert");
    const ifc = readFileSync(input);
    const t0 = performance.now();
    const r = convert(ifc, { raw, psets });
    const ms = performance.now() - t0;
    writeFileSync(out, r.bytes);
    console.log(`convert: bytes ${ifc.length} out_bytes ${r.bytes.length} ms ${ms.toFixed(0)} elements ${r.elements} shapes ${r.shapes} triangles ${r.triangles} openings uncut`);
    return 0;
  } catch (e) {
    console.error(`${input}: ${e.code === "ENOENT" ? "cannot open" : e.message}`);
    return 1;
  }
}

// Run as a program: also through a link, as npm installs a package's command (node_modules/.bin): Node gives
// this module its real path, and the link's path in argv.
const invoked = (() => { try { return realpathSync(process.argv[1]); } catch { return ""; } })();
if (invoked === realpathSync(fileURLToPath(import.meta.url))) process.exit(main(process.argv.slice(2)));
