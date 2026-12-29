#version 450
#extension GL_GOOGLE_include_directive : require
// A part of a model as the GS draws it.
layout(location = 0) noperspective in vec4 v_col;
layout(location = 1) in vec2 v_st;
layout(location = 2) noperspective in float v_fog;
layout(location = 3) flat in int v_draw;
layout(location = 4) flat in int v_gone;
layout(location = 5) in float v_out;
layout(location = 6) in vec4 v_flat;
layout(location = 12) in vec2 v_mid;
layout(location = 0) out vec4 o_col;
#ifdef MAPS
layout(location = 7) in vec3 v_mnrm;        // eg_part.vert
layout(location = 8) in vec3 v_mpos;
layout(location = 9) flat in int v_lit;
#endif
#ifdef SKY
layout(location = 8) in vec4 v_clip;
#endif
#ifdef SOLID
// A piece of a draw of which nothing can be left out (eg_scene.cpp Pieces): without discard the card tests depth before the shader runs
layout(early_fragment_tests) in;
#endif
#include "eg_texture.glsl"
#include "eg_beside.glsl"
#ifdef MAPS
// A part with a mod's normals, metal and roughness: lit again for each pixel by the game's own three lights (eg_part.vert)
#include "eg_maps.glsl"
layout(std430, set = 0, binding = 0) readonly buffer Quads { vec4 quad[]; };
vec4 K(int q) { return quad[d.at.x + q - 962]; }
vec3 L3(vec3 v) { return K(973).xyz * v.x + K(974).xyz * v.y + K(975).xyz * v.z; }
vec3 C3(vec3 v) { return K(977).xyz * v.x + K(978).xyz * v.y + K(979).xyz * v.z; }
vec3 Diffuse() { return (d.at.w >= 0 ? quad[d.at.w] : K(968)).xyz * K(971).xyz; }
// the vertex's light for another normal
vec3 Lit(vec3 n) { return K(980).xyz + C3(max(L3(n), vec3(0.0))) * Diffuse(); }
const float PI = 3.14159265;
// What the lights and the room give back off the surface, 1.0 = white: GGX, Smith's visibility, Schlick's Fresnel; the room as the
// ambient and half of each light from all sides, by Karis's fit of the split sum.  rm: roughness, metal
vec3 Shine(vec3 n, vec3 albedo, vec2 rm, float open) {     // (open: eg_maps.glsl Occlusion; what it hides is taken off after, so that a sum without it stays as it was to the last bit)
    const vec3 V = normalize(K(976).xyz - v_mpos), N = normalize(n);
    const float a = max(rm.x * rm.x, 0.002), a2 = a * a, nv = max(dot(N, V), 1e-4);
    const vec3 f0 = mix(vec3(0.04), albedo, rm.y);
    vec3 sum = vec3(0.0);
    for (int k = 0; k < 3; ++k) {
        const vec3 l = vec3(K(973)[k], K(974)[k], K(975)[k]);      // (the light's direction; its length is its strength, as in L3)
        const float ll = length(l), nl = ll > 0.0 ? dot(N, l / ll) : 0.0;
        if (nl <= 0.0) continue;
        const vec3 H = normalize(l / ll + V);
        const float nh = max(dot(N, H), 0.0), vh = max(dot(V, H), 0.0), q = nh * nh * (a2 - 1.0) + 1.0;
        const float D = a2 / (PI * q * q), vis = 0.5 / (nl * sqrt(nv * nv * (1.0 - a2) + a2) + nv * sqrt(nl * nl * (1.0 - a2) + a2));
        sum += K(977 + k).xyz * ll * nl * D * vis * PI * (f0 + (1.0 - f0) * pow(1.0 - vh, 5.0));
    }
    const vec4 r = rm.x * vec4(-1.0, -0.0275, -0.572, 0.022) + vec4(1.0, 0.0425, 1.04, -0.04);
    const float e = min(r.x * r.x, exp2(-9.28 * nv)) * r.x + r.y;
    const vec2 ab = vec2(-1.04, 1.04) * e + r.zw;
    vec3 all = sum + (K(980).xyz + C3(vec3(0.5)) * Diffuse()) * (f0 * ab.x + ab.y);
    if (open < 1.0) all -= (K(980).xyz + C3(vec3(0.5)) * Diffuse()) * (f0 * ab.x + ab.y) * (1.0 - open);
    return all;
}
#ifdef KIND
#include "eg_kind.glsl"
#endif
#endif
#ifdef SKY
#define SKY_SIZE d.wrap.zw
vec4 Texel(ivec2 i, ivec2 size) { return Texel(i); }
#include "../sky.glsl"
#endif

