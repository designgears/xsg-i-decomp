#version 450
// Native renderer fragment stage: the GS texture function, alpha test and fog
// for one batch (TEX0/TEST/FOGCOL/ALPHA as the GS state tracker saw them).
struct State {
    vec4 fogcol;        // FOGCOL 0..255, w: ALPHA.FIX
    ivec4 mode;         // x: TFX | TCC<<2 | TME<<3 | FGE<<4, y: ATE|ATST<<1|AFAIL<<4|ZTE<<6|ZTST<<7, z: AREF, w: alpha source (0 As, 2 FIX) | 4: Cs * alpha is all the blend takes of either | 8: translucent, leaves no depth | 16: blended
    ivec4 wrap;         // x: CLAMP.WMS, y: CLAMP.WMT, z: TEX1.MMAG (1 = linear), w: TEX0.TW | TH << 4 (tex can be larger, native.cpp RegionTex0)
    ivec4 region;       // CLAMP MINU/MSKU, MAXU/FIXU, MINV/MSKV, MAXV/FIXV
};
layout(std430, set = 0, binding = 4) readonly buffer States { State state[]; };   // one per run of batches
layout(location = 8) flat in uvec4 v_row;      // native.vert Rows
#define b state[v_row.x]
layout(push_constant) uniform Pass {
    vec4 target;        // x: XYOFFSET.x/16, y: XYOFFSET.y/16, z: 1/width, w: 1/height (GS pixels)
    float zscale;       // GS Z -> depth (1/2^24)
    float scale;        // high-res pixels per GS pixel
#ifdef MID
    float t;            // native.vert
#endif
} pass;
#ifdef MID
layout(location = 9) in vec4 v_other;
#endif
layout(set = 0, binding = 1) uniform sampler2D tex;   // RGBA8, alpha = the GS byte (0x80 = 1.0)
#ifdef LATE
// A batch after replayed effects (native.cpp DrawLate), drawn over the composite.
layout(r32ui, set = 0, binding = 6) readonly uniform uimage2D z_now;     // its Z in GS units
layout(r32ui, set = 0, binding = 7) readonly uniform uimage2D kind;      // composite.comp o_kind
#endif

layout(location = 0) in vec4 v_col;
layout(location = 1) in vec2 v_st;
layout(location = 2) in float v_fog;
layout(location = 3) in vec4 v_cur;    // VU clip position, this frame
layout(location = 4) in vec4 v_prev;   // the same point last frame
#ifdef SKIN_PPL
// Characters (set 2) with [renderer] lighting = perpixel: the VU1 programs' lighting
// (native_skin.vert) evaluated per pixel from the interpolated normal, pass 0 only.
struct SkinConst {
    vec4 m[4];
    vec4 scale;
    vec4 offset;
    vec4 lmat[3];
    vec4 lcol[4];
    vec4 diffuse;
    vec4 env;
    vec4 eye;
    vec4 c970;
    vec4 uvo;
    vec4 c1008;
    vec4 mirror;
    vec4 e1004[3];
    vec4 c1009;
    ivec4 cfg;
    ivec4 cfg2;
    ivec4 cfg3;
    vec4 pm[4];
    vec4 pmirror;
    vec4 fog;
};
layout(std430, set = 0, binding = 2) readonly buffer Skins { SkinConst skin[]; };
#define s skin[v_row.y]
#define CLIP_SCALE s.scale
layout(location = 5) in vec3 v_n;
layout(location = 6) in vec3 v_p;
layout(location = 7) in vec4 v_c;
vec3 L3(vec3 v) { return s.lmat[0].xyz * v.x + s.lmat[1].xyz * v.y + s.lmat[2].xyz * v.z; }
vec3 C3(vec3 v) { return s.lcol[0].xyz * v.x + s.lcol[1].xyz * v.y + s.lcol[2].xyz * v.z; }
vec4 LitPerPixel(vec4 vertex_col) {
    // As the VU: the normal is renormalised only when the model asks for it (1008.z);
    // otherwise its length (scaled models) is part of the lighting.
    vec3 nrm = v_n;
    if ((s.cfg.w & 1) != 0 && dot(nrm, nrm) > 0.0) nrm = normalize(nrm);
    const vec3 L = max(L3(nrm), vec3(0.0));
    const vec3 lit = (s.lcol[3].xyz + C3(L) * s.diffuse.xyz) * v_c.rgb;
    vec3 rgb = min(lit, vec3(255.0));
    const int variant = s.cfg.y;
    if (variant == 1 || variant == 3) {
        vec3 v = s.eye.xyz - v_p;
        float pinv = inversesqrt(max(dot(v, v), 1e-30));
        float d = dot(vec3(s.lmat[0].w, s.lmat[1].w, s.lmat[2].w) - v_p, nrm);
        vec3 R = 2.0 * nrm * d * pinv - v * pinv;
        vec3 S = max(L3(R), vec3(0.0));
        for (int j = 0; j <= s.cfg2.x; ++j) S *= S;
        vec3 sp = C3(S) * (s.c970.xyz * s.c1008.y);
        rgb = variant == 1 ? min(min(lit, vec3(255.0)) + sp * v_c.rgb, vec3(255.0))
                           : min(min(lit, vec3(255.0)) + sp * 128.0, vec3(255.0));
    }
    return vec4(floor(rgb), vertex_col.a);
}
#else
struct Geo { vec4 m[4], scale, offset, cscale, uv, fog, mprev[4], prev; };
layout(std430, set = 0, binding = 5) readonly buffer Geos { Geo geo[]; };
#define CLIP_SCALE geo[v_row.y].scale
#endif
layout(location = 0) out vec4 o_col;
layout(location = 1) out float o_id;   // the object id (port/docs/MOUSE.md), R16 UNORM
layout(location = 2) out vec2 o_mv;    // motion vector, high-res pixels (current - previous); no target unless wanted

