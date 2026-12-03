/*
 * Microcode set 4 (.vudata MPG chain 4, 0x2748 bytes): keyframe-morphed meshes
 * already in world space (no matrices per vertex), directionally lit plus the
 * three point lights of subroutine 0x0658 (as set 5's 0x05b0, result in qw 996).
 * In the Elsa cutscenes (ev2110-ev2131) most of the VU1 time goes here.
 *
 * Shape of a draw as in set 2: MSCAL entry (0x0050 constants, then stop) and per
 * batch MSCNT -> header -> jr vi15 (the entry's loop).  Two headers:
 *   0x03e8  morph P/N (xyzw), constant-colour fill (TOP.z), vf24 = qw 969 after
 *   0x0130  colours itof0 in place, morph P/N xyz (or C, 1008.w = 2) storing the
 *           key index's integer bits in w, vf24 = qw 971, vf25 = 968 * 971
 * References here (MSCNT runs; the entries stay on the interpreter):
 *   0x03e8 -> loop 0x11b0 "lit_pl"       lit + point lights
 *   0x03e8 -> loop 0x1400 "lit_pl_spec"  + specular (colour clamped to 1 before C)
 *   0x0130 -> loop 0x0ce0 "pl"           unlit: C * qw 971 + point lights; normals
 *                                        from the palette at qw 848 + N.x
 * Fog for all three: w = clamp(1007.z + 1007.w / W, 1007.x, 1007.y), ftoi4,
 * & 0xff0 | ADC shift register.  Every batch kicks 1017.x (no all-ADC skip).
 */
#include "vu1_ref.h"
#include "vu_float.h"
#include "vu1_set2_int.h"

#include <math.h>
#include <string.h>

