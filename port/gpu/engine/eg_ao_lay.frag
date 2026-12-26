#version 450
#extension GL_GOOGLE_include_directive : require
// The occlusion onto the picture, at its full size (it is multiplied by this): from our pixels around that lie on this one's surface.
// BOUNCE: the light that comes back from what is near a figure, onto the figure (it is added).  A room's paint holds its own already.
// RIM: a figure's edges, where it turns away from the camera, catch the light of what lies around it (added; renderer.rim_light).
#include "eg_ao.glsl"
layout(set = 0, binding = 1) uniform sampler2D zs;
layout(set = 0, binding = 2) uniform sampler2D normals;
layout(set = 0, binding = 3) uniform sampler2D light;
layout(set = 0, binding = 4) uniform sampler2D colors;
layout(set = 0, binding = 5) uniform sampler2D depth;
layout(set = 0, binding = 6) uniform sampler2D base;
layout(set = 0, binding = 7) uniform sampler2D share;
#ifdef RIM
layout(set = 0, binding = 8) uniform sampler2D full_normal;     // the side targets' own, at the scene's size (eg_side.h)
#endif
layout(location = 0) out vec4 o_col;

void main() {
    const ivec2 o = ivec2(gl_FragCoord.xy) + l.edge.x;
    const float z = Z(texelFetch(depth, o, 0).x), ambient = texelFetch(share, o, 0).x;
    if (z == 0.0 || ambient == 0.0) discard;                // what glows, the sky; the fog has taken its part already
    const int what = int(texelFetch(base, o, 0).a * 255.0 + 0.5);
    const bool figure = (what & 0x40) != 0, cutout = (what & 15) == 1;
#if defined(BOUNCE) || defined(RIM)
    if (!figure) discard;
#endif
    const vec3 P = At(vec2(o) + 0.5, z);
    const vec2 at = (vec2(o) + 0.5) * vec2(l.size.zw) / vec2(l.size.xy) - 0.5;
    const ivec2 h = ivec2(floor(at));
    const float near_ = 1.0 / (0.006 * z + 0.015);
    vec4 sum = vec4(0.0), closest = vec4(0.0, 0.0, 0.0, 1.0);
    vec3 col = vec3(0.0), closest_col = vec3(0.0);
    float all = 0.0, best = 1e9;
    for (int k = 0; k < 4; ++k) {
        const ivec2 q = clamp(h + ivec2(k & 1, k >> 1), ivec2(0), l.size.zw - 1);
        const float there = texelFetch(zs, q, 0).x;
        if (there == 0.0 || (there < 0.0) != figure) continue;
        const vec2 off = 1.0 - abs(at - vec2(h + ivec2(k & 1, k >> 1)));
        const float apart = abs(dot(texelFetch(normals, q, 0).xyz, At(Middle(q), abs(there)) - P));
        const vec4 v = texelFetch(light, q, 0);
        const vec3 c = texelFetch(colors, q, 0).rgb;
        if (apart < best) best = apart, closest = v, closest_col = c;
        const float w = (off.x * off.y + 0.001) * max(0.0, 1.0 - apart * near_);
        sum += w * v, col += w * c, all += w;
    }
    const vec4 v = all > 1e-4 ? sum / all : closest;
    const vec3 c = all > 1e-4 ? col / all : closest_col;
#if defined(RIM)
    // How far the surface turns away from the eye: 0 facing it, 1 at the outline.  The normals are the scene's own, at full size, so the
    // edge is as fine as the picture; only the last part of the turn counts, so a face seen from the front takes nothing.
    const vec2 e = texelFetch(full_normal, o, 0).xy;
    vec3 n = vec3(e, 1.0 - abs(e.x) - abs(e.y));
    const float t = max(-n.z, 0.0);
    n.xy += mix(vec2(t), vec2(-t), greaterThanEqual(n.xy, vec2(0.0)));
    n = normalize(mat3(l.turn) * n);
    const float facing = clamp(dot(n, -normalize(P)), 0.0, 1.0), edge = pow(1.0 - facing, 2.0);
    // in the colours around (what the trace saw, as lit), never darker than a little of the ambient light, and through the figure's own
    // texture half way, so dark hair takes a dark rim and a white coat a bright one; black takes nothing
    const vec3 own = texelFetch(base, o, 0).rgb, around = max(v.rgb, vec3(0.3 * ambient));
    o_col = vec4(around * mix(own, vec3(dot(own, vec3(0.299, 0.587, 0.114))) + 0.25, 0.5) * (edge * l.bounce.y * (cutout ? 0.5 : 1.0)), 1.0);
#elif defined(BOUNCE)
    // by the texture's own colour: black takes nothing, and what is near black little, so nothing dark gets lighter; it comes on top of
    // the figure's lights, whose share says nothing of it
    const float own = dot(c, vec3(0.299, 0.587, 0.114));
    o_col = vec4(texelFetch(base, o, 0).rgb * v.rgb * (l.bounce.x * smoothstep(0.01, 0.12, own) * (cutout ? 0.5 : 1.0)), 1.0);
#else
    // Less in the dark, by a little, that it stays readable; leaves are single sheets, and their normals say little
    float take = l.how.x * ambient * mix(1.0, smoothstep(0.02, 0.30, dot(c, vec3(0.299, 0.587, 0.114))), 0.4);
    if (cutout) take *= 0.5;
    // what hides gives back light of its own colour, a white wall much, a black boot nothing: never more than was there
    o_col = vec4(mix(vec3(1.0), min(vec3(v.a) + 0.8 * v.rgb, vec3(1.0)), take), 1.0);
#endif
}
