#version 450
#extension GL_GOOGLE_include_directive : require
// Surface detail ([renderer] surface_detail; eg_light_ao.cpp Detail): a height read from each pixel's own texture (the side targets' base, the
// texture's colour before any light), taken as relief.  First in the light's hook, before the reflections and the occlusion.
//  - grooves: where the texture is darker than around it (a seam, a panel line, a rivet's rim) the picture darkens a little;
//  - relief: the surface's normal is tilted along the height, and the change of a soft light from above and behind the camera is laid on as
//    a factor of what the game lit, never as light of its own (the rooms' light is painted in: RENDER2_SURFACE.md);
//  - shine: what the artists named metal takes a broad highlight off the tilted normal, of a light overhead and a little behind the camera.
// Only the same surface is read around a pixel (by depth and kind), so an outline is not taken for a groove.  Far away the height fades
// (its slope goes by the pixels a metre has there), so mipmapped textures do not glitter.
#include "eg_ao.glsl"
layout(set = 0, binding = 1) uniform sampler2D depth;      // the side targets' (eg_side.h), with their margin
layout(set = 0, binding = 2) uniform sampler2D normal;
layout(set = 0, binding = 3) uniform sampler2D base;
layout(set = 0, binding = 4) uniform sampler2D picture;    // the scene so far, without the margin
layout(set = 0, binding = 5) uniform sampler2D share;
layout(location = 0) out vec4 o_col;

vec3 Normal(ivec2 q) {
    const vec2 e = texelFetch(normal, q, 0).xy;
    vec3 n = vec3(e, 1.0 - abs(e.x) - abs(e.y));
    const float t = max(-n.z, 0.0);
    n.xy += mix(vec2(t), vec2(-t), greaterThanEqual(n.xy, vec2(0.0)));
    return normalize(mat3(l.turn) * n);
}
float Luma(vec3 c) { return dot(c, vec3(0.299, 0.587, 0.114)); }
// from P along the plane (normal n) to where the ray R meets it, flattened onto the plane; nothing where the ray runs along it
vec3 Along(vec3 R, vec3 P, vec3 n) {
    const float dn = dot(R, n);
    vec3 t = abs(dn) > 1e-5 ? R * (dot(P, n) / dn) - P : vec3(0.0);
    return t - n * dot(t, n);
}

int g_what;
float g_z, g_h;
// the height at q, or the middle's where q is another surface
float H(ivec2 q) {
    const vec4 b = texelFetch(base, q, 0);
    const float z = Z(texelFetch(depth, q, 0).x);
    if (int(b.a * 255.0 + 0.5) != g_what || abs(z - g_z) > 0.02 + 0.03 * g_z) return g_h;
    return Luma(b.rgb);
}

void main() {
    const ivec2 o = ivec2(gl_FragCoord.xy), q = o + l.edge.x;
    const float d = texelFetch(depth, q, 0).x;
    if (d == 0.0) discard;                                     // the sky, or what is seen through
    const vec4 b = texelFetch(base, q, 0);
    g_what = int(b.a * 255.0 + 0.5);
    const int kind = g_what & 7;
    const vec2 sh = texelFetch(share, q, 0).xy;
    if ((g_what & 0x90) != 0 || kind == 7 || kind >= 3 || sh.x == 0.0) discard;   // glowing, a face (its eyes would stand out), the sky, blended; fogged over
    g_z = Z(d), g_h = Luma(b.rgb);

    // the height's slope, by pixels: Sobel over 5 x 5 (every other pixel), the faintest left out; the mean around at 2 and 4 pixels for the grooves
    float a[9];
    for (int j = 0; j < 3; ++j)
        for (int i = 0; i < 3; ++i) a[j * 3 + i] = i == 1 && j == 1 ? g_h : H(q + 2 * ivec2(i - 1, j - 1));
    vec2 g = vec2(a[2] + 2.0 * a[5] + a[8] - a[0] - 2.0 * a[3] - a[6], a[6] + 2.0 * a[7] + a[8] - a[0] - 2.0 * a[1] - a[2]) / 16.0;
    g *= smoothstep(0.004, 0.012, length(g));                  // the texture's own grain is no relief
    float around = 0.0;
    for (int k = 0; k < 8; ++k) {
        const vec2 dir = vec2(cos(float(k) * 0.785398), sin(float(k) * 0.785398));
        around += H(q + ivec2(round(dir * 2.0))) + H(q + ivec2(round(dir * 4.0)));
    }
    around /= 16.0;

    const vec3 P = At(vec2(q) + 0.5, g_z), V = normalize(P), n = Normal(q);
    // pixels a metre is wide here; the height is taken as up to 15 cm over its texture's range, times l.how.y (2.5 at 100)
    const float metre = l.lens.w / g_z;
    const float k = 0.15 * metre;
    // the surface's directions along the screen's x and y: where the next pixels' rays meet its plane (a wall seen side on, its normal
    // along the screen's x, runs off into the depth; taken at the same depth instead, that direction was nothing and the normal NaN)
    vec3 tx = Along(At(vec2(q) + vec2(1.5, 0.5), 1.0), P, n), ty = Along(At(vec2(q) + vec2(0.5, 1.5), 1.0), P, n);
    if (dot(tx, tx) < 1e-12) tx = cross(ty, n);
    if (dot(ty, ty) < 1e-12) ty = cross(n, tx);
    vec2 slope = k * l.how.y * g;
    slope *= min(1.0, 1.5 / max(length(slope), 1e-4));
    vec3 bent = n;
    if (dot(tx, tx) > 1e-12 && dot(ty, ty) > 1e-12) bent = normalize(n - slope.x * normalize(tx) - slope.y * normalize(ty));

    const vec3 L = normalize(l.up.xyz - 0.6 * V);
    const float was = 0.5 + 0.5 * dot(n, L), now = 0.5 + 0.5 * dot(bent, L);
    const bool figure = (g_what & 0x40) != 0;
    float f = clamp(now / max(was, 0.05), 0.6, 1.5);
    f = mix(1.0, f, figure ? clamp(0.4 + sh.y, 0.0, 1.0) : 1.0);
    // grooves: darker than around, by up to a third at 100
    const float groove = clamp((around - g_h) * 8.0 - 0.1, 0.0, 1.0) * smoothstep(0.0, 2.4, k);
    f *= 1.0 - l.how.x * groove;

    vec3 c = texelFetch(picture, o, 0).rgb * f;
    if ((g_what & 8) != 0) {
        const vec3 Hv = normalize(normalize(l.up.xyz - 0.3 * V) - V);
        const float s = pow(max(dot(bent, Hv), 0.0), 12.0) * l.how.z;
        c += s * (0.15 + 1.5 * c);
    }
    o_col = vec4(c, 1.0);
}
