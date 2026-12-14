// The native app's navigation feel (ticket NAVFEEL, ADR 0084 amendment, decisions 40-46): node ccore/test/native_feel_test.mjs
// after `ccore/build.sh native-app` (out/app/bimble; NATIVE_BIN another binary). Offscreen, with a SIMULATED display
// (`--display-hz 120|60`: vblanks and the swapchain's acquire, FIFO or mailbox), a scripted 2 s view-cube drag and a 2 s
// orbit whose events come at a mouse's rate (125 Hz) and own times, on a synthetic scene of 17 links:
//   - inside a gesture every presented frame is a 3D moving frame: no frame of the UI alone, none with a stale 3D, no still
//     frame;
//   - every interval between two presented frames is within one refresh of the cadence (the display's period);
//   - input -> present at p95 at most 33 ms at every simulated rate (the owner's line: 60 fps, input -> frame under 33 ms; at
//     60 Hz that is 2 refreshes), on a hardware adapter; at 120 Hz the result is also printed in refreshes against the goal
//     (120 fps on a 120 Hz screen: 2 refreshes, 16.7 ms) as a declared open goal, not a check;
//   - the cube's orientation at every presented frame is the pointer's (yaw0 - dx * 0.008, pitch0 + dy * 0.008);
//   - one wheel notch is eased over several frames (nav_smoothing_ms 100), keeps the point under the cursor (+-1 px) and
//     ends exactly where the unsmoothed notch ends;
//   - inertia off: the camera does not move after the release; on (nav_inertia_ms 200): it does;
//   - the control: the same script with the off values (NUI4's loop) shows the owner's pattern (frames of the UI alone in
//     the gesture, input -> present above 2 refreshes), so the checks above fail on the code before NAVFEEL.
// The scene: 17 links made by native/bench/make_links.mjs (17 x 160 unique closed meshes of ~600 triangles) when the tcc
// host is built (out/tcc/bimble-ccore), else 17 copies of the test's IFC fixtures; NAVFEEL_SCENE=dir reuses a folder.
// A software rasteriser (lavapipe, llvmpipe): the timing checks are reported, not required.
import { spawnSync } from "node:child_process";
import { copyFileSync, existsSync, mkdirSync, mkdtempSync, readFileSync, readdirSync, rmSync, writeFileSync } from "node:fs";
import { tmpdir } from "node:os";
import { dirname, join, resolve } from "node:path";
import { fileURLToPath } from "node:url";

const CCORE = resolve(dirname(fileURLToPath(import.meta.url)), "..");
const BIN = process.env.NATIVE_BIN ?? join(CCORE, process.platform === "win32" ? "out/app/bimble.exe" : "out/app/bimble");
const REQUIRED = process.env.CCORE_NATIVE_REQUIRED === "1";
const tmp = mkdtempSync(join(process.env.NATIVE_TMP ?? tmpdir(), "navfeel-test-"));
let passed = 0, failed = 0;
const check = (name, ok, detail = "") => {
  if (ok) passed++;
  else failed++;
  console.log(`${ok ? "ok  " : "FAIL"} ${name}${detail ? `: ${detail}` : ""}`);
};
const done = (why) => {
  if (why) {
    console.log(`skipped: ${why}`);
    if (REQUIRED) failed++;
  }
  if (!process.env.NATIVE_KEEP) rmSync(tmp, { recursive: true, force: true });
  else console.log(`kept ${tmp}`);
  console.log(`native feel: ${passed} passed, ${failed} failed`);
  process.exit(failed ? 1 : 0);
};

