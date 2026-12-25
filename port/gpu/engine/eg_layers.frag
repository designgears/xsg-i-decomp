#version 450
// A figure's silhouette taken apart by how high over its feet it is, so that each layer can be blurred by its own distance (eg_shadow.frag).
// A layer has all the figure has there, also over a lower one: else the body's would have a hole where the sole is, and a pale ring round it.
layout(push_constant) uniform Pass { vec4 height; } pass;       // metres the depth spans, those under the feet, the figure's height
layout(set = 0, binding = 0) uniform sampler2D upper;
layout(set = 0, binding = 1) uniform sampler2D lower;
layout(set = 0, binding = 2) uniform sampler2D ground;
layout(location = 0) out vec4 o_layer;
layout(location = 1) out vec2 o_ground;     // covered, and there: the height of the room's surface under it

void main() {
    const ivec2 o = ivec2(gl_FragCoord.xy);
    const float top = texelFetch(upper, o, 0).x;
    if (top == 0.0) discard;
    const vec4 at = vec4(0.0, 0.15, 0.45, 1.0);
    // from the lower surface to the upper one it is taken to be solid
    const vec2 h = (vec2(texelFetch(lower, o, 0).x, top) * pass.height.x - pass.height.y) / pass.height.z;
    const vec4 q = clamp(at, vec4(h.x), vec4(max(h.x, h.y)));
    o_layer.x = 1.0 - smoothstep(at.x, at.y, q.x);
    o_layer.y = smoothstep(at.x, at.y, q.y) - smoothstep(at.y, at.z, q.y);
    o_layer.z = smoothstep(at.y, at.z, q.z) - smoothstep(at.z, at.w, q.z);
    o_layer.w = smoothstep(at.z, at.w, q.w);
    o_ground = vec2(1.0, texelFetch(ground, o, 0).x);
}
