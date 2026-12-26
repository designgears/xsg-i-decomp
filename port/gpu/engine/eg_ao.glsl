// Shared by the passes of the occlusion (eg_light_ao.cpp).  They work on a picture of their own size; seen from the camera: metres, z forward.
// "The scene" here is the side targets, with their margin (eg_side.h).
layout(std140, set = 0, binding = 0) uniform Occlusion {
    vec4 ray;           // x / z = ray.x * px + ray.z, y / z = ray.y * py + ray.w; px, py: the scene's pixels, their middles at .5
    vec4 lens;          // z = lens.x / (depth * lens.y + lens.z); w: the scene's pixels a metre has at z = 1
    ivec4 size;         // the scene's, ours
    mat4 turn;          // world -> camera, directions
    vec4 how;           // x strength, y radius (m), z how thick the room's things are taken to be (m), w figures
    ivec4 edge;         // x: the margin, the side targets' pixels around the picture
    vec4 bounce;        // x: how much of the light that comes back from what is near a figure falls on it (eg_ao_lay.frag BOUNCE); y: the rim's (RIM)
    vec4 up;            // xyz: the world's up, seen from the camera; w: how strongly floors mirror (eg_reflect.frag)
} l;

float Z(float depth) { return depth > 0.0 ? l.lens.x / (depth * l.lens.y + l.lens.z) : 0.0; }
vec3 At(vec2 px, float z) { return vec3((px * l.ray.xy + l.ray.zw) * z, z); }
// the scene's pixel that ours stands for
ivec2 Full(ivec2 o) { return min(ivec2((vec2(o) + 0.5) * vec2(l.size.xy) / vec2(l.size.zw)), l.size.xy - 1); }
vec2 Middle(ivec2 o) { return vec2(Full(o)) + 0.5; }
