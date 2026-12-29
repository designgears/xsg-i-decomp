#version 450
#extension GL_GOOGLE_include_directive : require
// Surface detail ([renderer] surface_detail; eg_light_ao.cpp Detail): a height read from each pixel's own texture (the side targets' base, the
// texture's colour before any light), taken as relief.  First in the light's hook, before the reflections and the occlusion.
//  - grooves: where the texture is darker than around it (a seam, a panel line, a rivet's rim) the picture darkens a little;
//  - relief: the surface's normal is tilted along the height, and the change of a soft light from above and behind the camera is laid on as
//    a factor of what the game lit, never as light of its own (the rooms' light is painted in: RENDER2_SURFACE.md);
//  - shine: what the artists named metal takes a broad highlight off the tilted normal, of a light overhead and a little behind the camera.
//  - depth ([renderer] relief), rooms only: the line of sight is followed below the surface to where it meets that height, and the pixel shows
//    what lies there: panel lines and tiles shift against each other as the camera moves, as if they were cut in.  The place is looked up in
//    the picture itself, already lit, so neither the parts' own shaders nor anything drawn after know of it.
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

// The same at any place, mixed between four pixels; below 0: not of the plane through P with the normal n
float Hs(vec2 p, vec3 P, vec3 n) {
    const ivec2 q = ivec2(p);
    const float z = Z(texelFetch(depth, q, 0).x), dn = dot(At(p, 1.0), n);
    if (int(texelFetch(base, q, 0).a * 255.0 + 0.5) != g_what || abs(dn) < 1e-4 || abs(z - dot(P, n) / dn) > 0.01 + 0.008 * g_z) return -1.0;
    return Luma(textureLod(base, p / vec2(textureSize(base, 0)), 0.0).rgb);
}
// a sharp copy between pixels (Catmull-Rom in five reads): the picture must not turn soft where it moves by a part of a pixel
vec3 Sharp(vec2 p) {
    const vec2 size = vec2(textureSize(picture, 0)), mid = floor(p - 0.5) + 0.5, f = p - mid;
    const vec2 w0 = f * (-0.5 + f * (1.0 - 0.5 * f)), w1 = 1.0 + f * f * (-2.5 + 1.5 * f), w2 = f * (0.5 + f * (2.0 - 1.5 * f)), w3 = f * f * (-0.5 + 0.5 * f);
    const vec2 w = w1 + w2, a = (mid - 1.0) / size, b = (mid + w2 / w) / size, c = (mid + 2.0) / size;
    vec4 sum = vec4(textureLod(picture, vec2(b.x, a.y), 0.0).rgb, 1.0) * w.x * w0.y + vec4(textureLod(picture, vec2(a.x, b.y), 0.0).rgb, 1.0) * w0.x * w.y
             + vec4(textureLod(picture, b, 0.0).rgb, 1.0) * w.x * w.y + vec4(textureLod(picture, vec2(c.x, b.y), 0.0).rgb, 1.0) * w3.x * w.y
             + vec4(textureLod(picture, vec2(b.x, c.y), 0.0).rgb, 1.0) * w.x * w3.y;
    return clamp(sum.rgb / sum.w, 0.0, 1.0);
}
// Where the line of sight through p (a surface at P, normal n) meets the height, in the scene's pixels.  Dark is deep: how much darker than
// the mean over some 25 cm around, so a dark wall has as much of it as a bright one.  The height is taken soft, over a few centimetres, and
// its place found by steps toward it, not by a search from above: whole panels and bands lie at their depth, and a painted seam moves along
// with its edge.  (The first version searched: the thin seams vanished behind their own edges, and those frayed.)
vec2 Sunk(vec2 p, vec3 P, vec3 n, float metre) {
    const float deep = l.how.w;                                 // metres
    const float seen = smoothstep(1.0, 4.0, deep * metre);       // (less than some pixels deep: nothing to see, only a shimmer)
    const vec3 V = normalize(P);
    const float down = -dot(V, n);
    if (seen == 0.0 || down < 0.08) return p;
    float mean = 0.0, w = 0.0;
    for (int k = 0; k < 16; ++k) {
        const float a = float(k) * 2.399963, far = sqrt((float(k) + 0.5) / 16.0) * 0.25 * metre;
        const float h = Hs(p + vec2(cos(a), sin(a)) * far, P, n);
        if (h >= 0.0) mean += h, w += 1.0;
    }
    const float sure = smoothstep(5.0, 14.0, w) * smoothstep(0.08, 0.25, down);     // (none toward the surface's end: it stays joined to the next)
    if (sure == 0.0) return p;
    mean /= w;
    const vec3 along = (V + n * down) / max(down, 0.35);         // along the surface for each metre down (seen from the side: held back)
    vec2 at = p;
    for (int i = 0; i < 3; ++i) {
        float sum = 0.0, m = 0.0;
        for (int k = 0; k < 8; ++k) {
            const float a = float(k) * 2.399963, far = sqrt((float(k) + 0.5) / 8.0) * 0.025 * metre;
            const float h = Hs(at + vec2(cos(a), sin(a)) * far, P, n);
            if (h >= 0.0) sum += h, m += 1.0;
        }
        if (m == 0.0) return p;
        const float h = clamp((mean - sum / m) / (mean + 0.04) * 2.0, -0.6, 1.0) * deep * seen * sure;
        const vec3 S = P + along * h;
        at = clamp((S.xy / S.z - l.ray.zw) / l.ray.xy, vec2(l.edge.x) + 0.5, vec2(l.edge.x + l.size.zw) - 0.5);
    }
    return Hs(at, P, n) < 0.0 ? p : at;
}

void main() {
    const ivec2 o = ivec2(gl_FragCoord.xy);
    ivec2 q = o + l.edge.x;
    const float d = texelFetch(depth, q, 0).x;
    if (d == 0.0) discard;                                     // the sky, or what is seen through
    const vec4 b = texelFetch(base, q, 0);
    g_what = int(b.a * 255.0 + 0.5);
    const int kind = g_what & 7;
    const vec2 sh = texelFetch(share, q, 0).xy;
    if ((g_what & 0x90) != 0 || kind == 7 || kind >= 3 || sh.x == 0.0) discard;   // glowing, a face (its eyes would stand out), the sky, blended; fogged over
    g_z = Z(d), g_h = Luma(b.rgb);
    vec3 c = texelFetch(picture, o, 0).rgb;
    if (l.how.w > 0.0 && (g_what & 0x40) == 0) {
        const vec2 mid = vec2(q) + 0.5, to = Sunk(mid, At(mid, g_z), Normal(q), l.lens.w / g_z);
        if (distance(to, mid) > 0.05) {
            q = ivec2(to), c = Sharp(to - float(l.edge.x));
            g_z = Z(texelFetch(depth, q, 0).x), g_h = Luma(texelFetch(base, q, 0).rgb);
        }
        if (l.how.y == 0.0) { o_col = vec4(c, 1.0); return; }
    }
    if (l.how.y == 0.0) discard;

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

    c *= f;
    if ((g_what & 8) != 0) {
        const vec3 Hv = normalize(normalize(l.up.xyz - 0.3 * V) - V);
        const float s = pow(max(dot(bent, Hv), 0.0), 12.0) * l.how.z;
        c += s * (0.15 + 1.5 * c);
    }
    o_col = vec4(c, 1.0);
}
