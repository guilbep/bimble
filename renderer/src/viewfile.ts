// The .bimbleview reader in JavaScript (ADR 0090): the second reader of the format, beside the C one
// (ccore/src/viewfile.c read_raw, read_meta, read_elem; the mesh codec is ccore/src/meshcodec.c). The
// layout is docs/spec/bimbleview.md. A file is untrusted input: every length is checked against the
// bytes that are left, every index against what was read, the origin, elevations and placements are
// finite (a mesh's coordinates are not checked, as the specification says), text is valid UTF-8,
// the inflated size is bounded. A damaged file throws a ViewFileError and never allocates more than
// a small multiple of its own size. The checks and their order follow the C reader's
// (ccore/test/renderer_viewfile.mjs reads the golden files and damaged copies of them).
//
// Not read here: the edge normals (decoded and dropped: only a section cut needs them) and the
// appended sections of a link's cache (SRCE, PROP, PRPZ, HLOD): skipped, as the C reader skips a
// section it does not know.

export class ViewFileError extends Error {}

/** One mesh: positions (x y z, mm), triangle indices, edge segments (2 points, 6 floats each). */
export interface ViewMesh {
  pos: Float32Array;
  idx: Uint32Array;
  edges: Float32Array;
}

export interface ViewElement {
  globalId: string;
  name: string;
  ifcClass: string;
  storey: string;
  material: string;
  /** The material family's name ("Concrete", "Steel"...), and its index in FAMILIES (7: other). */
  family: string;
  category: number;
  /** Its own mesh in scene coordinates, or null when it places a shared shape. */
  mesh: ViewMesh | null;
  /** The shared shape's index, or -1. */
  shape: number;
  /** With a shape: the placement's columns x, y, z, t (12 floats). */
  placement: Float32Array | null;
}

export interface ViewStorey { name: string; elevation: number; id: string }

export interface ViewFile {
  /** The scene's origin in the model, mm: positions are relative to it. */
  origin: [number, number, number];
  storeys: ViewStorey[];
  warnings: string[];
  shapes: ViewMesh[];
  elements: ViewElement[];
  /** The header's size of the geometry: the triangles stored (a shared shape once) plus one for
   *  each element that places a shape (viewfile.c). */
  storedTriangles: number;
}

/** MaterialCategory::label(), in the palette's order (viewfile.c FAMILY). */
export const FAMILIES = ["Concrete", "Steel", "Timber", "Masonry", "Insulation", "Earth", "Glass", "Other"];

const MAX_SECTION = 2 ** 30; // viewfile.c MAX_SECTION
const MAX_EXPANSION = 64; // viewfile.c MAX_EXPANSION: a gzipped file inflates to at most 64 times its size
const STEP = 0.0625; // 1/16 mm (meshcodec.c STEP)
const utf8 = new TextDecoder("utf-8", { fatal: true });

const bad = (why: string): never => { throw new ViewFileError(`not a valid .bimbleview: ${why}`); };

class Rd {
  o: number;
  readonly end: number;
  readonly b: Uint8Array;
  readonly dv: DataView;
  constructor(b: Uint8Array, dv: DataView, o: number, end: number) { this.b = b, this.dv = dv, this.o = o, this.end = end; }
  get left(): number { return this.end - this.o; }
  take(n: number): number {
    if (n > this.end - this.o) bad("cut short");
    const at = this.o;
    this.o += n;
    return at;
  }
  byte(): number { return this.b[this.take(1)]!; }
  varint(): number {
    let v = 0, mul = 1;
    for (let i = 0; i < 10; i++) {
      const x = this.byte();
      v += (x & 0x7f) * mul;
      if (x < 0x80) return v <= Number.MAX_SAFE_INTEGER ? v : bad("number too large");
      mul *= 128;
    }
    return bad("varint too long");
  }
  zig(): number { const v = this.varint(); return v % 2 === 0 ? v / 2 : -(v + 1) / 2; }
  /** A count of things that take at least `min` bytes each: never more than the bytes left hold. */
  count(min: number): number {
    const n = this.varint();
    if (n * min > this.left) bad("count past the end");
    return n;
  }
  f32(): number {
    const v = this.dv.getFloat32(this.take(4), true);
    return Number.isFinite(v) ? v : bad("number not finite");
  }
  /** A mesh coordinate: any float (the format keeps a mesh raw when a coordinate is not finite). */
  coord(): number { return this.dv.getFloat32(this.take(4), true); }
  f64(): number {
    const v = this.dv.getFloat64(this.take(8), true);
    return Number.isFinite(v) ? v : bad("number not finite");
  }
  str(): string {
    const n = this.count(1), at = this.take(n);
    try { return utf8.decode(this.b.subarray(at, at + n)); } catch { return bad("text not UTF-8"); }
  }
  sub(n: number): Rd { const at = this.take(n); return new Rd(this.b, this.dv, at, at + n); }
}

