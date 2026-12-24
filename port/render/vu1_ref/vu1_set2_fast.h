/*
 * The vertex loops of set 2 (vu1_set2*.c) and the lit ones of set 0 (vu1_set0_lit.c) four lanes at a time, bit for
 * bit what their scalar loops compute.
 *
 * The scalar helpers (vu_float.h) read each operand with the VU's rules: exponent 255 as +-FLT_MAX, denormals as 0.
 * Under the callers' MXCSR (toward zero, FTZ, DAZ) no result can be either, so only what comes from memory or the
 * register file needs that (in4), once.  x * 1.0 is x, then, and is left out.
 *
 * One routine for the four families (up to four weighted bones, one bone, two bones; set 0: none) and four kinds of
 * loop, compiled for each pair.  It is only for batches whose streams, output strips and palette do not run into each
 * other (set2_fast_ok); the scalar loops stay for the rest, and for set 5.
 */
#ifndef XSG_VU1_SET2_FAST_H
#define XSG_VU1_SET2_FAST_H
#include "vu1_set2_int.h"

enum { FAM_SKIN, FAM_RIGID, FAM_BLEND, FAM_OBJ };
enum { LOOP_LIT, LOOP_SPEC, LOOP_2PASS, LOOP_ENV };

#define FAST static inline __attribute__((always_inline))

FAST __m128 in4(const void* p) { return vu_in4a(vu_ld4(p)); }
FAST __m128 all4(__m128 v, const int l) { return l == 0 ? _mm_shuffle_ps(v, v, 0x00) : l == 1 ? _mm_shuffle_ps(v, v, 0x55) : l == 2 ? _mm_shuffle_ps(v, v, 0xaa) : _mm_shuffle_ps(v, v, 0xff); }
/* a * v.x + b * v.y + c * v.z */
FAST __m128 lin3(__m128 a, __m128 b, __m128 c, __m128 v) {
    return _mm_add_ps(_mm_add_ps(_mm_mul_ps(a, all4(v, 0)), _mm_mul_ps(b, all4(v, 1))), _mm_mul_ps(c, all4(v, 2)));
}
/* 1 / |v.xyz|, in every lane */
FAST __m128 rlen3(__m128 v) {
    const __m128 q = _mm_mul_ps(v, v);
    const __m128 s = _mm_add_ss(_mm_add_ss(q, all4(q, 1)), all4(q, 2));
    const vu_f p = vu_out(_mm_cvtss_f32(_mm_div_ss(_mm_set_ss(1.0f), _mm_sqrt_ss(s))));
    return _mm_castsi128_ps(vu_bc4(p));
}
FAST __m128 xyz_w(__m128 xyz, __m128 w) {   /* xyz of the one, w of the other */
    const __m128i m = _mm_set_epi32(0, -1, -1, -1);
    return _mm_castsi128_ps(vu_sel4(m, _mm_castps_si128(xyz), _mm_castps_si128(w)));
}
/* vu_ftoi of results: truncate, saturate */
FAST __m128i int4(__m128 v) {
    return vu_sel4(_mm_castps_si128(_mm_cmpge_ps(v, _mm_set1_ps(2147483648.0f))), _mm_set1_epi32(0x7fffffff), _mm_cvttps_epi32(v));
}
/* the palette row (or any quadword) a bone address names */
FAST __m128 row(const uint8_t* m, uint32_t q) { return in4(m + (size_t)(q & (VU1REF_MEM_QW - 1)) * 16); }
/* M (P,1) and M3 N for the matrix at q */
FAST void bone4(const uint8_t* m, uint32_t q, __m128 P, __m128 N, __m128* p, __m128* n) {
    const __m128 a = row(m, q), b = row(m, q + 1), c = row(m, q + 2), d = row(m, q + 3);
    *p = _mm_add_ps(lin3(a, b, c, P), d);
    *n = lin3(a, b, c, N);
}

/* The batch's streams end before its output, that (one strip or two, the second with its tag) before the palette, and
   nothing wraps. */
static inline int set2_fast_ok(const Vu1Ref* r, uint32_t n, uint32_t o, int strips) {
    const uint32_t first = r->regs.vi[2];
    return !r->add && n && n <= 40 && first >= 1 && first + 6 * n < o && o + strips * (3 * n + 1) <= 732;
}

