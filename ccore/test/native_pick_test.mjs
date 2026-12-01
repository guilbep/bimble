// The quick pick (ticket NUI4): node ccore/test/native_pick_test.mjs after `ccore/build.sh native-app` (NATIVE_BIN another
// binary). A pick used to draw the whole 3D frame again at full detail to read one pixel (100-265 ms on a large project);
// with `pick_quick` (on) the id target of the last frame answers it, but only when that frame is what a full frame drawn
// now would be (complete, still, at this camera and size, nothing changed since: app.c quick_pick_ok). The wrong element
// selected is worse than a slow pick, so every pick of a script is compared with the full path's (pick_quick=0):
//   the fixture and six links, at scale 1 and 2; picks settled, right after a camera move (the view cube), right after a
//   wheel (a moving frame), after hiding the element in front, and (links) while tiles still load (ancestors stand in).
// Each run's picks must equal the full path's, and the settled picks must have used the quick path (it fails on the code
// before NUI4: no quick path, no log_pick step).
import { spawnSync } from "node:child_process";
import { copyFileSync, existsSync, mkdirSync, mkdtempSync, readFileSync, rmSync, writeFileSync } from "node:fs";
import { tmpdir } from "node:os";
import { dirname, join, resolve } from "node:path";
import { fileURLToPath } from "node:url";

const CCORE = resolve(dirname(fileURLToPath(import.meta.url)), "..");
const BIN = process.env.NATIVE_BIN ?? join(CCORE, process.platform === "win32" ? "out/app/bimble.exe" : "out/app/bimble"); // WINAPP: .exe
const REQUIRED = process.env.CCORE_NATIVE_REQUIRED === "1";
let passed = 0, failed = 0;
const check = (name, ok, detail = "") => {
  if (ok) passed++;
  else failed++;
  console.log(`${ok ? "ok  " : "FAIL"} ${name}${detail ? `: ${detail}` : ""}`);
};
const skip = (why) => {
  if (REQUIRED) { console.log(`FAIL native pick: ${why} (CCORE_NATIVE_REQUIRED=1)`); process.exit(1); }
  console.log(`skipped: ${why}`);
  process.exit(0);
};
if (!existsSync(BIN)) skip(`${BIN} not built (ccore/build.sh native-app)`);
const tmp = mkdtempSync(join(process.env.NATIVE_TMP ?? tmpdir(), "nui4-pick-"));
const env = { ...process.env, BIMBLE_CONFIG_DIR: join(tmp, "conf"), BIMBLE_CACHE_DIR: join(tmp, "cache"), BIMBLE_LINK_CACHE_MIN: "0", LANG: "C" };

function run(name, script, file, scale, quick, sets = []) {
  const out = join(tmp, `${name}-s${scale}-q${quick}`);
  mkdirSync(out, { recursive: true });
  const sp = join(tmp, `${name}.txt`);
  writeFileSync(sp, script.trim() + "\n");
  const args = ["--offscreen", "--size", "1280x720", "--scale", String(scale), "--set", `pick_quick=${quick}`, "--set", "renderer_path=tiles", ...sets.flatMap((x) => ["--set", x]), "--script", sp, "--out", out];
  if (file) args.push(file);
  const r = spawnSync(BIN, args, { env, encoding: "utf8", timeout: 180000 });
  const err = (r.stderr ?? "") + (r.error ? String(r.error) : "");
  const all = [...err.matchAll(/^drive: pick (\S+) (\S+) quick (\d+)( moving)?$/gm)].map((m) => ({ id: m[1], link: m[2], quick: Number(m[3]), moving: !!m[4] }));
  let movingQuick = 0;
  for (let i = 1; i < all.length; i++) if (all[i].moving) movingQuick += all[i].quick - all[i - 1].quick;
  const picks = all.filter((p, i) => !p.moving && !(all[i + 1] && all[i + 1].moving)); // the log_pick before a moving one only counts
  // WINAPP: the adapter (summary.md): on a software rasteriser the frames are slow, so fewer settled frames are complete
  // and still in time for the quick path; the picks' correctness is checked everywhere, the quick count on hardware only
  let adapter = "?";
  try { adapter = (/^\| adapter \| (.*) \|$/m.exec(readFileSync(join(out, "summary.md"), "utf8")) ?? [])[1] ?? "?"; } catch { /* no summary */ }
  const software = /llvmpipe|lavapipe|swiftshader|software|Basic Render|WARP/i.test(adapter);
  return { code: r.status, signal: r.signal, err, picks, movingQuick, nmoving: all.filter((p) => p.moving).length, adapter, software };
}

