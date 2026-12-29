#version 450
#extension GL_GOOGLE_include_directive : require
// A mote of dust (eg_dust.vert): a soft dot, behind what is nearer.
#include "eg_beam.glsl"
layout(set = 0, binding = 1) uniform sampler2D depth;
layout(location = 0) in vec2 i_uv;
layout(location = 1) flat in vec4 i_col;
layout(location = 0) out vec4 o_col;

void main() {
    const float r = dot(i_uv, i_uv);
    if (r > 1.0 || texelFetch(depth, ivec2(gl_FragCoord.xy) + l.n.y, 0).x > i_col.a) discard;
    const vec3 c = i_col.rgb * (1.0 - r) * (1.0 - r);
    o_col = vec4(c / (1.0 + c), 0.0);
}