/* The same for set 0, whose four streams have the facing normals last. */
static inline int obj_fast_ok(const Vu1Ref* r, uint32_t n, uint32_t o, int strips) {
    const uint32_t first = r->regs.vi[2];
    return n && n <= 40 && first >= 1 && first + 4 * n < o && o + strips * (3 * n + 1) <= 962;
}

/* n vertices from the streams vi2.. into the strip at o (and o2).  I0: the colour limit of the first vertex; fog: set 0's
   (1007, or what vf9 has).  In and out: vi5, the ADC shift register; vi12, what all vertices' have in common. */
FAST void set2_fast(Vu1Ref* r, const int fam, const int loop, uint32_t n, uint32_t o, uint32_t o2, vu_f I0, const vu_f* fog,
                    uint32_t* pvi5, uint32_t* pvi12) {
    uint8_t* const m = vu1_ref_qw(r, 0);
#define MEM(q) (m + (size_t)(q) * 16)
#define ILW(q, l) vu1_ref_ilw(r, q, l)
    const uint8_t *P = MEM(VI(2)), *N = MEM(VI(3)), *C = MEM(VI(4)), *B = MEM(VI(6)), *W = MEM(VI(7));
    uint8_t *out = MEM(o), *out2 = MEM(o2);
    const __m128 zero = _mm_setzero_ps(), one = _mm_set1_ps(1.0f);
    const __m128i keep_w = _mm_set_epi32(0, -1, -1, -1);
    const __m128 uv = _mm_movelh_ps(in4(MEM(972)), zero);
    const __m128 c0 = in4(VF(28)), c1 = in4(VF(29)), c2 = in4(VF(30)), c3 = in4(VF(31));
    const __m128 sscale = in4(VF(26)), sofs = in4(VF(27));
    const __m128 k0 = in4(VF(20)), k1 = in4(VF(21)), k2 = in4(VF(22)), ambient = in4(VF(23)), diffuse = in4(VF(25));
    const __m128 k255 = _mm_set_ps(128.0f, 255.0f, 255.0f, 255.0f), only255 = _mm_set1_ps(255.0f);
    __m128 limit = xyz_w(_mm_castsi128_ps(vu_bc4(I0)), k255);
    limit = vu_in4a(_mm_castps_si128(limit));
    const __m128 n0 = in4(MEM(973)), n1 = in4(MEM(974)), n2 = in4(MEM(975));
    /* the light matrix: the specular loops load it again behind every vertex, the skinned ones before the first */
    __m128 l0 = n0, l1 = n1, l2 = n2;
    if (loop == LOOP_LIT || fam != FAM_SKIN) { l0 = in4(VF(17)); l1 = in4(VF(18)); l2 = in4(VF(19)); }
    const __m128 eye = in4(MEM(976));
    const __m128 gloss = _mm_mul_ps(in4(MEM(970)), all4(in4(MEM(1008)), 1));
    const uint32_t squares = ILW(1008, 0), fogw = ILW(998, 3);
    const uint32_t renorm = fam == FAM_OBJ && loop == LOOP_LIT ? 0 : ILW(1008, 2);   /* (set 0's plain loop has no such step) */
    const uint32_t clip0 = ILW(999, 3), clip1 = ILW(1000, 3);
    const int face_on = ILW(995, 1) || (fam != FAM_OBJ && ILW(1017, 2));
    const uint8_t* Nf = MEM(VI(10));
    const __m128 e0 = in4(MEM(1004)), e1 = in4(MEM(1005)), e2 = in4(MEM(1006)), env = in4(VF(24));
    const __m128i c1009 = vu_ld4(MEM(1009));
    uint32_t vi5 = *pvi5, vi12 = *pvi12;
    __m128 q4 = zero;
    for (uint32_t i = 0; i < n; ++i, P += 16, N += 16, C += 16, B += 16, W += 16, Nf += 16, out += 48, out2 += 48) {
        const __m128 p = in4(P), nr = in4(N), c = in4(C);
        /* skin */
        __m128 pos, nrm;
        uint32_t bone[4] = {0, 0, 0, 0};
        if (fam != FAM_OBJ) memcpy(bone, B, 16);
        if (fam == FAM_OBJ) {
            pos = p;
            nrm = nr;
        } else if (fam == FAM_RIGID) {
            bone4(m, bone[0] & 0xffff, p, nr, &pos, &nrm);
        } else if (fam == FAM_BLEND && loop == LOOP_LIT) {
            const __m128 b = in4(B);
            __m128 p1, nn1;
            bone4(m, bone[0] & 0xffff, p, nr, &pos, &nrm);
            bone4(m, bone[1] & 0xffff, p, nr, &p1, &nn1);
            pos = _mm_add_ps(_mm_mul_ps(pos, all4(b, 2)), _mm_mul_ps(p1, all4(b, 3)));
            nrm = _mm_add_ps(_mm_mul_ps(nrm, all4(b, 2)), _mm_mul_ps(nn1, all4(b, 3)));
        } else {
            const int most = fam == FAM_SKIN ? 4 : 2;
            vu_f weight[4];
            memcpy(weight, fam == FAM_SKIN ? W : B + 8, fam == FAM_SKIN ? 16 : 8);
            uint32_t at = bone[0] & 0xffff;
            pos = nrm = zero;
            for (int k = 0; k < most; ++k) {
                __m128 p1, nn1;
                bone4(m, at, p, nr, &p1, &nn1);
                const __m128 w = vu_in4a(vu_bc4(weight[k]));
                pos = _mm_add_ps(_mm_mul_ps(p1, w), pos);
                nrm = _mm_add_ps(_mm_mul_ps(nn1, w), nrm);
                at = bone[fam == FAM_SKIN ? (k + 1) & 3 : 1] & 0xffff;
                if (!at) break;
            }
        }
        if (renorm) nrm = _mm_mul_ps(nrm, rlen3(nrm));
        uint32_t face = 0;
        if (face_on && fam == FAM_OBJ) {
            const __m128 d = _mm_mul_ps(_mm_sub_ps(eye, pos), in4(Nf));
            face = ILW(1013 + (_mm_movemask_ps(_mm_add_ss(_mm_add_ss(d, all4(d, 2)), all4(d, 1))) & 1 ? 2 : 0), 3);
        } else if (face_on) {   /* mirror, facing test */
            vu_f f[4];
            vu_st4(f, _mm_castps_si128(pos));
            f[3] = ONE;
            face = set2_facing_0440(r, f);
            pos = _mm_castsi128_ps(vu_ld4(f));
        }
        /* light */
        const __m128 lit = lin3(k0, k1, k2, _mm_max_ps(lin3(l0, l1, l2, nrm), zero));
        __m128 col = _mm_mul_ps(xyz_w(_mm_add_ps(ambient, _mm_mul_ps(lit, diffuse)), diffuse), c);
        __m128 e, R, sp, Sraw;
        if (loop != LOOP_LIT) {   /* the eye's reflection */
            e = _mm_sub_ps(eye, pos);
            const __m128 lw = _mm_shuffle_ps(_mm_unpackhi_ps(l0, l1), l2, _MM_SHUFFLE(3, 3, 3, 2));   /* l0.w l1.w l2.w */
            const __m128 dv = _mm_mul_ps(_mm_sub_ps(lw, pos), nrm);
            const __m128 d = _mm_add_ss(_mm_add_ss(dv, all4(dv, 1)), all4(dv, 2));
            const __m128 s = rlen3(e), a = _mm_mul_ps(_mm_mul_ps(nrm, all4(d, 0)), s);
            R = _mm_sub_ps(_mm_add_ps(a, a), _mm_mul_ps(e, s));
            if (fam != FAM_OBJ || loop != LOOP_ENV) { l0 = n0; l1 = n1; l2 = n2; }
        }
        /* project */
        const __m128 clip = _mm_add_ps(lin3(c0, c1, c2, pos), c3);
        const __m128 lim = _mm_andnot_ps(_mm_set1_ps(-0.0f), all4(clip, 3));
        const int out_of = _mm_movemask_ps(_mm_cmpgt_ps(_mm_andnot_ps(_mm_set1_ps(-0.0f), clip), lim)) & 7;
        vu_f wv;
        _mm_store_ss((float*)&wv, all4(clip, 3));
        const vu_f q = vu_div(ONE, wv);
        q4 = _mm_castsi128_ps(vu_bc4(q));
        const __m128 st4 = _mm_shuffle_ps(_mm_unpackhi_ps(p, nr), one, _MM_SHUFFLE(0, 0, 3, 2));   /* P.w N.w 1 1 */
        const __m128 stq = _mm_mul_ps(_mm_add_ps(_mm_add_ps(zero, st4), uv), q4);
        const __m128 scr = _mm_add_ps(sofs, _mm_mul_ps(_mm_mul_ps(clip, q4), sscale));
        vi5 = ((vi5 | face | (out_of ? clip1 : clip0)) << 1) & 0xffff;
        vi12 &= vi5;
        uint32_t fw = fogw;
        if (fam == FAM_OBJ) {   /* clamp(f.z + f.w q, f.x, f.y) */
            const vu_f g = vu_madd(vu_mul(ONE, fog[2]), fog[3], q);
            fw = (uint32_t)vu_ftoi(vu_min(vu_max(g, fog[0]), fog[1]), 4) & 0xff0;
        }
        const __m128i w16 = _mm_set_epi32((int32_t)(int16_t)((fw | vi5) & 0xffff), 0, 0, 0);
        const __m128i xyzf = _mm_or_si128(_mm_and_si128(int4(_mm_mul_ps(scr, _mm_set1_ps(16.0f))), keep_w), w16);
        col = _mm_min_ps(col, limit);
        limit = k255;
        if (loop != LOOP_LIT) {
            Sraw = lin3(l0, l1, l2, R);
            l0 = n0; l1 = n1; l2 = n2;   /* (set 0's env loop has them only now) */
            __m128 S = _mm_max_ps(Sraw, zero);
            uint32_t k = squares;
            for (;; --k) {
                S = _mm_mul_ps(S, S);
                if (!k) break;
            }
            sp = lin3(k0, k1, k2, S);
        }
        if (loop == LOOP_SPEC) col = xyz_w(_mm_min_ps(_mm_add_ps(_mm_mul_ps(_mm_mul_ps(sp, gloss), c), col), only255), col);
        if (loop == LOOP_ENV) col = xyz_w(_mm_min_ps(_mm_add_ps(col, _mm_mul_ps(_mm_mul_ps(sp, gloss), _mm_set1_ps(128.0f))), only255), col);
        vu_st4(out, vu_sel4(keep_w, _mm_castps_si128(stq), vu_ld4(out)));
        vu_st4(out + 16, int4(col));
        vu_st4(out + 32, xyzf);
        if (loop == LOOP_2PASS) {
            const __m128 c4 = _mm_mul_ps(sp, _mm_mul_ps(c, gloss));
            vu_st4(out2, vu_sel4(keep_w, _mm_castps_si128(stq), vu_ld4(out2)));
            vu_st4(out2 + 16, int4(_mm_min_ps(xyz_w(c4, c), k255)));
            vu_st4(out2 + 32, xyzf);
        }
        if (loop == LOOP_ENV) {
            __m128 v = lin3(e0, e1, e2, Sraw);   /* ((x, y) + 1) / 2 * env.yw + env.xz, 1 */
            v = _mm_mul_ps(_mm_add_ps(v, one), _mm_set1_ps(0.5f));
            v = _mm_add_ps(_mm_mul_ps(v, _mm_shuffle_ps(env, env, _MM_SHUFFLE(3, 3, 3, 1))), _mm_shuffle_ps(env, env, _MM_SHUFFLE(2, 2, 2, 0)));
            v = _mm_mul_ps(_mm_movelh_ps(v, one), q4);
            const __m128i s2 = vu_sel4(keep_w, _mm_castps_si128(v), fam == FAM_OBJ ? vu_bc4(vu_mul(ONE, fog[2])) : vu_ld4(VF(8)));
            if (fam != FAM_SKIN) vu_st4(VF(8), s2);
            vu_st4(out2, s2);
            vu_st4(out2 + 16, c1009);
            vu_st4(out2 + 32, xyzf);
        }
    }
    if (loop != LOOP_LIT && fam != FAM_SKIN) memcpy(VF(17), MEM(973), 48);
    if (fam == FAM_RIGID || fam == FAM_OBJ) _mm_store_ss((float*)&r->regs.Q, q4);
    *pvi5 = vi5;
    *pvi12 = vi12;
#undef MEM
#undef ILW
}
#undef FAST
#endif
