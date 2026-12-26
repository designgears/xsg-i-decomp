#version 450
#extension GL_GOOGLE_include_directive : require
// Floors mirror what stands on them (renderer.reflections; eg_light_ao.cpp Reflect), before the occlusion and the figures' shadows (which so darken it too) and before what is seen through
// is drawn.  Screen space: from each floor pixel the mirrored ray is walked through the depth of the side targets until it passes behind
// something; that pixel of the picture so far is laid over the floor, the more the flatter the floor is seen (Fresnel, after Schlick),
// fading out where the walk comes to the picture's edge or goes far.  Nothing is remembered from one picture to the next.
#include "eg_ao.glsl"
layout(set = 0, binding = 1) uniform sampler2D depth;      // the side targets' (eg_side.h), with their margin
layout(set = 0, binding = 2) uniform sampler2D normal;
layout(set = 0, binding = 3) uniform sampler2D base;
layout(set = 0, binding = 4) uniform sampler2D picture;    // the scene so far, without the margin
layout(location = 0) out vec4 o_col;

const int kSteps = 64, kFine = 5;

vec3 Normal(ivec2 q) {
    const vec2 e = texelFetch(normal, q, 0).xy;
    vec3 n = vec3(e, 1.0 - abs(e.x) - abs(e.y));
    const float t = max(-n.z, 0.0);
    n.xy += mix(vec2(t), vec2(-t), greaterThanEqual(n.xy, vec2(0.0)));
    return normalize(mat3(l.turn) * n);
}
// where a point seen from the camera lies in the side targets, in their pixels
vec2 Pixel(vec3 q) { return (q.xy / q.z - l.ray.zw) / l.ray.xy; }

