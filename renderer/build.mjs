// Builds renderer/dist/bimble-renderer.js (one ES module, minified) and prints its size:
//   node renderer/build.mjs [--check] [--package]
// --check: also the type check, and the size against BUDGET (ADR 0090: the component stays small;
// the number is gzip -9 of the one file a page downloads). The tools are web-ui's (rolldown,
// TypeScript): the package has no installed dependencies of its own, and none at run time.
import { execFileSync } from "node:child_process";
import { copyFileSync, existsSync, mkdirSync, readdirSync, readFileSync, rmSync, writeFileSync } from "node:fs";
import { createRequire } from "node:module";
import { dirname, join, resolve } from "node:path";
import { fileURLToPath, pathToFileURL } from "node:url";
import { gzipSync } from "node:zlib";

export const BUDGET = 30000; // gzip bytes
const HERE = dirname(fileURLToPath(import.meta.url)), UI = resolve(HERE, "../web-ui");
const require = createRequire(join(UI, "package.json"));

export async function build() {
  const { rolldown } = await import(pathToFileURL(require.resolve("rolldown")).href);
  const out = join(HERE, "dist");
  rmSync(out, { recursive: true, force: true });
  mkdirSync(out, { recursive: true });
  const bundle = await rolldown({ input: join(HERE, "src/index.ts") });
  await bundle.write({ file: join(out, "bimble-renderer.js"), format: "esm", minify: true });
  await bundle.close();
  // the declarations (dist/types/renderer/src/index.d.ts): the public classes and types, imports rewritten to .js
  execFileSync(process.execPath, [require.resolve("typescript/bin/tsc"), "-p", HERE, "--noEmit", "false", "--declaration", "--emitDeclarationOnly",
    "--rewriteRelativeImportExtensions", "--rootDir", resolve(HERE, ".."), "--outDir", join(out, "types")], { stdio: "inherit" });
  // (tsc keeps the sources' ".ts" in a declaration's imports: a package's reader wants ".js")
  const types = join(out, "types/renderer/src");
  for (const f of readdirSync(types)) writeFileSync(join(types, f), readFileSync(join(types, f), "utf8").replace(/(from "\.\/[a-z]+)\.ts"/g, '$1.js"'));
  rmSync(join(out, "types/web-ui"), { recursive: true, force: true }); // the lab's module: bundled, not part of the public types
  // the convert command of the package (`npx -p bimble-renderer bimble-convert model.ifc`): the core's converter
  // wasm and its Node tool, when the wasm is built (ccore/build.sh wasm-convert). A build tool: no page loads it.
  const wasm = resolve(HERE, "../ccore/out/wasm/bimble-convert.wasm");
  const converter = existsSync(wasm);
  if (converter) {
    copyFileSync(wasm, join(out, "bimble-convert.wasm"));
    copyFileSync(resolve(HERE, "../ccore/tools/convert_wasm.mjs"), join(out, "convert.mjs"));
    copyFileSync(resolve(HERE, "../ccore/THIRD-PARTY.txt"), join(out, "THIRD-PARTY.txt")); // the notices of the code in the wasm
  }
  const js = readFileSync(join(out, "bimble-renderer.js"));
  return { file: join(out, "bimble-renderer.js"), bytes: js.length, gzip: gzipSync(js, { level: 9 }).length, converter };
}

if (process.argv[1] && resolve(process.argv[1]) === fileURLToPath(import.meta.url)) {
  const check = process.argv.includes("--check");
  if (check) execFileSync(process.execPath, [require.resolve("typescript/bin/tsc"), "-p", HERE], { stdio: "inherit" });
  const r = await build();
  console.log(`bimble-renderer.js: ${r.bytes} bytes, gzip -9 ${r.gzip} bytes (budget ${BUDGET})`);
  // --package (before a publish): the package must hold its convert command
  if (process.argv.includes("--package") && !r.converter) { console.error("FAIL no ccore/out/wasm/bimble-convert.wasm: run ccore/build.sh wasm-convert before packing"); process.exit(1); }
  if (check && r.gzip > BUDGET) { console.error(`FAIL bimble-renderer.js is ${r.gzip} bytes gzipped, over the budget of ${BUDGET}`); process.exit(1); }
}
