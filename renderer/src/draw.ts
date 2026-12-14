// The small WebGL2 renderer of <bimble-renderer> (ADR 0090): a view file's elements, flat shaded with
// their edges, as the lab draws them (web-ui/src/glviewport.ts: the same palette, light, ambient
// share, field of view and edge colour; the camera's maths is the lab's own module, gl/nav.ts).
// What it leaves out is what a model in a page does not need: links, tiles, proxies, a section box,
// plans, tools, WebGPU. One state texel per element (colour, shown) as the lab's u_state: a
// selection or a hidden element is a texel written, never a buffer rebuilt.
//
// Geometry: the elements with their own mesh in one vertex buffer (the element's index per vertex);
// a shared shape once, drawn instanced with a placement and an element index per instance. A pick
// draws the element's index + 1 into an off-screen target, one pixel of it (a scissor), and reads
// it back: exact, and no triangles are kept in the page's memory after the upload.
import { clipPlanes, eyeOf } from "../../web-ui/src/gl/nav.ts";
import type { OrbitCam, V3 } from "./types.ts";
import type { ViewFile, ViewMesh } from "./viewfile.ts";

// Palette, sRGB, by material category (glviewport.ts CATEGORY_SRGB; bimble-core style.rs:302).
const CATEGORY_SRGB = [[214, 214, 210], [150, 170, 196], [226, 196, 150], [206, 150, 128], [236, 220, 120], [176, 160, 132], [176, 214, 226], [238, 238, 236]];
export const BACKGROUND_SRGB: Rgb = [247, 247, 245];
export const EDGE_SRGB: Rgb = [26, 26, 28];
export const SELECTION_SRGB: Rgb = [215, 172, 182];
export const FOV_Y = (35 * Math.PI) / 180;
export const HOME_YAW = (-55 * Math.PI) / 180, HOME_PITCH = (28 * Math.PI) / 180;
const STATE_W = 2048;

export type Rgb = [number, number, number];

const VS = `#version 300 es
layout(location=0) in vec3 a_pos;
layout(location=1) in uint a_el;
layout(location=2) in vec3 a_ix;
layout(location=3) in vec3 a_iy;
layout(location=4) in vec3 a_iz;
layout(location=5) in vec3 a_it;
uniform highp sampler2D u_state;
uniform mat4 u_mvp;
out vec3 v_pos;
out vec3 v_col;
flat out uint v_el;
void main() {
  vec4 st = texelFetch(u_state, ivec2(int(a_el & 2047u), int(a_el >> 11u)), 0);
  v_el = a_el;
  if (st.a < 0.5) { v_pos = vec3(0.0); v_col = vec3(0.0); gl_Position = vec4(2.0, 2.0, 2.0, 1.0); return; }
  vec3 p = a_ix * a_pos.x + a_iy * a_pos.y + a_iz * a_pos.z + a_it;
  v_pos = p;
  v_col = st.rgb;
  gl_Position = u_mvp * vec4(p, 1.0);
}`;
const FS = `#version 300 es
precision highp float;
in vec3 v_pos;
in vec3 v_col;
flat in uint v_el;
uniform int u_mode;
uniform vec3 u_light;
uniform vec3 u_edge;
out vec4 o;
vec3 to_linear(vec3 c) { return mix(c / 12.92, pow((c + 0.055) / 1.055, vec3(2.4)), step(vec3(0.04045), c)); }
vec3 to_srgb(vec3 c) { return mix(c * 12.92, 1.055 * pow(c, vec3(1.0 / 2.4)) - 0.055, step(vec3(0.0031308), c)); }
void main() {
  if (u_mode == 1) { o = vec4(u_edge, 1.0); return; }
  if (u_mode == 2) { uint k = v_el + 1u; o = vec4(float(k & 255u), float((k >> 8u) & 255u), float((k >> 16u) & 255u), float(k >> 24u)) / 255.0; return; }
  if (u_mode == 3) { vec4 e = fract(gl_FragCoord.z * vec4(1.0, 255.0, 65025.0, 16581375.0)); o = e - e.yzww * vec4(1.0 / 255.0, 1.0 / 255.0, 1.0 / 255.0, 0.0); return; }
  vec3 n = cross(dFdx(v_pos), dFdy(v_pos));
  float len2 = dot(n, n);
  float lambert = len2 > 1e-30 ? abs(dot(n, u_light)) * inversesqrt(len2) : 1.0;
  o = vec4(to_srgb(to_linear(v_col) * (0.62 + 0.38 * lambert)), 1.0);
}`;

