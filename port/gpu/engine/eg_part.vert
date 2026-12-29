#version 450
#extension GL_GOOGLE_include_directive : require
// A part of a model: what the VU1 programs of the model library do with a vertex (VU1_PROGRAMS.md), written from our references
// (port/render/vu1_ref).  The constants are the programs' own, by their quadword in VU1 memory.
layout(location = 0) in vec4 a_p;      // xyz, w = S
layout(location = 1) in vec4 a_n;      // normal, w = T
layout(location = 2) in vec4 a_c;      // colour, 128 = 1.0
layout(location = 3) in uvec4 a_b;     // bones: quadwords of VU1 memory ("blend 8": two of them and two weights); strips: normal's number, that of the batch
layout(location = 4) in vec4 a_w;      // weights; without bones: the triangle's normal, for the facing test

layout(std430, set = 0, binding = 0) readonly buffer Quads { vec4 quad[]; };   // EG_NORMALS; then each part's 962..1023, its matrices (732 and on; programs with bones only)
struct Draw {
    ivec4 at;           // quadword 962 and 732 in quad[], the program (group | variant << 4 | strip << 8 | face << 12 | style << 16), changed constants or -1
    ivec4 mode, wrap, region, window;   // eg_part.frag
    vec4 fogcol, pic;
    ivec4 side;
};
layout(std430, set = 0, binding = 1) readonly buffer Draws { Draw draw[]; };
#define d draw[gl_InstanceIndex]
// SIDE: what a surface is, beside its colour (eg_side.frag); VIEW: from any view, for its depth (eg_depth.frag)
layout(push_constant) uniform Pass {
#ifdef VIEW
    mat4 view;          // world -> clip
    ivec4 test;
#else
    vec4 target;        // XYOFFSET in pixels less half a pixel of ours, 1 / the picture in GS pixels
#endif
} pass;

#ifdef SKY
#define SKY_VERTEX
#include "../sky.glsl"
layout(location = 8) out vec4 v_clip;
#endif

#if defined(SIDE) || defined(VIEW)
#define STRAIGHT
#else
#define STRAIGHT noperspective
#endif
// The GS goes in a straight line across the screen with colour and fog (RENDER2.md A7, exact)
layout(location = 0) STRAIGHT out vec4 v_col;
layout(location = 1) out vec2 v_st;
layout(location = 2) STRAIGHT out float v_fog;
layout(location = 3) flat out int v_draw;
layout(location = 5) out float v_out;       // above 0: a corner of the triangle is beyond what the VU lets through (its CLIP)
layout(location = 6) out vec4 v_flat;       // the colour straight across the surface, for a triangle that is cut
layout(location = 12) out vec2 v_mid;       // GS pixels from the middle of the picture, times w; and w (eg_part.frag)
layout(location = 13) out vec4 v_corner[3];  // the triangle's corners, for eg_beside.glsl
#ifdef SIDE
layout(location = 7) out vec3 v_normal;
layout(location = 8) out vec3 v_eye;
layout(location = 9) out vec3 v_is;
layout(location = 10) out vec3 v_was;
layout(location = 11) out vec2 v_share;
#endif
layout(location = 4) flat out int v_gone;   // the facing test by vertex: of a triangle's first vertex here, the last of its strip
#ifdef MAPS
layout(location = 7) out vec3 v_mnrm;       // the normal it is lit by and where it lies, in the lights' space (eg_part.frag MAPS)
layout(location = 8) out vec3 v_mpos;
layout(location = 9) flat out int v_lit;    // lit by the three lights here, not painted
#ifdef KIND
layout(location = 10) out vec4 v_tint;      // the vertex's colour, 1.0 = white; w: how far its normal looks up on the model at rest
layout(location = 11) out vec3 v_more;      // point lights
#endif
#endif

vec4 K(int q) { return quad[d.at.x + q - 962]; }
// Quadwords a batch header has changed (MeshChange.q: 968's colour, 969, 970, 1008.x)
vec4 Changed(int k, vec4 v) { return d.at.w >= 0 ? quad[d.at.w + k] : v; }

const float VMAX = 3.4028235e38;            // the VU's floats end there: bones the game hides are parked at it
vec3 S(vec3 v) { return clamp(v, vec3(-VMAX), vec3(VMAX)); }
vec4 S(vec4 v) { return clamp(v, vec4(-VMAX), vec4(VMAX)); }

