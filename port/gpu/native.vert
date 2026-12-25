#version 450
// Native renderer, set-0 strip (VU1 loop 0x0c18): port/docs/NATIVE_RENDERER.md.
// The same per-vertex math as port/render/vu1_ref/vu1_set0.c strip_loop, in
// IEEE floats instead of VU floats.
layout(location = 0) in vec4 a_p;      // xyz, w = S
layout(location = 1) in vec4 a_c;      // RGBA 0..255 (after ITOF)
layout(location = 2) in float a_t;     // T
layout(location = 3) in vec3 a_pp;     // previous frame's position (xyz; morph applied)

struct Geo {
    vec4 m[4];          // qw 962-965: clip = m0*x + m1*y + m2*z + m3
    vec4 scale;         // 966
    vec4 offset;        // 967
    vec4 cscale;        // vf24
    vec4 uv;            // 972
    vec4 fog;           // 1007: min, max, bias, scale
    vec4 mprev[4];      // previous frame's qw 962-965 (motion vectors)
    vec4 prev;          // x: 1 = has previous
};
// One per draw (its first instance).  x: its GS state (native.frag), y: its constants, z: the number of its first
// vertex, w: the object id for the mouse's picking and outlines (+ 0x8000: casts a real shadow), set-2 pass << 16,
// 0x40000 = a screen-space batch
layout(std430, set = 0, binding = 0) readonly buffer Rows { uvec4 row[]; };
layout(std430, set = 0, binding = 5) readonly buffer Geos { Geo geo[]; };
#define b geo[row[gl_InstanceIndex].y]
layout(push_constant) uniform Pass {
    vec4 target;        // x: XYOFFSET.x/16, y: XYOFFSET.y/16, z: 1/width, w: 1/height (GS pixels)
    float zscale;       // GS Z -> depth (1/2^24)
    float scale;        // high-res pixels per GS pixel
#ifdef MID
    float t;            // between the older game picture (0) and the newer
#endif
} pass;
#ifdef MID
// An in-between picture (native.cpp Between): b.m is for its time already.  Per draw: how far from its vertices the older
// picture's lie, or that there are none to blend with, or that only the older (kLoneA) or the newer has it at all.
layout(std430, set = 0, binding = 8) readonly buffer Olds { int old[]; };
layout(std430, set = 0, binding = 9) readonly buffer Arena { float arena[]; };
const int kLoneA = -2147483647, kLoneB = -2147483646;   // (-2147483648: none)
layout(location = 9) out vec4 v_other;                   // x, y, w where the other picture's camera has it, z != 0: it is alone
#endif
#ifdef SKY
#define SKY_VERTEX
#include "native_sky.glsl"
#endif

layout(location = 0) out vec4 v_col;
layout(location = 1) out vec2 v_st;
layout(location = 2) out float v_fog;
layout(location = 3) out vec4 v_cur;
layout(location = 4) out vec4 v_prev;
layout(location = 8) flat out uvec4 v_row;

#ifdef MID
// A GS vertex of a game picture where the camera in between has it, m: from the one's clip space into the other's.
vec4 Seen(vec3 scr, vec4 m0, vec4 m1, vec4 m2, vec4 m3) {
    const vec3 n = (scr - b.offset.xyz) / b.scale.xyz;
    const vec4 c = m0 * n.x + m1 * n.y + m2 * n.z + m3;
    return c.w > 1e-6 ? vec4(b.offset.xyz + c.xyz / c.w * b.scale.xyz, c.w) : vec4(scr, 1.0);
}
#endif

void main() {
    v_row = row[gl_InstanceIndex];
    // A screen-space batch (GPU_NATIVE_SCREEN, a program without a native form): the GS vertex
    // itself, with w = 1/Q so S/Q and T/Q interpolate as the GS's STQ does.
    // (a_p = GS X, Y, Z, S/Q; a_pp.x = 1/Q, .y = fog)
    const bool scrm = (v_row.w & 0x40000u) != 0u;
    vec3 p = a_p.xyz, pp = a_pp;
#ifdef MID
    const int o = old[gl_InstanceIndex];
    if (scrm) {
        vec4 s = Seen(p, b.m[0], b.m[1], b.m[2], b.m[3]);
        s.w *= pp.x;
        if (o > kLoneB) {
            const int at = (gl_VertexIndex + o) * 12;
            vec4 s0 = Seen(vec3(arena[at], arena[at + 1], arena[at + 2]), b.mprev[0], b.mprev[1], b.mprev[2], b.mprev[3]);
            s0.w *= arena[at + 9];
            if (distance(s0.xy, s.xy) < 64.0) s = mix(s0, s, pass.t);
        }
        p = s.xyz;
        pp.x = s.w;
    } else if (o > kLoneB) {
        const int at = (gl_VertexIndex + o) * 12;
        p = mix(vec3(arena[at], arena[at + 1], arena[at + 2]), p, pass.t);
    }
#endif
    vec4 clip = scrm ? vec4(p * pp.x, pp.x) : b.m[0] * p.x + b.m[1] * p.y + b.m[2] * p.z + b.m[3];
#ifdef SKY
    if (!scrm) clip += sky.move;
#endif
    float q = 1.0 / clip.w;
    v_st = vec2(a_p.w + b.uv.x, a_t + b.uv.y);           // S/Q, T/Q: interpolated perspective-correct
    // ftoi0(min(C*vf24, 255)), of which the GS takes the low 8 bits: a colour below 0 wraps (ev1430)
    v_col = vec4(ivec4(clamp(a_c * b.cscale, vec4(-2147483000.0), vec4(255.0))) & 255);
    v_fog = scrm ? pp.y : floor(clamp(b.fog.z + b.fog.w * q, b.fog.x, b.fog.y));
    vec3 scr = scrm ? p : b.offset.xyz + clip.xyz * q * b.scale.xyz;  // GS X/Y (pixels incl. offset), Z
    // The VU writes XYZF2 as ftoi4 (12.4 fixed point, truncated) and the GS
    // rasterises from that.  Snapping here makes vertices that two batches share
    // (computed with different part matrices) land on the same point, so no
    // cracks open between them at high resolution.
    scr.xy = trunc(scr.xy * 16.0) / 16.0;
    // GS samples a pixel at its integer corner, Vulkan at its centre: +0.5.
    vec2 px = scr.xy - pass.target.xy + 0.5;
    vec2 ndc = px * pass.target.zw * 2.0 - 1.0;
    float depth = clamp(floor(scr.z) * pass.zscale, 0.0, 1.0);
#ifdef SKY
    if (sky.look.z > 0.0) depth = min(depth, sky.look.z);
#endif
    float w = clip.w;
    gl_Position = vec4(ndc * w, depth * w, w);
#ifdef MID
    v_cur = v_prev = clip;
    v_other = vec4(0.0);
    if (!scrm && (o == kLoneA || o == kLoneB)) {
        const vec4 c = b.mprev[0] * p.x + b.mprev[1] * p.y + b.mprev[2] * p.z + b.mprev[3];
        const vec2 s = (b.offset.xy - pass.target.xy + 0.5) * c.w + c.xy * b.scale.xy;
        v_other = vec4(s * pass.target.zw * 2.0 - c.w, o == kLoneB ? 1.0 : -1.0, c.w);
    }
#else
    // Motion vectors: current minus previous clip position (no jitter anywhere).
    v_cur = clip;
    v_prev = b.prev.x != 0.0 ? b.mprev[0] * pp.x + b.mprev[1] * pp.y + b.mprev[2] * pp.z + b.mprev[3] : clip;
#endif
}
