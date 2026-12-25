#version 450
#extension GL_GOOGLE_include_directive : require
// DrawParts (eg_side.h): a part's depth from any view.
layout(location = 0) in vec4 v_col;
layout(location = 1) in vec2 v_st;
layout(location = 3) flat in int v_draw;
layout(push_constant) uniform Pass {
    mat4 view;
    ivec4 test;         // x: 0 all, 1 only what has a smaller depth than `other`, 2 only what has a greater one
} pass;
layout(set = 0, binding = 3) uniform sampler2D other;
#include "eg_texture.glsl"

void main() {
    const bool covers = (d.side.w & 15) == 2;
    if ((d.mode.y & 1) != 0 || covers) {
        vec4 t;
        const float a = Textured(floor(v_col + 1.0 / 256.0), v_st, t).a;
        if (!Passes(a) || (covers && a < 64.0)) discard;
    }
    if (pass.test.x != 0) {
        const float there = texelFetch(other, ivec2(gl_FragCoord.xy), 0).x;
        if (pass.test.x == 1 ? gl_FragCoord.z >= there : gl_FragCoord.z <= there) discard;
    }
}
