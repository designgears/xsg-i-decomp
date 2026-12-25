/*
 * The PCRTC's registers (GS_PRIV) as the game writes them, and what of them the picture needs without the GS: EXTWRITE.
 * The two circuits are not mixed: the game's default flicker filter (circuit 2 one line lower, half see-through) would only blur a picture
 * as fine as ours, and the classic renderer shows circuit 1 alone as well (xsg_gpu.cpp Priv).
 */
#include <cstdio>
#include <cstring>

#include "../menu/cfg.h"
#include "eg.h"
#include "eg_display.h"
#include "eg_prim.h"

namespace eg {

namespace {
uint64_t g_priv[16];                    // PMODE .. EXTWRITE, by their address / 16
GifParser g_own;                        // (the game's path 2 may be in the middle of something)
bool g_writing = false;
}  // namespace

void Priv(uint32_t off, uint64_t v) {
    off &= 0x1ff0;
    if (off < 0x100) g_priv[off >> 4] = v;
}

/* EXTWRITE: the PCRTC writes the picture of the circuit EXTBUF.FBIN names back into memory at EXTBUF.  The game's field interpolation
   (defocus type 9, Shion's dream, ev1190) shows that buffer on circuit 1; we show the picture drawn (Shown in eg_prim.cpp), so there the copy
   changed no pixel (2026-12-25, debug.engine_extwrite = 0).  It is made for whatever draws or reads that buffer.  As a copy at the end of the
   step, as the GS would make it at the vsync after it, of the whole frame (the PS2 writes it field by field). */
void WriteBack(Frame& f, Regs& g) {
    const uint64_t extbuf = g_priv[0xb], extdata = g_priv[0xc], dispfb = g_priv[Bits(extbuf, 20, 2) == 1 ? 9 : 7];
    const uint64_t sbp = Bits(dispfb, 0, 9) << 5, sbw = Bits(dispfb, 9, 6), psm = Bits(dispfb, 15, 5), dbp = Bits(extbuf, 0, 14), dbw = Bits(extbuf, 14, 6);
    const uint64_t w = Bits(extdata, 32, 12) + 1, h = (Bits(extdata, 44, 11) + 1) * (Bits(extbuf, 22, 1) ? 1 : 2);      // (WFFMD 0: a field a vsync, both together)
    static const bool wanted = xsgcfg::GetBool("debug.engine_extwrite");
    const bool on = (g_priv[0xd] & 1) && sbp != dbp && sbw && dbw;
    if (on != g_writing)
        std::fprintf(stderr, "[engine] %s writes circuit %u (bp %u, bw %u) back into bp %u, bw %u%s\n", on ? "EXTWRITE" : "EXTWRITE no longer", Bits(extbuf, 20, 2) + 1, unsigned(sbp), unsigned(sbw),
                     unsigned(dbp), unsigned(dbw), wanted ? "" : " (left out: debug.engine_extwrite = 0)");
    g_writing = on;
    if (!on || !wanted) return;
    const uint64_t q[10] = {
        4 | 1ull << 15 | 1ull << 60, 0xe,                                                   // GIFtag A+D x4, EOP
        sbp | sbw << 16 | psm << 24 | dbp << 32 | dbw << 48 | psm << 56, 0x50,               // BITBLTBUF
        Bits(dispfb, 32, 11) | uint64_t(Bits(dispfb, 43, 11)) << 16, 0x51,                  // TRXPOS
        w | h << 32, 0x52,                                                                  // TRXREG
        2, 0x53};                                                                           // TRXDIR local->local
    uint64_t was[4];
    std::memcpy(was, &g.r[0x50], sizeof was);
    g_own.Feed(g, reinterpret_cast<const uint8_t*>(q), sizeof q, Prims(f, g));
    std::memcpy(&g.r[0x50], was, sizeof was);    // (the game's own transfer registers stay as it left them)
}

}  // namespace eg