/* Batch header; returns 0 for a register batch (kicked, done). */
static int set4_header(Vu1Ref* r, int h130) {
    const uint32_t top = r->top;
    uint32_t hy = vu1_ref_ilw(r, top, 1), hz = vu1_ref_ilw(r, top, 2);
    uint32_t w967 = vu1_ref_ilw(r, 967, 3);
    VI(13) = top;
    if (hy == 0x4000) {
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
    if (h130) {
        Q4 c971 = ld(r, 971), c968 = ld(r, 968);
        for (int l = 0; l < 4; ++l) VF(25)[l] = vu_mul(c968.v[l], c971.v[l]);
        memcpy(VF(24), c971.v, 16);
    }
    vu1_ref_isw(r, 1017, 1, top);
    uint32_t out = (top + 0xf3) & 0xffff;
    vu1_ref_isw(r, 1017, 0, out);
    uint32_t hx = vu1_ref_ilw(r, top, 0), n = hx & 0x7fff;
    uint32_t p = (top + 1) & 0xffff, nm = (p + n) & 0xffff, c = (nm + n) & 0xffff, x = (c + n) & 0xffff;
    st(r, out, ld(r, 1011).v, 15);
    vu1_ref_isw(r, out, 0, hx);
    if (h130) {
        for (uint32_t i = 0; i < (n ? n : 0x10000); ++i) {
            int32_t ci[4];
            memcpy(ci, vu1_ref_qw(r, c + i), 16);
            vu_f f[4];
            for (int l = 0; l < 4; ++l) f[l] = vu_itof(ci[l], 0);
            st(r, c + i, f, 15);
        }
    } else {
        Q4 c0 = ld(r, c);
        for (uint32_t i = 0; i < hz; ++i) st(r, c + i, c0.v, 15);
    }
    uint32_t keys = vu1_ref_ilw(r, top, 3);
    if (keys) {
        vu_f wgt = vu_min(((vu_f*)vu1_ref_qw(r, 734))[3], vu_itof((int16_t)keys, 0));
        int32_t idx = vu_ftoi(wgt, 0);
        vu_f frac = vu_sub(wgt, vu_itof(idx, 0));
        vu_f inv = vu_sub(ONE, frac);
        uint32_t src = (x + 3 * n + (uint32_t)(idx & 0xffff)) & 0xffff, stride = keys + 1;
        uint32_t dst = p, cnt = 2 * n;
        if (h130 && vu1_ref_ilw(r, 1008, 3) == 2) { dst = c; cnt = n; }
        for (uint32_t i = 0; i < cnt; ++i) {
            Q4 a = ld(r, src), bb = ld(r, src + 1);
            vu_f o[4];
            for (int l = 0; l < 4; ++l) o[l] = vu_madd(vu_mul(a.v[l], inv), bb.v[l], frac);
            if (h130) o[3] = (vu_f)idx;   /* xyz only; sqi.xyzw stores vf3.w = ftoi0(weight) */
            st(r, (dst + i) & 0xffff, o, 15);
            src = (src + stride) & 0xffff;
        }
    }
    if (!h130) memcpy(VF(24), vu1_ref_qw(r, 969), 16);
    VI(2) = p; VI(3) = nm; VI(4) = c; VI(10) = x;
    VI(8) = (out + 1) & 0xffff; VI(9) = n; VI(5) = 0; VI(14) = hx;
    return 1;
}

/* fog word: clamp(f.z + f.w * q, f.x, f.y) -> ftoi4 */
static inline int32_t fog4(const vu_f f[4], vu_f q) {
    vu_f w = vu_madd(vu_mul(vu_mul(ONE, f[2]), ONE), f[3], q);
    w = vu_min(vu_max(w, f[0]), f[1]);
    return vu_ftoi(w, 4);
}

static inline void clip_of(Vu1Ref* r, const vu_f pos[3], vu_f clip[4]) {
    for (int l = 0; l < 4; ++l)
        clip[l] = vu_madd(vu_madd(vu_madd(vu_mul(VF(28)[l], pos[0]), VF(29)[l], pos[1]), VF(30)[l], pos[2]), VF(31)[l], ONE);
}

static inline void put_vertex(Vu1Ref* r, uint32_t o, const vu_f stq[3], const vu_f col[4], const vu_f clip[4], vu_f q,
                              int32_t fog, uint32_t vi5) {
    vu_f scr[3], xyzf[4];
    int32_t ci[4];
    for (int l = 0; l < 3; ++l) scr[l] = vu_madd(vu_mul(VF(27)[l], ONE), vu_mul(clip[l], q), VF(26)[l]);
    for (int l = 0; l < 3; ++l) xyzf[l] = (vu_f)vu_ftoi(scr[l], 4);
    xyzf[3] = (vu_f)(int32_t)(int16_t)(((uint32_t)fog & 0xff0) | vi5);
    for (int l = 0; l < 4; ++l) ci[l] = vu_ftoi(col[l], 0);
    st(r, o, stq, 14);
    st(r, o + 1, (vu_f*)ci, 15);
    st(r, o + 2, xyzf, 15);
}

/* loop 0x11b0 (spec = 0) and 0x1400 (spec = 1) */
static void lit_loop(Vu1Ref* r, int spec) {
    uint32_t n = VI(9), o = VI(8), vi5 = VI(5);
    if (n == 0) n = 0x10000;
    vu_f uv[4];
    memcpy(uv, vu1_ref_qw(r, 972), 16);
    for (uint32_t i = 0; i < n; ++i, o += 3) {
        Q4 P = ld(r, VI(2) + i), N = ld(r, VI(3) + i), C = ld(r, VI(4) + i);
        vu_f pos[3] = {P.v[0], P.v[1], P.v[2]}, nrm[3] = {N.v[0], N.v[1], N.v[2]};
        vu1_point_lights(r, pos, nrm, 996);
        vu_f s4[3];
        s4[2] = vu_add(0, ONE);
        s4[1] = vu_add(0, N.v[3]);
        s4[0] = vu_add(0, P.v[3]);
        s4[0] = vu_add(s4[0], uv[0]);
        s4[1] = vu_add(s4[1], uv[1]);
        const vu_f* f = spec ? VF(9) : (const vu_f*)vu1_ref_qw(r, 1007);
        vu_f d = 0, e[3], p = 0;
        if (spec) {
            if (vu1_ref_ilw(r, 1008, 2)) {
                float x = vu_in(nrm[0]), y = vu_in(nrm[1]), z = vu_in(nrm[2]);
                vu_f s = vu_out(1.0f / sqrtf(x * x + y * y + z * z));
                for (int l = 0; l < 3; ++l) nrm[l] = vu_mul(nrm[l], s);
            }
            for (int k = 0; k < 3; ++k) VF(17 + k)[3] = vu_sub(VF(17 + k)[3], pos[k]);
            vu_f eye[4];
            memcpy(eye, vu1_ref_qw(r, 976), 16);
            d = vu_madd(vu_madd(vu_mul(VF(17)[3], nrm[0]), VF(18)[3], nrm[1]), VF(19)[3], nrm[2]);
            for (int l = 0; l < 3; ++l) e[l] = vu_sub(eye[l], pos[l]);
            float x = vu_in(e[0]), y = vu_in(e[1]), z = vu_in(e[2]);
            p = vu_out(1.0f / sqrtf(x * x + y * y + z * z));
        }
        vu_f L[3], col[4], clip[4];
        for (int l = 0; l < 3; ++l) L[l] = vu_max(vu_madd(vu_madd(vu_mul(VF(17)[l], nrm[0]), VF(18)[l], nrm[1]), VF(19)[l], nrm[2]), 0);
        if (spec) for (int k = 0; k < 3; ++k) memcpy(VF(17 + k), vu1_ref_qw(r, 973 + k), 16);
        for (int l = 0; l < 3; ++l) col[l] = vu_madd(vu_madd(vu_mul(VF(20)[l], L[0]), VF(21)[l], L[1]), VF(22)[l], L[2]);
        for (int l = 0; l < 3; ++l) col[l] = vu_madd(vu_mul(VF(23)[l], ONE), col[l], VF(25)[l]);
        col[3] = VF(25)[3];
        clip_of(r, pos, clip);
        vu_f q = vu_div(ONE, clip[3]);
        r->regs.Q = q;
        uint32_t clipw = vu1_ref_ilw(r, 999 + (vu_clip(clip) ? 1 : 0), 3);
        int32_t fog = fog4(f, q);
        vu_f stq[3];
        for (int l = 0; l < 3; ++l) stq[l] = vu_mul(s4[l], q);
        const vu_f* pl = (const vu_f*)vu1_ref_qw(r, 996);
        vu_f out[4];
        if (!spec) {
            for (int l = 0; l < 4; ++l) out[l] = vu_madd(vu_mul(pl[l], ONE), col[l], C.v[l]);
        } else {
            for (int l = 0; l < 4; ++l) col[l] = vu_mul(vu_min(col[l], ONE), C.v[l]);
            vu_f n5[3], R[3], S[3];
            for (int l = 0; l < 3; ++l) n5[l] = vu_mul(nrm[l], d);
            for (int l = 0; l < 3; ++l) R[l] = vu_sub(vu_add(vu_mul(n5[l], p), vu_mul(n5[l], p)), vu_mul(e[l], p));
            for (int l = 0; l < 3; ++l) S[l] = vu_max(vu_madd(vu_madd(vu_mul(VF(17)[l], R[0]), VF(18)[l], R[1]), VF(19)[l], R[2]), 0);
            uint32_t c = vu1_ref_ilw(r, 1008, 0);
            for (;;) {
                for (int l = 0; l < 3; ++l) S[l] = vu_mul(S[l], S[l]);
                if (!c) break;
                c = (c - 1) & 0xffff;
            }
            const vu_f* m1008 = (const vu_f*)vu1_ref_qw(r, 1008);
            const vu_f* m970 = (const vu_f*)vu1_ref_qw(r, 970);
            vu_f sp[4];
            for (int l = 0; l < 3; ++l)
                sp[l] = vu_mul(vu_madd(vu_madd(vu_mul(VF(20)[l], S[0]), VF(21)[l], S[1]), VF(22)[l], S[2]), vu_mul(m970[l], m1008[1]));
            sp[3] = m1008[3];
            for (int l = 0; l < 3; ++l) out[l] = vu_madd(vu_madd(vu_mul(pl[l], ONE), sp[l], C.v[l]), col[l], ONE);
            out[3] = col[3];
        }
        for (int l = 0; l < 3; ++l) out[l] = vu_min(out[l], F255);
        out[3] = vu_min(out[3], F128);
        vi5 = ((vi5 | clipw) << 1) & 0xffff;
        put_vertex(r, o, stq, out, clip, q, fog, vi5);
    }
    VI(2) += n; VI(3) += n; VI(4) += n;
    VI(8) = o & 0xffff;
    VI(5) = vi5;
    VI(9) = 0;
    VI(14) = 0x7b;
    vu1_ref_xgkick(r, vu1_ref_ilw(r, 1017, 0));
}

/* loop 0x0ce0: C * vf24 + point lights, normal from the palette at 848 + N.x */
static void pl_loop(Vu1Ref* r) {
    uint32_t n = VI(9), o = VI(8), vi5 = VI(5);
    if (n == 0) n = 0x10000;
    const vu_f* f = (const vu_f*)vu1_ref_qw(r, 1007);
    for (uint32_t i = 0; i < n; ++i, o += 3) {
        Q4 P = ld(r, VI(2) + i), N = ld(r, VI(3) + i), C = ld(r, VI(4) + i);
        Q4 Np = ld(r, 848 + (N.v[0] & 0xffff));
        vu_f pos[3] = {P.v[0], P.v[1], P.v[2]}, nrm[3] = {Np.v[0], Np.v[1], Np.v[2]};
        vu_f clip[4];
        clip_of(r, pos, clip);
        vu_f q = vu_div(ONE, clip[3]);
        uint32_t clipw = vu1_ref_ilw(r, 999 + (vu_clip(clip) ? 1 : 0), 3);
        vu1_point_lights(r, pos, nrm, 0);   /* inline here: not stored */
        int32_t fog = fog4(f, q);
        vu_f stq[3] = {vu_mul(vu_add(0, P.v[3]), q), vu_mul(vu_add(0, N.v[3]), q), vu_mul(vu_add(0, ONE), q)};
        const vu_f* pl = VF(5);
        vu_f col[4];
        for (int l = 0; l < 4; ++l) col[l] = vu_mul(C.v[l], VF(24)[l]);
        for (int l = 0; l < 3; ++l) col[l] = vu_add(col[l], pl[l]);
        for (int l = 0; l < 4; ++l) col[l] = vu_min(col[l], F255);
        vi5 = ((vi5 | clipw) << 1) & 0xffff;
        put_vertex(r, o, stq, col, clip, q, fog, vi5);
    }
    VI(2) += n; VI(3) += n; VI(4) += n;
    VI(8) = o & 0xffff;
    VI(5) = vi5;
    VI(9) = 0;
    VI(14) = 0x24;
    vu1_ref_xgkick(r, vu1_ref_ilw(r, 1017, 0));
}

int vu1_ref_set4(Vu1Ref* r, const char** variant) {
    const uint32_t loop = (r->regs.vi[15] & 0xffff) * 8u;
    if (r->pc == 0x03e8 && (loop == 0x11b0 || loop == 0x1400)) {
        if (variant) *variant = loop == 0x11b0 ? "set4_lit_pl" : "set4_lit_pl_spec";
        if (set4_header(r, 0)) lit_loop(r, loop == 0x1400);
        return VU1REF_OK;
    }
    if (r->pc == 0x0130 && loop == 0x0ce0) {
        if (variant) *variant = "set4_pl";
        if (set4_header(r, 1)) pl_loop(r);
        return VU1REF_OK;
    }
    return VU1REF_UNSUPPORTED;
}
