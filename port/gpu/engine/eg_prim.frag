#version 450
// The GS's texture function, alpha test and fog for the prims of the packets; eg_prim.cpp takes a prim apart into the draws a card can blend.
struct Draw {
    ivec4 mode;         // TFX | TCC << 2 | TME << 3 | FGE << 4 | linear << 5 | a buffer of ours << 6 | without alpha (CT24) << 7 | FBA << 8 | Prim::low << 9 | a film's picture, enlarged (Sharp) << 11 | beside 4:3 into black (pic: its edges, the fade's width) << 12 | soft (Soft) << 13; ATST; AREF; how << 4 | it is subtracted << 2 | side
    ivec4 wrap;         // CLAMP's modes for S and T, the texture's size as TEX0 has it
    ivec4 region;       // MINU / MSKU, MAXU / FIXU, MINV / MSKV, MAXV / FIXV
    ivec4 window;       // where the image begins in the texture; a buffer: the pixels of it that CLAMP allows, first and last; zw, soft: its smallest shape's width and height in sixteenths of the GS's pixels
    vec4 fogcol;        // w: ALPHA.FIX, or -1: the pixel's alpha counts
    vec4 pic;           // a buffer: pixels of ours for one of the GS's, the GS's pixels left of its picture; w: those left of the target's
};
layout(std430, set = 0, binding = 0) readonly buffer Draws { Draw draw[]; };
#define d draw[v_draw]
layout(set = 0, binding = 1) uniform sampler2D tex;     // RGBA8; an image: alpha = the GS's byte (0x80 = 1.0); a buffer: 1 = 0x80
layout(set = 0, binding = 2) uniform sampler2D under;   // the side targets' depth (eg_side.h): the opaque surfaces alone
layout(set = 0, binding = 3) uniform sampler2D whose;   // ... and their base: a = Class | flags << 4 (eg_draw.h)
layout(push_constant) uniform Pass {
    vec4 target;        // (the vertices')
    vec4 lens;          // under's depth in metres: lens.x / (depth * lens.y + lens.z); w: its margin, below 0: nothing under
    vec2 metre;         // metres of one of the GS's pixels across and down, at a metre from the camera
} pass;

layout(location = 0) in vec4 v_col;
layout(location = 1) in vec3 v_st;
layout(location = 2) in float v_fog;
layout(location = 3) flat in int v_draw;
layout(location = 0) out vec4 o_col;
#ifdef DUAL
layout(location = 0, index = 1) out vec4 o_fac;     // the blend's factor, where it is not the alpha written (eg_prim.cpp Blends)
#endif

// mode.w >> 4
const int kPlain = 0, kProduct = 1, kLerp = 2, kUnder = 3, kOver = 4, kOverDest = 5, kFactor = 6, kMarked = 7, kSync = 8, kMark = 9, kWhole = 10, kFade = 11, kRest = 12;

