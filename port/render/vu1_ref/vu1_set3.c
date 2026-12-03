/*
 * Microcode set 3 (.vudata MPG chain 3, 0x1a90 bytes): s_aUcodePro* (s_nProgType 3), projected
 * textures: STQ comes from a projection matrix (qw 1004-1007) applied to the world position,
 * then x * vf24.y + vf24.x, y * vf24.w + vf24.z, z = 1, over the clip W.
 *
 * Batch headers:
 *   0x03e8  set 2's 0x0188 (B/W streams) with vf24 = 971, vf25 = 968 * 971 before, vf24 = 969 after
 *   0x0810  streams and the tag only (no register batches, no morph)
 *   0x0140  the morph header without set 4's vf24 reload
 * References (MSCNT runs):
 *   0x08e8 "skin_lit_pro"   up to 4 bones (P and N), facing (set 2's ring test, no mirror), lit,
 *                           XYZF w = 998.w | ADC, no fog
 *   0x0bf8 "rigid_lit_pro"  one matrix (B.x)                                 as 0x08e8
 *   0x0eb8 "blend_lit_pro"  two matrices (B.x, B.y) weighted by B.z / B.w     as 0x08e8
 *   0x1228 "pal_lit_pro"    clip from object P, world = M732 P for the projection; normal from the
 *                           palette at 848 + N.x; RGBA = lit * I (128 after the first vertex), fog
 *   0x14d8 "shadow_pro"     as 0x1228 with the palette normal (of vertex 0 only: vi3 never moves)
 *                           through M732, scaled by max(sum (L.w_k - world_k) eye_k, 0) * 1e6
 *   0x1878 "obj_lit_pro"    lit by the raw N, RGBA * C, fog
 * Every batch kicks 1017.x.
 */
#include "vu1_ref.h"
#include "vu_float.h"
#include "vu1_set2_int.h"

#include <string.h>

static const vu_f F1E6 = 0x49742400u;

static void m4(Vu1Ref* r, uint32_t q, const vu_f* P, vu_f o[4], int lanes) {
    Q4 m0 = ld(r, q), m1 = ld(r, q + 1), m2 = ld(r, q + 2), m3 = ld(r, q + 3);
    for (int l = 0; l < lanes; ++l) o[l] = vu_madd(vu_madd(vu_madd(vu_mul(m0.v[l], P[0]), m1.v[l], P[1]), m2.v[l], P[2]), m3.v[l], ONE);
}
static void m3(Vu1Ref* r, uint32_t q, const vu_f* N, vu_f o[3]) {
    Q4 m0 = ld(r, q), m1 = ld(r, q + 1), m2 = ld(r, q + 2);
    for (int l = 0; l < 3; ++l) o[l] = vu_madd(vu_madd(vu_mul(m0.v[l], N[0]), m1.v[l], N[1]), m2.v[l], N[2]);
}
static void clip_of(Vu1Ref* r, const vu_f* pos, vu_f clip[4]) {
    for (int l = 0; l < 4; ++l)
        clip[l] = vu_madd(vu_madd(vu_madd(vu_mul(VF(28)[l], pos[0]), VF(29)[l], pos[1]), VF(30)[l], pos[2]), VF(31)[l], ONE);
}
/* Lcol . max(Ldir . n, 0) (xyz) */
static void lcol(Vu1Ref* r, const vu_f* n, vu_f c[3]) {
    vu_f L[3];
    for (int l = 0; l < 3; ++l) L[l] = vu_max(vu_madd(vu_madd(vu_mul(VF(17)[l], n[0]), VF(18)[l], n[1]), VF(19)[l], n[2]), 0);
    for (int l = 0; l < 3; ++l) c[l] = vu_madd(vu_madd(vu_mul(VF(20)[l], L[0]), VF(21)[l], L[1]), VF(22)[l], L[2]);
}
/* projected STQ (before / W): proj(world) xy scaled + offset by vf24, z = 1 */
static void pro_stq(Vu1Ref* r, const vu_f* world, vu_f q, vu_f stq[3]) {
    vu_f p[4];
    m4(r, 1004, world, p, 2);
    vu_f s = vu_add(vu_mul(p[0], VF(24)[1]), VF(24)[0]);
    vu_f t = vu_add(vu_mul(p[1], VF(24)[3]), VF(24)[2]);
    stq[0] = vu_mul(s, q);
    stq[1] = vu_mul(t, q);
    stq[2] = vu_mul(vu_add(0, ONE), q);
}
static void scr_of(Vu1Ref* r, const vu_f clip[4], vu_f q, vu_f xyzf[4]) {
    for (int l = 0; l < 3; ++l) xyzf[l] = (vu_f)vu_ftoi(vu_madd(vu_mul(VF(27)[l], ONE), vu_mul(clip[l], q), VF(26)[l]), 4);
}
static int32_t fog4(const vu_f f[4], vu_f q) {
    vu_f w = vu_madd(vu_mul(vu_mul(ONE, f[2]), ONE), f[3], q);
    return vu_ftoi(vu_min(vu_max(w, f[0]), f[1]), 4);
}
static void store(Vu1Ref* r, uint32_t o, const vu_f stq[3], const vu_f col[4], const vu_f xyzf[4]) {
    vu_f c[4];
    int32_t ci[4];
    for (int l = 0; l < 3; ++l) c[l] = vu_min(col[l], F255);
    c[3] = vu_min(col[3], F128);
    for (int l = 0; l < 4; ++l) ci[l] = vu_ftoi(c[l], 0);
    st(r, o, stq, 14);
    st(r, o + 1, (vu_f*)ci, 15);
    st(r, o + 2, xyzf, 15);
}
static void finish(Vu1Ref* r, uint32_t o, uint32_t vi5, uint32_t vi14) {
    VI(8) = o & 0xffff;
    VI(5) = vi5;
    VI(9) = 0;
    VI(14) = vi14;
    vu1_ref_xgkick(r, vu1_ref_ilw(r, 1017, 0));
}
static uint32_t clipw_of(Vu1Ref* r, const vu_f clip[4]) { return vu1_ref_ilw(r, 999 + (vu_clip(clip) ? 1 : 0), 3); }