int g_joints, g_last;                       // where the matrices lie in quad[], and the last quadword one may begin at
void Bone(uint a, float w, inout vec3 pos, inout vec3 nrm) {
    const int i = int(a & 0x3ffu) - 732;
    if (i < 0 || i > g_last || w == 0.0) return;
    const vec4 m0 = quad[g_joints + i], m1 = quad[g_joints + i + 1], m2 = quad[g_joints + i + 2], m3 = quad[g_joints + i + 3];
    pos = S(pos + S(w * S(S(S(S(m0.xyz * a_p.x) + S(m1.xyz * a_p.y)) + S(m2.xyz * a_p.z)) + m3.xyz)));
    nrm = S(nrm + S(w * S(S(S(m0.xyz * a_n.x) + S(m1.xyz * a_n.y)) + S(m2.xyz * a_n.z))));
}
// eg_program.h
const int kPoints = 1, kProjected = 2, kScreen = 4, kPalette = 8, kFlat = 16, kShadow = 32, kSet4 = 64;

// Three point lights (set 5's subroutine 0x05b0, set 4's 0x0658): positions by columns, the third's again as a row
vec3 Points(vec3 pos, vec3 nrm) {
    const vec3 x = K(1013).xyz - pos.x, y = K(1014).xyz - pos.y, z = K(1015).xyz - pos.z;
    const vec3 f = max(x * nrm.x + y * nrm.y + z * nrm.z, vec3(0.0)) / max(x * x + y * y + z * z, vec3(1e-30));
    return K(1001).xyz * f.x + K(1002).xyz * f.y + K(1003).xyz * f.z;
}
vec3 L3(vec3 v) { return K(973).xyz * v.x + K(974).xyz * v.y + K(975).xyz * v.z; }
vec3 C3(vec3 v) { return K(977).xyz * v.x + K(978).xyz * v.y + K(979).xyz * v.z; }

void Skin(int group, bool own, out vec3 pos, out vec3 nrm) {
    pos = nrm = vec3(0.0);
    if (group == 0) {
        uint bone = a_b.x & 0xffffu;
        for (int k = 0; k < 4; ++k) {
            Bone(bone, a_w[k], pos, nrm);
            bone = a_b[(k + 1) & 3] & 0xffffu;
            if (bone == 0u) break;
        }
    } else if (group == 1) {
        Bone(a_b.x & 0xffffu, 1.0, pos, nrm);
    } else {
        Bone(a_b.x & 0xffffu, uintBitsToFloat(a_b.z), pos, nrm);
        if (group == 2 || (a_b.y & 0xffffu) != 0u) Bone(a_b.y & 0xffffu, uintBitsToFloat(a_b.w), pos, nrm);
    }
    const float mirror = K(1017).z;
    if (own && (floatBitsToUint(mirror) & 0xffffu) != 0u) pos.y = mirror - pos.y;
}