void main() {
    const ivec2 o = ivec2(gl_FragCoord.xy), q = o + l.edge.x;
    const float d = texelFetch(depth, q, 0).x;
    if (d == 0.0) discard;                                     // the sky, or what is seen through
    const int what = int(texelFetch(base, q, 0).a * 255.0 + 0.5);
    if ((what & 0x40) != 0 || (what & 15) == 1) discard;       // a figure, a cut-out (leaves, grates): never a floor
    const vec3 n = Normal(q);
    const float flat_ = dot(n, l.up.xyz);
    if (flat_ < 0.92) discard;                                  // walls, slopes, ceilings
    const vec3 P = At(vec2(q) + 0.5, Z(d)), V = normalize(P), R = reflect(V, n);
    if (R.z < 0.02) discard;                                    // toward the camera: what it would show is behind it

    // the walk: evenly along the mirrored ray's line on the screen (up to 7 m, every few pixels, depth taken in perspective), each pixel
    // starting a little further on than its neighbours so that what steps would show as bands is fine noise the blur below hides; then
    // halving between the last two steps
    const vec3 E = P + R * 7.0;
    const vec2 p0 = Pixel(P), p1 = Pixel(E), all = vec2(l.size.xy);
    vec2 most = vec2(1.0);                                      // how much of the line lies on the side targets
    for (int i = 0; i < 2; ++i) {
        const float dp = p1[i] - p0[i];
        if (dp > 1e-4) most[i] = (all[i] - 1.0 - p0[i]) / dp;
        else if (dp < -1e-4) most[i] = -p0[i] / dp;
    }
    const float end = clamp(min(most.x, most.y), 0.0, 1.0);
    const float pixels = length(p1 - p0) * end;
    if (pixels < 2.0) discard;
    const int steps = int(clamp(pixels / 3.0, 8.0, float(kSteps)));
    const float jitter = fract(52.9829189 * fract(dot(vec2(o), vec2(0.06711056, 0.00583715))));
    #define DEPTH(f) (1.0 / mix(1.0 / P.z, 1.0 / E.z, f))
    #define SCREEN(f) mix(p0, p1, f)
    float before = 0.0, hit = -1.0;
    for (int k = 0; k < steps; ++k) {
        const float f = end * (float(k) + jitter) / float(steps), z = DEPTH(f);
        const float there = Z(texelFetch(depth, ivec2(SCREEN(f)), 0).x);
        // the sky is not mirrored, the floor keeps its own; a thing is hit when the ray passes behind it by no more than a step's depth
        // or 12 cm and 6 cm a metre gone: thin legs and railings neither smear nor are stepped over, a seat seen from above is still met
        if (there != 0.0 && z > there && z - there < max(0.12 + 0.06 * length(mix(P / P.z, E / E.z, f) * z - P), 1.5 * abs(z - DEPTH(end * (float(k) + jitter - 1.0) / float(steps))))) { hit = f; break; }
        before = f;
    }
    if (hit < 0.0) discard;
    float lo = before, hi_f = hit;
    for (int k = 0; k < kFine; ++k) {
        const float mid = 0.5 * (lo + hi_f), z = DEPTH(mid);
        const float there = Z(texelFetch(depth, ivec2(SCREEN(mid)), 0).x);
        if (there != 0.0 && z > there) hi_f = mid; else lo = mid;
    }
    const vec2 px = SCREEN(hi_f);
    const float hi = length(mix(P / P.z, E / E.z, hi_f) * DEPTH(hi_f) - P);     // how far the ray went, metres
    const vec2 own = vec2(textureSize(picture, 0));
    const vec2 uv = (px - vec2(l.edge.x)) / own;
    if (any(lessThan(uv, vec2(0.0))) || any(greaterThan(uv, vec2(1.0)))) discard;      // (in the margin: drawn there, never shown)
    // a little softer the further it went, as a floor that is not a mirror would show it
    const float r = (0.0006 + 0.0012 * hi) * own.y;
    vec3 c = texture(picture, uv).rgb * 0.4;
    c += texture(picture, uv + vec2(r, 0.0) / own).rgb * 0.15 + texture(picture, uv - vec2(r, 0.0) / own).rgb * 0.15;
    c += texture(picture, uv + vec2(0.0, r) / own).rgb * 0.15 + texture(picture, uv - vec2(0.0, r) / own).rgb * 0.15;

    // the floor's own shade: where it lies darker than around it (a figure's shadow, the occlusion at its feet), the mirror image is fainter
    // and as dark, so a contact shadow stays.  Light is the picture against the texture before light, here and on eight sides at two reaches
    #define LIGHT(a) (dot(texelFetch(picture, clamp(a, ivec2(0), ivec2(own) - 1), 0).rgb, vec3(0.3, 0.55, 0.15)) / \
                      max(dot(texelFetch(base, clamp(a, ivec2(0), ivec2(own) - 1) + l.edge.x, 0).rgb, vec3(0.3, 0.55, 0.15)), 0.04))
    const float here = LIGHT(o);
    float around = here;
    for (int i = 0; i < 8; ++i) {
        const vec2 way = vec2(cos(float(i) * 0.785398), sin(float(i) * 0.785398));
        around = max(around, max(LIGHT(o + ivec2(way * 0.08 * own.y)), LIGHT(o + ivec2(way * 0.2 * own.y))));
    }
    const float shade = smoothstep(0.55, 1.0, here / max(around, 1e-3));
    c *= shade;

    const vec2 inside = min(uv, 1.0 - uv);
    const float edge = smoothstep(0.0, 0.08, min(inside.x, inside.y * own.y / own.x));
    const float far = 1.0 - smoothstep(2.5, 7.0, hi);
    const float cosv = clamp(dot(-V, n), 0.0, 1.0);
    const float fresnel = 0.15 + 0.6 * pow(1.0 - cosv, 5.0);
    const float w = l.up.w * shade * shade * fresnel * edge * far * smoothstep(0.92, 0.98, flat_) * smoothstep(0.02, 0.15, R.z);
    o_col = vec4(c, clamp(w, 0.0, 0.7));
}
