/*
 * Images out of the texture sets.  A set is a picture of the GS's texture area as the game uploads it; what is a texture in it only
 * the draws say (TEX0, CLAMP).  To take one out, the set is laid into a memory of the GS's layout, which is forgotten afterwards.  A
 * part names its images when it comes (Ahead): they are taken out on threads of their own (eg_ahead.h) while the game goes on.
 */
#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <tuple>

#include "device.hpp"
#include "eg_ahead.h"
#include "eg_drops.h"
#include "eg_frame.h"
#include "eg_room.h"
#include "eg_surface.h"
#include "eg_upload.h"
#include "ps2host/gs.h"

namespace eg {
namespace {

using ps2host::gs::Memory;

/* One for each thread that takes images out */
struct Area {
    std::vector<uint8_t> m = std::vector<uint8_t>(4u << 20);
    uint64_t has = 0;                   // the set that lies in it
    std::vector<uint8_t> wrote = std::vector<uint8_t>((4u << 20) / 64);    // which 64 bytes of it that set wrote,
    std::vector<uint32_t> dirty;                                            // and their list
};
thread_local Area t_area;

const uint8_t* Lay(uint64_t id, const Set& set) {
    Area& area = t_area;
    if (area.has == id) return area.m.data();
    area.has = id;
    /* What the set before wrote goes: a texture that reads beyond its own uploads (the title's logo) read another set's texels, which
       set that was depended on which thread laid what before, so it changed from run to run */
    for (const uint32_t b : area.dirty) std::memset(area.m.data() + size_t(b) * 64, 0, 64), area.wrote[b] = 0;
    area.dirty.clear();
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
                uint8_t* const o = area.m.data() + (Memory::Address(u.dbp, std::max(1u, u.dbw), (u.xy & 0xffff) + x, (u.xy >> 16) + y, u.psm, &nib) & 0x3fffff);
                if (const size_t b = size_t(o - area.m.data()) / 64; !area.wrote[b]) area.wrote[b] = 1, area.dirty.push_back(uint32_t(b));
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
    return area.m.data();
}
/* [debug] engine_drops: an address of the GS that the set laid last on this thread never wrote */
bool Unlaid(uint32_t a) { return drops::On() && !t_area.wrote[(a & 0x3fffff) / 64]; }

std::vector<uint32_t> Decode(const uint8_t* area, uint64_t tex0, int x0, int y0, int w, int h) {
    using namespace ps2host::gs;
    auto Read32 = [area](uint32_t a) { uint32_t v; std::memcpy(&v, area + (a & 0x3ffffc), 4); return v; };
    const uint32_t tbp = Bits(tex0, 0, 14), tbw = std::max(1u, Bits(tex0, 14, 6)), psm = Bits(tex0, 20, 6), cbp = Bits(tex0, 37, 14), cpsm = Bits(tex0, 51, 4);
    const bool eight = psm == PSMT8 || psm == PSMT8H, four = psm == PSMT4 || psm == PSMT4HL || psm == PSMT4HH;
    auto c16 = [](uint32_t c) { return (c & 31) << 3 | (c >> 5 & 31) << 11 | (c >> 10 & 31) << 19 | (c >> 15 ? 0x80000000u : 0u); };
    uint32_t clut[256] = {}, unlaid = 0;
    if (eight || four)
        for (uint32_t i = 0; i < (eight ? 256u : 16u); ++i) {
            uint32_t x = i % 8, y = i / 8, nib = 0;
            if (eight) { const uint32_t p = (i & 0xe7) | (i & 8) << 1 | (i & 16) >> 1; x = p % 16, y = p / 16; }
            const uint32_t a = Memory::Address(cbp, 1, x, y, cpsm ? cpsm : uint32_t(PSMCT32), &nib);
            clut[i] = cpsm ? c16(Read32(a) >> 8 * (a & 2)) : Read32(a);
            unlaid += Unlaid(a);
        }
    std::vector<uint32_t> out(size_t(w) * size_t(h));
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            uint32_t nib = 0, c;
            const uint32_t a = Memory::Address(tbp, tbw, uint32_t(x0 + x), uint32_t(y0 + y), psm, &nib) & 0x3fffff;
            unlaid += Unlaid(a);
            const uint8_t* const p = area + a;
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
    if (unlaid) {
        char name[64];
        std::snprintf(name, sizeof name, "%u texels tbp %x psm %x cbp %x set %llx", unlaid, tbp, psm, cbp, (unsigned long long)t_area.has);
        drops::Count(drops::kUnlaid, name);
    }
    return out;
}

/* All of an image but what the first draw with it says (surface::Fit); on any thread */
std::shared_ptr<Image> Make(Vulkan::Device& dev, uint64_t set_id, const Set& set, uint64_t tex0, uint64_t clamp) {
    int lo[2], n[2];
    for (int k = 0; k < 2; ++k) {           // what CLAMP lets a draw read: S, then T
        const int size = 1 << std::min(10u, Bits(tex0, 26 + 4 * uint32_t(k), 4));
        const int mode = int(Bits(clamp, 2 * uint32_t(k), 2)), a = int(Bits(clamp, 4 + 20 * uint32_t(k), 10)), b = int(Bits(clamp, 14 + 20 * uint32_t(k), 10));
        lo[k] = mode == 2 ? a : mode == 3 ? b : 0;
        n[k] = mode == 2 ? std::max(1, b - a + 1) : mode == 3 ? (a | b) - b + 1 : size;
    }
    const auto px = Decode(Lay(set_id, set), tex0, lo[0], lo[1], n[0], n[1]);
    auto ci = Vulkan::ImageCreateInfo::immutable_2d_image(uint32_t(n[0]), uint32_t(n[1]), VK_FORMAT_R8G8B8A8_UNORM);
    const Vulkan::ImageInitialData init = {px.data(), 0, 0};
    const bool over = std::any_of(px.begin(), px.end(), [](uint32_t c) { return c >> 24 > 0x80; });
    bool flat = n[0] >= 4 && n[1] >= 4;     // (the border may differ: the alarm of ev2042 has a dark last column that 4:3 never showed)
    for (int y = 1; flat && y < n[1] - 1; ++y)
        for (int x = 1; flat && x < n[0] - 1; ++x)
            for (int k = 0; k < 32; k += 8) flat = flat && std::abs(int(px[size_t(y * n[0] + x)] >> k & 255) - int(px[size_t(n[0] + 1)] >> k & 255)) <= 8;
    auto image = std::make_shared<Image>(Image{upload::Image(dev, ci, &init), lo[0], lo[1], n[0], n[1], over, flat, nullptr});
    double sum[3] = {};
    for (const uint32_t c : px) for (int k = 0; k < 3; ++k) sum[k] += double(c >> (8 * k) & 255) * double(c >> 24);
    for (int k = 0; k < 3; ++k) image->mean[k] = px.empty() ? 0.0f : float(sum[k] / (255.0 * 128.0 * double(px.size())));
    if (!image->img) {          // (the card's memory full: the image is not kept, and made again when it is drawn after a wait, GetImage)
        room::Failed();
        static std::atomic<unsigned> unmade{0};
        if (const unsigned k = ++unmade; !(k & (k - 1)))
            std::fprintf(stderr, "[engine] no room on the graphics card for a %d x %d texture: drawn without it, tried again a while later (%u so far)\n", n[0], n[1], k);
    }
    image->pic = surface::Texels(px, *image, tex0, clamp, !(set_id >> 63));       // (the uploads' sets have the top bit, eg_names.cpp)
    return image;
}

using Key = std::tuple<uint64_t, uint64_t, uint64_t>;      // set, TEX0 without what it does to a colour, CLAMP
struct Kept { std::shared_ptr<Image> image; uint32_t drawn; };         // drawn: the picture it was drawn in last (room::Picture)
std::map<Key, Kept> g_images;
struct Coming { ahead::Handle job; std::shared_ptr<Image> image; };
std::map<Key, std::shared_ptr<Coming>> g_coming;            // asked for ahead, not yet drawn
/* What found no room on the card: tried again from the picture next, after a wait that grows each time (room::Wait), not at each draw */
struct Unmade { uint32_t next, tries; };
std::map<Key, Unmade> g_unmade;
bool Waits(const Key& key) {
    const auto it = g_unmade.find(key);
    return it != g_unmade.end() && room::Picture() < it->second.next;
}

}  // namespace

void Ahead(Vulkan::Device& dev, uint64_t set_id, const Set& set, const State& s) {
    const Key key{set_id, s.tex0 & kTexels, s.clamp};
    if (g_images.count(key) || g_coming.count(key) || Waits(key)) return;
    auto c = std::make_shared<Coming>();
    c->job = ahead::Run(set_id, [&dev, set_id, &set, key, c] { c->image = Make(dev, set_id, set, std::get<1>(key), std::get<2>(key)); });
    g_coming.emplace(key, std::move(c));
}

std::shared_ptr<Image> GetImage(Vulkan::Device& dev, uint64_t set_id, const Set& set, const State& s) {
    const Key key{set_id, s.tex0 & kTexels, s.clamp};
    if (const auto it = g_images.find(key); it != g_images.end()) return it->second.drawn = room::Picture(), it->second.image;
    if (Waits(key)) return nullptr;
    std::shared_ptr<Image> have;
    if (const auto it = g_coming.find(key); it != g_coming.end()) {
        ahead::Finish(it->second->job);
        have = std::move(it->second->image);
        g_coming.erase(it);
        surface::Fit(dev, *have->pic, s);
    } else {
        have = MakeImage(dev, set_id, set, s);
    }
    if (!have->img) {           // (kept, it was left out of every picture after: parts of a room black for the rest of a scene)
        Unmade& u = g_unmade[key];
        u.next = room::Picture() + room::Wait(u.tries++);
        return nullptr;
    }
    g_unmade.erase(key);
    g_images[key] = {have, room::Picture()};
    return have;
}

std::vector<uint32_t> Whole(uint64_t set_id, const Set& set, uint64_t tex0, uint32_t* w, uint32_t* h) {
    *w = 1u << std::min(10u, Bits(tex0, 26, 4)), *h = 1u << std::min(10u, Bits(tex0, 30, 4));
    return Decode(Lay(set_id, set), tex0, 0, 0, int(*w), int(*h));
}
size_t ImagesKept() { return g_images.size(); }
void ForgetImages(uint64_t set_id) {
    ahead::Settle(set_id);
    g_coming.erase(g_coming.lower_bound({set_id, 0, 0}), g_coming.lower_bound({set_id + 1, 0, 0}));
    g_images.erase(g_images.lower_bound({set_id, 0, 0}), g_images.lower_bound({set_id + 1, 0, 0}));
    g_unmade.erase(g_unmade.lower_bound({set_id, 0, 0}), g_unmade.lower_bound({set_id + 1, 0, 0}));
}
size_t LetGoImages(uint32_t before) {
    size_t n = 0;
    for (auto it = g_images.begin(); it != g_images.end();)
        if (it->second.drawn < before) it = g_images.erase(it), ++n;
        else ++it;
    return n;
}

std::shared_ptr<Image> MakeImage(Vulkan::Device& dev, uint64_t set_id, const Set& set, const State& s) {
    auto image = Make(dev, set_id, set, s.tex0 & kTexels, s.clamp);
    surface::Fit(dev, *image->pic, s);
    return image;
}

}  // namespace eg
