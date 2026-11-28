#version 450
// A fullscreen triangle. WINAPP: no varying (its one fragment shader reads gl_FragCoord only): an output the next stage
// does not read moves SV_Position to another register in Direct3D 12's signatures, which then refuses to link them.
void main() {
    vec2 p = vec2((gl_VertexIndex << 1) & 2, gl_VertexIndex & 2);
    gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0);
}