function scene() {
  if (process.env.NAVFEEL_SCENE) return { dir: process.env.NAVFEEL_SCENE, kind: "given" };
  const dir = join(tmp, "links");
  mkdirSync(dir);
  const host = join(CCORE, "out/tcc/bimble-ccore");
  if (existsSync(host)) {
    const r = spawnSync(process.execPath, [join(CCORE, "native/bench/make_links.mjs"), dir, "17", "160", "600"], { env: { ...process.env, NAT2_TMP: tmp }, encoding: "utf8", timeout: 300000 });
    if (r.status === 0 && readdirSync(dir).filter((f) => f.endsWith(".ifc")).length === 17) return { dir, kind: "make_links 17 x 160 x 600" };
    console.log(`info: make_links failed (${(r.stderr ?? "").trim().split("\n").slice(-1)}): the fixtures instead`);
  }
  const fx = ["booleans", "chain18", "curves", "cyclic_map", "mirror", "tilt"];
  for (let i = 0; i < 17; i++) copyFileSync(join(CCORE, "test/fixtures", `${fx[i % fx.length]}.ifc`), join(dir, `link_${i}.ifc`));
  return { dir, kind: "17 copies of the IFC fixtures" };
}

function run(name, script, extra = [], file = null, control = false) {
  const out = join(tmp, name);
  mkdirSync(out, { recursive: true });
  const sp = join(tmp, `${name}.txt`);
  writeFileSync(sp, script.trim() + "\n");
  const args = ["--offscreen", "--size", "968x668", "--scale", "2", "--script", sp, "--out", out, "--config-dir", join(tmp, "conf"), ...extra];
  if (file) args.push(file);
  const r = spawnSync(BIN, args, { env: { ...process.env, BIMBLE_CACHE_DIR: join(tmp, "cache"), BIMBLE_LINK_CACHE_BESIDE: "0", LANG: "en_GB.UTF-8" }, encoding: "utf8", timeout: 300000 });
  const err = (r.stderr ?? "") + (r.error ? String(r.error) : "");
  let adapter = "?";
  try { adapter = (/^\| adapter \| (.*) \|$/m.exec(readFileSync(join(out, "summary.md"), "utf8")) ?? [])[1] ?? "?"; } catch { /* none */ }
  const software = /llvmpipe|lavapipe|swiftshader|software|Basic Render|WARP/i.test(adapter);
  let rows = [];
  try {
    const [head, ...lines] = readFileSync(join(out, "timeline.csv"), "utf8").trim().split("\n");
    const cols = head.split(",");
    rows = lines.map((l) => Object.fromEntries(l.split(",").map((v, i) => [cols[i], i === 2 ? v : Number(v)])));
  } catch { /* none */ }
  const gestures = err.split("\n").filter((l) => l.startsWith("feel: gesture: ")).map((l) => l.slice(15));
  const cams = Object.fromEntries(err.split("\n").filter((l) => l.startsWith("drive: cam ")).map((l) => { const p = l.split(" "); return [p[2], p.slice(3).map(Number)]; }));
  if (!control) for (const l of err.split("\n")) if (/^drive: FAIL /.test(l)) check(`${name}: ${l.slice(12)}`, false); // (a control run's are read by the caller)
  return { code: r.status, signal: r.signal, err, out, rows, gestures, cams, adapter, software };
}