/** One "BMG1" block (meshcodec.c cc_mesh_decode). */
function mesh(r: Rd): ViewMesh {
  const at = r.take(5), b = r.b;
  if (b[at] !== 0x42 || b[at + 1] !== 0x4d || b[at + 2] !== 0x47 || b[at + 3] !== 0x31) bad("mesh: not BMG1");
  const mode = b[at + 4]!;
  if (mode > 1) bad("mesh: unknown mode");
  const nv = r.varint(), ni = r.varint(), ne = r.varint(), nn = r.varint();
  if (nn > ne || ni % 3 !== 0) bad("mesh: counts");
  if (nv * (mode ? 3 : 12) + ni + 2 * ne + 2 * nn > r.left) bad("mesh: cut short");
  const pos = new Float32Array(3 * nv), idx = new Uint32Array(ni), edges = new Float32Array(6 * ne);
  const lo = [0, 0, 0];
  if (mode) for (let k = 0; k < 3; k++) lo[k] = r.coord();
  const point = (o: Float32Array, p: number, prev: number[]) => {
    for (let k = 0; k < 3; k++) {
      if (mode) {
        prev[k] = prev[k]! + r.zig();
        o[p + k] = Math.fround(lo[k]! + prev[k]! * STEP);
      } else o[p + k] = r.coord();
    }
  };
  const prev = [0, 0, 0];
  for (let i = 0; i < nv; i++) point(pos, 3 * i, prev);
  let last = 0;
  for (let i = 0; i < ni; i++) {
    last += r.zig();
    if (last < 0 || last >= nv) bad("mesh: index out of range");
    idx[i] = last;
  }
  let elast = 0;
  const eprev = [0, 0, 0];
  for (let e = 0; e < 2 * ne; e++) {
    const c = r.varint(), o = 3 * e;
    if (c === 1) { point(edges, o, eprev); continue; }
    if (c % 2) bad("mesh: edge code");
    const d = c / 2;
    elast += d % 2 === 0 ? d / 2 : -(d + 1) / 2;
    if (elast < 0 || elast >= nv) bad("mesh: edge vertex");
    edges[o] = pos[3 * elast]!, edges[o + 1] = pos[3 * elast + 1]!, edges[o + 2] = pos[3 * elast + 2]!;
  }
  const nt = r.varint();
  if (nt * 3 > r.left) bad("mesh: cut short");
  r.take(3 * nt);
  for (let i = 0; i < 2 * nn; i++) if (r.varint() >= nt) bad("mesh: normal");
  if (r.left) bad("mesh: bytes left in a block");
  return { pos, idx, edges };
}

