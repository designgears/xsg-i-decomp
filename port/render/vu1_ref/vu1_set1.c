/*
 * Microcode set 1 (.vudata MPG chain 1, 0xf78 bytes): s_aUcodeTexEnv / s_aUcodeDrop (s_nProgType 6/7).
 * Unlike sets 0/2 these programs apply no viewport scale/offset (the matrix at 962 already maps to
 * GS coordinates: XYZ = ftoi4(clip / W)) and set no ADC bits; RGBA's alpha clamps at 110.
 *
 * Two batch headers:
 *   0x0438  set 2's 0x0188 (B/W streams, 995.x = 0, morph P/N or C)  -> loops 0x0730 0x08f0 0x0af8
 *   0x0188  set 4's 0x03e8 + the 1008.w = 2 colour morph               -> loop 0x0da8
 * References (MSCNT runs):
 *   0x0730 "drop"       up to 4 bones (set2_skin's chain), position only; RGBA = vf7 with w = 0x6e
 *                       (integer bits), ST not written; XYZF w = 998.w
 *   0x08f0 "rigid_lit"  one matrix (B.x), lit; XYZF w = 998.w
 *   0x0af8 "blend_lit"  two matrices (B.x, B.y) weighted by B.z / B.w, lit; XYZF w = 998.w
 *   0x0da8 "world_lit"  world-space P/N, lit, fog from qw 1007 (as set 4), no ADC
 * Every batch kicks 1017.x.
 */
#include "vu1_ref.h"
#include "vu_float.h"
#include "vu1_set2_int.h"

#include <string.h>

static const vu_f F110 = 0x42dc0000u;

/* M (4 qw at q) . (P,1) -> tp xyz; M3 . N -> tn xyz (tn may be NULL) */
static void xf(Vu1Ref* r, uint32_t q, const vu_f* P, const vu_f* N, vu_f tp[3], vu_f tn[3]) {
    Q4 m0 = ld(r, q), m1 = ld(r, q + 1), m2 = ld(r, q + 2), m3 = ld(r, q + 3);
    for (int l = 0; l < 3; ++l) {
        tp[l] = vu_madd(vu_madd(vu_madd(vu_mul(m0.v[l], P[0]), m1.v[l], P[1]), m2.v[l], P[2]), m3.v[l], ONE);
        if (tn) tn[l] = vu_madd(vu_madd(vu_mul(m0.v[l], N[0]), m1.v[l], N[1]), m2.v[l], N[2]);
    }
}

static void clip_of(Vu1Ref* r, const vu_f pos[3], vu_f clip[4]) {
    for (int l = 0; l < 4; ++l)
        clip[l] = vu_madd(vu_madd(vu_madd(vu_mul(VF(28)[l], pos[0]), VF(29)[l], pos[1]), VF(30)[l], pos[2]), VF(31)[l], ONE);
}

/* (vf23 + (Lcol . max(Ldir . n, 0)) * vf25, vf25.w) */
static void lit(Vu1Ref* r, const vu_f n[3], vu_f col[4]) {
    vu_f L[3];
    for (int l = 0; l < 3; ++l) L[l] = vu_max(vu_madd(vu_madd(vu_mul(VF(17)[l], n[0]), VF(18)[l], n[1]), VF(19)[l], n[2]), 0);
    for (int l = 0; l < 3; ++l) col[l] = vu_madd(vu_madd(vu_mul(VF(20)[l], L[0]), VF(21)[l], L[1]), VF(22)[l], L[2]);
    for (int l = 0; l < 3; ++l) col[l] = vu_madd(vu_mul(VF(23)[l], ONE), col[l], VF(25)[l]);
    col[3] = VF(25)[3];
}

static void stq_of(const Q4* P, const Q4* N, const vu_f uv[4], vu_f s4[3]) {
    s4[2] = vu_add(0, ONE);
    s4[1] = vu_add(0, N->v[3]);
    s4[0] = vu_add(0, P->v[3]);
    s4[0] = vu_add(s4[0], uv[0]);
    s4[1] = vu_add(s4[1], uv[1]);
}

/* RGBA = ftoi0(min(col, 255 / 110)), XYZF = ftoi4(clip / W), w = wbits */
static void put(Vu1Ref* r, uint32_t o, const vu_f* stq, const vu_f col[4], const vu_f clip[4], vu_f q, int32_t wbits) {
    vu_f c[4], xyzf[4];
    int32_t ci[4];
    for (int l = 0; l < 3; ++l) c[l] = vu_min(col[l], F255);
    c[3] = vu_min(col[3], F110);
    for (int l = 0; l < 4; ++l) ci[l] = vu_ftoi(c[l], 0);
    for (int l = 0; l < 3; ++l) xyzf[l] = (vu_f)vu_ftoi(vu_mul(clip[l], q), 4);
    xyzf[3] = (vu_f)wbits;
    if (stq) st(r, o, stq, 14);
    st(r, o + 1, (vu_f*)ci, 15);
    st(r, o + 2, xyzf, 15);
}

static void finish(Vu1Ref* r, uint32_t n, uint32_t o, uint32_t vi14) {
    VI(8) = o & 0xffff;
    VI(9) = 0;
    VI(14) = vi14;
    vu1_ref_xgkick(r, vu1_ref_ilw(r, 1017, 0));
    (void)n;
}

