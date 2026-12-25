/* The GS registers, followed through the GIF data.  No video memory: who wants to know of prims and transfers is told (Sink). */
#include <algorithm>
#include <cstring>

#include "eg_frame.h"

namespace eg {

State Regs::Of(uint32_t prim) const {
    const uint32_t c = prim >> 9 & 1;
    if (!(r[0x1a] & 1)) prim = (prim & 7) | (uint32_t(r[0x1b]) & 0x7f8);     // PRMODECONT 0: all but the kind is PRMODE's
    return {r[0x06 + c], r[0x08 + c], r[0x14 + c], r[0x42 + c], r[0x47 + c], r[0x4c + c], r[0x4e + c], r[0x40 + c], r[0x18 + c], r[0x3b], r[0x3d], r[0x4a + c] & 1, prim};
}

namespace {
/* A register by its A+D address */
void Write(Regs& g, uint32_t a, uint64_t v, Sink* sink) {
    if (a == 0x16 || a == 0x17) {       // TEX2: format and palette of TEX0
        constexpr uint64_t mask = 0x3full << 20 | 0x7ffffffull << 37;
        g.r[a - 0x10] = (g.r[a - 0x10] & ~mask) | (v & mask);
        if (sink) sink->Changed();
        return;
    }
    g.Set(a, v);
    if (!sink) return;
    switch (a) {
    case 0x00: sink->Prim(); break;
    case 0x01: case 0x02: case 0x03: case 0x0a: break;      // the next vertex takes them
    case 0x04: case 0x05: sink->Kick(a, v, true); break;
    case 0x0c: case 0x0d: sink->Kick(a - 8, v, false); break;
    case 0x50: case 0x51: case 0x52: break;
    case 0x53: sink->Transfer(); break;
    default: sink->Changed(); break;
    }
}
}  // namespace

void Regs::Packet(const uint64_t* q, uint32_t quadwords) {
    const uint32_t n = std::min(uint32_t(q[0] & 0x7fff), quadwords - 1);
    for (uint32_t i = 1; i <= n; ++i) Write(*this, uint32_t(q[2 * i + 1]) & 0xff, q[2 * i], nullptr);
}

void GifParser::Feed(Regs& g, const uint8_t* data, uint32_t len, Sink* sink) {
    const uint32_t n = len / 16;
    auto word = [&](uint32_t i, int half) { uint64_t v; std::memcpy(&v, data + size_t(i) * 16 + 8 * half, 8); return v; };
    if (sink) sink->Changed();          // (what went by unheard may have set any)
    for (uint32_t i = 0; i < n;) {
        if (!left) {
            const uint64_t tag = word(i, 0);
            regs = word(i, 1);
            const uint32_t loops = uint32_t(tag & 0x7fff);
            flg = Bits(tag, 58, 2), nreg = Bits(tag, 60, 4), at = 0, q = 0x3f800000;
            if (!nreg) nreg = 16;
            if (Bits(tag, 46, 1) && !flg && loops) Write(g, 0, Bits(tag, 47, 11), sink);
            count = loops * nreg;
            left = flg == 0 ? count : flg == 1 ? (count + 1) / 2 : loops;
            ++i;
            continue;
        }
        const uint32_t k = std::min(left, n - i);
        if (flg == 0)
            for (uint32_t j = i; j < i + k; ++j) {
                const uint32_t d = Bits(regs, 4 * at, 4);
                const uint64_t lo = word(j, 0), hi = word(j, 1);
                if (++at == nreg) at = 0;
                switch (d) {
                case 1: g.Set(1, Bits(lo, 0, 8) | Bits(lo, 32, 8) << 8 | Bits(hi, 0, 8) << 16 | uint64_t(Bits(hi, 32, 8)) << 24 | uint64_t(q) << 32); break;
                case 2: g.Set(2, lo), q = uint32_t(hi); break;
                case 3: g.Set(3, Bits(lo, 0, 14) | Bits(lo, 32, 14) << 16); break;
                case 4: case 12:
                    if (sink) sink->Kick(4, Bits(lo, 0, 16) | uint64_t(Bits(lo, 32, 16)) << 16 | uint64_t(Bits(hi, 4, 24)) << 32 | uint64_t(Bits(hi, 36, 8)) << 56, d == 4 && !Bits(hi, 47, 1));
                    break;
                case 5: case 13:
                    if (sink) sink->Kick(5, Bits(lo, 0, 16) | uint64_t(Bits(lo, 32, 16)) << 16 | hi << 32, d == 5 && !Bits(hi, 47, 1));
                    break;
                case 10: g.Set(10, uint64_t(Bits(hi, 36, 8)) << 56); break;
                case 14: Write(g, uint32_t(hi) & 0xff, lo, sink); break;
                case 15: break;
                default: Write(g, d, lo, sink); break;
                }
            }
        else if (flg == 1)
            for (uint32_t j = 2 * i; j < 2 * (i + k) && count; ++j, --count) {
                const uint32_t d = Bits(regs, 4 * at, 4);
                if (++at == nreg) at = 0;
                if (d < 14) Write(g, d, word(j / 2, int(j & 1)), sink);
            }
        else if (sink)
            sink->Texels(data + size_t(i) * 16, k * 16);
        left -= k;
        i += k;
    }
}

}  // namespace eg
