#version 450
#extension GL_GOOGLE_include_directive : require
// eg_book.cpp: an enemy's parts in their own colours, from any view (eg_view.vert), for the enemy book's turning picture.
layout(location = 0) in vec4 v_col;
layout(location = 1) in vec2 v_st;
layout(location = 3) flat in int v_draw;
layout(push_constant) uniform Pass {
    mat4 view;
    ivec4 test;
} pass;
layout(location = 0) out vec4 o_col;
#include "eg_texture.glsl"

void main() {
    vec4 t;
    const vec4 c = Textured(floor(v_col + 1.0 / 256.0), v_st, t);
    const vec3 rgb = min(c.rgb / 255.0, vec3(1.0));
    if (!Passes(c.a)) discard;
    if (pass.test.x == 1) {         // the see-through parts, over the solid ones: their alpha (the GS's 128 is whole), premultiplied
        const float a = clamp(c.a / 128.0, 0.0, 1.0);
        if (a <= 0.0) discard;
        o_col = vec4(rgb * a, a);
        return;
    }
    if ((d.side.w & 15) == 2 && c.a < 64.0) discard;        // (2: blended, but it covers what is behind it, as eg_depth.frag)
    o_col = vec4(rgb, 1.0);
}
