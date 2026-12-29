#version 450
#extension GL_GOOGLE_include_directive : require
// Dust in the beams (eg_beam.cpp): motes that hang in a box round the camera and drift, each a small square, seen only where the air is lit.
#define AIR
#include "eg_beam.glsl"
layout(location = 0) out vec2 o_uv;
layout(location = 1) flat out vec4 o_col;       // a: its depth, as in the side targets

const float kBox = 14.0;                        // metres

vec3 Hash(uint i) {
    uvec3 v = uvec3(i, i * 1664525u + 1013904223u, i ^ 0x9e3779b9u) * 1664525u + 1013904223u;
    v.x += v.y * v.z, v.y += v.z * v.x, v.z += v.x * v.y;
    v ^= v >> 16u;
    v.x += v.y * v.z, v.y += v.z * v.x, v.z += v.x * v.y;
    return vec3(v & 0xffffffu) / 16777216.0;
}

void main() {
    const vec2 c = vec2(gl_VertexIndex == 1 || gl_VertexIndex == 2 || gl_VertexIndex == 4 ? 1.0 : -1.0, gl_VertexIndex == 2 || gl_VertexIndex >= 4 ? 1.0 : -1.0);
    const uint i = uint(gl_InstanceIndex);
    const vec3 h = Hash(i), g = Hash(i + 77777u);
    const float t = l.dust.w;
    // it sinks slowly, or rises, and sways (whole turns of the box in the 4096 s after which the time begins anew)
    vec3 way = round((g - vec3(0.5, 0.65, 0.5)) * vec3(8.0, 6.0, 8.0)) * t / 4096.0 * 2.0;
    way += 0.012 * sin(t * 6.2831853 / 4096.0 * round(vec3(90.0) + 300.0 * g.yzx) + 6.2831853 * h.zxy);
    const vec3 place = (fract(h + way - l.dust.xyz) - 0.5) * kBox;
    o_uv = c, o_col = vec4(0.0);
    gl_Position = vec4(0.0, 0.0, -1.0, 1.0);    // (not drawn)
    vec3 light = Lit(place);
    const float far = length(place);
    light *= smoothstep(0.5, 1.5, far) * (1.0 - smoothstep(0.35, 0.5, far / kBox));
    if (max(light.r, max(light.g, light.b)) < 0.002) return;
    const vec4 p = l.back * vec4(place, 1.0);
    if (p.w <= 0.0) return;
    // as large as it is from here, but no smaller than the picture can show: then dimmer
    const float high = l.size.y * 0.8 / far, is = mix(0.0022, 0.0045, g.x) * high, shown = max(is, 0.0011 * l.size.y);
    const float seen = is / shown;
    o_col = vec4(light * seen * mix(0.5, 2.0, g.y), p.z / p.w);
    const vec2 at = p.xy / p.w + c * shown;
    gl_Position = vec4(at / l.size.xy * 2.0 - 1.0, 0.5, 1.0);
}