const pct = (v, q) => { if (!v.length) return NaN; const s = [...v].sort((a, b) => a - b); return s[Math.min(s.length - 1, Math.floor(s.length * q))]; };
const FG = { cube: 1, ring: 2, orbit: 3, pan: 4, zoom: 5, anim: 7 }; // feel.c's FG_*
/** The frames of each gesture (timeline rows with that gesture id) whose kinds include `kind`, in order. */
function byGesture(rows, kind) {
  const g = new Map();
  for (const r of rows) if (r.gesture > 0 && (kind === undefined || r.gkinds & (1 << kind))) { if (!g.has(r.gesture)) g.set(r.gesture, []); g.get(r.gesture).push(r); }
  return [...g.values()];
}
/** A gesture's numbers: frames, UI alone, stale, still, intervals between presents, input -> present. */
function stats(fr, P) {
  // a frame of the UI alone after the gesture's last camera change is its release's (nothing moved): not counted
  const lastMove = fr.reduce((k, r, i) => (r.camchg ? i : k), -1);
  const uiIn = fr.filter((r, i) => r.kind === "ui" && i < lastMove).length;
  // the frames shown: a mailbox frame replaced by a newer one before its vblank never shows (the same t_present as the next)
  const shown = fr.filter((r, i) => r.kind !== "ui" && r.camchg && !(fr[i + 1] && fr[i + 1].t_present === r.t_present));
  const ivl = [];
  for (let i = 1; i < shown.length; i++) ivl.push(shown[i].t_present - shown[i - 1].t_present);
  const lat = fr.filter((r) => r.latency_ms >= 0).map((r) => r.latency_ms);
  return {
    n: fr.length, ui: uiIn, stale: fr.filter((r) => r.stale).length, still: fr.filter((r) => r.kind === "still").length,
    ivMed: pct(ivl, 0.5), ivMax: ivl.length ? Math.max(...ivl) : NaN, ivMin: ivl.length ? Math.min(...ivl) : NaN,
    latMed: pct(lat, 0.5), latP95: pct(lat, 0.95), refreshes: pct(lat, 0.95) / P,
  };
}
const fmt = (s) => `${s.n} frames, ${s.ui} UI alone, ${s.stale} stale, ${s.still} still; interval median ${s.ivMed.toFixed(1)}, ${s.ivMin.toFixed(1)}..${s.ivMax.toFixed(1)} ms; input -> present median ${s.latMed.toFixed(1)}, p95 ${s.latP95.toFixed(1)} ms`;

if (!existsSync(BIN)) done(`${BIN} not built (ccore/build.sh native-app)`);
{
  const fixture = join(tmp, "frame.json");
  copyFileSync(join(CCORE, "golden/frame.json"), fixture);
  const probe = spawnSync(BIN, ["--offscreen", "--quit-after", "1", "--config-dir", join(tmp, "conf"), fixture], { encoding: "utf8", timeout: 60000 });
  if (probe.status === 3) done(`no GPU device: ${(probe.stderr ?? "").split("\n")[0]}`);
}
const sc = scene();
console.log(`info: scene ${sc.kind}`);
const open = `open :new\nwait 300\nlink_folder ${sc.dir}\nwait complete\naction fit\nwait 1500\ncam -0.9 0.5\nwait 800`;
// a cube drag kept on the cube (24, 12 logical px over 2 s: slow and precise), then an orbit (300, 60 px over 2 s), at 125 Hz
const gestures = `${open}
feel_drag cube 0 -1 0 24 12 2000 125
wait_gen
wait 600
feel_drag orbit 0.5 0.5 300 60 2000 125
wait_gen
wait 600
quit`;
const OFF = ["--set", "nav_cadence=0", "--set", "nav_late_input=0", "--set", "budget_window=1", "--set", "nav_smoothing_ms=0"];

