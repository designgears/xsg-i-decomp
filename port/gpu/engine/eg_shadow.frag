#version 450
// The shadows of what moves, laid over the opaque picture (eg_light.cpp): how much of light 0 a figure takes from each pixel.
struct Caster {
    vec4 right, up, to;     // the light's axes, to: toward it; w: so that right and up give 0 to 1 over the map, to the height over its lowest place (m)
    vec4 map;               // its corner in the image and its size, texels; w: metres it spans
    vec4 height;            // x: metres the depth spans, y: how dark, z: the figure's height, w: metres under its feet
    vec4 feet;              // the middle of what is near its soles, at their height, from the eye (y up)
    vec4 across;            // ... half of how wide that is along x and z
};
layout(std140, set = 0, binding = 0) uniform Light {
    mat4 world;             // pixel, depth -> place, seen from the camera
    ivec4 n;                // x: casters, y: the side targets' margin
    Caster caster[32];
} l;
layout(std430, set = 0, binding = 1) readonly buffer Parts { uint casts[]; };       // by Frame::parts: not 0: a figure's, which takes no shadow
layout(set = 0, binding = 2) uniform sampler2D depth;
layout(set = 0, binding = 3) uniform sampler2D normal;
layout(set = 0, binding = 4) uniform usampler2D object;
layout(set = 0, binding = 5) uniform sampler2D share;
layout(set = 0, binding = 6) uniform sampler2D layers;      // eg_layers.frag, with mipmaps
layout(set = 0, binding = 7) uniform sampler2D ground;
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
        // a lamp has a size: sharp at the sole, a hand's breadth at the head
        if (over > 0.0) light *= 1.0 - over * Around(layers, c, q, (0.012 + 0.09 * clamp(d, 0.0, tall)) * texels)[k];
    }
    return (1.0 - light) * free;
}

// Where it stands: the light of the sky its body hides from the floor round its feet, whichever way the lamp is.  The game's own mark is
// that, under the soles; a lamp straight above or far to one side leaves the cast shadow little to give there.
float Contact(const Caster c, vec3 at, vec3 n) {
    if (n.y < 0.6) return 0.0;
    // how high the soles are over this floor carried on under them along its slope: on a ramp the floor uphill of them is then no higher
    // than that downhill (taken as it lies, the uphill side fell under the soles and went, and the patch lay behind her)
    const float above = c.feet.y - at.y + dot(n.xz, c.feet.xz - at.xz) / n.y;
    if (above < -0.1 || above > 0.6) return 0.0;
    const vec2 r = (at.xz - c.feet.xz) / (c.across.xy + 0.15);
    return (1.0 - smoothstep(0.3, 1.0, length(r))) * (1.0 - smoothstep(0.0, 0.6, above)) * smoothstep(-0.1, -0.05, above) * smoothstep(0.6, 0.9, n.y);
}

void main() {
    const ivec2 o = ivec2(gl_FragCoord.xy) + l.n.y;
    const float z = texelFetch(depth, o, 0).x;
    const uint part = texelFetch(object, o, 0).x;
    if (z == 0.0 || part == 0u || casts[part - 1u] != 0u) discard;
    const float lit = texelFetch(share, o, 0).y;
    if (lit == 0.0) discard;
    const vec4 p = l.world * vec4(gl_FragCoord.xy, z, 1.0);
    const vec3 at = p.xyz / p.w, n = Direction(texelFetch(normal, o, 0).xy);
    float dark = 0.0;
    float stands = 0.0;
    for (int i = 0; i < l.n.x; ++i) {
        const Caster c = l.caster[i];
        stands = max(stands, c.height.y * 1.4 * Contact(c, at, n));
        const vec2 q = vec2(dot(c.right.xyz, at) + c.right.w, dot(c.up.xyz, at) + c.up.w);
        const float h = dot(c.to.xyz, at) + c.to.w;
        if (any(lessThan(q, vec2(0.0))) || any(greaterThan(q, vec2(1.0))) || h <= 0.0 || h >= c.height.x) continue;
        const float faces = smoothstep(0.05, 0.35, dot(n, c.to.xyz));       // walls beside the light have their shade painted
        if (faces > 0.0) dark = max(dark, faces * c.height.y * Taken(c, q, h));
    }
    dark = 1.0 - (1.0 - dark) * (1.0 - stands);
    if (dark == 0.0) discard;
    o_col = vec4(0.0, 0.0, 0.0, dark * lit);
}