void main() {
    const vec4 at = v_out > 0.0 ? v_flat : v_col;
    vec4 c = floor(at + 1.0 / 256.0);
    if (FINE) c.rgb = at.rgb;
#ifdef MAPS
    const vec3 tilted = Tilted(v_mnrm, v_mpos, v_st);
    const vec2 rm = RoughMetal(v_st);
    const float open = Occlusion(v_st);
#ifdef KIND
    const vec2 st = Under(v_st);
#else
    const vec2 st = v_st;
    if (v_lit != 0 && open < 1.0) c.rgb = min(Whole(c.rgb * min(max(Lit(tilted) - K(980).xyz * (1.0 - open), vec3(0.0)) / max(Lit(v_mnrm), vec3(1.0 / 256.0)), vec3(4.0))), vec3(255.0));
    else if (v_lit != 0) c.rgb = min(Whole(c.rgb * min(Lit(tilted) / max(Lit(v_mnrm), vec3(1.0 / 256.0)), vec3(4.0))), vec3(255.0));     // (a flat map: as the vertex lit it)
#endif
#else
    const vec2 st = v_st;
#endif
    vec4 t;
    c = Textured(c, st, t);
#ifdef KIND
    if (v_lit != 0) c.rgb = min(Kinded(t.rgb / 255.0, tilted, vec3(open, rm)) * 255.0, vec3(255.0));
#elif defined(MAPS)
    if (v_lit != 0 && (d.mode.x & 65536) != 0) c.rgb = min(Whole(c.rgb * (1.0 - rm.y) + Shine(tilted, t.rgb / 255.0, rm, open) * 255.0), vec3(255.0));
#endif
#ifndef SOLID
    const int side = d.mode.x >> 8 & 3;
    // The VU drops a triangle with a corner far outside or behind the camera.  The game's own cameras count on it (close-ups through
    // a wall), the free one must not lose the floor at her feet.  Beside the 4:3 picture one not seen in 4:3 is kept: nothing there was
    // made to be seen without it, and the room would end there (bit 8192: into the screen, whose 4:3 part is the middle 512 pixels).  Not a
    // sky's: a few huge pieces of it overlap, and the drop picks the one seen (ev2020's star field, under another piece beside 4:3).
    // Bit 16384: a piece made for beside 4:3 alone (freecam_patch.cpp flag 32), left out of the 4:3 part.
    const bool gone = v_out > 0.0 && (d.mode.x >> 10 & 1) == 0 && ((d.mode.x & 8192) == 0 || abs(v_mid.x) < 256.0 * v_mid.y || SeenIn43()) || v_gone != 0 || (d.mode.x & 16384) != 0 && abs(v_mid.x) < 256.0 * v_mid.y || (side != 0 && gl_FrontFacing == (side == 1));
    if (gone || !Passes(c.a)) discard;
#endif
#ifdef KIND
    if ((d.mode.x >> 17 & 7) == HAIR) c.a = min(c.a * 128.0 / HAIR_CORE, 128.0);     // (the soft edge reaches 1.0 where the core begins)
#endif
    if ((d.mode.x & 16) != 0) c.rgb = FINE ? mix(d.fogcol.rgb, c.rgb, v_fog / 256.0) : floor(d.fogcol.rgb + (c.rgb - d.fogcol.rgb) * roundEven(v_fog) / 256.0 + 0.5);
    const float a = (d.mode.w & 3) == 2 ? d.fogcol.w : c.a;
    if ((d.mode.w & 4) != 0) c.rgb = (d.mode.w & 8) != 0 ? ceil(c.rgb * a / 128.0) : floor(c.rgb * a / 128.0);     // (the GS rounds the sum down, a card to the nearest: seen where many thin layers lie)
#ifdef SKY
    if ((d.mode.x & 4096) == 0) c.rgb += SkyDither();      // (into eight bits)
#endif
    o_col = vec4(c.rgb / 255.0, (d.mode.w & 16) != 0 ? 1.0 : min(a / 128.0, 1.0));
}