// One texel with the GS wrap modes (CLAMP): 0 repeat, 1 clamp, 2 region clamp
// (MIN..MAX), 3 region repeat ((i & MSK) | FIX).
int Wrap(int i, int size, int mode, int lo, int hi) {
    if (mode == 0) return i & (size - 1);
    if (mode == 1) return clamp(i, 0, size - 1);
    if (mode == 2) return clamp(i, lo, hi);
    return (i & lo) | hi;
}
vec4 Texel(ivec2 i, ivec2 size) {
    return texelFetch(tex, ivec2(Wrap(i.x, size.x, b.wrap.x, b.region.x, b.region.y),
                                 Wrap(i.y, size.y, b.wrap.y, b.region.z, b.region.w)), 0);
}
// The GS texture lookup: texel space, nearest or bilinear (4-bit fraction).
vec4 Sample(vec2 st) {
    const ivec2 size = ivec2(1 << (b.wrap.w & 15), 1 << (b.wrap.w >> 4));
    vec2 uv = st * vec2(size);
    if (b.wrap.z == 0) return Texel(ivec2(floor(uv)), size);
    uv -= 0.5;
    vec2 i0 = floor(uv);
    vec2 f = floor((uv - i0) * 16.0) / 16.0;
    ivec2 i = ivec2(i0);
    vec4 a = mix(Texel(i, size), Texel(i + ivec2(1, 0), size), f.x);
    vec4 c = mix(Texel(i + ivec2(0, 1), size), Texel(i + ivec2(1, 1), size), f.x);
    return mix(a, c, f.y);
}
#ifdef SKY
#define SKY_SIZE ivec2(1 << (b.wrap.w & 15), 1 << (b.wrap.w >> 4))
#include "native_sky.glsl"
#define Whole(x) (x)
#else
#define Whole(x) floor(x)
#endif

