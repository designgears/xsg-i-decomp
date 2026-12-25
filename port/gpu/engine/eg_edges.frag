#version 450
// Beside 4:3 in a field room (eg_edges.cpp): black where the set has ended (eg_edges.comp), and the set darkening into it over `radius`.
// The darkening is the share of what has ended in a box round the pixel, so it follows the edge's shape and moves with it smoothly; it
// goes to nothing toward the 4:3 edge, which is left as it is.
layout(std430, set = 0, binding = 2) readonly buffer Runs { ivec2 run[]; };
layout(std430, set = 0, binding = 3) readonly buffer Most { int most[]; };     // the longest of each 32 rows, left and right
layout(push_constant) uniform P {
    ivec4 a;        // y: the width beside 4:3 at each side, z, w: the scene's size
    vec4 b;         // x: radius, pixels
} p;
layout(location = 0) out vec4 o_col;

// How much of [x0, x1) has ended in row y
float Ended(int y, float x0, float x1) {
    const ivec2 r = run[clamp(y, 0, p.a.w - 1)];
    return max(0.0, min(float(r.x), x1) - max(0.0, x0)) + max(0.0, min(float(p.a.z), x1) - max(float(p.a.z - r.y), x0));
}

void main() {
    const vec2 at = gl_FragCoord.xy;
    const int y = int(at.y);
    const ivec2 r = run[y];
    const float x = at.x, rad = p.b.x;
    float dark;
    if (x < float(r.x) || x >= float(p.a.z - r.y)) {
        dark = 1.0;
    } else {
        int ml = 0, mr = 0;
        for (int b = max(0, int(at.y - rad)) >> 5; b <= min(p.a.w - 1, int(at.y + rad)) >> 5; ++b) ml = max(ml, most[b * 2]), mr = max(mr, most[b * 2 + 1]);
        if (x - rad >= float(ml) && x + rad <= float(p.a.z - mr)) discard;     // nothing has ended within reach
        float sum = 0.0, all = 0.0;
        for (int k = -12; k <= 12; ++k) {
            const float w = 13.0 - abs(float(k));
            sum += w * Ended(y + int(round(float(k) * rad / 12.0)), x - rad, x + rad);
            all += w;
        }
        const float inner = min(x - float(p.a.y), float(p.a.z - p.a.y) - x);       // < 0 beside 4:3: how far from its edge
        dark = smoothstep(0.0, 0.5, sum / (all * 2.0 * rad)) * smoothstep(0.0, rad, -inner);
    }
    o_col = vec4(0.0, 0.0, 0.0, dark);
}
