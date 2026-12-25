// What a sky's shaders have beside (-DSKY: engine/eg_part.*): its picture without the
// GS's coarse steps, and with [renderer] sky = enhanced what lies between the texels as well.  SKY_SIZE is the texture's size,
// Texel(i, size) one texel of it.
layout(std140, set = 1, binding = 3) uniform SkyConst {
    vec4 inv[4];        // clip -> world, rows
    vec4 eye;           // where the camera is; w: 1 = it is known
    vec4 move;          // a dome all around goes with the camera: that, in clip space
    vec4 region;        // the part of the texture it is: x, y, width, height in texels
    vec4 look;          // x: kind (sky_kinds.h; 0: as the game has it), y: bit 0 repeats along s, bit 1 along t, z: its depth, 0 as it is
    vec4 amount;        // detail, wide, tall (sky_kinds.h); w: the size of a point of light, high-res pixels
    vec4 drift;         // xy: how far the wind has come, in texels of the noise; z: sky_kinds.h pole
} sky;

#ifndef SKY_VERTEX
layout(set = 1, binding = 0) uniform sampler2D sky_a;       // CLOUDS, PICTURE, PLAIN: the picture at four times its size, DOME: at eight; STARS: what is behind them
layout(set = 1, binding = 1) uniform sampler2D sky_b;       // CLOUDS: the same without its clouds; STARS: per texel where the star in it is, and how bright
layout(set = 1, binding = 2) uniform sampler2D sky_c;       // STARS: its colour; a: a bit for each of the eight texels around that has one
layout(set = 1, binding = 4) uniform sampler2D sky_noise;   // four of them, tileable, 0.5 +- 1/6
const int kStars = 1, kClouds = 2, kDome = 3, kPicture = 4, kPlain = 5, kNight = 6;