/* 0x0810 */
static void header_0810(Vu1Ref* r) {
    const uint32_t top = r->top;
    VI(13) = top;
    vu1_ref_isw(r, 1017, 1, top);
    uint32_t out = (top + 0xf3) & 0xffff;
    vu1_ref_isw(r, 1017, 0, out);
    uint32_t hx = vu1_ref_ilw(r, top, 0), n = hx & 0x7fff;
    uint32_t p = (top + 1) & 0xffff, nm = (p + n) & 0xffff, c = (nm + n) & 0xffff, x = (c + n) & 0xffff;
    st(r, out, ld(r, 1011).v, 15);
    vu1_ref_isw(r, out, 0, hx);
    VI(2) = p; VI(3) = nm; VI(4) = c; VI(10) = x;
    VI(8) = (out + 1) & 0xffff; VI(9) = n; VI(5) = 0; VI(14) = hx;
}

/* 0x03e8 */
static int header_03e8(Vu1Ref* r) {
    if (vu1_ref_ilw(r, r->top, 1) != 0x4000) {
        Q4 c971 = ld(r, 971), c968 = ld(r, 968);
        for (int l = 0; l < 4; ++l) VF(25)[l] = vu_mul(c968.v[l], c971.v[l]);
        memcpy(VF(24), c971.v, 16);
    }
    if (!set2_header_0188(r)) return 0;
    memcpy(VF(24), vu1_ref_qw(r, 969), 16);
    return 1;
}

