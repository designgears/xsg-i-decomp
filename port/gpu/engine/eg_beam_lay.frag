#version 450
#extension GL_GOOGLE_include_directive : require
// The small picture of the beams onto the large one: of the four pixels round, those count whose surface is as far as this one's, so that a
// beam behind somebody stays behind them.
#include "eg_beam.glsl"
layout(set = 0, binding = 1) uniform sampler2D depth;
layout(set = 0, binding = 2) uniform sampler2D small;
layout(location = 0) out vec4 o_col;

void main() {
    const float z = texelFetch(depth, ivec2(gl_FragCoord.xy) + l.n.y, 0).x;
    const vec4 p = l.world * vec4(gl_FragCoord.xy, z > 0.0 ? z : 1e-5, 1.0);
    const float far = min(length(p.xyz / p.w), 1000.0);
    const vec2 at = gl_FragCoord.xy / float(l.n.z) - 0.5, f = fract(at);
    const ivec2 q = ivec2(floor(at)), most = ivec2(l.size.zw) - 1;
    vec4 sum = vec4(0.0);
    for (int i = 0; i < 4; ++i) {
        const ivec2 o = ivec2(i & 1, i >> 1);
        const vec4 c = texelFetch(small, clamp(q + o, ivec2(0), most), 0);
        const vec2 w = mix(1.0 - f, f, vec2(o));
        sum += vec4(c.rgb, 1.0) * (w.x * w.y + 1e-3) / (0.02 + abs(c.a - far) / max(min(c.a, far), 0.1));
    }
    const vec3 c = sum.rgb / sum.a;
    if (max(c.r, max(c.g, c.b)) < 0.001) discard;
    o_col = vec4(0.5 * c / (0.5 + c), 0.0);       // (never more than half: what lies behind has to stay)
}
