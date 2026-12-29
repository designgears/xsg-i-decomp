// The figures' maps from the light their shadows fall from, as eg_light.cpp ShadowsOf hands them on
struct Caster {
    vec4 right, up, to;     // the light's axes, to: toward it; w: so that right and up give 0 to 1 over the map, to the height over its lowest place (m)
    vec4 map;               // its corner in the image and its size, texels; w: metres it spans
    vec4 height;            // x: metres the depth spans, y: how dark, z: the figure's height, w: metres under its feet
    vec4 foot;              // x: its soles' height over the camera, y: how far it hangs over a vehicle's floor, 0: it stands
};
layout(std140, set = 0, binding = 0) uniform Light {
    mat4 world;             // pixel, depth -> place, seen from the camera
    ivec4 n;                // x: casters, y: the side targets' margin
    vec4 how;               // eg_figure.frag: how much of the light is turned, the shine
    Caster caster[32];
} l;

vec3 Direction(vec2 e) {    // (the side targets' normal)
    vec3 n = vec3(e, 1.0 - abs(e.x) - abs(e.y));
    const float t = max(-n.z, 0.0);
    n.xy += mix(vec2(t), vec2(-t), greaterThanEqual(n.xy, vec2(0.0)));
    return normalize(n);
}