const POINTS = [[0.5, 0.5], [0.42, 0.46], [0.58, 0.55], [0.35, 0.6], [0.62, 0.4]];
const settled = POINTS.map(([x, y]) => `click ${x} ${y}\nwait 400\nlog_pick`).join("\n");
const after = (lead) => POINTS.slice(0, 3).map(([x, y]) => `${lead}\nclick ${x} ${y}\nframes 3\nlog_pick`).join("\n");
// a pick in a moving frame (just after a wheel step) is drawn by the full path at the moving budget, its answer depends on
// the timing: those are not compared, but none may use the id target ("moving" marks them)
const moving = POINTS.slice(0, 3).map(([x, y]) => `log_pick\nwheel 0.5 0.5 1\nclick ${x} ${y}\nframes 3\nlog_pick moving`).join("\n");
const body = `
${settled}
${after("cube face\nwait 400")}
wait 600
${moving}
wait 600
click 0.5 0.5
wait 400
action hide_now
click 0.5 0.5
frames 3
log_pick
wait 400
click 0.5 0.5
wait 400
log_pick
quit
`;

try {
  const probe = spawnSync(BIN, ["--offscreen", "--quit-after", "1", "--config-dir", join(tmp, "conf")], { env, encoding: "utf8", timeout: 60000 });
  if (probe.status === 3) skip(`no GPU device: ${(probe.stderr ?? "").split("\n")[0]}`);
  const fixture = join(tmp, "frame.json");
  copyFileSync(join(CCORE, "golden/frame.json"), fixture);
  const lk = join(tmp, "links");
  mkdirSync(lk);
  for (const f of ["booleans", "chain18", "curves", "cyclic_map", "mirror", "tilt"]) copyFileSync(join(CCORE, "test/fixtures", `${f}.ifc`), join(lk, `${f}.ifc`));
  const fx = `wait complete\nwait 400\n${body}`;
  // links: the first picks while the links load (their tiles stood in for by ancestors), then settled
  const lx = `open :new\nwait 300\nlink_folder ${lk}\nclick 0.5 0.5\nframes 2\nlog_pick\nclick 0.45 0.5\nframes 2\nlog_pick\nwait complete\naction fit\nwait 600\n${body}`;
  // The six fixtures are linked at one origin: their faces overlap, coplanar (the truth test's "ties"). Where two elements
  // tie on a pixel, the order of a frame's passes (occlusion: pass 1 the elements seen last frame) picks the winner, so the
  // full path's own answer depends on the frame before it. Compared strictly with occlusion off (a fixed order); with
  // occlusion on the agreement is reported. The fixture has no ties: strict with the defaults.
  const sets = [
    ["fixture", fx, fixture, [], true],
    ["fixture no-occlusion", fx, fixture, ["draw_visible=false"], true],
    ["links6 no-occlusion", lx, null, ["draw_visible=false"], true],
    ["links6", lx, null, [], false],
  ];
  for (const [name, script, file, extra, strict] of sets)
    for (const scale of [1, 2]) {
      const q = run(name.replace(/ .*/, ""), script, file, scale, 1, extra), f = run(name.replace(/ .*/, ""), script, file, scale, 0, extra);
      const tag = `${name} scale ${scale}`;
      if (!strict) {
        const agree = q.picks.filter((p, i) => f.picks[i] && p.id === f.picks[i].id).length;
        console.log(`info ${tag}: ${agree} of ${q.picks.length} picks as the full frame's (coplanar ties between the overlapping links decide the rest)`);
        check(`${tag}: no pick in a moving frame used the id target (${q.nmoving} such picks)`, q.nmoving === 3 && q.movingQuick === 0);
        continue;
      }
      check(`${tag}: both runs exit 0`, q.code === 0 && f.code === 0 && !q.signal && !f.signal, `${q.code} ${f.code} ${q.err.trim().split("\n").slice(-1)}`);
      const same = q.picks.length === f.picks.length && q.picks.every((p, i) => p.id === f.picks[i].id && p.link === f.picks[i].link);
      const show = (r) => r.picks.map((p) => p.id.slice(0, 6)).join(" ");
      check(`${tag}: every pick (${q.picks.length}) selects what the full frame selects`, same && q.picks.length >= 10, `quick: ${show(q)} | full: ${show(f)}`);
      const quick = q.picks.length ? q.picks[q.picks.length - 1].quick : 0, full = f.picks.length ? f.picks[f.picks.length - 1].quick : -1;
      if (q.software) { // WINAPP: the count depends on the frames' time; correctness (above) and the full path's 0 still checked
        check(`${tag}: no quick pick with pick_quick=0 (${full})`, full === 0);
        console.log(`SKIP ${tag}: the settled picks' quick count on a software rasteriser (${q.adapter}): ${quick} quick picks (at least 3 asked on a hardware adapter)`);
      } else check(`${tag}: the settled picks used the id target (${quick} quick picks; ${full} with pick_quick=0)`, quick >= 3 && full === 0);
      check(`${tag}: some picks hit an element`, q.picks.some((p) => p.id !== "none"));
      check(`${tag}: no pick in a moving frame used the id target (${q.nmoving} such picks)`, q.nmoving === 3 && q.movingQuick === 0);
    }
} finally {
  if (!process.env.NATIVE_KEEP) rmSync(tmp, { recursive: true, force: true });
  else console.log(`kept ${tmp}`);
}
console.log(`native pick: ${passed} passed, ${failed} failed`);
process.exit(failed ? 1 : 0);