try {
  const runs = [
    ["mailbox 120 Hz (the default)", 120, ["--display-mailbox"], true],
    ["mailbox 60 Hz", 60, ["--display-mailbox"], true],
    ["FIFO 120 Hz (present_mode vsync)", 120, [], true],
    ["control: the off values, FIFO 120 Hz (NUI4's loop)", 120, OFF, null],
  ];
  for (const [name, hz, extra, strictLatency] of runs) {
    const tag = name.replace(/[^a-z0-9]+/gi, "-");
    const r = run(tag, gestures, ["--display-hz", String(hz), ...extra]);
    const P = 1000 / hz;
    check(`${name}: exit 0`, r.code === 0 && !r.signal, `${r.code} ${r.err.trim().split("\n").slice(-1)}`);
    const gs = [...byGesture(r.rows, FG.cube), ...byGesture(r.rows, FG.orbit)];
    check(`${name}: two gestures in the timeline (cube drag, orbit)`, gs.length === 2, `${gs.length}; ${r.gestures.join(" | ")}`);
    for (const [k, fr] of gs.entries()) {
      const s = stats(fr, P), what = `${name}, ${k ? "orbit" : "cube drag"}`;
      console.log(`info ${what}: ${fmt(s)} (${(s.latP95 / P).toFixed(2)} refreshes at p95)`);
      if (strictLatency === null) { // the control: the problem shows with the off values
        check(`${what}: the control shows frames of the UI alone in the gesture (${s.ui}) or input -> present above 2 refreshes (${s.refreshes.toFixed(2)})`, s.ui > 0 || s.refreshes > 2);
        continue;
      }
      // none with a stale 3D (the ticket's rule) and no still frame; a frame of the UI alone with the camera unchanged (an event
      // that moved nothing: under 2 % of the frames) is allowed, it shows nothing old
      check(`${what}: no frame with a stale 3D, no still frame inside, frames of the UI alone under 2 %`, s.stale === 0 && s.still === 0 && s.ui <= 0.02 * s.n, fmt(s));
      const timing = !r.software;
      const cad = s.ivMax <= 2 * P + 0.5 && s.ivMed <= P + 0.5;
      if (timing) check(`${what}: every interval within one refresh of the cadence (${P.toFixed(1)} ms)`, cad, fmt(s));
      else console.log(`SKIP ${what}: cadence on a software rasteriser (${r.adapter}): ${fmt(s)}`);
      if (strictLatency) {
        if (timing) check(`${what}: input -> present at most 33 ms at p95 (the owner's line)`, s.latP95 <= 33, `${s.latP95.toFixed(1)} ms (${(s.latP95 / P).toFixed(2)} refreshes)`);
        else console.log(`SKIP ${what}: latency on a software rasteriser: p95 ${s.latP95.toFixed(1)} ms`);
        if (timing && hz === 120 && extra.includes("--display-mailbox")) // the open goal (ADR 0084 NAVFEEL, results/native/navfeel.md)
          console.log(`GOAL ${what}: 120 Hz goal: input -> present p95 <= 2 refreshes (16.7 ms): measured ${s.latP95.toFixed(1)} ms (${(s.latP95 / P).toFixed(2)} refreshes)${s.latP95 <= 2 * P ? ": met" : ": open (a moving frame under ~7.7 ms needed)"}`);
      }
      if (k === 0) { // the cube follows the pointer: yaw0 - dx * 0.008, pitch0 + dy * 0.008 (logical px, scale 2)
        const moved = fr.filter((x) => x.kind === "moving");
        const f0 = r.rows.find((x) => x.gesture === fr[0].gesture);
        const press = /feel_drag cube from \(([\d.]+), ([\d.]+)\)/.exec(r.err); // the press (window px)
        const px = press ? Number(press[1]) : NaN, py = press ? Number(press[2]) : NaN;
        const before = r.rows.filter((x) => x.seq < f0.seq).slice(-1)[0];
        let worst = 0;
        for (const x of moved) {
          const ey = before.yaw - ((x.mx - px) / 2) * 0.008, ep = before.pitch + ((x.my - py) / 2) * 0.008;
          worst = Math.max(worst, Math.abs(x.yaw - ey), Math.abs(x.pitch - ep));
        }
        // (1e-3 rad: an event on the border between two cells counts as the ring's, 0.01 rad/px, as viewcube.rs `show`)
        check(`${what}: the cube's orientation is the pointer's at every presented frame (${moved.length} frames)`, moved.length > 20 && worst < 1e-3, `worst ${worst.toExponential(2)} rad`);
      }
    }
  }

  // ---- the wheel: one notch eased over several frames, the pivot kept, the end exact ----
  // (the golden fixture at the Home view: geometry under the pointer, as native_viewcube_test's wheel_keep)
  const fixture = join(tmp, "frame.json");
  const wheel = `wait complete\nwait 300\ncube_button home\nwait_anim\nwait 300\nfeel_wheel 0.55 0.5 1 100\nwait_gen\nwait 600\nprint_cam one\nwheel_keep 0.55 0.5 1\nwait 600\nprint_cam two\nquit`;
  const w1 = run("wheel-smooth", wheel, ["--display-hz", "120", "--display-mailbox", "--set", "nav_smoothing_ms=100"], fixture);
  const w0 = run("wheel-jump", wheel, ["--display-hz", "120", "--display-mailbox", "--set", "nav_smoothing_ms=0"], fixture);
  for (const [nm, r] of [["smoothed", w1], ["at once", w0]]) check(`wheel ${nm}: exit 0`, r.code === 0, r.err.trim().split("\n").slice(-1)[0]);
  const zoomFrames = (r) => { const g = byGesture(r.rows, FG.zoom)[0] ?? []; return g.filter((x) => x.kind === "moving" && x.camchg).length; };
  const n1 = zoomFrames(w1), n0 = zoomFrames(w0);
  check(`wheel: one notch eased over several frames (nav_smoothing_ms 100: ${n1} frames; 0: ${n0})`, n1 >= 4 && n0 <= 2);
  for (const tag of ["one", "two"]) {
    const a = w1.cams[tag], b = w0.cams[tag];
    const rel = a && b ? Math.max(...a.map((v, i) => Math.abs(v - b[i]) / Math.max(1, Math.abs(b[i])))) : 1;
    check(`wheel: the eased notch ends exactly where the jump ends (${tag}: largest relative difference ${rel.toExponential(2)})`, rel < 1e-9);
  }
  const keep = /drive: ok wheel 1 at .*?at most ([\d.]+) px off/.exec(w1.err);
  check(`wheel: the point under the cursor stays under it at every eased frame (+-1 px)`, !!keep, keep ? `${keep[1]} px` : w1.err.split("\n").filter((l) => l.includes("wheel 1 at")).join(" "));

  // ---- inertia: off, nothing moves after the release; on, it goes on ----
  const throwS = `${open}\nfeel_drag orbit 0.5 0.5 200 0 300 125\nwait_gen\nwait 20\nprint_cam rel\nwait 500\nprint_cam after\nquit`;
  const i0 = run("inertia-off", throwS, ["--display-hz", "120", "--display-mailbox"]);
  const i1 = run("inertia-on", throwS, ["--display-hz", "120", "--display-mailbox", "--set", "nav_inertia_ms=200"]);
  const moved = (r) => (r.cams.rel && r.cams.after ? Math.abs(r.cams.after[3] - r.cams.rel[3]) + Math.abs(r.cams.after[4] - r.cams.rel[4]) : NaN);
  check(`inertia off (the default): the camera does not move after the release`, moved(i0) === 0, `${moved(i0)} rad`);
  check(`inertia on (nav_inertia_ms 200): the camera goes on after the release`, moved(i1) > 0.01, `${moved(i1)} rad`);

  // ---- NAVFEEL2: the instrument tells a hitch from a pause; the cube's drag keeps what the press was on ----
  // an orbit whose hand rests 300 ms after each 400 ms (the button held): the rests are pauses, not hitches nor vblanks missed
  // (NAVFEEL's line counted each rest's resume as vblanks missed)
  const rests = run("rests", `${open}\nfeel_drag orbit 0.5 0.5 300 60 2400 125 400 300\nwait_gen\nwait 600\nquit`, ["--display-hz", "120", "--display-mailbox"]);
  const gl = rests.gestures.find((l) => l.startsWith("orbit")) ?? "";
  const hm = /(\d+) hitches \((\d+) vblanks missed\), (\d+) pauses \(longest (\d+) ms\)/.exec(gl);
  check(`rests: the gesture line splits hitches from pauses`, !!hm, gl.slice(0, 200));
  if (hm) {
    check(`rests: every rest of 300 ms is a pause (${hm[3]}, the longest ${hm[4]} ms)`, Number(hm[3]) >= 3 && Number(hm[4]) >= 250);
    // (NAVFEEL's rule counted the vblanks between a rest's end and its frame: 5 on this fixture timeline at 10 ms of latency; more
    // with more latency, as on the owner's project)
    if (!rests.software) check(`rests: the rests count as no vblank missed (${hm[2]} in ${hm[1]} hitches, at most 3 on a scene that holds 120 Hz)`, Number(hm[2]) <= 3, gl.slice(0, 200));
    else console.log(`SKIP rests: hitches on a software rasteriser (${rests.adapter}): ${hm[1]} (${hm[2]} vblanks)`);
  }
  // a drag pressed on the cube's front face and pulled 100 px down, out of the cube: it orbits all the way (pitch +0.8 rad,
  // yaw kept) with cube_drag_mode press, the default; with "pointer" (the lab's, viewcube.rs `show`) the part beyond the
  // cube's outline turned the yaw instead
  const pull = `${open}\nfeel_drag cube 0 -1 0 0 100 1000 125\nwait_gen\nwait 400\nexpect_cam_delta 0 0.8 1e-6\nquit`;
  const cp = run("cube-press", pull, ["--display-hz", "120", "--display-mailbox"]);
  check(`cube drag (press): pulled out of the cube, it orbits all the way (pitch +0.8 rad, yaw kept)`, cp.code === 0 && /drive: ok the drag turned/.test(cp.err),
    (cp.err.split("\n").find((l) => l.includes("the drag turned")) ?? "").slice(0, 200));
  const cq = run("cube-pointer", pull, ["--display-hz", "120", "--display-mailbox", "--set", "cube_drag_mode=pointer"], null, true);
  check(`cube drag (pointer, the control): the part beyond the outline turned the yaw instead`, /drive: FAIL the drag turned/.test(cq.err),
    (cq.err.split("\n").find((l) => l.includes("the drag turned")) ?? "").slice(0, 200));

  // ---- NAVFEEL2 nav_jit: at the owner's window size (1488 x 926, scale 2: a 3D view of 2.4 x 1.4 k px) the GPU is the bound;
  // reading the input when the frame on the GPU is about to end, not right after it was submitted, lowers input -> present
  const big = ["--display-hz", "120", "--display-mailbox", "--size", "1488x926"];
  const j0 = run("jit-off", gestures, [...big, "--set", "nav_jit=0"]), j1 = run("jit-on", gestures, big);
  const sj = (r) => stats([...byGesture(r.rows, FG.cube), ...byGesture(r.rows, FG.orbit)].flat(), 1000 / 120);
  const gpuMed = (r) => pct([...byGesture(r.rows, FG.cube), ...byGesture(r.rows, FG.orbit)].flat().filter((x) => x.kind === "moving").map((x) => x.gpu_ms), 0.5);
  const a0 = sj(j0), a1 = sj(j1), g0 = gpuMed(j0);
  console.log(`info nav_jit at 1488 x 926: off ${fmt(a0)}; on ${fmt(a1)}; GPU median ${g0.toFixed(1)} ms`);
  if (j0.software || !(g0 > 0.9 * 1000 / 120)) console.log(`SKIP nav_jit: not GPU-bound here (GPU median ${g0.toFixed(1)} ms, ${j0.adapter})`);
  else check(`nav_jit (GPU-bound, GPU median ${g0.toFixed(1)} ms): input -> present median lower by at least 1 ms (${a0.latMed.toFixed(1)} -> ${a1.latMed.toFixed(1)} ms), p95 not higher (${a0.latP95.toFixed(1)} -> ${a1.latP95.toFixed(1)} ms), no lower rate`,
    a1.latMed <= a0.latMed - 1 && a1.latP95 <= a0.latP95 + 0.5 && a1.n >= 0.95 * a0.n);
} finally {
  done();
}