// ---- column-major 4x4 matrices in f64 (glviewport.ts mul, lookAt, perspective) ----
type M4 = Float64Array;
const sub = (a: V3, b: V3): V3 => [a[0] - b[0], a[1] - b[1], a[2] - b[2]];
const dot = (a: V3, b: V3) => a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
const cross = (a: V3, b: V3): V3 => [a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]];
const norm = (a: V3): V3 => { const l = Math.hypot(a[0], a[1], a[2]) || 1; return [a[0] / l, a[1] / l, a[2] / l]; };
function mul(a: M4, b: M4): M4 {
  const o = new Float64Array(16);
  for (let c = 0; c < 4; c++)
    for (let r = 0; r < 4; r++) {
      let s = 0;
      for (let k = 0; k < 4; k++) s += a[k * 4 + r]! * b[c * 4 + k]!;
      o[c * 4 + r] = s;
    }
  return o;
}
function lookAt(eye: V3, target: V3, up: V3): M4 {
  const f = norm(sub(target, eye)), s = norm(cross(f, up)), v = cross(s, f);
  return new Float64Array([s[0], v[0], -f[0], 0, s[1], v[1], -f[1], 0, s[2], v[2], -f[2], 0, -dot(s, eye), -dot(v, eye), dot(f, eye), 1]);
}
function perspective(fovy: number, aspect: number, near: number, far: number): M4 {
  const f = 1 / Math.tan(fovy / 2), nf = 1 / (near - far);
  return new Float64Array([f / aspect, 0, 0, 0, 0, f, 0, 0, 0, 0, (far + near) * nf, -1, 0, 0, 2 * far * near * nf, 0]);
}
/** The inverse by Gauss-Jordan with partial pivoting, or null (singular). */
function invert(m: M4): M4 | null {
  const a = Array.from(m), inv = [1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1];
  for (let c = 0; c < 4; c++) {
    let p = c;
    for (let r = c + 1; r < 4; r++) if (Math.abs(a[c * 4 + r]!) > Math.abs(a[c * 4 + p]!)) p = r;
    if (Math.abs(a[c * 4 + p]!) < 1e-300) return null;
    for (let k = 0; k < 4; k++) {
      [a[k * 4 + c], a[k * 4 + p]] = [a[k * 4 + p]!, a[k * 4 + c]!];
      [inv[k * 4 + c], inv[k * 4 + p]] = [inv[k * 4 + p]!, inv[k * 4 + c]!];
    }
    const d = a[c * 4 + c]!;
    for (let k = 0; k < 4; k++) a[k * 4 + c] = a[k * 4 + c]! / d, inv[k * 4 + c] = inv[k * 4 + c]! / d;
    for (let r = 0; r < 4; r++) {
      if (r === c) continue;
      const f = a[c * 4 + r]!;
      for (let k = 0; k < 4; k++) a[k * 4 + r] = a[k * 4 + r]! - f * a[k * 4 + c]!, inv[k * 4 + r] = inv[k * 4 + r]! - f * inv[k * 4 + c]!;
    }
  }
  return new Float64Array(inv);
}
const apply = (m: M4, p: V3): [number, number, number, number] => [
  m[0]! * p[0] + m[4]! * p[1] + m[8]! * p[2] + m[12]!, m[1]! * p[0] + m[5]! * p[1] + m[9]! * p[2] + m[13]!,
  m[2]! * p[0] + m[6]! * p[1] + m[10]! * p[2] + m[14]!, m[3]! * p[0] + m[7]! * p[1] + m[11]! * p[2] + m[15]!,
];

export interface Box { lo: V3; hi: V3 }
const emptyBox = (): Box => ({ lo: [Infinity, Infinity, Infinity], hi: [-Infinity, -Infinity, -Infinity] });
function grow(b: Box, x: number, y: number, z: number) {
  if (!Number.isFinite(x + y + z)) return; // a coordinate that is not a number (the format allows it) frames nothing
  if (x < b.lo[0]) b.lo[0] = x; if (y < b.lo[1]) b.lo[1] = y; if (z < b.lo[2]) b.lo[2] = z;
  if (x > b.hi[0]) b.hi[0] = x; if (y > b.hi[1]) b.hi[1] = y; if (z > b.hi[2]) b.hi[2] = z;
}
function meshBox(m: ViewMesh): Box {
  const b = emptyBox(), p = m.pos;
  for (let i = 0; i < p.length; i += 3) grow(b, p[i]!, p[i + 1]!, p[i + 2]!);
  return b;
}
export const boxCenter = (b: Box): V3 => [(b.lo[0] + b.hi[0]) / 2, (b.lo[1] + b.hi[1]) / 2, (b.lo[2] + b.hi[2]) / 2];
export const boxRadius = (b: Box): number => Math.hypot(b.hi[0] - b.lo[0], b.hi[1] - b.lo[1], b.hi[2] - b.lo[2]) / 2;

