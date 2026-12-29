// The lit air of a room ([renderer] light_beams; eg_beam.cpp), for the beams and the dust in them.
layout(std140, set = 0, binding = 0) uniform Beams {
    mat4 world;             // pixel, depth -> place, seen from the camera
    mat4 back;              // place, seen from the camera -> pixel, depth (in front: w > 0)
    ivec4 n;                // y: the side targets' margin, z: pixels of the picture for one of the small one, w: the picture's number
    vec4 size;              // xy: the picture's, zw: the small one's
    vec4 dust;              // xyz: the camera's place in the box of motes, 0..1; w: seconds
    vec4 air;               // xyz: the camera's place in the box of air, metres; w: strength
} l;
#ifdef AIR
layout(set = 0, binding = 3) uniform sampler3D air;         // eg_paint.h Air
const vec3 kSize = vec3(54.0, 18.0, 54.0);  // metres

// How much light the air at a place has, seen from the camera
vec3 Lit(vec3 p) {
    const vec3 q = (p + l.air.xyz) / kSize, e = min(q, 1.0 - q) * kSize;
    const float in_ = min(e.x, min(e.y, e.z));
    return in_ <= 0.0 ? vec3(0.0) : textureLod(air, q, 0.0).rgb * smoothstep(0.0, 4.0, in_) * l.air.w;
}
#endif
