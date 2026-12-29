#version 450
// The shadows of what moves, laid over the opaque picture (eg_light.cpp): how much of light 0 a figure takes from each pixel.
struct Caster {
    vec4 right, up, to;     // the light's axes, to: toward it; w: so that right and up give 0 to 1 over the map, to the height over its lowest place (m)
    vec4 map;               // its corner in the image and its size, texels; w: metres it spans
    vec4 height;            // x: metres the depth spans, y: how dark, z: the figure's height, w: metres under its feet
    vec4 foot;              // x: its soles' height over the camera, y: how far it hangs over a vehicle's floor, 0: it stands
};
layout(std140, set = 0, binding = 0) uniform Light {
    mat4 world;             // pixel, depth -> place, seen from the camera
    ivec4 n;                // x: casters, y: the side targets' margin
    Caster caster[32];
} l;
layout(std430, set = 0, binding = 1) readonly buffer Parts { uint casts[]; };       // by Frame::parts: a figure's (not 0) takes no shadow, a vehicle's (bit 16) all but its own
layout(set = 0, binding = 2) uniform sampler2D depth;
layout(set = 0, binding = 3) uniform sampler2D normal;
layout(set = 0, binding = 4) uniform usampler2D object;
layout(set = 0, binding = 5) uniform sampler2D share;
layout(set = 0, binding = 6) uniform sampler2D layers;      // eg_layers.frag, with mipmaps
layout(set = 0, binding = 7) uniform sampler2D ground;
layout(set = 0, binding = 8) uniform sampler2D base;
layout(location = 0) out vec4 o_col;

vec3 Direction(vec2 e) {
    vec3 n = vec3(e, 1.0 - abs(e.x) - abs(e.y));
    const float t = max(-n.z, 0.0);
    n.xy += mix(vec2(t), vec2(-t), greaterThanEqual(n.xy, vec2(0.0)));
    return normalize(n);
}

// Around a place of the map (texels), as far as `wide`: the middle and eight about it, from the mipmap whose texels fill the gaps.  Nothing is
// scattered, so there is no noise to hide.
vec4 Around(sampler2D from, const Caster c, vec2 at, float wide) {
    const float lod = clamp(log2(max(wide * 0.7, 1.0)), 0.0, 5.0), inside = 0.5 * exp2(lod);
    const vec2 lo = c.map.xy + inside, hi = c.map.xy + c.map.z - inside, one = 1.0 / vec2(textureSize(from, 0));
    vec4 sum = 0.25 * textureLod(from, clamp(at, lo, hi) * one, lod);
    for (int i = 0; i < 8; ++i) {
        const float a = float(i) * 0.785398163;
        sum += 0.09375 * textureLod(from, clamp(at + wide * 0.75 * vec2(cos(a), sin(a)), lo, hi) * one, lod);
    }
    return sum;
}

// The game stands people 25 cm over the floor of a shuttle, and its flat mark hung there with them.  So that the shadow begins at the soles,
// that floor counts as one at their height, there where the eye sees it.
vec3 AtSole(const Caster c, vec3 at) {
    const float gap = c.foot.x - at.y, most = c.foot.y + 0.1;
    if (c.foot.y == 0.0 || gap <= 0.0 || gap >= most + 0.1 || at.y > -0.2) return at;
    const float along = gap / -at.y;                                    // (of the way to the eye)
    return at * (1.0 - along * (1.0 - smoothstep(most, most + 0.1, gap)) * (1.0 - smoothstep(0.8, 1.4, along * length(at))));
}

// The part of light 0 a caster takes at a height (m) over the lowest place of its map
float Taken(const Caster c, vec2 at, float h) {
    const float texels = c.map.z / c.map.w, tall = c.height.z;
    const vec2 q = c.map.xy + at * c.map.z;
    const vec2 under = Around(ground, c, q, 0.12 * texels).xy;
    if (under.x < 0.002) return 0.0;
    const float room = under.y / under.x * c.height.x, free = smoothstep(room - 0.25, room - 0.12, h);      // else something of the room lies between
    if (free == 0.0) return 0.0;
    const vec4 at_height = vec4(0.0, 0.15, 0.45, 1.0) * tall;
    float light = 1.0;
    for (int k = 0; k < 4; ++k) {
        const float d = at_height[k] + c.height.w - h;      // how far over this place the layer is
        const float over = smoothstep(-0.3, -0.12, d) * (1.0 - smoothstep(2.5 + tall, 5.0 + tall, d));
        // a lamp has a size: sharp at the sole, half a hand's breadth at the head
        if (over > 0.0) light *= 1.0 - over * Around(layers, c, q, (0.01 + 0.045 * clamp(d, 0.0, tall)) * texels)[k];
    }
    return (1.0 - light) * free;
}

void main() {
    const ivec2 o = ivec2(gl_FragCoord.xy) + l.n.y;
    const float z = texelFetch(depth, o, 0).x;
    const uint part = texelFetch(object, o, 0).x;
    const uint whose = part == 0u ? 0u : casts[part - 1u];       // (never read at -1: a pixel that is discarded may still run on, and the card faults)
    if (z == 0.0 || part == 0u) discard;
    if (whose != 0u && (whose >> 16) != 1u) discard;
    const int own = int(whose & 0xffffu) - 1;
    // The game's light 0 says nothing of where the room's light comes from: a shuttle's floor darkens as the painted floor beside it does
    const float lit = whose == 0u ? texelFetch(share, o, 0).y : (int(texelFetch(base, o, 0).a * 255.0 + 0.5) & 0x10) != 0 ? 0.0 : 1.0;      // (0x10: it glows)
    if (lit == 0.0) discard;
    const vec4 p = l.world * vec4(gl_FragCoord.xy, z, 1.0);
    const vec3 at = p.xyz / p.w, n = Direction(texelFetch(normal, o, 0).xy);
    float dark = 0.0;
    for (int i = 0; i < l.n.x; ++i) {
        if (i == own) continue;
        const Caster c = l.caster[i];
        const vec3 on = AtSole(c, at);
        const vec2 q = vec2(dot(c.right.xyz, on) + c.right.w, dot(c.up.xyz, on) + c.up.w);
        const float h = dot(c.to.xyz, on) + c.to.w;
        if (any(lessThan(q, vec2(0.0))) || any(greaterThan(q, vec2(1.0))) || h <= 0.0 || h >= c.height.x) continue;
        const float faces = smoothstep(0.05, 0.35, dot(n, c.to.xyz));       // walls beside the light have their shade painted
        if (faces > 0.0) dark = max(dark, faces * c.height.y * Taken(c, q, h));
    }
    if (dark == 0.0) discard;
    o_col = vec4(0.0, 0.0, 0.0, dark * lit);
}