/* 0x08e8 (kind 0, skinned), 0x0bf8 (1, rigid), 0x0eb8 (2, blend) */
static void lit_pro_loop(Vu1Ref* r, int kind) {
    uint32_t n = VI(9), o = VI(8), vi5 = VI(5);
    if (n == 0) n = 0x10000;
    const int32_t w998 = (int32_t)vu1_ref_ilw(r, 998, 3);
    for (uint32_t i = 0; i < n; ++i, o += 3) {
        Q4 P = ld(r, VI(2) + i), N = ld(r, VI(3) + i), C = ld(r, VI(4) + i), B = ld(r, VI(6) + i);
        vu_f pos[4] = {0, 0, 0, ONE}, nrm[3] = {0, 0, 0};
        if (kind == 0) {
            Q4 W = ld(r, VI(7) + i);
            uint32_t bone = B.v[0] & 0xffff;
            for (int k = 0; k < 4; ++k) {
                vu_f tp[4], tn[3];
                m4(r, bone, P.v, tp, 3);
                m3(r, bone, N.v, tn);
                for (int l = 0; l < 3; ++l) {
                    pos[l] = vu_madd(vu_mul(tp[l], W.v[k]), pos[l], ONE);
                    nrm[l] = vu_madd(vu_mul(tn[l], W.v[k]), nrm[l], ONE);
                }
                bone = B.v[(k + 1) & 3] & 0xffff;
                if (!bone) break;
            }
        } else if (kind == 1) {
            m4(r, B.v[0] & 0xffff, P.v, pos, 3);
            m3(r, B.v[0] & 0xffff, N.v, nrm);
        } else {
            vu_f p0[4], n0[3], p1[4], n1[3];
            m4(r, B.v[0] & 0xffff, P.v, p0, 3); m3(r, B.v[0] & 0xffff, N.v, n0);
            m4(r, B.v[1] & 0xffff, P.v, p1, 3); m3(r, B.v[1] & 0xffff, N.v, n1);
            for (int l = 0; l < 3; ++l) {
                nrm[l] = vu_madd(vu_mul(n0[l], B.v[2]), n1[l], B.v[3]);
                pos[l] = vu_madd(vu_mul(p0[l], B.v[2]), p1[l], B.v[3]);
            }
        }
        uint32_t face = vu1_facing_ring(r, pos);
        vu_f col[4], clip[4], stq[3], xyzf[4];
        lcol(r, nrm, col);
        for (int l = 0; l < 3; ++l) col[l] = vu_madd(vu_mul(VF(23)[l], ONE), col[l], VF(25)[l]);
        col[3] = VF(25)[3];
        clip_of(r, pos, clip);
        vu_f q = vu_div(ONE, clip[3]);
        r->regs.Q = q;
        pro_stq(r, pos, q, stq);
        for (int l = 0; l < 4; ++l) col[l] = vu_mul(col[l], C.v[l]);
        vi5 = ((vi5 | face | clipw_of(r, clip)) << 1) & 0xffff;
        scr_of(r, clip, q, xyzf);
        xyzf[3] = (vu_f)(int32_t)(int16_t)((w998 | vi5) & 0xffff);
        store(r, o, stq, col, xyzf);
    }
    finish(r, o, vi5, 0x7b);
}

/* 0x1228 (shadow = 0) and 0x14d8 (shadow = 1) */
static void pal_loop(Vu1Ref* r, int shadow) {
    uint32_t n = VI(9), o = VI(8), vi5 = VI(5);
    if (n == 0) n = 0x10000;
    vu_f f[4];
    memcpy(f, vu1_ref_qw(r, 1007), 16);
    memcpy(VF(9), f, 16);
    vu_f I = r->regs.I;
    for (uint32_t i = 0; i < n; ++i, o += 3) {
        Q4 P = ld(r, VI(2) + i), N = ld(r, VI(3) + (shadow ? 0 : i));
        vu_f nrm[3];
        memcpy(nrm, vu1_ref_qw(r, 848 + (N.v[0] & 0xffff)), 12);
        vu_f world[4], clip[4], col[4], stq[3], xyzf[4];
        clip_of(r, P.v, clip);
        if (shadow) m3(r, 732, nrm, nrm);
        m4(r, 732, P.v, world, 3);
        lcol(r, nrm, col);
        vu_f q = vu_div(ONE, clip[3]);
        r->regs.Q = q;
        if (shadow) {
            const vu_f* eye = (const vu_f*)vu1_ref_qw(r, 976);
            vu_f d[3];
            for (int k = 0; k < 3; ++k) d[k] = vu_sub(((const vu_f*)vu1_ref_qw(r, 973 + k))[3], world[k]);
            vu_f s = vu_madd(vu_madd(vu_mul(d[0], eye[0]), d[1], eye[1]), d[2], eye[2]);
            s = vu_mul(vu_max(s, 0), F1E6);
            for (int k = 0; k < 3; ++k) VF(17 + k)[3] = k < 2 ? d[k] : s;
            for (int l = 0; l < 3; ++l) col[l] = vu_mul(col[l], s);
            I = F128;
        }
        for (int l = 0; l < 3; ++l) col[l] = vu_madd(vu_mul(VF(23)[l], ONE), col[l], VF(25)[l]);
        col[3] = VF(25)[3];
        pro_stq(r, world, q, stq);
        for (int l = 0; l < 4; ++l) col[l] = vu_mul(col[l], I);
        I = F128;
        vi5 = ((vi5 | clipw_of(r, clip)) << 1) & 0xffff;
        scr_of(r, clip, q, xyzf);
        xyzf[3] = (vu_f)(int32_t)(int16_t)(((uint32_t)fog4(f, q) & 0xff0) | vi5);
        store(r, o, stq, col, xyzf);
    }
    r->regs.I = F128;
    finish(r, o, vi5, 0x100);
}

