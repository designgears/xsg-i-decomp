/*
 * Set 0, prelit programs behind the batch header 0x0418 (MSCNT resume after the 0x0408 stop):
 * streams P +1 (here: S, T, Q base in xyz, w = the qw address of the vertex's position), C +1+n
 * (integer RGBA, itof0 in place by the header), vf24 = qw 971.
 *   entry 0x0de0 -> loop 0x0e20 "indexed"  position = qw[P.w]; STQ = (P.x + u, P.y + v, P.z) / W;
 *                                          RGBA = min(C * 971, 255) (all four); XYZF w = ADC only
 * Every batch kicks 1017.x.  Loops 0x1220 / 0x1360 (subroutines 0x0888 / 0x0900 / 0x09f8) are not
 * referenced.
 */
#include "vu1_set2_int.h"

/* returns 0 for a register batch (kicked) */
static int header_0418(Vu1Ref* r) {
    const uint32_t top = r->top;
    VI(13) = top;
    if (vu1_ref_ilw(r, top, 1) == 0x4000) {
        uint32_t hz = vu1_ref_ilw(r, top, 2), w967 = vu1_ref_ilw(r, 967, 3);
        Q4 a = ld(r, top + 1), b = ld(r, top + 2), c = ld(r, top + 3), d = ld(r, top + 4);
        memcpy(VF(1), a.v, 16); memcpy(VF(2), b.v, 16); memcpy(VF(3), c.v, 16); memcpy(VF(4), d.v, 16);
        memcpy(VF(7), vu1_ref_qw(r, 971), 16);
        if (hz == 0x4000) {
            Q4 c971 = ld(r, 971), x8 = ld(r, top + 8), x7 = ld(r, top + 7), x5 = ld(r, top + 5), x6 = ld(r, top + 6);
            st(r, 1008, x8.v, 8);
            st(r, 970, x7.v, 14);
            for (int l = 0; l < 3; ++l) VF(25)[l] = vu_mul(x5.v[l], c971.v[l]);
            VF(25)[3] = vu_mul(VF(25)[3], c971.v[3]);
            memcpy(VF(24), x6.v, 16);
        }
        uint32_t o = (top + 0xf3) & 0xffff;
        st(r, o, a.v, 15);
        st(r, o + 1, b.v, 15);
        st(r, 985, b.v, 15);
        st(r, 983, c.v, 15);
        if (w967 == 0) st(r, o + 2, c.v, 15);
        else { st(r, o + 2, d.v, 15); st(r, 983, d.v, 15); }
        VI(12) = o;
        vu1_ref_xgkick(r, o);
        return 0;
    }
    vu1_ref_isw(r, 1017, 1, top);
    uint32_t out = (top + 0xf3) & 0xffff;
    vu1_ref_isw(r, 1017, 0, out);
    uint32_t hx = vu1_ref_ilw(r, top, 0), n = hx & 0x7fff;
    uint32_t p = (top + 1) & 0xffff, c = (p + n) & 0xffff, x = (c + n) & 0xffff;
    st(r, out, ld(r, 1011).v, 15);
    vu1_ref_isw(r, out, 0, hx);
    memcpy(VF(24), vu1_ref_qw(r, 971), 16);
    for (uint32_t i = 0; i < (n ? n : 0x10000); ++i) {
        int32_t ci[4];
        memcpy(ci, vu1_ref_qw(r, c + i), 16);
        vu_f f[4];
        for (int l = 0; l < 4; ++l) f[l] = vu_itof(ci[l], 0);
        st(r, c + i, f, 15);
    }
    VI(2) = p; VI(4) = c; VI(10) = x;
    VI(8) = (out + 1) & 0xffff; VI(9) = n; VI(5) = 0; VI(14) = hx;
    return 1;
}

static void indexed_loop(Vu1Ref* r) {
    uint32_t n = VI(9), o = VI(8), vi5 = VI(5);
    if (n == 0) n = 0x10000;
    vu_f uv[4];
    memcpy(uv, vu1_ref_qw(r, 972), 16);
    vu_f q = r->regs.Q;
    for (uint32_t i = 0; i < n; ++i, o += 3) {
        Q4 T = ld(r, VI(2) + i), C = ld(r, VI(4) + i);
        Q4 P = ld(r, T.v[3] & 0xffff);
        vu_f s4[3], col[4], clip[4], stq[3], xyzf[4];
        int32_t ci[4];
        for (int l = 0; l < 3; ++l) s4[l] = vu_add(0, T.v[l]);
        s4[0] = vu_add(s4[0], uv[0]);
        s4[1] = vu_add(s4[1], uv[1]);
        for (int l = 0; l < 4; ++l) col[l] = vu_min(vu_mul(C.v[l], VF(24)[l]), F255);
        for (int l = 0; l < 4; ++l) ci[l] = vu_ftoi(col[l], 0);
        for (int l = 0; l < 4; ++l)
            clip[l] = vu_madd(vu_madd(vu_madd(vu_mul(VF(28)[l], P.v[0]), VF(29)[l], P.v[1]), VF(30)[l], P.v[2]), VF(31)[l], ONE);
        q = vu_div(ONE, clip[3]);
        uint32_t clipw = vu1_ref_ilw(r, 999 + (vu_clip(clip) ? 1 : 0), 3);
        vi5 = ((vi5 | clipw) << 1) & 0xffff;
        for (int l = 0; l < 3; ++l) stq[l] = vu_mul(s4[l], q);
        for (int l = 0; l < 3; ++l) xyzf[l] = (vu_f)vu_ftoi(vu_madd(vu_mul(VF(27)[l], ONE), vu_mul(clip[l], q), VF(26)[l]), 4);
        xyzf[3] = (vu_f)(int32_t)(int16_t)vi5;
        st(r, o, stq, 14);
        st(r, o + 1, (vu_f*)ci, 15);
        st(r, o + 2, xyzf, 15);
    }
    r->regs.Q = q;
    VI(8) = o & 0xffff;
    VI(5) = vi5;
    VI(9) = 0;
    VI(14) = 0x81;
    vu1_ref_xgkick(r, vu1_ref_ilw(r, 1017, 0));
}

int set0_pre(Vu1Ref* r, const char** variant) {
    const uint32_t loop = (r->regs.vi[15] & 0xffff) * 8u;
    if (r->pc == 0x0418 && loop == 0x0e20) {
        if (variant) *variant = "set0_indexed";
        if (header_0418(r)) indexed_loop(r);
        return VU1REF_OK;
    }
    return VU1REF_UNSUPPORTED;
}
