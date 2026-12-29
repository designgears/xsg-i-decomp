#version 450
#extension GL_GOOGLE_include_directive : require
// The game's figures under the room's light ([renderer] character_light, character_shine; eg_figure.cpp).  The game lights each by three
// lights and an ambient, and in most rooms the strongest hangs straight overhead.  Here that light comes from where the figure's shadow
// falls from: the pixel takes the ratio of what the light gives there to what it gave as the game had it, so textures, painted shades and
// the author's colours stay.  The figure, and who stands beside it, take that light away where they are in its way.
#include "eg_casters.glsl"
struct Lit {                // of a part
    vec4 to[3];             // toward the game's lights, in the world; w of the first: the caster whose light it is, -1: leave it; of the second: what it is made of (eg_light.h Stuff)
    vec4 color[3];          // what each gives; w of the first: how much of it is turned
    vec4 ambient;
};
layout(std430, set = 0, binding = 1) readonly buffer Parts { Lit part[]; };     // by Frame::parts
layout(set = 0, binding = 2) uniform sampler2D depth;       // the side targets' (eg_side.h)
layout(set = 0, binding = 3) uniform sampler2D normal;
layout(set = 0, binding = 4) uniform usampler2D object;
layout(set = 0, binding = 5) uniform sampler2D share;
layout(set = 0, binding = 6) uniform sampler2D base;
layout(set = 0, binding = 7) uniform sampler2D upper;       // the figures from their light, larger is nearer to it
layout(set = 0, binding = 8) uniform sampler2D ground;      // and what of the room lies under them
layout(set = 0, binding = 9) uniform sampler2D picture;     // the scene so far
layout(location = 0) out vec4 o_col;
const int HAIR = 1, SKIN = 2, CLOTH = 3, METAL = 4, LEATHER = 5, FACE = 6, EYE = 7;

float Luma(vec3 c) { return dot(c, vec3(0.299, 0.587, 0.114)); }

// How much of the light a caster takes away from a place on a figure.  Two dozen places on a sunflower's spiral, always the same, each mixed
// between its four texels, as eg_kind.glsl has it: soft without noise
float Taken(const Caster c, vec3 at, vec3 n, float wide) {
    const float texel = c.map.w / c.map.z;
    const vec3 p = at + n * (0.004 + 1.5 * texel);
    const vec2 q = vec2(dot(c.right.xyz, p) + c.right.w, dot(c.up.xyz, p) + c.up.w);
    const float h = dot(c.to.xyz, p) + c.to.w;
    const float edge = 2.0 / c.map.z;
    if (any(lessThan(q, vec2(edge))) || any(greaterThan(q, vec2(1.0 - edge))) || h <= 0.0 || h >= c.height.x) return 0.0;
    const vec2 size = vec2(textureSize(upper, 0)), lo = c.map.xy + 1.0, hi = c.map.xy + c.map.z - 1.0, mid = c.map.xy + q * c.map.z;
    const float floor_ = textureLod(ground, mid / size, 0.0).x * c.height.x;
    if (floor_ > h + 0.15) return 0.0;                      // (a floor or a wall of the room lies between)
    // the places beside it lie on the surface too, which slants
    const vec3 rows = vec3(dot(n, c.right.xyz) * c.map.w, dot(n, c.up.xyz) * c.map.w, dot(n, c.to.xyz));
    const vec2 slant = clamp(-rows.xy / max(rows.z, 0.1), vec2(-3.0), vec2(3.0)) * texel;
    const float r = max(wide / texel, 1.5);
    float dark = 0.0;
    for (int k = 0; k < 24; ++k) {
        const float a = 2.399963 * float(k), far = sqrt((float(k) + 0.5) / 24.0) * r;
        const vec2 o = vec2(cos(a), sin(a)) * far, t = clamp(mid + o, lo, hi);
        const vec4 over = textureGather(upper, t / size) * c.height.x - h - dot(o, slant);
        const vec2 f = fract(t - 0.5);
        const vec4 w = vec4((1.0 - f.x) * f.y, f.x * f.y, f.x * (1.0 - f.y), (1.0 - f.x) * (1.0 - f.y));
        dark += dot(w, smoothstep(vec4(0.004), vec4(0.02), over));
    }
    return dark / 24.0;
}

float Ggx(float nh, float rough) {
    const float a = rough * rough, a2 = a * a, q = nh * nh * (a2 - 1.0) + 1.0;
    return a2 / (q * q);
}

