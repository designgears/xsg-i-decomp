#version 450
#extension GL_GOOGLE_include_directive : require
// The light of the effects ([renderer] effect_light; eg_effect.cpp): spells, shots and explosions shine on the floor, the walls and the
// people round them.  Laid over what the game lit, by the surface's own colour; no shadows, so none reaches far.
layout(std140, set = 0, binding = 0) uniform Effects {
    mat4 world;             // pixel, depth -> place, seen from the camera
    ivec4 n;                // x: lights, y: the side targets' margin
    vec4 at[8];             // w: how large it is (m)
    vec4 color[8];          // w: how far it reaches (m)
} l;
layout(set = 0, binding = 1) uniform sampler2D depth;       // the side targets' (eg_side.h)
layout(set = 0, binding = 2) uniform sampler2D normal;
layout(set = 0, binding = 3) uniform sampler2D base;
layout(set = 0, binding = 4) uniform sampler2D share;
layout(location = 0) out vec4 o_col;

void main() {
    const ivec2 q = ivec2(gl_FragCoord.xy) + l.n.y;
    const float z = texelFetch(depth, q, 0).x;
    if (z == 0.0) discard;
    const vec4 b = texelFetch(base, q, 0), place = l.world * vec4(gl_FragCoord.xy, z, 1.0);
    if ((int(b.a * 255.0 + 0.5) & 0x10) != 0 || texelFetch(share, q, 0).x == 0.0) discard;      // (it glows; fogged over)
    const vec3 at = place.xyz / place.w;
    const vec2 e = texelFetch(normal, q, 0).xy;
    vec3 n = vec3(e, 1.0 - abs(e.x) - abs(e.y));
    const float t = max(-n.z, 0.0);
    n.xy += mix(vec2(t), vec2(-t), greaterThanEqual(n.xy, vec2(0.0)));
    n = normalize(n);
    vec3 sum = vec3(0.0);
    for (int k = 0; k < min(l.n.x, 8); ++k) {
        const vec3 to = l.at[k].xyz - at;
        const float d2 = dot(to, to), r = l.at[k].w, far = l.color[k].w;
        const float edge = max(1.0 - d2 / (far * far), 0.0);
        if (edge == 0.0) continue;
        // (a ball of light: close to it its rays come from all round)
        const float wrap = clamp(r / sqrt(d2 + r * r), 0.15, 0.8), facing = max((dot(n, to) / sqrt(d2 + 1e-4) + wrap) / (1.0 + wrap), 0.0);
        sum += l.color[k].rgb * facing * edge * edge / (d2 + r * r + 0.15);
    }
    if (max(sum.r, max(sum.g, sum.b)) < 0.002) discard;
    // the light's own hue stays, however much of it there is; a hit fills no wall with white
    const float most = max(sum.r, max(sum.g, sum.b));
    sum *= 0.75 / (0.75 + most);
    o_col = vec4((b.rgb * 0.85 + 0.05) * sum, 0.0);
}
