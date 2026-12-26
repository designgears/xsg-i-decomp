#version 450
#extension GL_GOOGLE_include_directive : require
// Distance haze ([renderer] haze; eg_light_ao.cpp Haze): what lies far gives way to the colour of the distance (eg_haze_mean.comp), so
// a room reads in depth.  After the opaque surfaces and their light, before what is seen through.  Not on the sky, half on what glows,
// and none where the game's own fog has taken the place already (the share of the light from all around is 0 there).
#include "eg_ao.glsl"
layout(set = 0, binding = 1) uniform sampler2D depth;      // the side targets' (eg_side.h), with their margin
layout(set = 0, binding = 2) uniform sampler2D base;
layout(set = 0, binding = 3) uniform sampler2D share;
layout(set = 0, binding = 4) uniform sampler2D mean;
layout(location = 0) out vec4 o_col;

void main() {
    const ivec2 q = ivec2(gl_FragCoord.xy) + l.edge.x;
    const float z = Z(texelFetch(depth, q, 0).x);
    if (z == 0.0 || texelFetch(share, q, 0).x == 0.0) discard;
    // l.how: x strength, y at most; by the picture's own depth (eg_haze_mean.comp: x from, y the farthest), and a little more for what is
    // really far (z: metres for most of that)
    const vec2 span = texelFetch(mean, ivec2(1, 0), 0).xy;
    const float t = smoothstep(span.x, max(span.y, span.x + 4.0), z);
    float a = l.how.x * l.how.y * clamp(t * t * (2.0 - t) + 0.5 * (1.0 - exp(-z / l.how.z)) * t, 0.0, 1.0);
    const int what = int(texelFetch(base, q, 0).a * 255.0 + 0.5);
    if ((what & 0x10) != 0) a *= 0.5;
    if (a <= 0.002) discard;
    o_col = vec4(texelFetch(mean, ivec2(0), 0).rgb, a);
}
