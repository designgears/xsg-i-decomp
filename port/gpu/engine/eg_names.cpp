#include "eg_room.h"
#include "eg_names.h"

#include <algorithm>
#include <cstring>
#include <map>
#include <tuple>
#include <unordered_map>

#include "ps2host/gs.h"

namespace eg::names {
namespace {

using namespace ps2host::gs;

constexpr uint32_t kBlocks = 16384, kOurs = 1u << 31;
uint32_t g_name[kBlocks];               // 0: nobody's; kOurs | buffer; else an upload's number, counting up

struct Sent {
    EgUpload head;
    std::vector<uint8_t> texels;
    uint64_t hash;
    uint32_t blocks;
    uint32_t set = 0, of = 0;               /* or an upload of a model's set: texels are there */
};
struct Lain { const Set* set; std::vector<uint64_t> hashes; };
std::unordered_map<uint32_t, Lain> g_sets;
std::unordered_map<uint32_t, Sent> g_uploads;
uint32_t g_last;
size_t g_bytes;

struct Made { std::shared_ptr<Image> image; uint32_t used, next = 0, tries = 0; };      // next, tries: no room on the card (room::Wait)
std::map<std::tuple<uint64_t, uint64_t, uint64_t>, Made> g_images;      // the uploads' contents and places, TEX0, CLAMP
uint32_t g_pictures;

void BlockSize(uint32_t psm, uint32_t* w, uint32_t* h) {
    *w = psm == PSMT4 ? 32 : psm == PSMT8 || psm == PSMCT16 || psm == PSMCT16S || psm == PSMZ16 || psm == PSMZ16S ? 16 : 8;
    *h = psm == PSMT4 || psm == PSMT8 ? 16 : 8;
}

template <class F> void Blocks(uint32_t bp, uint32_t bw, uint32_t psm, const Rect& r, F&& f) {
    uint32_t w, h;
    BlockSize(psm, &w, &h);
    for (uint32_t y = uint32_t(r.y0) / h * h; y < uint32_t(r.y1); y += h)
        for (uint32_t x = uint32_t(r.x0) / w * w; x < uint32_t(r.x1); x += w) {
            uint32_t nibble = 0;
            f((Memory::Address(bp, std::max(1u, bw), x, y, psm, &nibble) >> 8) & (kBlocks - 1));
        }
}

void Name(uint32_t block, uint32_t name) {
    const uint32_t old = g_name[block];
    if (old == name) return;
    g_name[block] = name;
    if (!old || old & kOurs) return;
    const auto it = g_uploads.find(old);
    if (it != g_uploads.end() && !--it->second.blocks) {
        g_bytes -= it->second.texels.size();
        g_uploads.erase(it);
    }
}

const uint8_t* Texels(const Sent& u) {
    if (!u.set) return u.texels.data();
    const auto it = g_sets.find(u.set);
    return it == g_sets.end() ? nullptr : it->second.set->bytes.data() + sizeof(EgSet) + reinterpret_cast<const EgSet*>(it->second.set->bytes.data())->n * sizeof(EgUpload) + u.head.at;
}
uint64_t Hash(const Sent& u) {
    uint64_t h = 0x9e3779b97f4a7c15ull;
    auto mix = [&h](uint64_t v) { h = (h ^ v) * 0x9e3779b97f4a7c15ull, h ^= h >> 32; };
    const EgUpload& e = u.head;
    mix(uint64_t(e.dbp) << 32 | e.dbw << 8 | e.psm), mix(uint64_t(e.w) << 32 | e.h), mix(e.xy);
    size_t i = 0;
    const uint8_t* const p = Texels(u);
    for (uint64_t v; p && i + 8 <= e.size; i += 8) std::memcpy(&v, p + i, 8), mix(v);
    return h ? h : 1;
}

/* The image that these uploads make, seen through TEX0 and CLAMP */
std::shared_ptr<Image> Make(Vulkan::Device& dev, const State& s, std::vector<uint32_t>& found) {
    std::sort(found.begin(), found.end());      // as they came: later ones lie over earlier ones
    uint64_t id = 0;
    for (const uint32_t n : found) {
        Sent& u = g_uploads[n];
        if (!u.hash) {
            u.hash = Hash(u);
            if (u.set) if (const auto it = g_sets.find(u.set); it != g_sets.end()) it->second.hashes[u.of] = u.hash;
        }
        id = (id ^ u.hash) * 0x9e3779b97f4a7c15ull, id ^= id >> 29;
    }
    id |= 1ull << 63;                           // (the models' sets count from 1)
    Made& have = g_images[{id, s.tex0 & kTexels, s.clamp}];
    have.used = g_pictures;
    if (!have.image && room::Picture() >= have.next) {
        Set set;
        EgSet head = {uint32_t(found.size()), 0, 0, 0};
        std::vector<EgUpload> table;
        for (const uint32_t n : found) {
            table.push_back(g_uploads[n].head);
            table.back().at = head.bytes;
            head.bytes += (table.back().size + 15) & ~15u;
        }
        const size_t at = sizeof head + table.size() * sizeof(EgUpload);
        set.bytes.resize(at + head.bytes);
        std::memcpy(set.bytes.data(), &head, sizeof head);
        std::memcpy(set.bytes.data() + sizeof head, table.data(), table.size() * sizeof(EgUpload));
        for (size_t i = 0; i < found.size(); ++i)
            if (const uint8_t* const p = Texels(g_uploads[found[i]]); p && table[i].size) std::memcpy(set.bytes.data() + at + table[i].at, p, table[i].size);
        have.image = MakeImage(dev, id, set, s);
        if (!have.image->img) have.image.reset(), have.next = room::Picture() + room::Wait(have.tries++);   // (no room on the card: made again a while later)
        else have.tries = 0;
    }
    return have.image;
}

}  // namespace

void Upload(const EgUpload& head, std::vector<uint8_t>&& texels) {
    const uint32_t name = ++g_last & ~kOurs;
    Sent& u = g_uploads[name];
    u = {head, std::move(texels), 0, 0};
    u.head.at = 0, u.head.size = uint32_t(u.texels.size());
    g_bytes += u.texels.size();
    const int32_t x = int32_t(head.xy & 0xffff), y = int32_t(head.xy >> 16);
    Blocks(head.dbp, head.dbw, head.psm, {x, y, x + int32_t(head.w), y + int32_t(head.h)}, [&](uint32_t b) {
        if (g_name[b] != name) ++u.blocks, Name(b, name);
    });
}

void Laid(uint32_t set_id, const Set& set) {
    EgSet h;
    std::memcpy(&h, set.bytes.data(), sizeof h);
    Lain& l = g_sets[set_id];
    l.set = &set, l.hashes.resize(h.n);
    for (uint32_t i = 0; i < h.n; ++i) {
        const uint32_t name = ++g_last & ~kOurs;
        Sent& u = g_uploads[name];
        u = {};
        std::memcpy(&u.head, set.bytes.data() + sizeof h + i * sizeof(EgUpload), sizeof(EgUpload));
        u.hash = l.hashes[i], u.set = set_id, u.of = i;
        Blocks(u.head.dbp, u.head.dbw, u.head.psm, {0, 0, int32_t(u.head.w), int32_t(u.head.h)}, [&](uint32_t b) {
            if (g_name[b] != name) ++u.blocks, Name(b, name);
        });
    }
}
void Forget(uint32_t set_id) {
    if (!g_sets.erase(set_id)) return;
    for (uint32_t b = 0; b < kBlocks; ++b) {
        const auto it = g_name[b] & kOurs ? g_uploads.end() : g_uploads.find(g_name[b]);
        if (it != g_uploads.end() && it->second.set == set_id) Name(b, 0);
    }
}

void Buffer(int32_t target, uint32_t bp, uint32_t bw, uint32_t psm, const Rect& r) {
    Blocks(bp, bw, psm, r, [&](uint32_t b) { Name(b, kOurs | uint32_t(target)); });
}

Found Look(Vulkan::Device& dev, const State& s, const Rect& r) {
    static std::vector<uint32_t> found;
    found.clear();
    uint32_t last = 0, ours = 0, blocks = 0, buffer = 0;
    auto see = [&](uint32_t b) {
        const uint32_t name = g_name[b];
        ++blocks;
        if (name & kOurs) ++ours, buffer = name;
        else if (name && name != last && std::find(found.begin(), found.end(), name) == found.end()) found.push_back(name);
        last = name;
    };
    const uint32_t psm = Bits(s.tex0, 20, 6);
    Blocks(Bits(s.tex0, 0, 14), Bits(s.tex0, 14, 6), psm, r, see);
    if (ours) return {found.empty() || 2 * ours > blocks ? Found::kBuffer : Found::kMixed, int32_t(buffer & ~kOurs), nullptr};
    if (found.empty()) return {Found::kNothing, -1, nullptr};
    const bool eight = psm == PSMT8 || psm == PSMT8H, four = psm == PSMT4 || psm == PSMT4HL || psm == PSMT4HH;
    if (eight || four) Blocks(Bits(s.tex0, 37, 14), 1, Bits(s.tex0, 51, 4), {0, 0, eight ? 16 : 8, eight ? 16 : 2}, see);
    if (ours) return {Found::kMixed, -1, nullptr};
    return {Found::kImage, -1, Make(dev, s, found)};
}

bool Uploaded(const State& s, const Rect& r) {
    bool any = false;
    auto see = [&](uint32_t b) {
        const uint32_t name = g_name[b];
        if (const auto it = name & kOurs ? g_uploads.end() : g_uploads.find(name); it != g_uploads.end() && !it->second.set) any = true;
    };
    const uint32_t psm = Bits(s.tex0, 20, 6);
    Blocks(Bits(s.tex0, 0, 14), Bits(s.tex0, 14, 6), psm, r, see);
    const bool eight = psm == PSMT8 || psm == PSMT8H, four = psm == PSMT4 || psm == PSMT4HL || psm == PSMT4HH;
    if (eight || four) Blocks(Bits(s.tex0, 37, 14), 1, Bits(s.tex0, 51, 4), {0, 0, eight ? 16 : 8, eight ? 16 : 2}, see);
    return any;
}

int32_t BufferIn(uint32_t block) { const uint32_t n = g_name[block & (kBlocks - 1)]; return n & kOurs ? int32_t(n & ~kOurs) : -1; }

void Picture() {
    if (++g_pictures % 8) return;
    for (auto it = g_images.begin(); it != g_images.end();) {
        const Image* const i = it->second.image.get();
        const uint32_t keep = i && i->w * i->h > 256 * 256 ? 8 : 600;       // (whole pictures are a film's, or shown once)
        it = g_pictures - it->second.used > keep ? g_images.erase(it) : std::next(it);
    }
}

Count Kept() { return {g_uploads.size(), g_bytes, g_images.size()}; }

}  // namespace eg::names