/* loop 0x0730 */
static void drop_loop(Vu1Ref* r) {
    uint32_t n = VI(9), o = VI(8);
    if (n == 0) n = 0x10000;
    VF(7)[3] = 0x6e;
    const int32_t w998 = (int32_t)(int16_t)vu1_ref_ilw(r, 998, 3);
    vu_f q = r->regs.Q;
    for (uint32_t i = 0; i < n; ++i, o += 3) {
        Q4 P = ld(r, VI(2) + i), B = ld(r, VI(6) + i), W = ld(r, VI(7) + i);
        vu_f pos[3] = {0, 0, 0};
        uint32_t bone = B.v[0] & 0xffff;
        for (int k = 0; k < 4; ++k) {
            vu_f tp[3];
            xf(r, bone, P.v, NULL, tp, NULL);
            for (int l = 0; l < 3; ++l) pos[l] = vu_madd(vu_mul(tp[l], W.v[k]), pos[l], ONE);
            bone = B.v[(k + 1) & 3] & 0xffff;
            if (!bone) break;
        }
        vu_f clip[4];
        clip_of(r, pos, clip);
        q = vu_div(ONE, clip[3]);
        vu_f xyzf[4];   /* RGBA: vf7 stored as is (no clamp / ftoi) */
        for (int l = 0; l < 3; ++l) xyzf[l] = (vu_f)vu_ftoi(vu_mul(clip[l], q), 4);
        xyzf[3] = (vu_f)w998;
        st(r, o + 1, VF(7), 15);
        st(r, o + 2, xyzf, 15);
    }
    r->regs.Q = q;
    finish(r, n, o, 0x85);
}

/* loop 0x08f0 (blend = 0) and 0x0af8 (blend = 1) */
static void lit_loop(Vu1Ref* r, int blend) {
    uint32_t n = VI(9), o = VI(8);
    if (n == 0) n = 0x10000;
    vu_f uv[4];
    memcpy(uv, vu1_ref_qw(r, 972), 16);
    const int32_t w998 = (int32_t)(int16_t)vu1_ref_ilw(r, 998, 3);
    vu_f q = r->regs.Q;
    for (uint32_t i = 0; i < n; ++i, o += 3) {
        Q4 P = ld(r, VI(2) + i), N = ld(r, VI(3) + i), C = ld(r, VI(4) + i), B = ld(r, VI(6) + i);
        vu_f s4[3], pos[3], nrm[3], col[4], clip[4], stq[3];
        stq_of(&P, &N, uv, s4);
        if (!blend) {
            xf(r, B.v[0] & 0xffff, P.v, N.v, pos, nrm);
        } else {
            vu_f p0[3], n0[3], p1[3], n1[3];
            xf(r, B.v[0] & 0xffff, P.v, N.v, p0, n0);
            xf(r, B.v[1] & 0xffff, P.v, N.v, p1, n1);
            for (int l = 0; l < 3; ++l) {
                nrm[l] = vu_madd(vu_mul(n0[l], B.v[2]), n1[l], B.v[3]);
                pos[l] = vu_madd(vu_mul(p0[l], B.v[2]), p1[l], B.v[3]);
            }
        }
        lit(r, nrm, col);
        clip_of(r, pos, clip);
        q = vu_div(ONE, clip[3]);
        for (int l = 0; l < 3; ++l) stq[l] = vu_mul(s4[l], q);
        for (int l = 0; l < 4; ++l) col[l] = vu_mul(col[l], C.v[l]);
        put(r, o, stq, col, clip, q, w998);
    }
    r->regs.Q = q;
    finish(r, n, o, 0x85);
}

/* loop 0x0da8 */
static void world_loop(Vu1Ref* r) {
    uint32_t n = VI(9), o = VI(8);
    if (n == 0) n = 0x10000;
    vu_f uv[4], f[4];
    memcpy(uv, vu1_ref_qw(r, 972), 16);
    memcpy(f, vu1_ref_qw(r, 1007), 16);
    memcpy(VF(9), f, 16);
    vu_f q = r->regs.Q;
    for (uint32_t i = 0; i < n; ++i, o += 3) {
        Q4 P = ld(r, VI(2) + i), N = ld(r, VI(3) + i), C = ld(r, VI(4) + i);
        vu_f s4[3], col[4], clip[4], stq[3];
        stq_of(&P, &N, uv, s4);
        lit(r, N.v, col);
        clip_of(r, P.v, clip);
        q = vu_div(ONE, clip[3]);
        vu_f w = vu_madd(vu_mul(vu_mul(ONE, f[2]), ONE), f[3], q);
        w = vu_min(vu_max(w, f[0]), f[1]);
        const int32_t fog = vu_ftoi(w, 4);
        for (int l = 0; l < 3; ++l) stq[l] = vu_mul(s4[l], q);
        for (int l = 0; l < 4; ++l) col[l] = vu_mul(col[l], C.v[l]);
        put(r, o, stq, col, clip, q, (int32_t)(int16_t)(fog & 0xff0));
    }
    r->regs.Q = q;
    finish(r, n, o, 0x2f);
}

int vu1_ref_set1(Vu1Ref* r, const char** variant) {
    const uint32_t loop = (r->regs.vi[15] & 0xffff) * 8u;
    if (r->pc == 0x0438 && (loop == 0x0730 || loop == 0x08f0 || loop == 0x0af8)) {
        if (variant) *variant = loop == 0x0730 ? "set1_drop" : loop == 0x08f0 ? "set1_rigid_lit" : "set1_blend_lit";
        if (!set2_header_0188(r)) return VU1REF_OK;
        if (loop == 0x0730) drop_loop(r); else lit_loop(r, loop == 0x0af8);
        return VU1REF_OK;
    }
    if (r->pc == 0x0188 && loop == 0x0da8) {
        if (variant) *variant = "set1_world_lit";
        if (vu1_morph_header(r, 0, 1)) world_loop(r);
        return VU1REF_OK;
    }
    return VU1REF_UNSUPPORTED;
}