/** Reads the raw (not gzipped) stream. */
export function readViewFile(bytes: Uint8Array): ViewFile {
  const dv = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength);
  const MAGIC = "BIMBLEVW";
  if (bytes.length < 12) bad("too short");
  for (let i = 0; i < 8; i++) if (bytes[i] !== MAGIC.charCodeAt(i)) bad("no BIMBLEVW at the start");
  const version = dv.getUint32(8, true);
  if (version !== 1) throw new ViewFileError(`.bimbleview version ${version}: this reader knows version 1`);
  const r = new Rd(bytes, dv, 12, bytes.length);
  const v: ViewFile = { origin: [0, 0, 0], storeys: [], warnings: [], shapes: [], elements: [], storedTriangles: 0 };
  let table: string[] | null = null, head = false, wantElements = 0, wantShapes = 0;
  while (r.left) {
    if (r.left < 12) bad("cut short");
    const k = r.take(4), kind = String.fromCharCode(bytes[k]!, bytes[k + 1]!, bytes[k + 2]!, bytes[k + 3]!);
    const lo32 = dv.getUint32(r.take(4), true), hi32 = dv.getUint32(r.take(4), true);
    if (hi32 !== 0 || lo32 > MAX_SECTION) bad("section too large");
    const s = r.sub(lo32);
    if (kind === "HEAD" && !head) {
      wantElements = s.varint(), wantShapes = s.varint(), v.storedTriangles = s.varint();
      v.origin = [s.f64(), s.f64(), s.f64()];
      head = true;
    } else if (!head) bad("no header first");
    else if (kind === "META" && !table) {
      const t: string[] = [];
      for (let n = s.count(1); n > 0; n--) t.push(s.str());
      for (let n = s.count(10); n > 0; n--) v.storeys.push({ name: s.str(), elevation: s.f64(), id: s.str() });
      for (let n = s.count(33); n > 0; n--) { s.str(); s.f64(); s.f64(); s.f64(); s.f64(); } // grid axes: plans only
      for (let n = s.count(9); n > 0; n--) { s.str(); s.f64(); } // densities: quantities only
      for (let n = s.count(1); n > 0; n--) v.warnings.push(s.str());
      table = t;
    } else if (kind === "ELEM") {
      if (!table) bad("elements before the string table");
      const names = table!;
      for (let n = s.count(1); n > 0; n--) v.shapes.push(mesh(s.sub(s.varint())));
      for (let n = s.count(7); n > 0; n--) {
        const globalId = s.str(), name = s.str(), t: string[] = [];
        for (let j = 0; j < 4; j++) {
          const i = s.varint();
          t.push(i < names.length ? names[i]! : bad("name index"));
        }
        const family = t[3]!, cat = FAMILIES.indexOf(family);
        const el: ViewElement = { globalId, name, ifcClass: t[0]!, storey: t[1]!, material: t[2]!, family, category: cat < 0 ? 7 : cat, mesh: null, shape: -1, placement: null };
        const geometry = s.byte();
        if (geometry === 0) el.mesh = mesh(s.sub(s.varint()));
        else if (geometry === 1) {
          el.shape = s.varint();
          if (el.shape >= v.shapes.length) bad("shape index");
          const p = new Float32Array(12);
          for (let j = 0; j < 12; j++) p[j] = s.f32();
          el.placement = p;
        } else bad("geometry kind");
        v.elements.push(el);
      }
    } else if (kind === "GEOR") {
      s.str();
    } else if (kind === "HEAD" || kind === "META") bad("section repeated");
    else continue; // a later addition, or a link cache's own sections: skipped
    if (s.left) bad("bytes left in a section");
  }
  if (!head) bad("no header");
  if (wantElements !== v.elements.length || wantShapes !== v.shapes.length) bad("cut short");
  return v;
}

/** Inflates a gzipped file with the platform's own inflater, bounded as the C reader bounds it. */
export async function inflate(bytes: Uint8Array, maxBytes = 2 ** 30): Promise<Uint8Array> {
  const limit = Math.min(maxBytes, bytes.length * MAX_EXPANSION);
  const stream = new Blob([bytes as BlobPart]).stream().pipeThrough(new DecompressionStream("gzip"));
  const parts: Uint8Array[] = [];
  let n = 0;
  const reader = stream.getReader();
  try {
    for (;;) {
      const { done, value } = await reader.read();
      if (done) break;
      n += value.length;
      if (n > limit) { await reader.cancel(); bad("inflates to too much"); }
      parts.push(value);
    }
  } catch (e) {
    if (e instanceof ViewFileError) throw e;
    bad("gzip stream damaged");
  }
  const out = new Uint8Array(n);
  let o = 0;
  for (const p of parts) out.set(p, o), o += p.length;
  return out;
}

/** A .bimbleview as written (gzipped) or raw. */
export async function openViewFile(bytes: Uint8Array, maxBytes?: number): Promise<ViewFile> {
  const gz = bytes.length >= 2 && bytes[0] === 0x1f && bytes[1] === 0x8b;
  return readViewFile(gz ? await inflate(bytes, maxBytes) : bytes);
}
