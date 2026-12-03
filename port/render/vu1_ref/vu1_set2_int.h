/* Shared pieces of the set-2 references (vu1_set2*.c). */
#ifndef XSG_VU1_SET2_INT_H
#define XSG_VU1_SET2_INT_H
#include "vu1_ref.h"
#include "vu_float.h"
#include <string.h>

typedef struct { vu_f v[4]; } Q4;

static inline Q4 ld(Vu1Ref* r, uint32_t q) { Q4 o; memcpy(o.v, vu1_ref_qw(r, q), 16); return o; }
static inline void st(Vu1Ref* r, uint32_t q, const vu_f* v, unsigned mask) {
    uint8_t* p = vu1_ref_qw(r, q);
    for (int l = 0; l < 4; ++l)
        if (mask >> (3 - l) & 1) memcpy(p + 4 * l, &v[l], 4);
}
#define VF(n) (r->regs.vf[n])
#define VI(n) (r->regs.vi[n])
static const vu_f ONE = 0x3f800000u;
static const vu_f F255 = 0x437f0000u, F128 = 0x43000000u;
/* Set 5 (r->add): its programs are set 2's with an accumulator seeded from qw 1007 (the colour of
   three point lights, which subroutine 0x05b0 computes per vertex, set5_lights) before the colour's
   last product:
   mulaw ACC, 1007, vf0w (= 1007 x 1.0), then madd / madda in place of mul / mula / add. */
static inline vu_f addc(Vu1Ref* r, int l) { return vu_mul(((const vu_f*)vu1_ref_qw(r, 1007))[l], ONE); }
/* x * c, or for set 5 addc + x * c */
static inline vu_f mul_add(Vu1Ref* r, int l, vu_f x, vu_f c) { return r->add ? vu_madd(addc(r, l), x, c) : vu_mul(x, c); }
/* x * c + y (spec), or for set 5 (addc + x * c) + y */
static inline vu_f spec_add(Vu1Ref* r, int l, vu_f x, vu_f c, vu_f y) {
    return r->add ? vu_madd(vu_madd(addc(r, l), x, c), y, ONE) : vu_madd(vu_mul(x, c), y, ONE);
}
/* y + x (env), or for set 5 (addc + x) + y */
static inline vu_f env_add(Vu1Ref* r, int l, vu_f y, vu_f x) {
    return r->add ? vu_madd(vu_madd(addc(r, l), x, ONE), y, ONE) : vu_add(y, x);
}


void set2_init_0050(Vu1Ref* r);                 /* entry constant loader (0x0050) */
int set2_header_0188(Vu1Ref* r);
int vu1_morph_header(Vu1Ref* r, int h130, int colsel);   /* vu1_set4.c: set 4 0x0130/0x03e8, set 1 0x0188 */
int vu1_morph_header3(Vu1Ref* r, int h130, int colsel, int no969);   /* + set 3 0x0140 */
uint32_t vu1_facing_ring(Vu1Ref* r, const vu_f pos[4]);   /* set 2's 0x0440 after the mirror = set 3's 0x06b8 */                /* batch header; 0 = register batch (done) */
uint32_t set2_facing_0440(Vu1Ref* r, vu_f pos[4]); /* mirror + facing word */
void vu1_point_lights(Vu1Ref* r, const vu_f pos[3], const vu_f nrm[3], uint32_t out); /* set 5 0x05b0 / set 4 0x0658 */
#define set5_lights(r, pos, nrm) vu1_point_lights(r, pos, nrm, 1007)
void set2_skin(Vu1Ref* r, const Q4* P, const Q4* N, const Q4* B, const Q4* W, vu_f pos[4], vu_f nrm[4]);

/* Per-file dispatch for the other loops; each returns VU1REF_UNSUPPORTED for a
   (pc, vi15) it does not own.  MSCNT batches arrive with pc 0x0188, loop = vi15*8. */
int set2_spec(Vu1Ref* r, const char** variant);   /* vu1_set2_spec.c:  0x08e0 0x0d60 0x1228 */
int set2_rigid(Vu1Ref* r, const char** variant);  /* vu1_set2_rigid.c: 0x1790 0x1a88 0x1ec0 0x2338 */
int set2_blend(Vu1Ref* r, const char** variant);  /* vu1_set2_blend.c: 0x2850 0x2be8 0x3058 0x3510 (+Face/Back) */

#endif