void main() {
    v_draw = gl_InstanceIndex;
    v_gone = 0;
#ifdef MAPS
    v_lit = 0;
#endif
    const int group = d.at.z & 15, variant = d.at.z >> 4 & 15, strip = d.at.z >> 8 & 15, face = d.at.z >> 12 & 3, style = d.at.z >> 16;
    const bool own = (style & (kProjected | kScreen | kFlat)) == 0;     // the figures' and rooms' programs, not the shadows'
    vec3 pos = a_p.xyz, nrm = a_n.xyz;
    g_joints = d.at.y, g_last = 226;
    if (group < 4) Skin(group, own, pos, nrm);
    if ((style & kPalette) != 0) nrm = quad[((style & kShadow) != 0 ? a_b.y : a_b.x) & 127u].xyz;
    vec3 points = (style & kPoints) != 0 && group >= 4 ? Points(pos, nrm) : vec3(0.0);
    if (own && (group == 4 && variant != 0 || group < 4))
        if ((floatBitsToUint(K(1008).z) & 0xffffu) != 0u && dot(nrm, nrm) > 0.0) nrm *= inversesqrt(dot(nrm, nrm));
    if ((style & kPoints) != 0 && group < 4) points = Points(pos, nrm);
    vec4 clip = S(S(S(S(K(962) * pos.x) + S(K(963) * pos.y)) + S(K(964) * pos.z)) + K(965));
#ifdef SKY
    clip += sky.move;
    v_clip = clip;
#endif
    float q = 1.0 / clip.w;
    if (abs(q) < 1.1754944e-38) q = 0.0;

    vec2 st = vec2(a_p.w, a_n.w) + K(972).xy;
    vec4 col;
    if (face != 0 && group == 5) v_gone = int((dot(K(976).xyz - pos, a_n.xyz) < 0.0) == (face == 2));
    if ((style & kFlat) != 0) {             // a figure's outline: set 6 one value, set 1 what its register has left
        col = (style & kScreen) != 0 ? vec4(vec3(floatBitsToUint(K(971)).xyz & 255u), 110.0) : vec4(floor(K(980).w));
    } else if ((style & kProjected) != 0) { // a texture thrown onto the part from a light: set 3
        const int w = d.at.y;               // model -> world
        const vec3 world = group < 4 ? pos : quad[w].xyz * pos.x + quad[w + 1].xyz * pos.y + quad[w + 2].xyz * pos.z + quad[w + 3].xyz;
        const vec2 p = K(1004).xy * world.x + K(1005).xy * world.y + K(1006).xy * world.z + K(1007).xy;
        st = p * K(969).yw + K(969).xz;
        if ((style & kShadow) != 0) nrm = quad[w].xyz * nrm.x + quad[w + 1].xyz * nrm.y + quad[w + 2].xyz * nrm.z;
        vec3 lit = C3(max(L3(nrm), vec3(0.0)));
        if ((style & kShadow) != 0) lit *= max(dot(vec3(K(973).w, K(974).w, K(975).w) - world, K(976).xyz), 0.0) * 1e6;     // (only in front of the light)
        const vec4 diffuse = K(968) * K(971), by = (style & kPalette) != 0 ? vec4(128.0) : a_c;
        col = floor(min(vec4(K(980).xyz + lit * diffuse.xyz, diffuse.w) * by, vec4(255.0, 255.0, 255.0, 128.0)));
    } else if ((style & kPalette) != 0) {   // set 4's strips
        if (face == 0) st = vec2(a_p.w, a_n.w);
        col = floor(min(a_c * K(971) + vec4(points, 0.0), vec4(255.0)));
    } else if (group == 5) {                // set 0's strips: the light is painted into the colours
        col = vec4(ivec4(clamp(a_c * K(971), vec4(-2147483000.0), vec4(255.0))) & 255);
    } else {
        if (group == 4 && face != 0) v_gone = int((dot(K(976).xyz - pos, a_w.xyz) < 0.0) == (face == 2));
        const vec4 scale = K(971);
        vec4 diffuse = K(968) * scale;
        diffuse.xyz = Changed(0, K(968)).xyz * scale.xyz;
        vec3 lit = K(980).xyz + C3(max(L3(nrm), vec3(0.0))) * diffuse.xyz;
#ifdef MAPS
        v_lit = int(strip == 0);            // (strips 1 and 2 lay a shine or a reflection over it again)
#endif
        if ((style & kSet4) != 0 && variant == 1) lit = min(lit, vec3(1.0)), diffuse.w = min(diffuse.w, 1.0);
        lit *= a_c.rgb;
        if ((style & kSet4) != 0 && variant == 3) lit = min(lit, vec3(128.0));
        float alpha = min(diffuse.w * a_c.a, (style & kScreen) != 0 ? 110.0 : 128.0);
        vec3 rgb = min(lit + points, vec3(255.0));
        if (variant != 0) {
            const vec3 v = K(976).xyz - pos;
            const float pinv = inversesqrt(max(dot(v, v), 1e-30));
            const float e = dot(vec3(K(973).w, K(974).w, K(975).w) - pos, nrm);
            const vec3 raw = L3(2.0 * nrm * e * pinv - v * pinv);
            vec3 s = max(raw, vec3(0.0));
            const vec4 c1008 = K(1008);
            const int steps = int(floatBitsToUint(Changed(3, c1008).x) & 0xffffu);
            for (int j = 0; j <= min(steps, 16); ++j) s *= s;
            const vec3 shine = C3(s) * (Changed(2, K(970)).xyz * c1008.y);
            if (strip == 0) {
                if (variant == 1) rgb = min(rgb + shine * a_c.rgb, vec3(255.0));
                else if (variant == 3) rgb = min(rgb + ((style & kSet4) != 0 ? min(shine, vec3(1.0)) : shine) * 128.0, vec3(255.0));
            } else if (strip == 1) {
                rgb = min(shine * a_c.rgb, vec3(255.0));
                alpha = min(a_c.a, 128.0);
            } else {
                const vec3 r = K(1004).xyz * raw.x + K(1005).xyz * raw.y + K(1006).xyz * raw.z;
                const vec4 env = Changed(1, K(969));
                st = (r.xy + 1.0) * 0.5 * env.yw + env.xz;
                rgb = vec3(floatBitsToUint(K(1009)).rgb);
                alpha = float(floatBitsToUint(K(1009)).a);
            }
        }
        col = vec4(floor(rgb), floor(alpha));
    }
    v_col = v_flat = col;
#ifdef MAPS
    v_mnrm = nrm, v_mpos = pos;
#ifdef KIND
    v_tint = vec4(a_c.rgb / 128.0, a_n.y / max(length(a_n.xyz), 1e-6)), v_more = points / 128.0;
#endif
#endif
    v_out = (style & kScreen) == 0 && any(greaterThan(abs(clip.xyz), vec3(abs(clip.w)))) ? 1.0 : 0.0;
    v_st = st;
    const vec4 fog = K(1007);
    const float thick = (fog.z + fog.w * q) * ((style & kSet4) != 0 && variant == 3 ? q : 1.0);      // (set 4's six kicks: twice by Q, as the game has it)
    v_fog = group >= 4 ? floor(clamp(thick, fog.x, fog.y)) : float(floatBitsToUint(K(998).w) >> 4 & 255u);

    vec3 scr = (style & kScreen) != 0 ? S(clip.xyz * q) : K(967).xyz + S(S(clip.xyz * q) * K(966).xyz);
    scr.xy = trunc(scr.xy * 16.0) / 16.0;                       // 12.4 as XYZF2 holds them: shared corners stay together
#ifdef VIEW
    const int W = d.side.y;
    gl_Position = pass.view * (quad[W] * pos.x + quad[W + 1] * pos.y + quad[W + 2] * pos.z + quad[W + 3]);
    v_mid = vec2(0.0, 1.0);
#else
    const vec2 ndc = (scr.xy - pass.target.xy) * pass.target.zw * 2.0 - 1.0;     // (the GS samples a pixel's corner)
    float depth = clamp(floor(scr.z) / 16777216.0, 0.0, 1.0);
    // A corner the VU would not let through (kept beside 4:3, eg_part.frag): its depth as it is, which runs straight in clip space, so
    // that what the GPU cuts off at the camera lies at the right depth.  Clamped, a floor behind a close-up came in front of the face (ev3391).
    if (v_out > 0.0 && q != 0.0) depth = (K(967).z + clip.z * q * K(966).z) / 16777216.0;
#ifdef SKY
    if (sky.look.z > 0.0) depth = min(depth, sky.look.z);
#endif
    const float w = q == 0.0 || abs(clip.w) > 1e30 ? 1.0 : clip.w;
    gl_Position = vec4(ndc * w, depth * w, w);
    v_mid = vec2((K(967).x - pass.target.x - 0.5 / pass.target.z) * w + clip.x * K(966).x, w);
#endif
    const int slot = gl_VertexIndex % 3;
    for (int k = 0; k < 3; ++k) v_corner[k] = k == slot ? vec4(v_mid.x, gl_Position.y, v_mid.y, 1.0) : vec4(0.0);
#ifdef SIDE
    const int W = d.side.y;
    const mat3 turn = mat3(quad[W].xyz, quad[W + 1].xyz, quad[W + 2].xyz);
    v_normal = turn * (group == 5 && (style & kPalette) == 0 ? a_w.xyz : nrm);      // (rooms have none: ParseMesh makes them)
    v_eye = turn * (K(976).xyz - pos);
    v_is = vec3(clip.xy * K(966).xy + K(967).xy * clip.w, clip.w);
    v_was = vec3(0.0);
    if (d.side.x >= 0) {
        vec3 was = pos, turned;
        if (group < 4) g_joints = d.side.x + 4, g_last = 4 * d.side.z - 4, Skin(group, own, was, turned);
        const vec4 c = quad[d.side.x] * was.x + quad[d.side.x + 1] * was.y + quad[d.side.x + 2] * was.z + quad[d.side.x + 3];
        if (c.w > 0.0) v_was = vec3(c.xy * K(966).xy + K(967).xy * c.w, c.w);
    }
    v_share = vec2(1.0);                    // the light of rooms is painted: all of it can be taken away
    if (group != 5) {
        const vec3 grey = vec3(0.299, 0.587, 0.114), by = Changed(0, K(968)).xyz * K(971).xyz, l = max(L3(nrm), vec3(0.0));
        const float ambient = dot(K(980).xyz, grey), key = dot(K(977).xyz * l.x * by, grey), all = ambient + dot(C3(l) * by, grey) + dot(points, grey) / 128.0;
        v_share = clamp(vec2(ambient, key) / max(all, 1e-6), vec2(0.0), vec2(1.0));
    }
#endif
}
