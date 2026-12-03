/*
 * Microcode set 6 (.vudata MPG chain 6, 0xdc8 bytes): s_aUcodeDrop / TexEnv (s_nProgType 7/6), flat
 * shadow-style geometry: RGBA = ftoi0(vf23.w) in all four lanes, no lighting, no texture.
 *
 * Batch headers: 0x0188 is set 2's (byte for byte), 0x0450 set 1's 0x0188 (morph, vf24 = 969).
 * References (MSCNT runs):
 *   0x0730 "drop_skin"   up to 4 bones (position only); ST slot not written
 *   0x0938 "drop_rigid"  one matrix (B.x); the ST slot gets (1.0, 1.0, 1.0, 1.0)
 *   0x0ad8 "drop_blend"  two matrices weighted by B.z / B.w; ST slot not written
 *   0x0cc8 "drop_obj"    P as is (header 0x0450); ST slot = vf10 as the registers hold it (xyz),
 *                        XYZF w = the ADC register alone; kicks 1017.x
 * The first three: XYZF w = 998.w | ADC, all-ADC batches kick 999.x instead of 1017.x.
 */
#include "vu1_ref.h"
#include "vu_float.h"
#include "vu1_set2_int.h"

#include <string.h>

static void m4(Vu1Ref* r, uint32_t q, const vu_f* P, vu_f o[3]) {
    Q4 m0 = ld(r, q), m1 = ld(r, q + 1), m2 = ld(r, q + 2), m3 = ld(r, q + 3);
    for (int l = 0; l < 3; ++l) o[l] = vu_madd(vu_madd(vu_madd(vu_mul(m0.v[l], P[0]), m1.v[l], P[1]), m2.v[l], P[2]), m3.v[l], ONE);
}

static void clip_of(Vu1Ref* r, const vu_f* pos, vu_f clip[4]) {
    for (int l = 0; l < 4; ++l)
        clip[l] = vu_madd(vu_madd(vu_madd(vu_mul(VF(28)[l], pos[0]), VF(29)[l], pos[1]), VF(30)[l], pos[2]), VF(31)[l], ONE);
}

/* loops 0x0730 (kind 0), 0x0938 (1), 0x0ad8 (2), 0x0cc8 (3) */
static void drop_loop(Vu1Ref* r, int kind) {
    uint32_t n = VI(9), o = VI(8), vi5 = VI(5), vi12 = 0x8000;
    if (n == 0) n = 0x10000;
    const uint32_t w998 = vu1_ref_ilw(r, 998, 3);
    int32_t ci[4];
    const vu_f c = vu_mul(ONE, VF(23)[3]);
    for (int l = 0; l < 4; ++l) ci[l] = vu_ftoi(c, 0);
    vu_f stq[3];
    memcpy(stq, VF(10), 12);
    vu_f q = r->regs.Q;
    for (uint32_t i = 0; i < n; ++i, o += 3) {
        Q4 P = ld(r, VI(2) + i);
        vu_f pos[3];
        if (kind == 0) {
            Q4 B = ld(r, VI(6) + i), W = ld(r, VI(7) + i);
            pos[0] = pos[1] = pos[2] = 0;
            uint32_t bone = B.v[0] & 0xffff;
            for (int k = 0; k < 4; ++k) {
                vu_f tp[3];
                m4(r, bone, P.v, tp);
                for (int l = 0; l < 3; ++l) pos[l] = vu_madd(vu_mul(tp[l], W.v[k]), pos[l], ONE);
                bone = B.v[(k + 1) & 3] & 0xffff;
                if (!bone) break;
            }
        } else if (kind == 1) {
            m4(r, ld(r, VI(6) + i).v[0] & 0xffff, P.v, pos);
        } else if (kind == 2) {
            Q4 B = ld(r, VI(6) + i);
            vu_f p0[3], p1[3];
            m4(r, B.v[0] & 0xffff, P.v, p0);
            m4(r, B.v[1] & 0xffff, P.v, p1);
            for (int l = 0; l < 3; ++l) pos[l] = vu_madd(vu_mul(p0[l], B.v[2]), p1[l], B.v[3]);
        } else {
            memcpy(pos, P.v, 12);
        }
        vu_f clip[4], xyzf[4];
        clip_of(r, pos, clip);
        q = vu_div(ONE, clip[3]);
        const uint32_t clipw = vu1_ref_ilw(r, 999 + (vu_clip(clip) ? 1 : 0), 3);
        vi5 = ((vi5 | clipw) << 1) & 0xffff;
        vi12 &= vi5;
        for (int l = 0; l < 3; ++l) xyzf[l] = (vu_f)vu_ftoi(vu_madd(vu_mul(VF(27)[l], ONE), vu_mul(clip[l], q), VF(26)[l]), 4);
        xyzf[3] = (vu_f)(int32_t)(int16_t)((kind == 3 ? vi5 : (w998 | vi5)) & 0xffff);
        if (kind == 1) {
            const vu_f ones[4] = {ONE, ONE, ONE, ONE};
            st(r, o, ones, 15);
        } else if (kind == 3) {
            st(r, o, stq, 14);
        }
        st(r, o + 1, (vu_f*)ci, 15);
        st(r, o + 2, xyzf, 15);
    }
    r->regs.Q = q;
    VI(8) = o & 0xffff;
    VI(5) = vi5;
    VI(9) = 0;
    VI(14) = kind == 3 ? 0x88 : 0x2f;
    vu1_ref_xgkick(r, vu1_ref_ilw(r, kind != 3 && vi12 ? 999 : 1017, 0));
}

int vu1_ref_set6(Vu1Ref* r, const char** variant) {
    const uint32_t loop = (r->regs.vi[15] & 0xffff) * 8u;
    if (r->pc == 0x0188 && (loop == 0x0730 || loop == 0x0938 || loop == 0x0ad8)) {
        const int kind = loop == 0x0730 ? 0 : loop == 0x0938 ? 1 : 2;
        if (variant) *variant = kind == 0 ? "set6_drop_skin" : kind == 1 ? "set6_drop_rigid" : "set6_drop_blend";
        if (set2_header_0188(r)) drop_loop(r, kind);
        return VU1REF_OK;
    }
    if (r->pc == 0x0450 && loop == 0x0cc8) {
        if (variant) *variant = "set6_drop_obj";
        if (vu1_morph_header(r, 0, 1)) drop_loop(r, 3);
        return VU1REF_OK;
    }
    return VU1REF_UNSUPPORTED;
}
