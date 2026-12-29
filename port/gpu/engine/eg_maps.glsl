// A mod's maps for the light (eg_surface.h Look; MODS_TEXTURES.md "Normals, metal and roughness"), read where the colour's texel is:
// normals as glTF has them (x along the picture's right, y up it, z out of the surface), and glTF's metal and roughness (green the
// roughness, blue the metal).  Included by eg_part.frag and eg_side.frag with MAPS, after eg_texture.glsl; `d` is the draw.
// Mode bit 15: it has normals, bit 16: metal and roughness, bits 17 to 19: its kind (eg_kind.glsl), bit 20: the map's red is occlusion.  Call both before any discard: they take derivatives.
layout(set = 0, binding = 4) uniform sampler2D normals;
layout(set = 0, binding = 5) uniform sampler2D metal_rough;

vec2 MapAt(vec2 st) { return (st * vec2(d.wrap.zw) - vec2(d.window.xy)) * d.pic.xy; }     // (as eg_surface.glsl's Smooth)

// n tilted by the normals at st.  p: where the surface lies, in n's space; the directions of the picture along the surface come from
// how p and st change between pixels (a cotangent frame), so no tangents are needed and mirrored halves of a picture come out right.
vec3 Tilted(vec3 n, vec3 p, vec2 st) {
    const vec2 uv = MapAt(st);
    const vec3 m = texture(normals, uv).xyz * 2.0 - 1.0;
    const vec3 dp1 = dFdx(p), dp2 = dFdy(p);
    const vec2 du1 = dFdx(uv), du2 = dFdy(uv);
    const float len = length(n);
    if ((d.mode.x & 32768) == 0 || len == 0.0) return n;
    const vec3 N = n / len, a = cross(dp2, N), b = cross(N, dp1);
    const vec3 T = a * du1.x + b * du2.x, B = a * du1.y + b * du2.y;    // along the picture's u and v
    const float most = max(dot(T, T), dot(B, B));
    if (most < 1e-30) return n;
    const float k = inversesqrt(most);
    return normalize(T * k * m.x - B * k * m.y + N * max(m.z, 0.0)) * len;     // (glTF's y goes up the picture, against v)
}

// 1: nothing hides the surface from the room's light
float Occlusion(vec2 st) {
    const float v = texture(metal_rough, MapAt(st)).r;
    return (d.mode.x & 1048576) != 0 ? v : 1.0;
}
// (roughness, metal); without the map (1, 0): no shine
vec2 RoughMetal(vec2 st) {
    const vec2 v = texture(metal_rough, MapAt(st)).gb;
    return (d.mode.x & 65536) != 0 ? v : vec2(1.0, 0.0);
}
