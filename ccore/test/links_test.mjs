// Linked models in the native host (ticket B5, session/links.h): node ccore/test/links_test.mjs
// Starts out/tcc/bimble-ccore (or $HOST_BIN) on golden/frame.json and checks, through the calls:
// /mesh before any link is the single-model BMSH (no trailer; byte-equal with a second host's);
// link_model of golden/ifc/fixtures/mapped_item.ifc and golden/view/frame2.bimbleview; query links
// (state.rs links_json shape); /mesh = the open model's BMSH unchanged + the LNKS trailer, each
// link's BMSH byte-equal (rev field aside) with the /mesh of a host that opened that file
// read-only; pick/select of a linked element: the change JSON's selection and "linked", query
// element {id, link} answers read-only info, the open model's selection is empty and the edit
// verbs cannot touch it; selecting in the open model drops it; hide (visible false, flag 0 in the
// trailer, select refused), show; reload (same content, in place), the same file linked again
// replaces it; remove; errors (no path, unknown link, unknown id); a new open drops the links;
// the enabled lists (link_model, manage_links on with a model, off without).
// Prints "N passed, M failed"; exits non-zero on a failure. Kills what it starts.
import { spawn } from "node:child_process";
import { copyFileSync, mkdirSync, mkdtempSync, readFileSync, renameSync, rmSync } from "node:fs";
import { tmpdir } from "node:os";
import { dirname, join, resolve } from "node:path";
import { fileURLToPath } from "node:url";
import { port } from "./ports.mjs";
/** WINAPP: a path as the host names it on Windows ('/' separators; platform.h real_path); elsewhere as is */
const SL = (p) => (process.platform === "win32" ? p.replace(/\\/g, "/") : p);
import { hostEnv } from "./lib/host_env.mjs"; // FIXSES: never the caller's BIMBLE_CONFIG_DIR

const CCORE = resolve(dirname(fileURLToPath(import.meta.url)), "..");
const G = join(CCORE, "golden");
const BIN = process.env.HOST_BIN ?? join(CCORE, "out/tcc/bimble-ccore");
const TOKEN = "links-test-token";
const PORT = port("links_test");
let passed = 0, failed = 0;
const check = (name, ok, detail = "") => {
  if (ok) passed++;
  else failed++;
  console.log(`${ok ? "ok  " : "FAIL"} ${name}${detail ? `: ${detail}` : ""}`);
};
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
const tmp = mkdtempSync(join(tmpdir(), "ccore-links-"));
const hosts = [];

async function startHost(port, model) {
  const h = spawn(BIN, [String(port), ...(model ? [model] : [])], {
    env: hostEnv({ BIMBLE_TOKEN: TOKEN, CCORE_SEED: "1" }), stdio: ["ignore", "ignore", "pipe"],
  });
  h.log = "";
  h.stderr.on("data", (d) => (h.log += d));
  hosts.push(h);
  for (let i = 0; i < 400 && !h.log.includes("listening"); i++) {
    if (h.exitCode !== null) break;
    await sleep(10);
  }
  if (!h.log.includes("listening")) throw new Error(`host on ${port} did not start: ${h.log}`);
  const call = async (op, name = "-", body = "") => {
    const r = await fetch(`http://127.0.0.1:${port}/${op}/${encodeURIComponent(name)}?t=${TOKEN}`,
      { method: "POST", body, headers: { "Content-Type": "text/plain" } });
    return { status: r.status, text: await r.text() };
  };
  const q = async (name, args = {}) => {
    const r = await call("query", name, JSON.stringify(args));
    if (r.status !== 200) throw new Error(`query ${name}: ${r.status} ${r.text}`);
    return JSON.parse(r.text);
  };
  const mesh = async () => {
    const r = await fetch(`http://127.0.0.1:${port}/mesh?t=${TOKEN}`);
    return { status: r.status, bytes: Buffer.from(await r.arrayBuffer()) };
  };
  const change = async () => (await (await fetch(`http://127.0.0.1:${port}/change?since=0&t=${TOKEN}`)).json()).change;
  return { h, call, q, mesh, change };
}

