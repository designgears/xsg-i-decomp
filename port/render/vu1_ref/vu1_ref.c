/*
 * VU1 reference dispatch and the programs shared by every microcode set.
 * See vu1_ref.h and port/docs/VU1_PROGRAMS.md.
 */
#include "vu1_ref.h"

#include <string.h>

void vu1_ref_xgkick(Vu1Ref* r, uint32_t q) {
    if (r->nkick >= sizeof r->kick / sizeof r->kick[0]) return;
    Vu1RefKick* k = &r->kick[r->nkick++];
    k->qaddr = q & (VU1REF_MEM_QW - 1);
    /* Nothing is written behind a kick: every program ends with its kicks.  A packet that does not go round the end of
       memory is sent from where it is. */
    for (unsigned at = k->qaddr, n = 0; at + n < VU1REF_MEM_QW;) {
        uint64_t lo;
        memcpy(&lo, vu1_ref_qw(r, at + n), 8);
        const unsigned nloop = (unsigned)(lo & 0x7fff), flg = (unsigned)(lo >> 58) & 3, nreg = (unsigned)(lo >> 60) & 15;
        n += 1 + (flg == 0 ? nloop * (nreg ? nreg : 16) : flg == 1 ? (nloop * (nreg ? nreg : 16) + 1) / 2 : nloop);
        if (!(lo >> 15 & 1)) continue;
        if (at + n > VU1REF_MEM_QW) break;
        k->qw = vu1_ref_qw(r, at);
        k->nqw = n;
        return;
    }
    k->qw = r->out + r->out_used;
    k->nqw = 0;
    for (unsigned guard = 0; guard < 1024; ++guard) {
        uint64_t lo;
        memcpy(&lo, vu1_ref_qw(r, q), 8);
        unsigned nloop = (unsigned)(lo & 0x7fff), eop = (unsigned)(lo >> 15) & 1;
        unsigned flg = (unsigned)(lo >> 58) & 3, nreg = (unsigned)(lo >> 60) & 15;
        if (!nreg) nreg = 16;
        unsigned body = flg == 0 ? nloop * nreg : flg == 1 ? (nloop * nreg + 1) / 2 : nloop;
        if (body > 1024) break;
        for (unsigned left = body + 1; left;) {     /* in runs up to the end of memory */
            unsigned n = VU1REF_MEM_QW - (q & (VU1REF_MEM_QW - 1));
            if (n > left) n = left;
            if (n > (sizeof r->out - r->out_used) / 16) n = (unsigned)((sizeof r->out - r->out_used) / 16);
            if (!n) return;
            memcpy(r->out + r->out_used, vu1_ref_qw(r, q), n * 16);
            r->out_used += n * 16;
            k->nqw += n;
            q += n;
            left -= n;
        }
        if (eop) break;
    }
}

/*
 * 0x0000  nop[E]                       : empty program (the MSCNT stop point too)
 * 0x0010  iaddiu vi14, 0x3d5 ; b 0 ; xgkick vi14
 *                                      : kick the A+D packet nmlPacketAddGsFlush
 *                                        UNPACKed at qw 0x3d5 (then stop at 0x0)
 * 0x0038  as 0x10 for qw 0x2dc         : nmlPacketAddGsFlushWide
 *
 * vi14 keeps the packet address afterwards; nothing else changes.
 */
int vu1_ref_common(Vu1Ref* r, const char** variant) {
    switch (r->pc) {
    case 0x0000: case 0x0028:
        if (variant) *variant = "nop";
        return VU1REF_OK;
    case 0x0010:
        if (variant) *variant = "gs_flush_3d5";
        r->regs.vi[14] = 0x3d5;
        vu1_ref_xgkick(r, 0x3d5);
        return VU1REF_OK;
    case 0x0038:
        if (variant) *variant = "gs_flush_2dc";
        r->regs.vi[14] = 0x2dc;
        vu1_ref_xgkick(r, 0x2dc);
        return VU1REF_OK;
    }
    return VU1REF_UNSUPPORTED;
}

/* Set 5 (s_aUcodeAddEnv*): set 2 with subroutine 0x05b0 (three point lights -> qw 1007) inserted,
   so every program from 0x05b0 on sits 0x148 + 0x20 per program higher, and each adds qw 1007 to
   its colour.  0x0000-0x05b0 (constants, the MSCNT header 0x0188, the facing subroutine 0x0440) are
   byte for byte set 2's.  The MSCNT runs map onto the set-2 references (r->add); the entries
   (MSCAL, which call 0x05b0) stay on the interpreter. */
static const uint32_t k_set2_loops[12] = {0x05f0, 0x0920, 0x0da0, 0x1268, 0x17d0, 0x1ac8,
                                          0x1f00, 0x2378, 0x2890, 0x2c28, 0x3098, 0x3550};
static int set5_run(Vu1Ref* r, const char** variant) {
    if (r->pc != 0x0188) return VU1REF_UNSUPPORTED;
    const uint32_t loop5 = (r->regs.vi[15] & 0xffff) * 8u;
    for (int k = 0; k < 12; ++k) {
        if (k_set2_loops[k] + 0x148u + 0x20u * (uint32_t)k != loop5) continue;
        r->regs.vi[15] = k_set2_loops[k] / 8;
        r->add = 1;
        const int rc = vu1_ref_set2(r, variant);
        r->add = 0;
        if ((r->regs.vi[15] & 0xffff) == k_set2_loops[k] / 8) r->regs.vi[15] = loop5 / 8;
        if (rc != VU1REF_OK) r->regs.vi[15] = loop5 / 8;
        return rc;
    }
    return VU1REF_UNSUPPORTED;
}

int vu1_ref_run(Vu1Ref* r, const char** variant) {
    r->nkick = 0;
    r->out_used = 0;
    r->add = 0;
    if (variant) *variant = "?";
    if (vu1_ref_common(r, variant) == VU1REF_OK) return VU1REF_OK;
    switch (r->set) {
    case 0: return vu1_ref_set0(r, variant);
    case 1: return vu1_ref_set1(r, variant);
    case 2: return vu1_ref_set2(r, variant);
    case 3: return vu1_ref_set3(r, variant);
    case 4: return vu1_ref_set4(r, variant);
    case 5: return set5_run(r, variant);
    case 6: return vu1_ref_set6(r, variant);
    default: return VU1REF_UNSUPPORTED;
    }
}
