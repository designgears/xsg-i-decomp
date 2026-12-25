/* GS textures as RGBA8 (gs_texture.h). */
#include "gs_texture.h"

#include <algorithm>
#include <cstring>

#include "ps2host/gs.h"

namespace xsgtex {
namespace {

inline uint32_t Bits(uint64_t v, int lo, int n) { return uint32_t((v >> lo) & ((1ull << n) - 1)); }

uint32_t ReadU32(const uint8_t* vram, uint32_t a) {
    uint32_t v;
    std::memcpy(&v, vram + (a & 0x3fffff), 4);
    return v;
}

/* 24 and 16-bit texels and CLUT entries as RGBA8, their alpha from TEXA. */
uint32_t Rgb24(uint32_t c, bool aem, uint32_t ta0) { c &= 0xffffff; return c | ((aem && !c) ? 0u : ta0 << 24); }
uint32_t Rgb16(uint32_t c, bool aem, uint32_t ta0, uint32_t ta1) {
    const uint32_t rgb = ((c & 31) << 3) | (((c >> 5) & 31) << 11) | (((c >> 10) & 31) << 19);
    return rgb | ((c & 0x8000) ? ta1 : ((aem && !(c & 0x7fff)) ? 0u : ta0)) << 24;
}

}  // namespace

/* The colours of an indexed TEX0 texture: from the CLUT buffer as loaded (ClutLoad), CSA for 4-bit. */
void ClutColours(uint64_t tex0, uint64_t texa, const uint16_t* cbuf, uint32_t* clut) {
    using namespace ps2host::gs;
    const uint32_t psm = Bits(tex0, 20, 6), cpsm = Bits(tex0, 51, 4), fmt = cpsm == 0 ? PSMCT32 : cpsm;
    const bool aem = Bits(texa, 15, 1), eight = psm == PSMT8 || psm == PSMT8H, w32 = fmt == PSMCT32 || fmt == PSMCT24;
    const uint32_t ta0 = Bits(texa, 0, 8), ta1 = Bits(texa, 32, 8), csa = Bits(tex0, 56, 5);
    const uint32_t count = eight ? 256 : 16, base = eight ? 0 : (w32 ? (csa & 15) : csa) * 16;
    for (uint32_t i = 0; i < count; ++i) {
        const uint32_t b = (base + i) & 511;
        const uint32_t raw = w32 ? uint32_t(cbuf[b & 255]) | uint32_t(cbuf[(b & 255) + 256]) << 16 : cbuf[b];
        clut[i] = fmt == PSMCT32 ? raw : fmt == PSMCT24 ? Rgb24(raw, aem, ta0) : Rgb16(raw & 0xffff, aem, ta0, ta1);
    }
}

/* A TEX0 texture as RGBA8 (alpha = the GS byte), decoded from local memory. */
std::vector<uint32_t> DecodeTexture(const uint8_t* vram, uint64_t tex0, uint64_t texa, uint32_t* w, uint32_t* h, const uint16_t* cbuf) {
    using namespace ps2host::gs;
    const uint32_t tbp = Bits(tex0, 0, 14), tbw = std::max(1u, Bits(tex0, 14, 6)), psm = Bits(tex0, 20, 6);
    const uint32_t tw = std::min(10u, Bits(tex0, 26, 4)), th = std::min(10u, Bits(tex0, 30, 4));
    const uint32_t cbp = Bits(tex0, 37, 14), cpsm = Bits(tex0, 51, 4);
    const bool aem = Bits(texa, 15, 1);
    const uint32_t ta0 = Bits(texa, 0, 8), ta1 = Bits(texa, 32, 8);
    *w = 1u << tw;
    *h = 1u << th;
    auto c24 = [&](uint32_t c) { return Rgb24(c, aem, ta0); };
    auto c16 = [&](uint32_t c) { return Rgb16(c, aem, ta0, ta1); };
    // CLUT (CSM1): entries at their swizzled spots in the CLUT's buffer.
    uint32_t clut[256] = {};
    const bool eight = psm == PSMT8 || psm == PSMT8H, four = psm == PSMT4 || psm == PSMT4HL || psm == PSMT4HH;
    if ((eight || four) && cbuf) {
        ClutColours(tex0, texa, cbuf, clut);
    } else if (eight || four) {
        const uint32_t fmt = cpsm == 0 ? PSMCT32 : cpsm;
        const uint32_t count = eight ? 256 : 16;
        for (uint32_t i = 0; i < count; ++i) {
            uint32_t x, y, nib = 0;
            if (eight) { uint32_t p = (i & 0xE7) | ((i & 0x08) << 1) | ((i & 0x10) >> 1); x = p % 16; y = p / 16; }
            else { x = i % 8; y = i / 8; }
            const uint32_t a = Memory::Address(cbp, 1, x, y, fmt, &nib);
            const uint32_t raw = ReadU32(vram, a);
            clut[i] = fmt == PSMCT32 ? raw : fmt == PSMCT24 ? c24(raw) : c16(raw & 0xffff);
        }
    }
    std::vector<uint32_t> out(size_t(*w) * *h);
    for (uint32_t y = 0; y < *h; ++y)
        for (uint32_t x = 0; x < *w; ++x) {
            uint32_t nib = 0;
            const uint32_t a = Memory::Address(tbp, tbw, x, y, psm, &nib) & 0x3fffff;
            const uint8_t* p = vram + a;
            uint32_t c;
            switch (psm) {
            case PSMCT32: c = ReadU32(vram, a); break;
            case PSMCT24: c = c24(ReadU32(vram, a)); break;
            case PSMCT16: case PSMCT16S: c = c16(uint32_t(p[0]) | uint32_t(p[1]) << 8); break;
            case PSMT8: c = clut[p[0]]; break;
            case PSMT4: c = clut[nib ? p[0] >> 4 : p[0] & 15]; break;
            case PSMT8H: c = clut[p[3]]; break;
            case PSMT4HL: c = clut[p[3] & 15]; break;
            case PSMT4HH: c = clut[p[3] >> 4]; break;
            default: c = 0xff00ff80u; break;
            }
            out[size_t(y) * *w + x] = c;
        }
    return out;
}

}  // namespace xsgtex