interface ShapeDraw { i0: number; ni: number; e0: number; ne: number; first: number; count: number }

export class Renderer {
  readonly gl: WebGL2RenderingContext;
  cam: OrbitCam = { yaw: HOME_YAW, pitch: HOME_PITCH, distance: 10000, target: [0, 0, 0] };
  background: Rgb = BACKGROUND_SRGB;
  edge: Rgb = EDGE_SRGB;
  selection: Rgb = SELECTION_SRGB;
  edges = true;
  /** Frames drawn and picks made (a test reads them: nothing is drawn while nothing changes). */
  frames = 0;
  picks = 0;
  /** Per element: its box in scene coordinates (6 floats), or NaN when it has no geometry. */
  boxes = new Float32Array(0);
  box: Box = { lo: [0, 0, 0], hi: [0, 0, 0] };
  triangles = 0;
  private n = 0;
  private cats = new Uint8Array(0);
  private selected = new Uint8Array(0);
  private hidden = new Uint8Array(0);
  private state: Uint8Array = new Uint8Array(0);
  private prog: WebGLProgram;
  private u: Record<string, WebGLUniformLocation | null> = {};
  private tex: WebGLTexture;
  private own: { vao: WebGLVertexArrayObject; ni: number; evao: WebGLVertexArrayObject; nev: number } | null = null;
  private shapes: { vao: WebGLVertexArrayObject; evao: WebGLVertexArrayObject; inst: WebGLBuffer; draws: ShapeDraw[] } | null = null;
  private buffers: WebGLBuffer[] = [];
  private vaos: WebGLVertexArrayObject[] = [];
  private fbo: { fb: WebGLFramebuffer; col: WebGLTexture; depth: WebGLRenderbuffer; w: number; h: number } | null = null;

  constructor(canvas: HTMLCanvasElement) {
    const gl = canvas.getContext("webgl2", { antialias: true, alpha: false });
    if (!gl) throw new Error("WebGL2 is not available in this browser");
    this.gl = gl;
    const sh = (type: number, src: string) => {
      const s = gl.createShader(type)!;
      gl.shaderSource(s, src), gl.compileShader(s);
      if (!gl.getShaderParameter(s, gl.COMPILE_STATUS) && !gl.isContextLost()) throw new Error(`shader: ${gl.getShaderInfoLog(s)}`);
      return s;
    };
    const p = gl.createProgram()!;
    gl.attachShader(p, sh(gl.VERTEX_SHADER, VS)), gl.attachShader(p, sh(gl.FRAGMENT_SHADER, FS)), gl.linkProgram(p);
    if (!gl.getProgramParameter(p, gl.LINK_STATUS) && !gl.isContextLost()) throw new Error(`program: ${gl.getProgramInfoLog(p)}`);
    this.prog = p;
    for (const k of ["u_state", "u_mvp", "u_mode", "u_light", "u_edge"]) this.u[k] = gl.getUniformLocation(p, k);
    this.tex = gl.createTexture()!;
  }

  private buffer(target: number, data: ArrayBufferView): WebGLBuffer {
    const gl = this.gl, b = gl.createBuffer()!;
    gl.bindBuffer(target, b), gl.bufferData(target, data, gl.STATIC_DRAW);
    this.buffers.push(b);
    return b;
  }
  private vao(): WebGLVertexArrayObject {
    const v = this.gl.createVertexArray()!;
    this.vaos.push(v);
    return v;
  }