void main() {
#ifdef MID
    // A batch that only one of the two game pictures has.  Where the other one's camera did not look it is there all the
    // time between them; elsewhere it came or went, and does so half way.
    if (v_other.z != 0.0 && (v_other.z > 0.0) == (pass.t < 0.5) && max(abs(v_other.x), abs(v_other.y)) < v_other.w) discard;
#endif
#ifdef LATE
    // kGs: the GS drew there after it.  From kEdge on nothing of ours lies there yet, and the GS's pixel shows what is
    // translucent already (but not the second strip of a character, whose first is drawn here).
    const ivec2 at_px = ivec2(gl_FragCoord.xy);
    const uint k = imageLoad(kind, at_px).r;
    if (k == 4u || (k >= 2u && (b.mode.w & 8) != 0 && (v_row.w >> 16 & 3u) == 0u)) discard;
    // an effect in front of it, or (kEdge) the GS's pixel?  The scene's own depth is tested as ever, to the bit
    if ((k == 0u || k == 2u) && (b.mode.y & 64) != 0 && (b.mode.y >> 7 & 3) > 1) {
        const float zb = float(imageLoad(z_now, at_px).r);
        if (gl_FragCoord.z / pass.zscale + max(64.0, zb * 2e-4) < zb) discard;
    }
#endif
    int m = b.mode.x;
    int tfx = m & 3;
    bool tcc = (m & 4) != 0, tme = (m & 8) != 0, fge = (m & 16) != 0;
    vec4 c = v_col;   // 0..255
#ifdef SKIN_PPL
    if (s.cfg.z != 0 && (v_row.w >> 16 & 3u) == 0u) c = LitPerPixel(v_col);
#endif
#ifdef LATE
    // Scenery with soft edges is drawn twice, what is opaque (alpha >= 0x7f) before the effects and the rest (<= 0x7f) after
    // them.  Three vertices of 0x80 come out a hair under it here, the texel then as 0x7f, and the opaque part lay
    // over the effects as well, in a noise.
    c.a = floor(c.a + 1.0 / 64.0);
#endif
    if (tme) {
#ifdef SKY
        vec4 t = SkySample(v_st, v_cur, v_col.rgb);
#else
        vec4 t = floor(Sample(v_st) * 255.0 + 0.5);
#endif
        if (tfx == 0) {
            c.rgb = min(Whole(t.rgb * c.rgb / 128.0), vec3(255.0));
            if (tcc) c.a = min(floor(t.a * c.a / 128.0), 255.0);
        } else if (tfx == 1) {
            c.rgb = t.rgb;
            if (tcc) c.a = t.a;
        } else {
            c.rgb = min(floor(t.rgb * c.rgb / 128.0) + c.a, vec3(255.0));
            if (tcc) c.a = tfx == 2 ? min(t.a + c.a, 255.0) : t.a;
        }
    }
    int at = b.mode.y;
    if ((at & 1) != 0) {
        int atst = (at >> 1) & 7, afail = (at >> 4) & 3;
        float aref = float(b.mode.z);
        bool pass = atst == 1 || (atst == 2 && c.a < aref) || (atst == 3 && c.a <= aref) ||
                    (atst == 4 && c.a == aref) || (atst == 5 && c.a >= aref) || (atst == 6 && c.a > aref) ||
                    (atst == 7 && c.a != aref);
        if (!pass && afail != 1) discard;   // FB_ONLY (1) is approximated as a pass
    }
    if (fge) c.rgb = Whole((v_fog * c.rgb + (255.0 - v_fog) * b.fogcol.rgb) / 256.0);
#ifdef SKY
    c.rgb += SkyDither();
#endif
    float a = (b.mode.w & 3) == 2 ? b.fogcol.w : c.a;
    // 0x80 is 1.0 and glows go up to twice that, which a blend factor cannot: it is in the colour then.
    if (a > 128.0 && (b.mode.w & 4) != 0) c.rgb *= a / 128.0;
    o_col = vec4(c.rgb / 255.0, min(a / 128.0, 1.0));
#ifdef LATE
    if ((b.mode.w & 16) == 0) o_col.a = c.a / 255.0;   // the composite's is the GS's byte
#endif
    o_mv = v_prev.w > 0.0 && v_cur.w > 0.0 ? (v_cur.xy / v_cur.w - v_prev.xy / v_prev.w) * (CLIP_SCALE.xy * pass.scale) : vec2(0.0);
    o_id = float(v_row.w & 0xffffu) / 65535.0;
}