/* 0x1878 */
static void obj_loop(Vu1Ref* r) {
    uint32_t n = VI(9), o = VI(8), vi5 = VI(5);
    if (n == 0) n = 0x10000;
    vu_f f[4];
    memcpy(f, vu1_ref_qw(r, 1007), 16);
    memcpy(VF(9), f, 16);
    for (uint32_t i = 0; i < n; ++i, o += 3) {
        Q4 P = ld(r, VI(2) + i), N = ld(r, VI(3) + i), C = ld(r, VI(4) + i);
        vu_f world[4], clip[4], col[4], stq[3], xyzf[4];
        clip_of(r, P.v, clip);
        m4(r, 732, P.v, world, 3);
        lcol(r, N.v, col);
        for (int l = 0; l < 3; ++l) col[l] = vu_madd(vu_mul(VF(23)[l], ONE), col[l], VF(25)[l]);
        col[3] = VF(25)[3];
        vu_f q = vu_div(ONE, clip[3]);
        r->regs.Q = q;
        pro_stq(r, world, q, stq);
        for (int l = 0; l < 4; ++l) col[l] = vu_mul(col[l], C.v[l]);
        vi5 = ((vi5 | clipw_of(r, clip)) << 1) & 0xffff;
        scr_of(r, clip, q, xyzf);
        xyzf[3] = (vu_f)(int32_t)(int16_t)(((uint32_t)fog4(f, q) & 0xff0) | vi5);
        store(r, o, stq, col, xyzf);
    }
    r->regs.I = F128;
    finish(r, o, vi5, 0x26);
}

int vu1_ref_set3(Vu1Ref* r, const char** variant) {
    const uint32_t loop = (r->regs.vi[15] & 0xffff) * 8u;
    if (r->pc == 0x03e8 && (loop == 0x08e8 || loop == 0x0bf8 || loop == 0x0eb8)) {
        const int kind = loop == 0x08e8 ? 0 : loop == 0x0bf8 ? 1 : 2;
        if (variant) *variant = kind == 0 ? "set3_skin_lit_pro" : kind == 1 ? "set3_rigid_lit_pro" : "set3_blend_lit_pro";
        if (header_03e8(r)) lit_pro_loop(r, kind);
        return VU1REF_OK;
    }
    if (r->pc == 0x0810 && (loop == 0x1228 || loop == 0x14d8)) {
        if (variant) *variant = loop == 0x1228 ? "set3_pal_lit_pro" : "set3_shadow_pro";
        header_0810(r);
        pal_loop(r, loop == 0x14d8);
        return VU1REF_OK;
    }
    if (r->pc == 0x0140 && loop == 0x1878) {
        if (variant) *variant = "set3_obj_lit_pro";
        if (vu1_morph_header3(r, 0, 1, 1)) obj_loop(r);
        return VU1REF_OK;
    }
    return VU1REF_UNSUPPORTED;
}