int Wrap(int i, int size, int mode, int lo, int hi) {
    if (mode == 0) return i & (size - 1);
    if (mode == 1) return clamp(i, 0, size - 1);
    if (mode == 2) return clamp(i, lo, hi);
    return (i & lo) | hi;
}
vec4 Texel(ivec2 i) {
    if ((d.mode.x & 64) != 0) return floor(texelFetch(tex, clamp(i, d.window.xy, d.window.zw), 0) * vec4(255.0, 255.0, 255.0, 128.0) + 0.5);
    i = ivec2(Wrap(i.x, d.wrap.z, d.wrap.x, d.region.x, d.region.y), Wrap(i.y, d.wrap.w, d.wrap.y, d.region.z, d.region.w)) - d.window.xy;
    return floor(texelFetch(tex, i, 0) * 255.0 + 0.5);
}
// A film's picture enlarged to our pixels (Catmull-Rom; eg_prim.cpp clamps it to the film): nearest left uneven steps that crawl as it moves,
// linear is soft
vec4 Sharp(vec2 uv) {
    uv -= 0.5;
    const ivec2 i = ivec2(floor(uv));
    const vec2 f = fract(uv), f2 = f * f, f3 = f2 * f;
    const vec2 w[4] = vec2[4](0.5 * (-f3 + 2.0 * f2 - f), 0.5 * (3.0 * f3 - 5.0 * f2) + 1.0, 0.5 * (-3.0 * f3 + 4.0 * f2 + f), 0.5 * (f3 - f2));
    vec4 c = vec4(0.0);
    for (int y = 0; y < 4; ++y) {
        vec4 row = vec4(0.0);
        for (int x = 0; x < 4; ++x) row += Texel(i + ivec2(x - 1, y - 1)) * w[x].x;
        c += row * w[y].y;
    }
    return floor(clamp(c, 0.0, 255.0) + 0.5);
}
// Linear in sixteenths, at the pixels of the image read
vec4 Linear(vec2 uv) {
    uv -= 0.5;
    const ivec2 i = ivec2(floor(uv));
    const vec2 f = floor(fract(uv) * 16.0) / 16.0;
    return mix(mix(Texel(i), Texel(i + ivec2(1, 0)), f.x), mix(Texel(i + ivec2(0, 1)), Texel(i + ivec2(1, 1)), f.x), f.y);
}
vec2 Ours(vec2 uv) { return (uv - 0.5 + vec2(d.pic.y, 0.0)) * d.pic.xz + 0.5; }     // a buffer's texels of the GS: our pixels of it
// A sprite 1:1 with a buffer of ours that is larger than the GS's, read with the bilinear filter: the GS mixes the two texels on each side
// of where its pixel's corner falls, one texel apart, which blurs what is copied off half a texel (ev2420's shadow: copied over to the
// other half of its picture and back, 3x3 texels).  At our pixels the two would lie a pixel of ours apart and only move it, so each is
// taken a texel of the GS away, in the same mix, as near as it is to the corner of our own pixel.
vec4 Apart(vec2 uv) {
    const vec2 at = (gl_FragCoord.xy - 0.5) / d.pic.xz - vec2(d.pic.w, 0.0);       // where our pixel is in the GS's
    const vec2 f = floor(fract(uv - at - 0.5) * 16.0) / 16.0, o = uv - f;
    return mix(mix(Linear(Ours(o)), Linear(Ours(o + vec2(1.0, 0.0))), f.x), mix(Linear(Ours(o + vec2(0.0, 1.0))), Linear(Ours(o + 1.0)), f.x), f.y);
}
vec4 Sample(bool one) {         // nearest, or linear in sixteenths
    vec2 uv = v_st.xy / v_st.z * vec2(d.wrap.zw) + 1.0 / 256.0;     // (a hair, so that a texel's edge does not fall to the one before)
    if (one) return floor(Apart(uv));
    if ((d.mode.x & 64) != 0) uv = Ours(uv);
    if ((d.mode.x & 2048) != 0) return Sharp(uv);
    if ((d.mode.x & 32) == 0) return Texel(ivec2(floor(uv)));
    uv -= 0.5;
    const ivec2 i = ivec2(floor(uv));
    vec2 f = floor(fract(uv) * 16.0);
    // Where a sprite goes 1:1 with its texture and is not aligned to the pixels, the GS comes out below: 9/16 are 8/16 there, and the
    // next texel has no part in it (the layers of the defocus had dark rims)
    f = mix(f, vec2(0.0), bvec2((d.mode.x & 512) != 0 && f.x == 1.0, (d.mode.x & 1024) != 0 && f.y == 1.0)) / 16.0;
    return floor(mix(mix(Texel(i), Texel(i + ivec2(1, 0)), f.x), mix(Texel(i + ivec2(0, 1)), Texel(i + ivec2(1, 1)), f.x), f.y));
}

float Metres(float depth) { return pass.lens.x / (depth * pass.lens.y + pass.lens.z); }
// Soft particles, an addition of ours (eg_prim.cpp Softens): an effect fades out within kSoft of an opaque surface of the room behind it, so that it
// does not end in a straight line where it goes into the floor.  Not where it lies along that surface (a mark on the ground): there it would go;
// nor before a figure, which it would leave without the glow about it.  A small sprite fades over a quarter of its size at most: the sparks
// and flames that stand on the floor (cf9024's) went faint all over within the 30 cm.
const float kSoft = 0.3;        // metres
float Soft(vec2 slope) {
    const ivec2 o = ivec2(gl_FragCoord.xy) + int(pass.lens.w);
    const float there = texelFetch(under, o, 0).x;
    if (there <= 0.0 || (int(texelFetch(whose, o, 0).a * 255.0 + 0.5) & 0x40) != 0) return 1.0;
    const float z = Metres(gl_FragCoord.z), back = Metres(there), apart = back - z;
    const float reach = min(kSoft, 0.25 * z * min(float(d.window.z) * pass.metre.x, float(d.window.w) * pass.metre.y) / 16.0);
    if (apart >= reach || reach <= 0.0) return 1.0;
    const float x = texelFetch(under, o + ivec2(1, 0), 0).x, y = texelFetch(under, o + ivec2(0, 1), 0).x;
    const vec2 its = vec2(x > 0.0 ? Metres(x) - back : 0.0, y > 0.0 ? Metres(y) - back : 0.0), own = -z * z * pass.lens.y / pass.lens.x * slope;
    if (length(own - its) < 0.25 * length(its) + 1e-4 * z) return 1.0;
    return smoothstep(0.0, 1.0, max(apart, 0.0) / reach);
}

