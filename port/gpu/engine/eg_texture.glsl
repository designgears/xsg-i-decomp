// One draw of a part: its texture as the GS reads it, the texture function, the alpha test.  Included by eg_part.frag, eg_side.frag, eg_depth.frag;
// `d` is the draw.
struct Draw {
    ivec4 at;
    ivec4 mode;         // TFX | TCC << 2 | TME << 3 | FGE << 4 | linear << 5 | a buffer of ours << 6 | without alpha (CT24) << 7 | the side left out << 8 (1 front, 2 back) | cut << 10 | into the screen << 13; ATE | ATST << 1 | AFAIL << 4; AREF; how the blend takes alpha: 0 As, 2 FIX, | 4: its product alone, | 8: taken away
    ivec4 wrap;         // CLAMP's modes for S and T, the texture's size as TEX0 has it
    ivec4 region;       // MINU / MSKU, MAXU / FIXU, MINV / MSKV, MAXV / FIXV
    ivec4 window;       // where the image begins in the texture; a buffer: the pixels of it that CLAMP allows, first and last
    vec4 fogcol;        // w: ALPHA.FIX
    vec4 pic;           // a buffer: pixels of ours for one of the GS's, the GS's pixels left of its picture
    ivec4 side;         // eg_side.*: where the part was (quad[], or -1) and how many matrices it had then, its way into the world, class | flags << 4 | number << 16
};
layout(std430, set = 0, binding = 1) readonly buffer Draws { Draw draw[]; };
#define d draw[v_draw]
layout(set = 0, binding = 2) uniform sampler2D tex;     // RGBA8, alpha = the GS's byte (0x80 = 1.0)


// An opaque draw into more than eight bits: its colour is not cut off, so that what lies between two steps is there for the dither
#ifdef SKY
vec4 SkySample(vec2 st, vec4 clip, vec3 light);     // ../sky.glsl
#define FINE true
#else
#define FINE ((d.mode.x & 4096) != 0)
#endif
vec3 Whole(vec3 c) { return FINE ? c : floor(c); }
int Wrap(int i, int size, int mode, int lo, int hi) {
    if (mode == 0) return i & (size - 1);
    if (mode == 1) return clamp(i, 0, size - 1);
    if (mode == 2) return clamp(i, lo, hi);
    return (i & lo) | hi;
}
vec4 Texel(ivec2 i) {
    if ((d.mode.x & 64) != 0) return texelFetch(tex, clamp(i, d.window.xy, d.window.zw), 0) * vec4(1.0, 1.0, 1.0, 128.0 / 255.0);
    return texelFetch(tex, ivec2(Wrap(i.x, d.wrap.z, d.wrap.x, d.region.x, d.region.y), Wrap(i.y, d.wrap.w, d.wrap.y, d.region.z, d.region.w)) - d.window.xy, 0);
}
#include "eg_surface.glsl"
vec4 Sample(vec2 st) {      // nearest, or linear in sixteenths; before any discard: Smooth goes by how the texture runs over the pixels
    if ((d.mode.x & 2048) != 0) return Smooth(tex, st, d.wrap, d.window, d.pic);
    vec2 uv = st * vec2(d.wrap.zw);
    if ((d.mode.x & (64 | 32)) == (64 | 32) && (d.at.z >> 16 & 2) != 0 && (d.pic.x > 1.0 || d.pic.z > 1.0)) {
        /* A picture of ours a light throws on a room (set 3), with the bilinear filter: mixed as the GS does, between its texels, each as
           our first pixel of it has it (where the GS's pixel samples).  Mixed between our pixels it was as sharp as we draw it, where the
           game's is its texels enlarged (ev2420's shadow on the wall) */
        uv -= 0.5;
        const vec2 f = FINE ? fract(uv) : floor(fract(uv) * 16.0) / 16.0, o = floor(uv) + vec2(d.pic.y, 0.0);
        const ivec2 a = ivec2(ceil(o * d.pic.xz - 1.0 / 256.0)), b = ivec2(ceil((o + 1.0) * d.pic.xz - 1.0 / 256.0));
        return mix(mix(Texel(a), Texel(ivec2(b.x, a.y)), f.x), mix(Texel(ivec2(a.x, b.y)), Texel(b), f.x), f.y);
    }
    if ((d.mode.x & 64) != 0) uv = (uv - 0.5 + vec2(d.pic.y, 0.0)) * d.pic.xz + 0.5;
    if ((d.mode.x & 32) == 0) return Texel(ivec2(floor(uv)));
    uv -= 0.5;
    const ivec2 i = ivec2(floor(uv));
    const vec2 f = FINE ? fract(uv) : floor(fract(uv) * 16.0) / 16.0;
    return mix(mix(Texel(i), Texel(i + ivec2(1, 0)), f.x), mix(Texel(i + ivec2(0, 1)), Texel(i + ivec2(1, 1)), f.x), f.y);
}


// The colour with the texture laid on, both in the GS's numbers (0 to 255, alpha 128 = 1.0); t: the texture alone
vec4 Textured(vec4 c, vec2 st, out vec4 t) {
    const int tfx = d.mode.x & 3;
    const bool tcc = (d.mode.x & 4) != 0;
    t = vec4(255.0, 255.0, 255.0, 128.0);
    if ((d.mode.x & 8) != 0) {
#ifdef SKY
        t = SkySample(st, v_clip, c.rgb);
#else
        t = Sample(st) * 255.0;
#endif
        t = vec4(FINE ? t.rgb : floor(t.rgb + 0.5), floor(t.a + 0.5));
        if ((d.mode.x & 128) != 0) t.a = 128.0;
        if (tfx == 0) {
            c.rgb = min(Whole(t.rgb * c.rgb / 128.0), vec3(255.0));
            if (tcc) c.a = min(floor(t.a * c.a / 128.0), 255.0);
        } else if (tfx == 1) {
            c.rgb = t.rgb;
            if (tcc) c.a = t.a;
        } else {
            c.rgb = min(Whole(t.rgb * c.rgb / 128.0) + c.a, vec3(255.0));
            if (tcc) c.a = tfx == 2 ? min(t.a + c.a, 255.0) : t.a;
        }
    }
    return c;
}
// false: the alpha test leaves the pixel out (FB_ONLY passes; its depth is the pipeline's)
bool Passes(float a) {
    if ((d.mode.y & 1) == 0 || (d.mode.y >> 4 & 3) == 1) return true;
    const int atst = d.mode.y >> 1 & 7;
    const float ref = float(d.mode.z);
    return atst == 1 || (atst == 2 && a < ref) || (atst == 3 && a <= ref) || (atst == 4 && a == ref) || (atst == 5 && a >= ref) || (atst == 6 && a > ref) || (atst == 7 && a != ref);
}
