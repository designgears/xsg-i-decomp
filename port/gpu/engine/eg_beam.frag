#version 450
#extension GL_GOOGLE_include_directive : require
// Light beams ([renderer] light_beams; eg_beam.cpp): what the room's lit air throws back, looked through from the camera to the surface
// behind, in a small picture.  a: how far that surface is, for eg_beam_lay.frag.
#define AIR
#include "eg_beam.glsl"
layout(set = 0, binding = 1) uniform sampler2D depth;       // the side targets' (eg_side.h)
layout(location = 0) out vec4 o_col;

void main() {
    const vec2 at = min((floor(gl_FragCoord.xy) + 0.5) * float(l.n.z), l.size.xy - 0.5);
    const float z = texelFetch(depth, ivec2(at) + l.n.y, 0).x;
    const vec4 p = l.world * vec4(at, z > 0.0 ? z : 1e-5, 1.0);
    const vec3 to = p.xyz / p.w;
    const float len = length(to), far = min(len, 60.0);
    const vec3 dir = to / max(len, 1e-4);
    const float noise = fract(52.9829189 * fract(dot(gl_FragCoord.xy + 5.588238 * float(l.n.w & 31), vec2(0.06711056, 0.00583715))));
    // what of the way lies in the box of air
    const vec3 d = mix(dir, vec3(1e-5), lessThan(abs(dir), vec3(1e-5))), s = -l.air.xyz / d, t = (kSize - l.air.xyz) / d, lo = min(s, t), hi = max(s, t);
    const float from = max(max(lo.x, max(lo.y, lo.z)), 0.0), end = min(min(hi.x, min(hi.y, hi.z)), far);
    vec3 sum = vec3(0.0);
    if (end > from) {
        const int kSteps = 32;
        const float each = (end - from) / float(kSteps);
        for (int i = 0; i < kSteps; ++i) {
            const float m = from + (float(i) + noise) * each;
            sum += Lit(dir * m) * smoothstep(0.3, 2.0, m);      // (nothing right before the eyes)
        }
        sum *= each * 0.1;
    }
    o_col = vec4(sum, min(len, 1000.0));
}