/** The size of the BMSH at `off` (session/mesh.c). */
function bmshSize(b, off) {
  if (b.toString("latin1", off, off + 4) !== "BMSH") throw new Error(`no BMSH at ${off}`);
  const u = (o) => b.readUInt32LE(off + o);
  return 52 + 48 * u(12) + 12 * u(16) + 4 * u(20) + 32 * u(24);
}
/** The open model's BMSH and the links of the LNKS trailer (session/links.h). */
function parseMesh(b) {
  const main = bmshSize(b, 0);
  const out = { main: b.subarray(0, main), links: [], trailer: b.length > main };
  if (!out.trailer) return out;
  let o = main;
  if (b.toString("latin1", o, o + 4) !== "LNKS") throw new Error("no LNKS");
  if (b.readUInt32LE(o + 4) !== 1) throw new Error("LNKS version");
  const n = b.readUInt32LE(o + 8);
  o += 12;
  for (let i = 0; i < n; i++) {
    const L = b.readUInt32LE(o);
    const name = b.toString("utf8", o + 4, o + 4 + L);
    o += 4 + L + ((4 - (L % 4)) % 4);
    const flags = b.readUInt32LE(o), B = b.readUInt32LE(o + 4);
    o += 8;
    if (o % 4) throw new Error("BMSH not 4-aligned");
    const bm = b.subarray(o, o + B);
    if (bmshSize(b, o) !== B) throw new Error(`link ${name}: BMSH size`);
    o += B;
    out.links.push({ name, visible: (flags & 1) === 1, bmsh: bm });
  }
  if (o !== b.length) throw new Error(`trailing bytes: ${b.length - o}`);
  return out;
}
/** BMSH bytes with the rev field zeroed. */
const norev = (b) => { const c = Buffer.from(b); c.writeUInt32LE(0, 8); return c; };
const ids = (bm) => {
  const n = bm.readUInt32LE(12), r = [];
  for (let e = 0; e < n; e++) r.push(bm.toString("latin1", 52 + 48 * e, 52 + 48 * e + 22));
  return r;
};

