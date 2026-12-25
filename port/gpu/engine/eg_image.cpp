/*
 * Images out of the texture sets.  A set is a picture of the GS's texture area as the game uploads it; what is a texture in it only
 * the draws say (TEX0, CLAMP).  To take one out, the set is laid into a memory of the GS's layout, which is forgotten afterwards.
 */
#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <map>
#include <tuple>

#include "device.hpp"
#include "eg_frame.h"
#include "eg_surface.h"
#include "ps2host/gs.h"

namespace eg {
namespace {

using ps2host::gs::Memory;

std::vector<uint8_t> g_area(4u << 20);
uint64_t g_area_has = 0;            // the set that lies in it

void Lay(uint64_t id, const Set& set) {
    if (g_area_has == id) return;
    g_area_has = id;
    EgSet h;
    std::memcpy(&h, set.bytes.data(), sizeof h);
    const uint8_t* const table = set.bytes.data() + sizeof h;
    const uint8_t* const data = table + h.n * sizeof(EgUpload);
    for (uint32_t i = 0; i < h.n; ++i) {
        EgUpload u;
        std::memcpy(&u, table + i * sizeof u, sizeof u);
        const uint8_t* p = data + u.at;
        const uint8_t* const end = p + u.size;
        const bool eight = u.psm == ps2host::gs::PSMT8, four = u.psm == ps2host::gs::PSMT4, two = u.psm == ps2host::gs::PSMCT16 || u.psm == ps2host::gs::PSMCT16S;
        for (uint32_t y = 0, k = 0; y < u.h; ++y)
            for (uint32_t x = 0; x < u.w; ++x, ++k) {
                uint32_t nib = 0;
                uint8_t* const o = g_area.data() + (Memory::Address(u.dbp, std::max(1u, u.dbw), (u.xy & 0xffff) + x, (u.xy >> 16) + y, u.psm, &nib) & 0x3fffff);
                if (eight) {
                    if (p + k < end) *o = p[k];
                } else if (four) {
                    if (p + k / 2 >= end) continue;
                    const uint8_t v = k & 1 ? p[k / 2] >> 4 : p[k / 2] & 15;
                    *o = nib ? uint8_t((*o & 15) | v << 4) : uint8_t((*o & 0xf0) | v);
                } else if (two) {
                    if (p + 2 * k + 2 <= end) std::memcpy(o, p + 2 * k, 2);
                } else if (p + 4 * k + 4 <= end) {
                    std::memcpy(o, p + 4 * k, 4);
                }
            }
    }
}

uint32_t Read32(uint32_t a) { uint32_t v; std::memcpy(&v, g_area.data() + (a & 0x3ffffc), 4); return v; }

std::vector<uint32_t> Decode(uint64_t tex0, int x0, int y0, int w, int h) {
    using namespace ps2host::gs;
    const uint32_t tbp = Bits(tex0, 0, 14), tbw = std::max(1u, Bits(tex0, 14, 6)), psm = Bits(tex0, 20, 6), cbp = Bits(tex0, 37, 14), cpsm = Bits(tex0, 51, 4);
    const bool eight = psm == PSMT8 || psm == PSMT8H, four = psm == PSMT4 || psm == PSMT4HL || psm == PSMT4HH;
    auto c16 = [](uint32_t c) { return (c & 31) << 3 | (c >> 5 & 31) << 11 | (c >> 10 & 31) << 19 | (c >> 15 ? 0x80000000u : 0u); };
    uint32_t clut[256] = {};
    if (eight || four)
        for (uint32_t i = 0; i < (eight ? 256u : 16u); ++i) {
            uint32_t x = i % 8, y = i / 8, nib = 0;
            if (eight) { const uint32_t p = (i & 0xe7) | (i & 8) << 1 | (i & 16) >> 1; x = p % 16, y = p / 16; }
            const uint32_t a = Memory::Address(cbp, 1, x, y, cpsm ? cpsm : uint32_t(PSMCT32), &nib);
            clut[i] = cpsm ? c16(Read32(a) >> 8 * (a & 2)) : Read32(a);
        }
    std::vector<uint32_t> out(size_t(w) * size_t(h));
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            uint32_t nib = 0, c;
            const uint32_t a = Memory::Address(tbp, tbw, uint32_t(x0 + x), uint32_t(y0 + y), psm, &nib) & 0x3fffff;
            const uint8_t* const p = g_area.data() + a;
            switch (psm) {
            case PSMCT32: c = Read32(a); break;
            case PSMCT24: c = (Read32(a) & 0xffffff) | 0x80000000u; break;
            case PSMCT16: case PSMCT16S: c = c16(uint32_t(p[0]) | uint32_t(p[1]) << 8); break;
            case PSMT8: c = clut[p[0]]; break;
            case PSMT4: c = clut[nib ? p[0] >> 4 : p[0] & 15]; break;
            case PSMT8H: c = clut[p[3]]; break;
            case PSMT4HL: c = clut[p[3] & 15]; break;
            case PSMT4HH: c = clut[p[3] >> 4]; break;
            default: c = 0xff00ff80u; break;
            }
            out[size_t(y) * size_t(w) + size_t(x)] = c;
        }
    return out;
}

std::map<std::tuple<uint64_t, uint64_t, uint64_t>, std::shared_ptr<Image>> g_images;    // set, TEX0 without what it does to a colour, CLAMP

}  // namespace