void main() {
    const int how = d.mode.w >> 4, side = d.mode.w & 3, tfx = d.mode.x & 3;
    const vec2 slope = vec2(dFdx(gl_FragCoord.z), dFdy(gl_FragCoord.z));      // (before any discard)
    const bool tcc = (d.mode.x & 4) != 0, less = (d.mode.w & 4) != 0;
    if (how == kSync) {
        if (texelFetch(tex, ivec2(gl_FragCoord.xy), 0).a < 0.998) discard;
        o_col = vec4(0.0);
        return;
    }
    vec4 c = floor(v_col + 1.0 / 64.0);
    if (how == kMarked) {       // the picture times the colour, laid over the picture: a factor for it
        o_col = vec4(1.0 + (c.rgb / 128.0 - 1.0) * (d.fogcol.w / 128.0), float(d.mode.z) / 128.0);
        return;
    }
    // (before any discard: how the texture runs over the pixels)
    const vec2 ux = dFdx(v_st.xy / v_st.z * vec2(d.wrap.zw)) * d.pic.x, uy = dFdy(v_st.xy / v_st.z * vec2(d.wrap.zw)) * d.pic.z;
    const bool one = (d.mode.x & (64 | 32)) == (64 | 32) && (d.pic.x > 1.0 || d.pic.z > 1.0) && all(lessThan(abs(vec4(ux - vec2(1.0, 0.0), uy - vec2(0.0, 1.0))), vec4(1.0 / 64.0)));
    if ((d.mode.x & 8) != 0) {
        vec4 t = Sample(one);
        if ((d.mode.x & 128) != 0) t.a = 128.0;
        if (tfx == 0) {
            c.rgb = min(floor(t.rgb * c.rgb / 128.0), vec3(255.0));
            if (tcc) c.a = min(floor(t.a * c.a / 128.0), 255.0);
        } else if (tfx == 1) {
            c.rgb = t.rgb;
            if (tcc) c.a = t.a;
        } else {
            c.rgb = min(floor(t.rgb * c.rgb / 128.0) + c.a, vec3(255.0));
            if (tcc) c.a = tfx == 2 ? min(t.a + c.a, 255.0) : t.a;
        }
    }
    if ((d.mode.x & 4096) != 0) {     // a picture with no more beside 4:3 (eg_prim.cpp, dark): its edge's texels fade into black there
        const float past = max(d.pic.x - gl_FragCoord.x, gl_FragCoord.x - d.pic.y);
        c.rgb = floor(c.rgb * (1.0 - smoothstep(0.0, d.pic.z, past)));
    }
    if (side != 0) {
        const int atst = d.mode.y;
        const float ref = float(d.mode.z);
        const bool passes = atst == 1 || (atst == 2 && c.a < ref) || (atst == 3 && c.a <= ref) || (atst == 4 && c.a == ref) ||
                            (atst == 5 && c.a >= ref) || (atst == 6 && c.a > ref) || (atst == 7 && c.a != ref);
        if (passes != (side == 1)) discard;
    }
    if ((d.mode.x & 16) != 0) c.rgb = floor((v_fog * c.rgb + (255.0 - v_fog) * d.fogcol.rgb) / 256.0);
    const float a = (d.fogcol.w < 0.0 ? c.a : d.fogcol.w) / 128.0 * ((d.mode.x & 8192) != 0 && pass.lens.w >= 0.0 ? Soft(slope) : 1.0);
    o_col = vec4(c.rgb / 255.0, (d.mode.x & 256) != 0 ? 1.0 : c.a / 128.0);
#ifdef DUAL
    const float own = o_col.a;
#endif
    // Where the card rounds the GS rounds the whole down: what is added is cut off, what is subtracted goes up (many thin layers show it)
    if (how == kProduct) {
        o_col.rgb = (less ? ceil(c.rgb * a) : floor(c.rgb * a)) / 255.0;
    } else if (how == kLerp || how == kUnder) {
        if (how == kUnder && a > 1.0) discard;
        o_col = vec4(max(c.rgb + (less ? 0.498 : -0.498) / max(a, 0.004), vec3(0.0)) / 255.0, a);
    } else if (how == kWhole) {         // Cd * a + Cs
        o_col.a = a;
    } else if (how == kFade) {          // Cd * a, or Cd - Cd * a, of a copy: the card would round, half a step too bright in every picture of a fade
        const vec3 was = floor(texelFetch(tex, ivec2(gl_FragCoord.xy), 0).rgb * 255.0 + 0.5);
        o_col.rgb = (less ? was - ceil(was * a) : min(floor(was * a), vec3(255.0))) / 255.0;
    } else if (how == kRest) {          // Cd * a + Cs * (1 - a)
        o_col = vec4(max(c.rgb - 0.498 / max(1.0 - a, 0.004), vec3(0.0)) / 255.0, a);
    } else if (how == kOver) {
        if (a <= 1.0) discard;
        o_col = vec4(o_col.rgb * a, a - 1.0);
    } else if (how == kOverDest) {
        if (a <= 1.0) discard;
        o_col.rgb = vec3(a - 1.0);
    } else if (how == kFactor) {
        o_col.rgb = vec3(a);
    } else if (how == kMark) {
        o_col.a = o_col.a >= 1.0 ? 1.0 : 0.0;
    }
#ifdef DUAL
    o_fac = vec4(o_col.a);
    o_col.a = own;
#endif
}
