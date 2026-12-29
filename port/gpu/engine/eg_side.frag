#version 450
#extension GL_GOOGLE_include_directive : require
// What a pixel's surface is, beside its colour (RENDER2.md A4; eg_side.h): for light, motion and picking.
layout(location = 0) in vec4 v_col;
layout(location = 1) in vec2 v_st;
layout(location = 2) in float v_fog;
layout(location = 3) flat in int v_draw;
layout(location = 4) flat in int v_gone;
layout(location = 5) in float v_out;
layout(location = 7) in vec3 v_normal;      // of the world
layout(location = 8) in vec3 v_eye;         // to the camera
layout(location = 9) in vec3 v_is;          // the place on the screen in the GS's pixels, times z
layout(location = 10) in vec3 v_was;        // the same in the last picture; z 0: it was not there
layout(location = 11) in vec2 v_share;
layout(location = 12) in vec2 v_mid;
layout(push_constant) uniform Pass {
    vec4 target;
    vec4 size;          // xy: pixels of ours for one of the GS's
} pass;
layout(location = 0) out vec4 o_base;
layout(location = 1) out vec2 o_normal;
layout(location = 2) out vec2 o_motion;
layout(location = 3) out uint o_object;
layout(location = 4) out vec2 o_share;
#include "eg_texture.glsl"
#include "eg_beside.glsl"
#ifdef MAPS
#include "eg_maps.glsl"
#endif

vec2 Octahedron(vec3 n) {
    n /= abs(n.x) + abs(n.y) + abs(n.z);
    return n.z >= 0.0 ? n.xy : (1.0 - abs(n.yx)) * mix(vec2(-1.0), vec2(1.0), greaterThanEqual(n.xy, vec2(0.0)));
}

void main() {
    const int side = d.mode.x >> 8 & 3, kind = d.side.w & 15, flags = d.side.w >> 4 & 15;
    const bool gone = v_out > 0.0 && (d.mode.x >> 10 & 1) == 0 && ((d.mode.x & 8192) == 0 || abs(v_mid.x) < 256.0 * v_mid.y || SeenIn43()) || v_gone != 0 || (d.mode.x & 16384) != 0 && abs(v_mid.x) < 256.0 * v_mid.y || (side != 0 && gl_FrontFacing == (side == 1));   // (eg_part.frag)
    const vec3 flat_ = cross(dFdx(v_eye), dFdy(v_eye));
#ifdef MAPS
    const vec3 tilted = Tilted(dot(v_normal, v_normal) > 0.0 ? normalize(v_normal) : normalize(flat_), -v_eye, v_st);     // (v_eye: to the camera)
#endif
    vec4 t;
    const vec4 c = Textured(floor(v_col + 1.0 / 256.0), v_st, t);
    if (gone || !Passes(c.a) || (kind == 2 && c.a < 64.0)) discard;     // (2: blended, but it covers what is behind it: the figures' hair)
    o_base = vec4(t.rgb, float(d.side.w & 255 | (d.side.w >> 11 & 1) << 3)) / 255.0;     // (bit 8 of the class: metal, eg_draw.h kMetal)
    vec3 n = dot(v_normal, v_normal) > 0.0 ? normalize(v_normal) : normalize(flat_);
    if (dot(n, v_eye) < 0.0) n = -n;                            // rooms are seen from either side
#ifdef MAPS
    n = normalize(dot(n, tilted) < 0.0 ? -tilted : tilted);
#endif
    o_normal = Octahedron(n);
    o_motion = v_was.z > 0.0 ? (v_was.xy / v_was.z - v_is.xy / v_is.z) * pass.size.xy : vec2(uintBitsToFloat(0x7fc00000u));
    o_object = uint(d.side.w) >> 16;
    o_share = (flags & 1) != 0 || kind == 7 ? vec2(0.0) : v_share * ((d.mode.x & 16) != 0 ? clamp(v_fog / 255.0, 0.0, 1.0) : 1.0);
}
