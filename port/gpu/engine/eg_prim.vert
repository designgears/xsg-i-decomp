#version 450
// A prim out of the game's packets: on the screen already.
layout(location = 0) in vec4 a_p;      // pixels of the buffer, z / 2^24, fog
layout(location = 1) in vec3 a_st;     // S, T, Q; 1 = the texture's size
layout(location = 2) in uvec4 a_c;

layout(push_constant) uniform Pass {
    vec4 target;        // what of the buffer is at the left and top edge, 1 / its size, in the GS's pixels
} pass;

layout(location = 0) out vec4 v_col;
layout(location = 1) out vec3 v_st;
layout(location = 2) out float v_fog;
layout(location = 3) flat out int v_draw;

void main() {
    v_draw = gl_InstanceIndex;
    v_col = vec4(a_c);
    v_st = a_st;
    v_fog = a_p.w;
    gl_Position = vec4((a_p.xy - pass.target.xy) * pass.target.zw * 2.0 - 1.0, clamp(a_p.z, 0.0, 1.0), 1.0);
}