// GS texels of the region -> its images' coordinates.  Where it does not repeat it ends in the middle of the last texel.
vec2 SkyAt(vec2 p) {
    const vec2 lim = clamp(p, vec2(0.5), sky.region.zw - 0.5);
    const int rep = int(sky.look.y);
    return vec2((rep & 1) != 0 ? p.x : lim.x, (rep & 2) != 0 ? p.y : lim.y) / sky.region.zw;
}
// The GS's bilinear filter, but not in sixteen steps
vec3 SkyPlain(vec2 st) {
    const ivec2 size = SKY_SIZE;
    const vec2 uv = st * vec2(size) - 0.5, f = fract(uv);
    const ivec2 i = ivec2(floor(uv));
    return mix(mix(Texel(i, size).rgb, Texel(i + ivec2(1, 0), size).rgb, f.x),
               mix(Texel(i + ivec2(0, 1), size).rgb, Texel(i + ivec2(1, 1), size).rgb, f.x), f.y);
}
// A layer of cloud over the land, bent down to the horizon.  x: how thick it is, about 0 +- 0.5, y, z: which way it pushes
vec3 SkyWisps(vec3 way, float fine) {
    const vec2 q = way.xz / (max(way.y, 0.0) + 0.16) * 0.137;         // (the noise's own coordinates: 70 of its 512 texels)
    const vec2 off = sky.drift.xy / 512.0;
    const vec2 far = (texture(sky_noise, q + off).xy - 0.5) * 0.09;
    const vec2 p = q * fine + far + off * 0.6;
    const vec4 a = texture(sky_noise, p + vec2(0.078, 0.176)), l = texture(sky_noise, p + vec2(0.068, 0.170));
    const vec4 f = texture(sky_noise, q * fine * 3.3 + far * 1.4 + off * 1.5);
    const float thick = (a.x * 0.75 + f.x * 0.25 - 0.5) * 3.0 + (a.x - l.x) * 2.2 + (f.y - 0.5) * 0.3;
    return vec3(thick, (a.y - 0.5) * 5.0 + (f.y - 0.5) * 3.0, (f.y - 0.5) * 4.0 - (a.y - 0.5) * 2.0);
}
// The bright dots as what they stand for: a point in each texel that had one, a few pixels wide however large the texel is
vec3 SkyStars(vec2 p) {
    vec3 c = textureLod(sky_a, SkyAt(p), 0.0).rgb;
    const vec2 dx = dFdx(p), dy = dFdy(p);
    const float det = dx.x * dy.y - dx.y * dy.x;
    if (abs(det) < 1e-12) return c;
    const mat2 px = mat2(dy.y, -dx.y, -dy.x, dx.x) / det;        // texels -> pixels
    const float texel = 1.0 / sqrt(abs(det));                    // how large one is, in pixels: a star stays in its own, and gives no more light than it
    const ivec2 at = ivec2(floor(p)), size = ivec2(sky.region.zw);
    const int rep = int(sky.look.y);
    if (((rep & 1) == 0 && (at.x < 0 || at.x >= size.x)) || ((rep & 2) == 0 && (at.y < 0 || at.y >= size.y))) return c;
    const int around = int(texelFetch(sky_c, (at % size + size) % size, 0).a * 255.0 + 0.5);
    for (int k = 0; k < 9; ++k) {
        if (k != 4 && (around >> (k < 4 ? k : k - 1) & 1) == 0) continue;
        ivec2 i = at + ivec2(k % 3 - 1, k / 3 - 1);
        const vec2 mid = vec2(i) + 0.5;
        i = (i % size + size) % size;
        const vec4 s = texelFetch(sky_b, i, 0);
        if (s.z == 0.0) continue;
        const float bright = s.z * 3.0;
        const vec2 away = px * (mid + s.xy * 2.0 - 1.0 - p);
        const float r = clamp(sky.amount.w * (0.46 + 0.34 * clamp(bright - 0.5, 0.0, 1.6)), 0.7, max(0.5 * texel, 0.7)), far = dot(away, away);
        float light = exp(-far / (2.0 * r * r)) * min(pow(bright, 0.75) * 1.5, 1.15);
        light += exp(-sqrt(far) / (r * 2.6)) * clamp(bright - 0.9, 0.0, 1.0) * 0.1;
        c += texelFetch(sky_c, i, 0).rgb * light * min(texel * texel / (5.0 * r * r), 1.0);
    }
    return c;
}
// A random number of a cell, 0..1
vec3 SkyHash(vec3 p) {
    p = fract(p * vec3(0.1031, 0.1030, 0.0973));
    p += dot(p, p.yxz + 33.33);
    return fract((p.xxy + p.yxx) * p.zyx);
}
// Stars in cells of a cube round the camera, n to a side of it: one in some, somewhere in it, white to a warm or a cool tint.
// pixel: how wide one is, in radians
vec3 SkyStarsAt(vec3 way, float n, float many, float pixel) {
    const vec3 a = abs(way);
    const int axis = a.x > a.y && a.x > a.z ? 0 : a.y > a.z ? 1 : 2;
    const vec2 uv = (axis == 0 ? way.yz : axis == 1 ? way.xz : way.xy) / a[axis];
    const vec2 cell = floor((uv * 0.5 + 0.5) * n);
    vec3 light = vec3(0.0);
    for (int k = 0; k < 9; ++k) {           // (a star near the edge of its cell lights the next one's pixels too)
        const vec2 c = cell + vec2(k % 3 - 1, k / 3 - 1);
        const vec3 h = SkyHash(vec3(c, float(axis) * 157.0 + sign(way[axis]) * 31.0 + n));
        if (h.x > many) continue;
        const vec2 at = ((c + 0.2 + 0.6 * h.yz) / n) * 2.0 - 1.0;
        const vec3 p = normalize(axis == 0 ? vec3(sign(way.x), at) : axis == 1 ? vec3(at.x, sign(way.y), at.y) : vec3(at, sign(way.z)));
        const float far = acos(clamp(dot(p, way), -1.0, 1.0)) / max(pixel, 1e-6);       // in pixels
        const float bright = pow(h.y * h.z, 2.2) * 0.9 + 0.12, r = 0.45 + 0.2 * min(bright, 1.0);
        const vec3 tint = h.z > 0.5 ? mix(vec3(1.0), vec3(1.0, 0.9, 0.78), h.x / many) : mix(vec3(1.0), vec3(0.78, 0.86, 1.0), h.x / many);
        light += exp(-far * far / (2.0 * r * r)) * bright * tint;
    }
    return light;
}
// sky_night.cpp: space over Kukai, as cf2020 shows it (MC_KUK02 utyuu): a dark navy, lighter toward the colony along the
// horizon, and sparse stars of a pixel, none of them near white (there the brightest is about half).  0..1
vec3 SkyNight(vec3 way) {
    const float up = way.y, pixel = length(fwidth(way));
    vec3 c = mix(vec3(0.17, 0.21, 0.25), vec3(0.12, 0.13, 0.18), smoothstep(-0.02, 0.45, up));
    if (up < 0.0) return c * smoothstep(-0.25, 0.0, up);
    const vec3 stars = SkyStarsAt(way, 90.0, 0.035, pixel) + SkyStarsAt(way, 200.0, 0.02, pixel) * 0.45;
    return c + stars * 0.5 * smoothstep(0.0, 0.12, up);
}
// The picture's upper edge, all of it: a dome's top has no picture, only that row of texels running together in one point
vec3 SkyTop(ivec2 size) {
    vec3 c = vec3(0.0);
    for (int i = 0; i < 8; ++i) c += Texel(ivec2(sky.region.xy + vec2((float(i) + 0.5) * sky.region.z / 8.0, 0.5)), size).rgb;
    return c / 8.0;
}
// Where it is light it nears white and never gets there, with the light of the vertices on it: a cloud keeps its shape
vec3 SkyRoll(vec3 c, vec3 light, float from) {
    const vec3 l = max(light / 128.0, vec3(0.01)), x = c * l;
    return mix(x, from + (0.97 - from) * (1.0 - exp((from - x) / (0.97 - from))), step(vec3(from), x)) / l;
}
// 0..255, not whole numbers.  light: the vertices' colour, by which it will be multiplied
vec4 SkySample(vec2 st, vec4 clip, vec3 light) {
    const ivec2 size = SKY_SIZE;
    const float a = floor(Texel(ivec2(floor(st * vec2(size))), size).a * 255.0 + 0.5);
    const int kind = int(sky.look.x);
    const vec3 w = sky.inv[0].xyz * clip.x + sky.inv[1].xyz * clip.y + sky.inv[2].xyz * clip.z + sky.inv[3].xyz * clip.w;
    float top = 0.0;
    if (sky.drift.z > 0.0 && sky.eye.w != 0.0 && w.y > sky.drift.z) {
        st.y = (sky.region.y + 0.5) / float(size.y);
        top = smoothstep(0.0, 1.0, (w.y / sky.drift.z - 1.0) * 7.0);
    }
    if (kind == 0) return vec4((top > 0.0 ? mix(SkyPlain(st), SkyTop(size), top) : SkyPlain(st)) * 255.0, a);
    const vec2 p = st * vec2(size) - sky.region.xy;
    if (kind == kStars) return vec4(SkyStars(p) * 255.0, a);
    if (kind == kNight)         // (the dim light on the ball, sky_night.cpp: taken out again)
        return vec4((sky.eye.w != 0.0 ? SkyNight(normalize(w - sky.eye.xyz)) : vec3(0.0)) * 255.0 * 128.0 / max(light, vec3(1.0)), a);
    if (kind == kPicture || kind == kPlain || sky.amount.x == 0.0 || sky.eye.w == 0.0) return vec4(textureLod(sky_a, SkyAt(p), 0.0).rgb * 255.0, a);

    const vec3 way = normalize(w - sky.eye.xyz);
    const float up = degrees(asin(clamp(way.y, -1.0, 1.0)));
    if (kind == kDome) {
        // (cf0230: the picture goes round twice, its middle is at 10 degrees)
        const vec2 at = vec2((atan(way.x, way.z) / 3.14159265 + 0.444) * sky.region.z, clamp(1.0 - (up + 2.6) / 52.6, 0.0, 1.0) * sky.region.w);
        vec3 c = textureLod(sky_a, vec2(at.x, clamp(at.y, 0.5, sky.region.w - 0.5)) / sky.region.zw, 0.0).rgb;
        if (up > 42.0) c = mix(c, SkyTop(size), smoothstep(42.0, 75.0, up));
        const float haze = pow(clamp((up - 1.5) / 16.0, 0.0, 1.0), 0.8);
        return vec4(SkyRoll(c * (1.0 + SkyWisps(way, 1.1).x * haze * sky.amount.x), light, 0.68) * 255.0, a);
    }
    const float haze = clamp((up - 1.0) / 10.0, 0.0, 1.0);
    const vec3 n = SkyWisps(way, 1.8) * haze;
    vec3 c = textureLod(sky_a, SkyAt(p + n.yz * sky.amount.yz), 0.0).rgb, g = textureLod(sky_b, SkyAt(p), 0.0).rgb;
    if (top > 0.0) {
        const vec3 all = SkyTop(size);
        c = mix(c, all, top), g = mix(g, all, top);
    }
    return vec4((g + (c - g) * clamp(1.0 + n.x * 0.75, 0.6, 1.8)) * (1.0 + n.x * sky.amount.x) * 255.0, a);
}
// What eight bits cannot show is in how often a pixel is one step brighter: no bands.  The same in every picture
float SkyDither() {
    return fract(52.9829189 * fract(dot(floor(gl_FragCoord.xy), vec2(0.06711056, 0.00583715)))) - 0.5;
}
#endif