std::shared_ptr<Image> GetImage(Vulkan::Device& dev, uint64_t set_id, const Set& set, const State& s) {
    auto& have = g_images[{set_id, s.tex0 & kTexels, s.clamp}];
    if (!have) have = MakeImage(dev, set_id, set, s);
    return have;
}

std::vector<uint32_t> Whole(uint64_t set_id, const Set& set, uint64_t tex0, uint32_t* w, uint32_t* h) {
    *w = 1u << std::min(10u, Bits(tex0, 26, 4)), *h = 1u << std::min(10u, Bits(tex0, 30, 4));
    Lay(set_id, set);
    return Decode(tex0, 0, 0, int(*w), int(*h));
}
size_t ImagesKept() { return g_images.size(); }
void ForgetImages(uint64_t set_id) {
    g_images.erase(g_images.lower_bound({set_id, 0, 0}), g_images.lower_bound({set_id + 1, 0, 0}));
}

std::shared_ptr<Image> MakeImage(Vulkan::Device& dev, uint64_t set_id, const Set& set, const State& s) {
    const uint64_t tex0 = s.tex0 & kTexels;
    int lo[2], n[2];
    for (int k = 0; k < 2; ++k) {           // what CLAMP lets a draw read: S, then T
        const int size = 1 << std::min(10u, Bits(tex0, 26 + 4 * uint32_t(k), 4));
        const int mode = int(Bits(s.clamp, 2 * uint32_t(k), 2)), a = int(Bits(s.clamp, 4 + 20 * uint32_t(k), 10)), b = int(Bits(s.clamp, 14 + 20 * uint32_t(k), 10));
        lo[k] = mode == 2 ? a : mode == 3 ? b : 0;
        n[k] = mode == 2 ? std::max(1, b - a + 1) : mode == 3 ? (a | b) - b + 1 : size;
    }
    Lay(set_id, set);
    const auto px = Decode(tex0, lo[0], lo[1], n[0], n[1]);
    auto ci = Vulkan::ImageCreateInfo::immutable_2d_image(uint32_t(n[0]), uint32_t(n[1]), VK_FORMAT_R8G8B8A8_UNORM);
    const Vulkan::ImageInitialData init = {px.data(), 0, 0};
    const bool over = std::any_of(px.begin(), px.end(), [](uint32_t c) { return c >> 24 > 0x80; });
    bool flat = n[0] >= 4 && n[1] >= 4;     // (the border may differ: the alarm of ev2042 has a dark last column that 4:3 never showed)
    for (int y = 1; flat && y < n[1] - 1; ++y)
        for (int x = 1; flat && x < n[0] - 1; ++x)
            for (int k = 0; k < 32; k += 8) flat = flat && std::abs(int(px[size_t(y * n[0] + x)] >> k & 255) - int(px[size_t(n[0] + 1)] >> k & 255)) <= 8;
    auto image = std::make_shared<Image>(Image{dev.create_image(ci, &init), lo[0], lo[1], n[0], n[1], over, flat, nullptr});
    image->pic = surface::Take(dev, px, *image, s, !(set_id >> 63));      // (the uploads' sets have the top bit, eg_names.cpp)
    return image;
}

}  // namespace eg
