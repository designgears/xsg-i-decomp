/* GS memory addresses of frame and Z buffer pixels, by table (#3).
 *
 * Memory::Address computes the whole page/block/column swizzle per call; the
 * live pass called it for every pixel of the displayed buffer, its Z and the
 * ownership plane (~2 ms a frame on the renderer thread).  A frame or Z
 * buffer starts on a page (FBP/ZBP count pages), so a pixel's address is its
 * page's base plus an in-page offset that depends only on the format and the
 * pixel's place in the page (64 x 32 pixels, 64 x 64 for 16-bit formats).
 * The offsets come from Memory::Address itself, once per format. */
#pragma once
#include <cstdint>
#include "ps2host/gs.h"

namespace xsggs {

struct PageTab {
    uint32_t ph = 0;          // page height (pixels); 0: not a format this covers
    uint32_t off[64 * 64];
};

inline const PageTab& Tab(uint32_t psm) {
    static PageTab tabs[64];
    static bool ready = [] {
        static const uint32_t fmts[] = {0x00, 0x01, 0x02, 0x0A, 0x30, 0x31, 0x32, 0x3A};
        for (uint32_t f : fmts) {
            PageTab& t = tabs[f];
            t.ph = (f == 0x02 || f == 0x0A || f == 0x32 || f == 0x3A) ? 64 : 32;
            for (uint32_t y = 0; y < t.ph; ++y)
                for (uint32_t x = 0; x < 64; ++x) {
                    uint32_t nib = 0;
                    t.off[y * 64 + x] = ps2host::gs::Memory::Address(0, 1, x, y, f, &nib);
                }
        }
        return true;
    }();
    (void)ready;
    return tabs[psm & 63];
}

/* Byte address (within the 4 MB) of pixel (x, y) of a buffer at page `pages` (FBP/ZBP). */
inline uint32_t Addr(uint32_t pages, uint32_t fbw, uint32_t x, uint32_t y, uint32_t psm) {
    const PageTab& t = Tab(psm);
    if (t.ph && fbw && psm < 64) {
        const uint32_t page = pages + (y / t.ph) * fbw + (x >> 6);
        return (page * 8192u + t.off[(y % t.ph) * 64 + (x & 63)]) & 0x3fffff;
    }
    uint32_t nib = 0;
    return ps2host::gs::Memory::Address(pages * 32, fbw, x, y, psm, &nib) & 0x3fffff;
}

/* Addresses along one row: Row r(pages, fbw, y, psm); r(x). */
struct Row {
    const uint32_t* off = nullptr;
    uint32_t base = 0, pages = 0, fbw = 0, y = 0, psm = 0;
    Row(uint32_t pg, uint32_t w, uint32_t yy, uint32_t p) : pages(pg), fbw(w), y(yy), psm(p) {
        const PageTab& t = Tab(p);
        if (t.ph && w && p < 64) {
            off = t.off + (yy % t.ph) * 64;
            base = (pg + (yy / t.ph) * w) * 8192u;
        }
    }
    uint32_t operator()(uint32_t x) const {
        if (off) return (base + (x >> 6) * 8192u + off[x & 63]) & 0x3fffff;
        return Addr(pages, fbw, x, y, psm);
    }
};

/* A frame-buffer pixel as 0xAABBGGRR from its bytes (16-bit: 5:5:5:1 expanded; 24-bit: alpha 0x80). */
inline uint32_t Pixel(const uint8_t* p, uint32_t psm) {
    if (psm == 0x02 || psm == 0x0A) {
        const uint32_t c = uint32_t(p[0]) | uint32_t(p[1]) << 8;
        return ((c & 31) << 3) | (((c >> 5) & 31) << 11) | (((c >> 10) & 31) << 19) | ((c & 0x8000) ? 0x80000000u : 0);
    }
    const uint32_t c = uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24;
    return psm == 0x01 ? (c & 0xffffff) | 0x80000000u : c;
}

/* A row's pixels [x0, x1) as raw words: the 4 bytes at each pixel's address (the 2 bytes for a 16-bit
   format).  The page and the row of offsets are found once per 64 pixels, not per pixel: the
   live pass's three per-pixel loops (colour, Z, ownership) were ~22 % of xsg-gpu's CPU time. */
inline void ReadRow(const uint8_t* vram, uint32_t pages, uint32_t fbw, uint32_t y, uint32_t psm, uint32_t x0, uint32_t x1,
                    uint32_t* out) {
    const PageTab& t = Tab(psm);
    const bool b16 = psm == 0x02 || psm == 0x0A || psm == 0x32 || psm == 0x3A;
    if (!(t.ph && fbw && psm < 64)) {
        for (uint32_t x = x0; x < x1; ++x) {
            const uint8_t* p = vram + Addr(pages, fbw, x, y, psm);
            *out++ = b16 ? uint32_t(p[0]) | uint32_t(p[1]) << 8
                         : uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24;
        }
        return;
    }
    const uint32_t* off = t.off + (y % t.ph) * 64;
    const uint32_t base = (pages + (y / t.ph) * fbw) * 8192u;
    for (uint32_t x = x0; x < x1;) {
        const uint32_t end = x1 < (x | 63) + 1 ? x1 : (x | 63) + 1;
        const uint8_t* p = vram + ((base + (x >> 6) * 8192u) & 0x3fffff);
        if (b16)
            for (; x < end; ++x) { uint16_t v; __builtin_memcpy(&v, p + off[x & 63], 2); *out++ = v; }
        else
            for (; x < end; ++x) { uint32_t v; __builtin_memcpy(&v, p + off[x & 63], 4); *out++ = v; }
    }
}

/* Pixel() of a raw word from ReadRow. */
inline uint32_t FromRaw(uint32_t c, uint32_t psm) {
    if (psm == 0x02 || psm == 0x0A)
        return ((c & 31) << 3) | (((c >> 5) & 31) << 11) | (((c >> 10) & 31) << 19) | ((c & 0x8000) ? 0x80000000u : 0);
    return psm == 0x01 ? (c & 0xffffff) | 0x80000000u : c;
}
/* A Z value from a raw word of its format (0x30 32-bit, 0x31 24-bit, 0x32 / 0x3a 16-bit). */
inline uint32_t ZFromRaw(uint32_t c, uint32_t zpsm) { return zpsm == 0x31 ? c & 0xffffff : c; }

}  // namespace xsggs