void main() {
    const ivec2 o = ivec2(gl_FragCoord.xy), q = o + l.n.y;
    const float z = texelFetch(depth, q, 0).x;
    const uint which = texelFetch(object, q, 0).x;
    const Lit p = part[which == 0u ? 0u : which - 1u];      // (never at -1: a pixel that is discarded may still run on, and the card faults)
    const int whose = int(p.to[0].w), mine = clamp(whose, 0, 31);
    if (z == 0.0 || which == 0u || whose < 0) discard;
    const vec4 b = texelFetch(base, q, 0);
    if ((int(b.a * 255.0 + 0.5) & 0x10) != 0) discard;      // (it glows)
    const vec2 sh = texelFetch(share, q, 0).xy;
    if (sh.x == 0.0) discard;                               // (all fog)
    const vec4 place = l.world * vec4(gl_FragCoord.xy, z, 1.0);
    const vec3 at = place.xyz / place.w, n = Direction(texelFetch(normal, q, 0).xy), V = normalize(-at);
    const int stuff = int(p.to[1].w);
    const vec3 L = l.caster[mine].to.xyz;

    // The sets are one from overhead and two from the sides, the same in every room.  A good half of all they give is gathered into one light
    // from the room's; the rest stays where the author had it, so nobody has a black side
    vec3 was = p.ambient.rgb, beam = vec3(0.0);
    for (int k = 0; k < 3; ++k) was += p.color[k].rgb * max(dot(n, p.to[k].xyz), 0.0), beam += p.color[k].rgb;
    const vec3 rest = p.ambient.rgb + (was - p.ambient.rgb) * 0.34;
    beam *= 0.72;
    // (a face's few normals lean with its nose and its lids: the light wraps far around it, or both turn into spots)
    const float soft = stuff == EYE ? 1.0 : stuff == FACE ? 0.9 : stuff == SKIN ? 0.6 : stuff == HAIR ? 0.4 : 0.3;
    const float facing = clamp((dot(n, L) + soft) / (1.0 + soft), 0.0, 1.0);
    float dark = 0.0;
    if (facing > 0.0 && stuff != EYE)                       // (they lie behind the face's own skin)
        for (int i = 0; i < l.n.x; ++i) dark = max(dark, Taken(l.caster[i], at, n, i != mine ? 0.06 : stuff == FACE || stuff == SKIN ? 0.045 : 0.025) * (i == mine ? 1.0 : l.caster[i].height.y));
    dark *= stuff == FACE ? 0.4 : stuff == SKIN ? 0.55 : 0.8;
    const float open = 1.0 - dark * min(l.how.x * 1.5, 1.0);
    const vec3 now = rest + beam * facing * open;
    // who stands with their back to the light is not to be dark for it: what looks at the camera gets as much as the author gave it, and all
    // of the figure goes up with that, so its shape stays
    vec3 seen = p.ambient.rgb;
    for (int k = 0; k < 3; ++k) seen += p.color[k].rgb * max(dot(V, p.to[k].xyz), 0.0);
    const vec3 turned = p.ambient.rgb + (seen - p.ambient.rgb) * 0.34 + beam * clamp((dot(V, L) + soft) / (1.0 + soft), 0.0, 1.0);
    const float fill = clamp(Luma(seen + 0.03) / Luma(turned + 0.03), 1.0, 1.7);
    vec3 f = clamp(fill * (now + 0.03) / (was + 0.03), vec3(0.35), vec3(1.8));
    // no tint: the lights' colours differ, and a face must not turn green on one side
    f = mix(vec3(Luma(f)), f, 0.5);
    f = mix(vec3(1.0), f, l.how.x * (stuff == EYE ? 0.4 : stuff == FACE ? 0.75 : 1.0));
    const vec3 before = texelFetch(picture, o, 0).rgb;
    vec3 c = before * f;
    // what gets brighter has only the room there is under white, and takes its colour along: bright skin went flat white
    const float top = max(before.r, max(before.g, before.b)), up = max(c.r, max(c.g, c.b)), left = max(0.96 - top, 0.01);
    if (up > top) c *= (top + left * (1.0 - exp((top - up) / left))) / up;

    if (l.how.y > 0.0 && stuff != 0 && stuff != EYE) {
        const vec3 H = normalize(L + V);
        const float nh = max(dot(n, H), 0.0), rim = pow(1.0 - clamp(dot(n, V), 0.0, 1.0), 4.0), y = Luma(b.rgb);
        float s = 0.0, tint = 0.0;
        if (stuff == HAIR) {                                // along strands that hang down over the head: a band, not a spot (Kajiya and Kay)
            const vec3 down = vec3(0.0, -1.0, 0.0) + n * n.y;
            const vec3 T = normalize(down + n * 1e-3);
            const float a = dot(normalize(T - 0.12 * n), H), a2 = dot(normalize(T + 0.18 * n), H);
            s = 0.24 * pow(max(1.0 - a * a, 0.0), 60.0) + 0.17 * pow(max(1.0 - a2 * a2, 0.0), 14.0);
            s *= smoothstep(-0.1, 0.5, dot(n, L)) * (0.35 + 1.3 * y), tint = 0.6;
        } else if (stuff == SKIN || stuff == FACE) s = 0.05 * Ggx(nh, 0.62) + 0.04 * rim;
        else if (stuff == METAL) s = 0.35 * Ggx(nh, 0.42) * (0.3 + y) + 0.12 * rim, tint = 0.7;
        else if (stuff == LEATHER) s = 0.16 * Ggx(nh, 0.45) * (0.4 + y) + 0.05 * rim, tint = 0.2;
        else s = 0.06 * rim;                                // cloth: the nap against the light
        const vec3 light = beam + p.ambient.rgb * 0.5;
        c += l.how.y * s * light * mix(0.35, 1.0, open) * mix(vec3(1.0), b.rgb / max(y, 0.05), tint) * clamp(sh.x + 0.5, 0.0, 1.0);
    }
    o_col = vec4(min(c, vec3(1.0)), 1.0);
}