  /** Uploads a view file's geometry. The file's arrays are not kept. */
  load(f: ViewFile) {
    const gl = this.gl, n = f.elements.length;
    this.free();
    this.n = n;
    this.cats = new Uint8Array(n), this.selected = new Uint8Array(n), this.hidden = new Uint8Array(n);
    this.boxes = new Float32Array(6 * n).fill(NaN);
    const all = emptyBox();
    let tris = 0;
    // ---- the elements with their own mesh: one buffer ----
    let nv = 0, ni = 0, nev = 0;
    for (const e of f.elements) if (e.mesh) nv += e.mesh.pos.length / 3, ni += e.mesh.idx.length, nev += e.mesh.edges.length / 3;
    const pos = new Float32Array(3 * nv), el = new Uint32Array(nv), idx = new Uint32Array(ni), epos = new Float32Array(3 * nev), eel = new Uint32Array(nev);
    let v0 = 0, i0 = 0, e0 = 0;
    const shapeBox = f.shapes.map(meshBox);
    const count: number[] = f.shapes.map(() => 0);
    f.elements.forEach((e, k) => {
      this.cats[k] = e.category;
      let b: Box;
      if (e.mesh) {
        const m = e.mesh, mv = m.pos.length / 3;
        pos.set(m.pos, 3 * v0), el.fill(k, v0, v0 + mv);
        for (let i = 0; i < m.idx.length; i++) idx[i0 + i] = m.idx[i]! + v0;
        epos.set(m.edges, 3 * e0), eel.fill(k, e0, e0 + m.edges.length / 3);
        v0 += mv, i0 += m.idx.length, e0 += m.edges.length / 3, tris += m.idx.length / 3;
        b = meshBox(m);
      } else {
        count[e.shape] = count[e.shape]! + 1;
        tris += f.shapes[e.shape]!.idx.length / 3;
        const s = shapeBox[e.shape]!, p = e.placement!;
        b = emptyBox();
        for (let c = 0; c < 8; c++) {
          const x = c & 1 ? s.hi[0] : s.lo[0], y = c & 2 ? s.hi[1] : s.lo[1], z = c & 4 ? s.hi[2] : s.lo[2];
          grow(b, p[0]! * x + p[3]! * y + p[6]! * z + p[9]!, p[1]! * x + p[4]! * y + p[7]! * z + p[10]!, p[2]! * x + p[5]! * y + p[8]! * z + p[11]!);
        }
      }
      if (b.lo[0] <= b.hi[0]) {
        this.boxes.set([...b.lo, ...b.hi], 6 * k);
        grow(all, ...b.lo), grow(all, ...b.hi);
      }
    });
    this.box = all.lo[0] <= all.hi[0] ? all : { lo: [0, 0, 0], hi: [0, 0, 0] };
    this.triangles = tris;
    const attrs = (p: WebGLBuffer, e: WebGLBuffer) => {
      gl.bindBuffer(gl.ARRAY_BUFFER, p), gl.enableVertexAttribArray(0), gl.vertexAttribPointer(0, 3, gl.FLOAT, false, 0, 0);
      gl.bindBuffer(gl.ARRAY_BUFFER, e), gl.enableVertexAttribArray(1), gl.vertexAttribIPointer(1, 1, gl.UNSIGNED_INT, 0, 0);
    };
    this.own = null;
    if (nv) {
      const vao = this.vao();
      gl.bindVertexArray(vao);
      attrs(this.buffer(gl.ARRAY_BUFFER, pos), this.buffer(gl.ARRAY_BUFFER, el));
      this.buffer(gl.ELEMENT_ARRAY_BUFFER, idx); // (stays bound to the vertex array)
      const evao = this.vao();
      gl.bindVertexArray(evao);
      attrs(this.buffer(gl.ARRAY_BUFFER, epos), this.buffer(gl.ARRAY_BUFFER, eel));
      this.own = { vao, ni, evao, nev };
    }
    // ---- the shared shapes: each once, an instance per element that places it ----
    this.shapes = null;
    const placed = count.reduce((a, b) => a + b, 0);
    if (placed) {
      let sv = 0, si = 0, se = 0;
      for (const s of f.shapes) sv += s.pos.length / 3, si += s.idx.length, se += s.edges.length / 3;
      const spos = new Float32Array(3 * sv), sidx = new Uint32Array(si), sedge = new Float32Array(3 * se);
      const draws: ShapeDraw[] = [];
      let a = 0, b = 0, c = 0, first = 0;
      f.shapes.forEach((s, k) => {
        spos.set(s.pos, 3 * a);
        for (let i = 0; i < s.idx.length; i++) sidx[b + i] = s.idx[i]! + a;
        sedge.set(s.edges, 3 * c);
        draws.push({ i0: b, ni: s.idx.length, e0: c, ne: s.edges.length / 3, first, count: count[k]! });
        a += s.pos.length / 3, b += s.idx.length, c += s.edges.length / 3, first += count[k]!;
      });
      // an instance: the placement's four columns (12 floats) and the element's index, 52 bytes
      const inst = new ArrayBuffer(52 * placed), fv = new Float32Array(inst), uv = new Uint32Array(inst);
      const next = draws.map((d) => d.first);
      f.elements.forEach((e, k) => {
        if (e.mesh) return;
        const at = 13 * next[e.shape]!;
        next[e.shape] = next[e.shape]! + 1;
        fv.set(e.placement!, at), uv[at + 12] = k;
      });
      const ib = this.buffer(gl.ARRAY_BUFFER, new Uint8Array(inst));
      const vao = this.vao();
      gl.bindVertexArray(vao);
      gl.bindBuffer(gl.ARRAY_BUFFER, this.buffer(gl.ARRAY_BUFFER, spos)), gl.enableVertexAttribArray(0), gl.vertexAttribPointer(0, 3, gl.FLOAT, false, 0, 0);
      this.buffer(gl.ELEMENT_ARRAY_BUFFER, sidx);
      const evao = this.vao();
      gl.bindVertexArray(evao);
      gl.bindBuffer(gl.ARRAY_BUFFER, this.buffer(gl.ARRAY_BUFFER, sedge)), gl.enableVertexAttribArray(0), gl.vertexAttribPointer(0, 3, gl.FLOAT, false, 0, 0);
      for (const v of [vao, evao]) {
        gl.bindVertexArray(v);
        for (let l = 1; l <= 5; l++) gl.enableVertexAttribArray(l), gl.vertexAttribDivisor(l, 1);
      }
      this.shapes = { vao, evao, inst: ib, draws };
    }
    gl.bindVertexArray(null);
    // ---- the state texture ----
    const rows = Math.max(1, Math.ceil(n / STATE_W));
    this.state = new Uint8Array(4 * STATE_W * rows);
    gl.bindTexture(gl.TEXTURE_2D, this.tex);
    gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MIN_FILTER, gl.NEAREST), gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MAG_FILTER, gl.NEAREST);
    gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA8, STATE_W, rows, 0, gl.RGBA, gl.UNSIGNED_BYTE, null);
    this.writeState();
  }

  private writeState() {
    const gl = this.gl, s = this.state;
    for (let k = 0; k < this.n; k++) {
      const c = this.selected[k] ? this.selection : CATEGORY_SRGB[this.cats[k]!]!;
      s[4 * k] = c[0]!, s[4 * k + 1] = c[1]!, s[4 * k + 2] = c[2]!, s[4 * k + 3] = this.hidden[k] ? 0 : 255;
    }
    gl.bindTexture(gl.TEXTURE_2D, this.tex);
    gl.texSubImage2D(gl.TEXTURE_2D, 0, 0, 0, STATE_W, s.length / (4 * STATE_W), gl.RGBA, gl.UNSIGNED_BYTE, s);
  }
  /** The elements drawn in the selection colour, and the ones not drawn (indices). */
  setState(selected: Iterable<number>, hidden: Iterable<number>) {
    this.selected.fill(0), this.hidden.fill(0);
    for (const k of selected) this.selected[k] = 1;
    for (const k of hidden) this.hidden[k] = 1;
    this.writeState();
  }
  isHidden(k: number): boolean { return this.hidden[k] === 1; }

  /** The view-projection matrix for a target of w by h pixels. */
  matrix(w: number, h: number): M4 {
    const c = this.cam, eye = eyeOf(c), { near, far } = clipPlanes(c, boxCenter(this.box), boxRadius(this.box));
    return mul(perspective(FOV_Y, w / Math.max(1, h), near, far), lookAt(eye, c.target, [0, 0, 1]));
  }

  private pass(mode: number, mvp: M4) {
    const gl = this.gl;
    gl.useProgram(this.prog);
    gl.uniformMatrix4fv(this.u.u_mvp!, false, new Float32Array(mvp));
    gl.uniform1i(this.u.u_mode!, mode);
    gl.activeTexture(gl.TEXTURE0), gl.bindTexture(gl.TEXTURE_2D, this.tex), gl.uniform1i(this.u.u_state!, 0);
    const lines = mode === 1;
    if (this.own) {
      // a constant placement (the identity) for the merged buffer: generic attributes 2 to 5
      gl.vertexAttrib3f(2, 1, 0, 0), gl.vertexAttrib3f(3, 0, 1, 0), gl.vertexAttrib3f(4, 0, 0, 1), gl.vertexAttrib3f(5, 0, 0, 0);
      gl.bindVertexArray(lines ? this.own.evao : this.own.vao);
      if (lines) gl.drawArrays(gl.LINES, 0, this.own.nev);
      else gl.drawElements(gl.TRIANGLES, this.own.ni, gl.UNSIGNED_INT, 0);
    }
    if (this.shapes) {
      gl.bindVertexArray(lines ? this.shapes.evao : this.shapes.vao);
      gl.bindBuffer(gl.ARRAY_BUFFER, this.shapes.inst);
      for (const d of this.shapes.draws) {
        if (!d.count) continue;
        // WebGL2 has no base instance: the instance attributes start at this shape's first instance
        const at = 52 * d.first;
        for (let l = 0; l < 4; l++) gl.vertexAttribPointer(2 + l, 3, gl.FLOAT, false, 52, at + 12 * l);
        gl.vertexAttribIPointer(1, 1, gl.UNSIGNED_INT, 52, at + 48);
        if (lines) gl.drawArraysInstanced(gl.LINES, d.e0, d.ne, d.count);
        else gl.drawElementsInstanced(gl.TRIANGLES, d.ni, gl.UNSIGNED_INT, 4 * d.i0, d.count);
      }
    }
    gl.bindVertexArray(null);
  }

  /** One frame into the canvas. */
  draw() {
    const gl = this.gl, w = gl.drawingBufferWidth, h = gl.drawingBufferHeight;
    if (!w || !h || gl.isContextLost()) return;
    gl.bindFramebuffer(gl.FRAMEBUFFER, null);
    gl.viewport(0, 0, w, h), gl.disable(gl.SCISSOR_TEST);
    gl.clearColor(this.background[0] / 255, this.background[1] / 255, this.background[2] / 255, 1);
    gl.clear(gl.COLOR_BUFFER_BIT | gl.DEPTH_BUFFER_BIT);
    gl.enable(gl.DEPTH_TEST), gl.depthFunc(gl.LEQUAL);
    const c = this.cam, mvp = this.matrix(w, h), e = eyeOf(c);
    const to = norm(sub(e, c.target)), light = norm([to[0] - 0.3, to[1] - 0.2, to[2] + 0.9]); // glviewport.ts: the light follows the eye
    gl.useProgram(this.prog);
    gl.uniform3f(this.u.u_light!, light[0], light[1], light[2]);
    gl.uniform3f(this.u.u_edge!, this.edge[0] / 255, this.edge[1] / 255, this.edge[2] / 255);
    gl.enable(gl.POLYGON_OFFSET_FILL), gl.polygonOffset(1, 1); // the faces behind their own edges
    this.pass(0, mvp);
    gl.disable(gl.POLYGON_OFFSET_FILL);
    if (this.edges) this.pass(1, mvp);
    this.frames++;
  }

  /** The element under a pixel of the drawing buffer (x right, y down), or -1; with `point`, also
   *  where the ray meets it (scene mm). */
  pick(x: number, y: number, point = false): { element: number; point: V3 | null } {
    const gl = this.gl, w = gl.drawingBufferWidth, h = gl.drawingBufferHeight;
    const none = { element: -1, point: null };
    x = Math.floor(x), y = Math.floor(y);
    if (!w || !h || x < 0 || y < 0 || x >= w || y >= h || gl.isContextLost()) return none;
    if (!this.fbo || this.fbo.w !== w || this.fbo.h !== h) {
      if (this.fbo) gl.deleteFramebuffer(this.fbo.fb), gl.deleteTexture(this.fbo.col), gl.deleteRenderbuffer(this.fbo.depth);
      const fb = gl.createFramebuffer()!, col = gl.createTexture()!, depth = gl.createRenderbuffer()!;
      gl.bindTexture(gl.TEXTURE_2D, col), gl.texStorage2D(gl.TEXTURE_2D, 1, gl.RGBA8, w, h);
      gl.bindRenderbuffer(gl.RENDERBUFFER, depth), gl.renderbufferStorage(gl.RENDERBUFFER, gl.DEPTH_COMPONENT24, w, h);
      gl.bindFramebuffer(gl.FRAMEBUFFER, fb);
      gl.framebufferTexture2D(gl.FRAMEBUFFER, gl.COLOR_ATTACHMENT0, gl.TEXTURE_2D, col, 0);
      gl.framebufferRenderbuffer(gl.FRAMEBUFFER, gl.DEPTH_ATTACHMENT, gl.RENDERBUFFER, depth);
      this.fbo = { fb, col, depth, w, h };
    }
    const mvp = this.matrix(w, h), px = new Uint8Array(4), gy = h - 1 - y;
    gl.bindFramebuffer(gl.FRAMEBUFFER, this.fbo.fb);
    gl.viewport(0, 0, w, h), gl.enable(gl.SCISSOR_TEST), gl.scissor(x, gy, 1, 1);
    gl.enable(gl.DEPTH_TEST), gl.depthFunc(gl.LEQUAL), gl.disable(gl.POLYGON_OFFSET_FILL);
    const one = (mode: number) => {
      gl.clearColor(0, 0, 0, 0), gl.clear(gl.COLOR_BUFFER_BIT | gl.DEPTH_BUFFER_BIT);
      this.pass(mode, mvp);
      gl.readPixels(x, gy, 1, 1, gl.RGBA, gl.UNSIGNED_BYTE, px);
    };
    one(2);
    this.picks++;
    const k = px[0]! + px[1]! * 256 + px[2]! * 65536 + px[3]! * 16777216;
    let at: V3 | null = null;
    if (k && point) {
      one(3);
      const z = px[0]! / 255 + px[1]! / 65025 + px[2]! / 16581375 + px[3]! / 4228250625;
      const inv = invert(mvp);
      if (inv) {
        const q = apply(inv, [((x + 0.5) / w) * 2 - 1, ((gy + 0.5) / h) * 2 - 1, z * 2 - 1]);
        if (q[3]) at = [q[0] / q[3], q[1] / q[3], q[2] / q[3]];
      }
    }
    gl.disable(gl.SCISSOR_TEST), gl.bindFramebuffer(gl.FRAMEBUFFER, null);
    return k ? { element: k - 1, point: at } : none;
  }

  /** The ray through a pixel of the drawing buffer: its origin (the eye) and unit direction. */
  ray(x: number, y: number): { origin: V3; dir: V3 } {
    const gl = this.gl, w = gl.drawingBufferWidth, h = gl.drawingBufferHeight, inv = invert(this.matrix(w, h)), eye = eyeOf(this.cam);
    if (!inv) return { origin: eye, dir: norm(sub(this.cam.target, eye)) };
    const q = apply(inv, [(x / w) * 2 - 1, 1 - (y / h) * 2, 1]);
    return { origin: eye, dir: norm(sub([q[0] / q[3], q[1] / q[3], q[2] / q[3]], eye)) };
  }

  /** A scene point on the drawing buffer (pixels, y down), and whether it is in front of the eye. */
  project(p: V3): { x: number; y: number; front: boolean } {
    const gl = this.gl, w = gl.drawingBufferWidth, h = gl.drawingBufferHeight, q = apply(this.matrix(w, h), p);
    const k = q[3] || 1e-9;
    return { x: ((q[0] / k + 1) / 2) * w, y: ((1 - q[1] / k) / 2) * h, front: q[3] > 0 };
  }

  /** The camera that shows a box whole, with the angles kept. */
  fit(b: Box, w: number, h: number): OrbitCam {
    const r = Math.max(1, boxRadius(b)), half = Math.atan(Math.tan(FOV_Y / 2) * Math.min(1, w / Math.max(1, h)));
    return { ...this.cam, target: boxCenter(b), distance: (r / Math.sin(half)) * 1.05 };
  }

  private free() {
    const gl = this.gl;
    for (const b of this.buffers) gl.deleteBuffer(b);
    for (const v of this.vaos) gl.deleteVertexArray(v);
    this.buffers = [], this.vaos = [], this.own = null, this.shapes = null;
  }

  /** Frees the GPU's memory and the context (a browser keeps about 16 contexts a page). */
  dispose() {
    const gl = this.gl;
    this.free();
    if (this.fbo) gl.deleteFramebuffer(this.fbo.fb), gl.deleteTexture(this.fbo.col), gl.deleteRenderbuffer(this.fbo.depth);
    gl.deleteTexture(this.tex), gl.deleteProgram(this.prog);
    gl.getExtension("WEBGL_lose_context")?.loseContext();
  }
}