try {
  // Each linked file opened by itself in its own host: its /mesh is what the trailer must hold.
  const IFC = join(tmp, "mapped_item.ifc"), VIEW = join(tmp, "frame2.bimbleview");
  copyFileSync(join(G, "ifc/fixtures/mapped_item.ifc"), IFC);
  copyFileSync(join(G, "view/frame2.bimbleview"), VIEW);
  const alone = {};
  for (const [k, f] of [["ifc", IFC], ["view", VIEW], ["frame", join(G, "frame.json")]]) {
    const o = await startHost(PORT, k === "frame" ? f : null);
    if (k !== "frame") {
      // read-only open, as File -> Open (CCORE_MODEL / argv opens editable: use the action)
      const r = await o.call("action", "open", JSON.stringify({ path: f, discard: true }));
      if (r.status !== 200) throw new Error(`open ${f}: ${r.text}`);
    }
    alone[k] = (await o.mesh()).bytes;
    o.h.kill("SIGKILL");
    await new Promise((r) => o.h.once("exit", r));
  }

  const { call, q, mesh, change } = await startHost(PORT, join(G, "frame.json"));
  const enabled = async () => Object.fromEntries((await q("actions")).filter((a) => /link/.test(a.name)).map((a) => [a.name, a.enabled]));
  const en0 = await enabled();
  check("link_model and manage_links enabled with a model (ribbon.rs `loaded`)", en0.link_model === true && en0.manage_links === true, JSON.stringify(en0));
  // link_pdf: ticket L1 (session/links_ref.h), link_dxf: ticket L2. FAKE1 (requirement change): Rust's rule, ribbon.rs:595
  // `REFERENCE_PLANS && loaded && flat`: off in the 3D view, on in a plan of an editable model.
  check("link_dxf and link_pdf off in the 3D view (ribbon.rs:595)", en0.link_dxf === false && en0.link_pdf === false, JSON.stringify(en0));
  {
    const ov = await q("open_views");
    const plan = ov.views.find((v) => v.type === "plan" || v.auto_name?.kind === "plan");
    await call("tab", "-", JSON.stringify({ op: "open", tab: { type: "view", id: plan.id } }));
    const en1 = await enabled();
    check("link_dxf and link_pdf on in a plan of an editable model (ribbon.rs:595)", en1.link_dxf === true && en1.link_pdf === true, JSON.stringify(en1));
    await call("tab", "-", JSON.stringify({ op: "open", tab: { type: "view", id: ov.views[0].id } }));
  }
  const m0 = await mesh();
  const c0 = await change();
  check("no link: /mesh is the single-model BMSH, no trailer", m0.status === 200 && m0.bytes.length === bmshSize(m0.bytes, 0), `${m0.bytes.length} bytes`);
  check("no link: /mesh byte-equal with a fresh host's", m0.bytes.equals(alone.frame));
  check("no link: query links is []", JSON.stringify(await q("links")) === "[]");
  check("no link: the change JSON has no links/linked keys", !("links" in c0) && !("linked" in c0), JSON.stringify(c0));
  const rev0 = c0.rev;

  let r = await call("action", "link_model");
  check("link_model without a path -> 400 (no file dialog)", r.status === 400 && /path/.test(r.text), r.text);
  r = await call("action", "link_model", JSON.stringify({ path: join(tmp, "missing.ifc") }));
  check("link_model of a missing file -> 400, nothing linked", r.status === 400 && /cannot open/.test(r.text) && (await q("links")).length === 0, r.text);

  r = await call("action", "link_model", JSON.stringify({ path: IFC }));
  check("link_model mapped_item.ifc -> 200", r.status === 200, r.text);
  r = await call("action", "link_model", JSON.stringify({ path: VIEW }));
  check("link_model frame2.bimbleview -> 200", r.status === 200, r.text);
  const links = await q("links");
  check("query links: both, in link order, state.rs shape", JSON.stringify(links) ===
    JSON.stringify([{ id: "mapped_item.ifc", kind: "ifc", name: "mapped_item.ifc", visible: true },
      { id: "frame2.bimbleview", kind: "bimbleview", name: "frame2.bimbleview", visible: true }]), JSON.stringify(links));
  const c1 = await change();
  check("change JSON: rev unchanged (no model change), links counter", c1.rev === rev0 && c1.links === 2, JSON.stringify(c1));
  const m1 = await mesh();
  const p1 = parseMesh(m1.bytes);
  check("/mesh: the open model's BMSH unchanged, then the trailer", p1.trailer && p1.main.equals(m0.bytes));
  check("/mesh trailer: two links, names and visible", p1.links.length === 2 && p1.links[0].name === "mapped_item.ifc" &&
    p1.links[1].name === "frame2.bimbleview" && p1.links.every((k) => k.visible), JSON.stringify(p1.links.map((k) => [k.name, k.visible])));
  check("link 0's BMSH = /mesh of mapped_item.ifc opened read-only (rev aside)", norev(p1.links[0].bmsh).equals(norev(alone.ifc)),
    `${p1.links[0].bmsh.length} vs ${alone.ifc.length} bytes`);
  check("link 1's BMSH = /mesh of frame2.bimbleview opened read-only (rev aside)", norev(p1.links[1].bmsh).equals(norev(alone.view)),
    `${p1.links[1].bmsh.length} vs ${alone.view.length} bytes`);
  const lids = ids(p1.links[0].bmsh), vids = ids(p1.links[1].bmsh), mids = ids(p1.main);
  console.log(`elements: model ${mids.length}, mapped_item.ifc ${lids.length}, frame2.bimbleview ${vids.length}; mesh ${m0.bytes.length} -> ${m1.bytes.length} bytes`);
  check("/mesh contains every element of the three files", lids.length > 0 && vids.length > 0 && mids.length > 0);
  const m1b = await mesh();
  check("/mesh with links served again: same bytes", m1b.bytes.equals(m1.bytes));

  // Select a linked element (the page's pick sends this).
  const pickIfc = lids[0], pickView = vids[0];
  await call("select", "-", JSON.stringify([mids[0]]));
  r = await call("select", "-", JSON.stringify({ link: "mapped_item.ifc", ids: [pickIfc] }));
  check("select {link, ids} -> 200", r.status === 200, r.text);
  let c = await change();
  check("change JSON: selection [linked id] and linked {id, link}", JSON.stringify(c.selection) === JSON.stringify([pickIfc]) &&
    c.linked?.id === pickIfc && c.linked?.link === "mapped_item.ifc", JSON.stringify(c));
  const vis = await q("visibility");
  // M1LINKS (ADR 0081, DEVIATIONS 39): a linked element is hidden by its GlobalId: hide_now is on for it (LNK1: off)
  check("the open model's selection is empty, the linked element hideable (hide_now on, M1LINKS)", (await q("actions")).find((a) => a.name === "hide_now").enabled &&
    vis.hidden_now.count === 0, JSON.stringify(vis).slice(0, 80));
  let el = await call("query", "element", JSON.stringify({ id: pickIfc, link: "mapped_item.ifc" }));
  let d = el.status === 200 ? JSON.parse(el.text) : null;
  console.log(`linked element (ifc): ${el.text}`);
  check("query element {id, link}: read-only info of the linked element", d && d.read_only === true && d.link === "mapped_item.ifc" &&
    d.id === pickIfc && typeof d.class === "string" && d.class.startsWith("Ifc") && typeof d.name === "string" && d.volume_m3 > 0 &&
    typeof d.family === "string" && JSON.stringify(d.generator_params) === "{}", el.text);
  el = await call("query", "element", JSON.stringify({ id: pickIfc }));
  check("query element without link: not the open model's (no such id there)", el.status === 400, el.text);
  r = await call("verb", "rename", JSON.stringify({ id: pickIfc, name: "edited" }));
  check("rename of the linked element -> 400, rev unchanged", r.status === 400 && (await change()).rev === rev0, r.text);
  r = await call("select", "-", JSON.stringify({ link: "frame2.bimbleview", ids: [pickView] }));
  el = await call("query", "element", JSON.stringify({ id: pickView, link: "frame2.bimbleview" }));
  d = el.status === 200 ? JSON.parse(el.text) : null;
  console.log(`linked element (bimbleview): ${el.text}`);
  check("select and query element in the .bimbleview link", r.status === 200 && d?.link === "frame2.bimbleview" && d.id === pickView &&
    d.storey_name !== undefined && d.volume_m3 > 0, el.text);
  r = await call("select", "-", JSON.stringify({ link: "frame2.bimbleview", ids: ["0000000000000000000000"] }));
  check("select an unknown id in a link -> 400", r.status === 400 && /unknown GlobalIds/.test(r.text), r.text);
  r = await call("select", "-", JSON.stringify({ link: "nope.ifc", ids: [pickView] }));
  check("select in an unknown link -> 400", r.status === 400 && /no linked model/.test(r.text), r.text);
  await call("select", "-", JSON.stringify([mids[0]]));
  c = await change();
  check("a selection in the open model drops the linked one", JSON.stringify(c.selection) === JSON.stringify([mids[0]]) && !("linked" in c), JSON.stringify(c));

  // Hide, show.
  await call("select", "-", JSON.stringify({ link: "mapped_item.ifc", ids: [pickIfc] }));
  r = await call("action", "manage_links", JSON.stringify({ op: "hide", name: "mapped_item.ifc" }));
  c = await change();
  let p = parseMesh((await mesh()).bytes);
  check("hide: 200, visible false in links and the trailer, its selection dropped", r.status === 200 &&
    (await q("links"))[0].visible === false && p.links[0].visible === false && p.links[1].visible && !("linked" in c), r.text);
  r = await call("select", "-", JSON.stringify({ link: "mapped_item.ifc", ids: [pickIfc] }));
  check("select in a hidden link -> 400", r.status === 400 && /hidden/.test(r.text), r.text);
  await call("action", "manage_links", JSON.stringify({ op: "show", name: "mapped_item.ifc" }));
  check("show: visible again", (await q("links"))[0].visible === true);
  r = await call("action", "manage_links");
  check("manage_links with no body answers the list", r.status === 200 && JSON.stringify(JSON.parse(r.text)) === JSON.stringify(await q("links")), r.text);
  r = await call("action", "manage_links", JSON.stringify({ op: "frobnicate", name: "x" }));
  check("manage_links with an unknown op -> 400", r.status === 400, r.text);

  // Reload: in place, same content; the same file again replaces.
  const before = (await mesh()).bytes;
  const g0 = (await change()).links;
  r = await call("action", "manage_links", JSON.stringify({ op: "reload", name: "mapped_item.ifc" }));
  const after = (await mesh()).bytes;
  check("reload: 200, counter + 1, same /mesh bytes, same order", r.status === 200 && (await change()).links === g0 + 1 &&
    after.equals(before) && (await q("links"))[0].name === "mapped_item.ifc", r.text);
  // TESS1 (ADR 0085): a Reload may name the link's own reader detail; the panel says it; null: the settings' again.
  const panelOf = async (n) => (await q("links_panel")).models.find((m) => m.name === n);
  r = await call("action", "manage_links", JSON.stringify({ op: "reload", name: "mapped_item.ifc", detail: "light" }));
  check("TESS1: reload at light: 200, the panel names it", r.status === 200 && (await panelOf("mapped_item.ifc")).detail?.name === "light", r.text);
  r = await call("action", "manage_links", JSON.stringify({ op: "reload", name: "mapped_item.ifc", detail: "custom", chord_mm: 5, max_deg: 22.5 }));
  const cd = (await panelOf("mapped_item.ifc")).detail;
  check("TESS1: reload at custom 5 mm, 22.5 degrees", r.status === 200 && cd?.name === "custom" && cd.chord_mm === 5 && cd.max_deg === 22.5, r.text);
  r = await call("action", "manage_links", JSON.stringify({ op: "reload", name: "mapped_item.ifc", detail: "custom" }));
  check("TESS1: custom without its numbers -> 400", r.status === 400 && /detail: exact, standard, light, custom/.test(r.text), r.text);
  r = await call("action", "manage_links", JSON.stringify({ op: "reload", name: "mapped_item.ifc", detail: "fine" }));
  check("TESS1: an unknown detail -> 400, the link's own kept", r.status === 400 && (await panelOf("mapped_item.ifc")).detail?.name === "custom", r.text);
  r = await call("action", "manage_links", JSON.stringify({ op: "reload", name: "mapped_item.ifc", detail: null }));
  check("TESS1: detail null: the settings' again (no detail in the panel)", r.status === 200 && !("detail" in (await panelOf("mapped_item.ifc"))), r.text);
  r = await call("action", "link_model", JSON.stringify({ path: IFC }));
  check("the same file linked again replaces it (still two links)", r.status === 200 && (await q("links")).length === 2);
  rmSync(VIEW);
  r = await call("action", "manage_links", JSON.stringify({ op: "reload", name: "frame2.bimbleview" }));
  check("reload of a file gone -> 400, the link kept", r.status === 400 && (await q("links")).length === 2, r.text);

  // Remove.
  r = await call("action", "manage_links", JSON.stringify({ op: "remove", name: "frame2.bimbleview" }));
  p = parseMesh((await mesh()).bytes);
  check("remove: 200, one link left in links and /mesh", r.status === 200 && (await q("links")).length === 1 && p.links.length === 1 &&
    p.links[0].name === "mapped_item.ifc", r.text);
  r = await call("action", "manage_links", JSON.stringify({ op: "remove", name: "frame2.bimbleview" }));
  check("remove again -> 400 no linked model", r.status === 400 && /no linked model/.test(r.text), r.text);
  r = await call("action", "manage_links", JSON.stringify({ op: "remove", name: "mapped_item.ifc" }));
  const m2 = await mesh();
  check("last link removed: /mesh is the single-model BMSH again", r.status === 200 && m2.bytes.equals(m0.bytes));

  // A new open drops the links (lib.rs:1668).
  await call("action", "link_model", JSON.stringify({ path: IFC }));
  r = await call("action", "open", JSON.stringify({ path: join(G, "frame.json"), discard: true }));
  check("open another model drops the links", r.status === 200 && (await q("links")).length === 0 &&
    (await mesh()).bytes.length === bmshSize((await mesh()).bytes, 0), r.text);
  // A read-only scene can take links too (mission 1: superpose files).
  await call("action", "open", JSON.stringify({ path: IFC, discard: true }));
  r = await call("action", "link_model", JSON.stringify({ path: join(G, "frame.json") }));
  p = parseMesh((await mesh()).bytes);
  check("an IFC open read-only takes a .bimble link (its scene)", r.status === 200 && p.links.length === 1 &&
    norev(p.main).equals(norev(alone.ifc)) && norev(p.links[0].bmsh).equals(norev(alone.frame)), r.text);
  await call("action", "close", JSON.stringify({ discard: true }));
  const en1 = await enabled();
  check("nothing open: link_model and manage_links off", en1.link_model === false && en1.manage_links === false, JSON.stringify(en1));
  r = await call("action", "link_model", JSON.stringify({ path: IFC }));
  check("link_model with nothing open -> 400 not enabled", r.status === 400 && /not enabled/.test(r.text), r.text);
  // ---- LNK1: the Links panel's rows, links kept in the .bimble, a moved link located (DEVIATIONS 29) ----
  {
    const work = join(tmp, "lnk1"), sub = join(work, "models"), out = join(work, "out");
    for (const d of [work, sub, out]) mkdirSync(d, { recursive: true });
    for (const n of ["a.ifc", "b.ifc", "c.ifc"]) copyFileSync(join(G, "ifc/frame.ifc"), join(sub, n));
    copyFileSync(join(G, "dxf/fixtures/r12.dxf"), join(work, "plan.dxf"));
    copyFileSync(join(G, "frame.json"), join(work, "host.json"));
    r = await call("action", "open", JSON.stringify({ path: join(work, "host.json"), discard: true }));
    for (const n of ["a.ifc", "b.ifc", "c.ifc"]) r = await call("action", "link_model", JSON.stringify({ path: join(sub, n) }));
    const ov = await q("open_views");
    const plan = ov.views.find((v) => v.type === "plan");
    await call("tab", "-", JSON.stringify({ op: "open", tab: { type: "view", id: plan.id } }));
    r = await call("action", "link_dxf", JSON.stringify({ path: join(work, "plan.dxf") }));
    check("LNK1: three IFC and a DXF linked", r.status === 200 && (await q("links")).length === 4, r.text);
    let lp = await q("links_panel");
    check("LNK1: links_panel lists the models (path, kind, missing false) and the reference (view, placement)",
      lp.models.length === 3 && lp.models.every((m) => m.kind === "ifc" && !m.missing && m.visible && m.path.startsWith(sub)) &&
      lp.references.length === 1 && lp.references[0].kind === "dxf" && lp.references[0].view === plan.id &&
      Array.isArray(lp.references[0].offset_mm) && typeof lp.references[0].rotation_deg === "number", JSON.stringify(lp));
    check("LNK1: query links stays Rust's shape (id, kind, name, visible)",
      (await q("links")).every((l) => JSON.stringify(Object.keys(l)) === JSON.stringify(["id", "kind", "name", "visible"])));
    await call("action", "manage_links", JSON.stringify({ op: "hide", name: "b.ifc" }));
    const st = await q("state");
    check("LNK1: links changed: the model is unsaved", st.unsaved === true, JSON.stringify(st));
    const saved = join(out, "coord.bimble");
    r = await call("action", "save_as", JSON.stringify({ path: saved }));
    check("LNK1: save_as", r.status === 200 && !(await q("state")).unsaved, r.text);
    r = await call("action", "open", JSON.stringify({ path: join(G, "frame.json"), discard: true }));
    r = await call("action", "open", JSON.stringify({ path: saved }));
    lp = await q("links_panel");
    check("LNK1: reopened: the three models are back, in order, b.ifc still hidden, the DXF in its view",
      r.status === 200 && lp.models.map((m) => `${m.name}:${m.visible}:${m.missing}`).join() === "a.ifc:true:false,b.ifc:false:false,c.ifc:true:false" &&
      lp.references.length === 1 && lp.references[0].name === "plan.dxf", r.text + JSON.stringify(lp));
    check("LNK1: reopened: not unsaved", (await q("state")).unsaved === false);
    // The text form says where: path as linked, relative from the saved file's folder.
    r = await call("action", "save_as", JSON.stringify({ path: join(out, "coord.json") }));
    const txt = JSON.parse(readFileSync(join(out, "coord.json"), "utf8"));
    const L = txt.model?.links ?? txt.links;
    check("LNK1: the file's links: name, path, relative (../models/a.ifc), hidden only when hidden",
      Array.isArray(L) && L.length === 3 && L[0].relative === "../models/a.ifc" && L[0].path === SL(join(sub, "a.ifc")) &&
      L[1].hidden === true && !("hidden" in L[0]), JSON.stringify(L));
    // The folder moves with the file: found by its relative path.
    const moved = join(tmp, "lnk1-moved");
    renameSync(work, moved);
    r = await call("action", "open", JSON.stringify({ path: join(moved, "out/coord.bimble"), discard: true }));
    lp = await q("links_panel");
    check("LNK1: the whole folder moved: found by the relative path", r.status === 200 && lp.models.length === 3 &&
      lp.models.every((m) => !m.missing && SL(m.path).startsWith(SL(join(moved, "models")))), JSON.stringify(lp));
    // One file moved away: kept as missing, located again.
    renameSync(join(moved, "models/a.ifc"), join(moved, "a-elsewhere.ifc"));
    r = await call("action", "open", JSON.stringify({ path: join(moved, "out/coord.bimble"), discard: true }));
    lp = await q("links_panel");
    const pm = parseMesh((await mesh()).bytes);
    check("LNK1: a link not found: kept as missing, drawn empty, the others there", r.status === 200 &&
      lp.models[0].missing === true && lp.models[0].name === "a.ifc" && !lp.models[1].missing && pm.links.length === 3 &&
      pm.links[0].visible === false && ids(pm.links[0].bmsh).length === 0, JSON.stringify(lp.models));
    r = await call("action", "manage_links", JSON.stringify({ op: "locate", name: "a.ifc", path: join(moved, "a-elsewhere.ifc") }));
    lp = await q("links_panel");
    check("LNK1: locate: linked from the new path, in its place", r.status === 200 && lp.models[0].name === "a-elsewhere.ifc" &&
      !lp.models[0].missing && (await q("state")).unsaved === true, r.text + JSON.stringify(lp.models));
    // A located link's element: selected, then Box to selection around it (ISS71 on a linked element).
    const lid = ids(parseMesh((await mesh()).bytes).links[0].bmsh)[0];
    r = await call("select", "-", JSON.stringify({ link: "a-elsewhere.ifc", ids: [lid] }));
    const bx = await call("action", "box_to_selection");
    const vis = await q("visibility");
    check("LNK1: a linked element selected, Box to selection turns the box on around it", r.status === 200 && bx.status === 200 &&
      vis.section_box?.on === true && vis.section_box.box.max[0] > vis.section_box.box.min[0], JSON.stringify(vis.section_box));
    r = await call("action", "manage_links", JSON.stringify({ op: "locate", name: "b.ifc" }));
    check("LNK1: locate without a path -> 400", r.status === 400 && /path/.test(r.text), r.text);
    // A links-only .bimble draws the links on paper (DEVIATIONS 29).
    await call("action", "new", JSON.stringify({ discard: true }));
    await call("action", "link_model", JSON.stringify({ path: join(moved, "models/b.ifc") }));
    const ov2 = await q("open_views"), p2 = ov2.views.find((v) => v.type === "plan");
    r = await call("query", "view_svg", JSON.stringify({ view: p2.id, bare: true }));
    check("LNK1: a links-only model: its plan draws the link's cut", r.status === 200 && (JSON.parse(r.text).svg.match(/<path/g) ?? []).length > 10,
      r.text.slice(0, 200));
    await call("action", "open", JSON.stringify({ path: join(G, "frame.json"), discard: true }));
  }
  // ---- end LNK1 ----
} catch (e) {
  check("no exception", false, e.stack ?? String(e));
} finally {
  for (const h of hosts) if (h.exitCode === null) h.kill("SIGKILL");
  rmSync(tmp, { recursive: true, force: true });
}
console.log(`${passed} passed, ${failed} failed`);
process.exit(failed ? 1 : 0);
