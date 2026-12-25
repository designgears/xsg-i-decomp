/*
 * xsg-gpu native renderer: set-2 characters (GPU skinning) and motion vectors.
 * See native_skin.h and port/docs/NATIVE_RENDERER.md §7-8.
 */
#include "native_skin.h"
#include "native.h"
#include "menu/cfg.h"

#include "device.hpp"

#define STB_IMAGE_WRITE_STATIC
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <unordered_map>

namespace xsgskin {
namespace {

const uint32_t kVert[] = {
#include "native_skin.vert.inc"
};
const uint32_t kFrag[] = {
#include "native_ppl.frag.inc"   // native.frag with SKIN_PPL: per-pixel lighting
};
const uint32_t kLate[] = {
#include "native_ppl_late.frag.inc"
};
const uint32_t kMv[] = {
#include "native_mv.comp.inc"
};
const uint32_t kMidVert[] = {
#include "native_skin_mid.vert.inc"
};
const uint32_t kMidFrag[] = {
#include "native_ppl_mid.frag.inc"
};
const uint32_t kMidLate[] = {
#include "native_ppl_late_mid.frag.inc"
};
const uint32_t kMidPalette[] = {
#include "native_mid_palette.comp.inc"
};

Vulkan::Device* g_dev;
Vulkan::Program *g_prog, *g_late, *g_mid, *g_mid_late;   // (Bind)
Vulkan::Program* g_mid_palette;
Vulkan::Program* g_mvprog;
Vulkan::ImageHandle g_mv, g_rawmv;
bool g_view, g_want;
float g_view_full = 16.0f;
/* GPU rings, host-visible, written once when a message arrives: bone palettes
   (slot = serial % kPalSlots) and skin vertices + indices. */
constexpr uint32_t kPalSlots = 2048;       // 30 a vsync in the field, 50 in battle, 80 at most
constexpr uint64_t kArena = 64ull << 20;   // ~0.5 MB a vsync in the field, a few in battle
Vulkan::BufferHandle g_palbuf, g_arenabuf;
uint8_t* g_palmap;
uint8_t* g_arenamap;
uint64_t g_pal;         // serial of the current palette (0 = none yet)
std::vector<uint8_t> g_early;   // ... which came before Init (the renderer turned on mid-game: the game may be first)
uint64_t g_arena_head;  // bytes ever allocated (offset = head % kArena)
/* n bytes at a multiple of `unit` (the draws count vertices, indices and constants from the arena's start). */
uint64_t Alloc(uint64_t n, uint64_t unit) {
    uint64_t base = g_arena_head - g_arena_head % kArena, off = (g_arena_head % kArena + unit - 1) / unit * unit;
    if (off + n > kArena) { base += kArena; off = 0; }
    g_arena_head = base + off + n;
    return base + off;
}
/* The indices of a strip drawn whole, for any n: behind the arena, in the same buffer. */
constexpr uint32_t kWhole = 1024;
bool PalLive(uint64_t serial) { return serial && g_pal - serial < kPalSlots - 512; }
bool ArenaLive(uint64_t at) { return g_arena_head - at < kArena - (16ull << 20); }
uint64_t g_nbatch, g_nvert, g_ntri, g_nculled, g_nbadbone, g_nprev, g_nset0prev, g_nset0, g_nset0lit;

/* Motion history per draw key (VIF address of the batch's MSCNT, occurrence). */
struct Hist {
    uint32_t frame = 0;
    float m[16];
    std::vector<float> p;
    uint64_t pal = 0;
    float mirror = 0;
    bool mirror_on = false;
};
/* (VIF address << 32 | occurrence): std::hash is the identity, and the low bits (occurrence)
   barely vary, so buckets filled unevenly; a mixed hash and a reserved table keep lookups short. */
struct KeyHash {
    size_t operator()(uint64_t k) const {
        k ^= k >> 33; k *= 0xff51afd7ed558ccdull; k ^= k >> 33; k *= 0xc4ceb9fe1a85ec53ull; k ^= k >> 33;
        return size_t(k);
    }
};
/* Open addressing (power-of-two table, linear probing) over a dense array of entries: the
   std::unordered_map this replaces spent ~1 us a lookup (a 64-bit modulo by a prime bucket count
   and a pointer chase per node) on xsg-gpu's main thread, ~1-2 ms a vsync in busy scenes (#4). */
struct HistMap {
    static constexpr uint32_t kEmpty = ~0u;
    std::vector<uint64_t> keys;
    std::vector<uint32_t> slot;   // index into vals, or kEmpty
    std::vector<Hist> vals;
    std::vector<uint64_t> vkey;   // each entry's key (for rebuilding)
    size_t mask = 0;
    void reserve(size_t n) {
        size_t cap = 16;
        while (cap < n * 2) cap <<= 1;
        Rehash(cap);
        vals.reserve(n);
        vkey.reserve(n);
    }
    void Rehash(size_t cap) {
        keys.assign(cap, 0);
        slot.assign(cap, kEmpty);
        mask = cap - 1;
        for (uint32_t i = 0; i < vals.size(); ++i) Place(vkey[i], i);
    }
    void Place(uint64_t k, uint32_t i) {
        size_t h = KeyHash()(k) & mask;
        while (slot[h] != kEmpty) h = (h + 1) & mask;
        keys[h] = k;
        slot[h] = i;
    }
    Hist& operator[](uint64_t k) {
        if (slot.empty()) Rehash(16);
        for (size_t h = KeyHash()(k) & mask;; h = (h + 1) & mask) {
            if (slot[h] == kEmpty) break;
            if (keys[h] == k) return vals[slot[h]];
        }
        if ((vals.size() + 1) * 2 > slot.size()) Rehash(slot.size() * 2);
        vals.emplace_back();
        vkey.push_back(k);
        Place(k, uint32_t(vals.size() - 1));
        return vals.back();
    }
    /* drop entries not used for more than `age` vblanks */
    void Prune(uint32_t frame, uint32_t age) {
        size_t j = 0;
        for (size_t i = 0; i < vals.size(); ++i) {
            if (frame - vals[i].frame > age) continue;
            if (i != j) { vals[j] = std::move(vals[i]); vkey[j] = vkey[i]; }
            ++j;
        }
        vals.resize(j);
        vkey.resize(j);
        Rehash(slot.size());
    }
    size_t size() const { return vals.size(); }
    size_t bucket_count() const { return slot.size(); }
};
HistMap g_hist2, g_hist0;
constexpr uint32_t kMaxAge = 6;   // vblanks: older history is a "new" draw (zero motion)

inline uint64_t Key(uint32_t key, uint32_t occ) { return uint64_t(key) << 32 | occ; }

struct GpuVertex {
    float p[4], n[4], c[4];
    uint32_t b[4];
    float w[4];
    float pp[4];   // last frame's position: only there when motion vectors are wanted
};
size_t VertexSize() { return g_want ? sizeof(GpuVertex) : offsetof(GpuVertex, pp); }

/* What the batches arriving now are drawn with: [0] set 2, [1] the set-0 lit loops. */
struct Cur {
    GpuNativeSkin b;
    Const c;
    bool ok = false;
    int group = 0, variant = 0;
    uint64_t pal = 0;                   // the palette c names
    uint32_t serial = 0, index = 0;     // the frame that has c, and where (0: none)
    unsigned cfg = ~0u;                 // the settings' version c was made with
} g_cur[2];
Cur* g_last = g_cur;                    // the last batch's
/* The constants as the shader wants them, but for the palette and the motion history. */
void BuildConst(Cur& k, bool set0) {
    const GpuNativeSkin& b = k.b;
    Const* u = &k.c;
    std::memset(u, 0, sizeof *u);
    std::memcpy(u->m, b.m, 64);
    std::memcpy(u->scale, b.scale, 16);
    std::memcpy(u->offset, b.offset, 16);
    std::memcpy(u->lmat, b.lmat, 48);
    std::memcpy(u->lcol, b.lcol, 64);
    std::memcpy(u->diffuse, b.diffuse, 16);
    std::memcpy(u->env, b.env, 16);
    std::memcpy(u->eye, b.eye, 16);
    std::memcpy(u->c970, b.c970, 16);
    std::memcpy(u->uvo, b.uv, 16);
    std::memcpy(u->c1008, b.c1008, 16);
    std::memcpy(u->mirror, b.mirror, 16);
    std::memcpy(u->e1004, b.e1004, 48);
    for (int l = 0; l < 4; ++l) u->c1009[l] = float(int32_t(b.c1009[l]));
    uint32_t c1008x, c1008z;
    std::memcpy(&c1008x, &b.c1008[0], 4);
    std::memcpy(&c1008z, &b.c1008[2], 4);
    u->cfg[0] = k.group;
    u->cfg[1] = k.variant;
    static unsigned ver = ~0u;   // read once per settings change (the lookup was ~4% of xsg-gpu in battle)
    static int ppl;
    if (ver != xsgcfg::Version()) {
        ver = xsgcfg::Version();
        ppl = xsgcfg::Get("renderer.lighting") == "perpixel";
    }
    u->cfg[2] = ppl;
    u->cfg[3] = ((c1008z & 0xffff) ? 1 : 0) | (b.mirror_on ? 2 : 0) | (set0 ? 16 : 0);
    std::memcpy(u->fog, b.fog, 16);
    u->cfg2[0] = int32_t(std::min<uint32_t>(c1008x & 0xffff, 16));
    u->cfg2[1] = int32_t(b.ifirst);
    u->cfg2[2] = int32_t((b.fogw >> 4) & 0xff);
    k.cfg = xsgcfg::Version();
    k.pal = ~0ull;
    k.serial = 0;
}

}  // namespace

int Variant(uint32_t loop) {
    switch (loop) {
    case 0x05f0: case 0x17d0: case 0x2890: return 0;
    case 0x0920: case 0x1ac8: case 0x2c28: return 1;
    case 0x0da0: case 0x1f00: case 0x3098: return 2;
    case 0x1268: case 0x2378: case 0x3550: return 3;
    }
    return -1;
}

/* Set 0 (GPU_NATIVE_SET0_LIT): 0x1458 lit, 0x1738 lit + specular, 0x1fa0 lit + specular + env strip. */
static int Set0Variant(uint32_t loop) { return loop == 0x1458 ? 0 : loop == 0x1738 ? 1 : loop == 0x1fa0 ? 3 : -1; }

static int Group(uint32_t loop) {
    if (loop < 0x1790) return 0;
    if (loop < 0x2850) return 1;
    return loop == 0x2890 ? 2 : 3;
}

bool Init(Vulkan::Device* dev) {
    g_dev = dev;
    Vulkan::ResourceLayout vl, fl, cl;
    vl.input_mask = 0x3f;
    vl.sets[0].storage_buffer_mask = 1 | 4 | 8 | 32;     // (5: the strips', native.vert)
    vl.push_constant_size = 24;
    fl.output_mask = 7;
    fl.sets[0].storage_buffer_mask = 4 | 16 | 32;        // the constants (per-pixel lighting), the GS states
    fl.sets[0].sampled_image_mask = 2;
    fl.push_constant_size = 24;
    for (int i = 0; i < 6; ++i) vl.sets[0].meta[i].array_size = fl.sets[0].meta[i].array_size = 1;
    g_prog = dev->request_program(dev->request_shader(kVert, sizeof kVert, &vl), dev->request_shader(kFrag, sizeof kFrag, &fl));
    fl.sets[0].storage_image_mask = 64 | 128;
    fl.sets[0].meta[6].array_size = fl.sets[0].meta[7].array_size = 1;
    g_late = dev->request_program(dev->request_shader(kVert, sizeof kVert, &vl), dev->request_shader(kLate, sizeof kLate, &fl));
    cl.sets[0].sampled_image_mask = 7;
    cl.sets[0].storage_image_mask = 8 | 16;
    cl.sets[0].storage_buffer_mask = 32;
    for (int i = 0; i < 6; ++i) cl.sets[0].meta[i].array_size = 1;
    cl.push_constant_size = 36;
    g_mvprog = dev->request_program(dev->request_shader(kMv, sizeof kMv, &cl));
    Vulkan::BufferCreateInfo bi = {};
    bi.domain = xsgnative::StreamDomain(*dev);
    bi.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
    bi.size = VkDeviceSize(kPalSlots) * GPU_SKIN_PAL_NQW * 16;
    g_palbuf = dev->create_buffer(bi);
    bi.usage = VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
    bi.size = kArena + kWhole * 6;
    g_arenabuf = dev->create_buffer(bi);
    if (!g_palbuf || !g_arenabuf) return false;
    g_palmap = static_cast<uint8_t*>(dev->map_host_buffer(*g_palbuf, Vulkan::MEMORY_ACCESS_WRITE_BIT));
    g_arenamap = static_cast<uint8_t*>(dev->map_host_buffer(*g_arenabuf, Vulkan::MEMORY_ACCESS_WRITE_BIT));
    if (!g_palmap || !g_arenamap) return false;
    if (!g_early.empty()) std::memcpy(g_palmap + (g_pal % kPalSlots) * GPU_SKIN_PAL_NQW * 16, g_early.data(), g_early.size());
    for (uint32_t i = 0, *w = reinterpret_cast<uint32_t*>(g_arenamap + kArena); i + 1 < kWhole; i += 2, w += 3) {
        const uint16_t t[6] = {uint16_t(i), uint16_t(i + 1), uint16_t(i + 2), uint16_t(i + 1), uint16_t(i + 2), uint16_t(i + 3)};
        std::memcpy(w, t, sizeof t);
    }
    if (const char* s = xsgcfg::CStr("debug.mv_view"); s && *s) {
        g_view = std::atof(s) != 0.0;
        if (std::atof(s) > 1.0) g_view_full = float(std::atof(s));
    }
    const char* shots = xsgcfg::CStr("debug.native_shot");
    g_want = g_view || (shots && *shots);
    if (g_want) {
        g_hist0.reserve(16384);
        g_hist2.reserve(4096);
        std::fprintf(stderr, "[native] motion vectors on%s\n", g_view ? ", shown" : "");
    }
    return g_prog && g_mvprog;
}

void MidInit() {
    if (g_mid) return;
    Vulkan::ResourceLayout vl, fl, cl;
    vl.input_mask = 0x3f;
    vl.sets[0].storage_buffer_mask = 1 | 4 | 8 | 32 | 256 | 512;
    vl.push_constant_size = 28;
    fl.output_mask = 7;
    fl.sets[0].storage_buffer_mask = 4 | 16 | 32;
    fl.sets[0].sampled_image_mask = 2;
    fl.push_constant_size = 28;
    for (int i = 0; i < 10; ++i) vl.sets[0].meta[i].array_size = fl.sets[0].meta[i].array_size = 1;
    auto* vs = g_dev->request_shader(kMidVert, sizeof kMidVert, &vl);
    g_mid = g_dev->request_program(vs, g_dev->request_shader(kMidFrag, sizeof kMidFrag, &fl));
    fl.sets[0].storage_image_mask = 64 | 128;
    g_mid_late = g_dev->request_program(vs, g_dev->request_shader(kMidLate, sizeof kMidLate, &fl));
    cl.sets[0].storage_buffer_mask = 1 | 2 | 4;
    for (int i = 0; i < 3; ++i) cl.sets[0].meta[i].array_size = 1;
    cl.push_constant_size = 4;
    g_mid_palette = g_dev->request_program(g_dev->request_shader(kMidPalette, sizeof kMidPalette, &cl));
}
Vulkan::Program* MidProgram() { return g_mid_palette; }

Vulkan::BufferHandle Palettes(Vulkan::CommandBuffer& cmd, const std::vector<std::array<uint32_t, 2>>& pairs, float t) {
    Vulkan::BufferCreateInfo bi = {};
    bi.domain = Vulkan::BufferDomain::Device;
    bi.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
    bi.size = std::max<size_t>(1, pairs.size()) * kPalette * 16;
    auto out = g_dev->create_buffer(bi);
    if (pairs.empty()) return out;
    bi.domain = xsgnative::StreamDomain(*g_dev);
    bi.size = pairs.size() * sizeof pairs[0];
    auto in = g_dev->create_buffer(bi, pairs.data());
    cmd.set_program(g_mid_palette);
    cmd.set_storage_buffer(0, 0, *g_palbuf);
    cmd.set_storage_buffer(0, 1, *out);
    cmd.set_storage_buffer(0, 2, *in);
    cmd.push_constants(&t, 0, sizeof t);
    cmd.dispatch(uint32_t(pairs.size()), 1, 1);
    cmd.barrier(VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT, VK_PIPELINE_STAGE_2_VERTEX_SHADER_BIT,
                VK_ACCESS_2_SHADER_STORAGE_READ_BIT);
    return out;
}

bool MvWanted() { return g_want; }

uint8_t* Put(uint32_t n, uint32_t size, uint32_t* first) {
    const uint64_t at = Alloc(uint64_t(n) * size, size) % kArena;
    *first = uint32_t(at / size);
    return g_arenamap + at;
}
Mark Now() { return {g_arena_head, g_pal}; }
bool Live(const Mark& m) { return ArenaLive(m.arena) && (!m.pal || PalLive(m.pal)); }

namespace {
/* The motion history of this batch into its constants, and the batch into the history. */
const float* History(Cur& k, bool set0, const GpuNativeHead& h, const GpuNativeSkinVertex* sv, uint32_t n, std::vector<float>& last) {
    Hist& hi = g_hist2[Key(h.key, h.occ)];
    const float* pp = nullptr;
    Const was = k.c;
    k.c.cfg[3] &= ~(4 | 8);
    std::memset(k.c.pm, 0, sizeof k.c.pm);
    k.c.pmirror[2] = 0;
    k.c.cfg3[0] = k.c.cfg2[3];
    if (hi.frame && hi.frame != h.frame && h.frame - hi.frame <= kMaxAge && (set0 || (PalLive(hi.pal) && g_pal)) &&
        hi.p.size() == size_t(n) * 4) {
        last = hi.p;
        pp = last.data();
        k.c.cfg[3] |= 4 | (hi.mirror_on ? 8 : 0);
        std::memcpy(k.c.pm, hi.m, sizeof k.c.pm);
        k.c.pmirror[2] = hi.mirror;
        k.c.cfg3[0] = int32_t((hi.pal % kPalSlots) * GPU_SKIN_PAL_NQW);
        g_nprev++;
    }
    if (std::memcmp(&was, &k.c, sizeof was)) k.serial = 0;
    if (hi.frame != h.frame) {
        hi.frame = h.frame;
        std::memcpy(hi.m, k.b.m, sizeof hi.m);
        hi.p.resize(size_t(n) * 4);
        for (uint32_t i = 0; i < n; ++i) std::memcpy(&hi.p[size_t(i) * 4], sv[i].p, 16);
        hi.pal = g_pal;
        hi.mirror = k.b.mirror[2];
        hi.mirror_on = k.b.mirror_on != 0;
    }
    return pp;
}
/* Bones outside the palette with a non-zero weight would be dropped by the shader. */
void CheckBones(int group, const GpuNativeSkinVertex* sv, uint32_t n) {
    for (uint32_t i = 0; i < n && group != 4; ++i) {
        const GpuNativeSkinVertex& v = sv[i];
        auto bad = [&](uint32_t a, float w) {
            const int at = int(a & 0x3ff) - int(GPU_SKIN_PAL_QW0);
            if (w != 0.0f && (at < 0 || at + 3 >= int(GPU_SKIN_PAL_NQW))) g_nbadbone++;
        };
        if (group == 1) bad(v.b[0], 1.0f);
        else if (group == 0) {
            for (int k = 0; k < 4; ++k) {
                bad(v.b[k], v.w[k]);
                if (k < 3 && !(v.b[k + 1] & 0xffff)) break;
            }
        } else {
            float w0, w1;
            std::memcpy(&w0, &v.b[2], 4);
            std::memcpy(&w1, &v.b[3], 4);
            bad(v.b[0], w0);
            if (v.b[1] & 0xffff) bad(v.b[1], w1);
        }
    }
}
}  // namespace

bool Message(uint32_t kind, uint32_t nvert, const uint8_t* payload, uint32_t len, Draw* d) {
    if (kind == GPU_NATIVE_SET2_PALETTE) {
        if (len < GPU_SKIN_PAL_NQW * 16) return false;
        ++g_pal;
        if (g_palmap) std::memcpy(g_palmap + (g_pal % kPalSlots) * GPU_SKIN_PAL_NQW * 16, payload, GPU_SKIN_PAL_NQW * 16);
        else g_early.assign(payload, payload + GPU_SKIN_PAL_NQW * 16);
        return false;
    }
    if (kind == GPU_NATIVE_CONST_SKIN) {
        const bool set0 = nvert != 0;
        Cur& k = g_cur[set0];
        k.ok = false;
        if (len < sizeof k.b) return false;
        std::memcpy(&k.b, payload, sizeof k.b);
        k.variant = set0 ? Set0Variant(k.b.loop) : Variant(k.b.loop);
        k.group = set0 ? 4 : Group(k.b.loop);   // 4: no bones (P/N in object space)
        k.ok = k.variant >= 0;
        BuildConst(k, set0);
        return false;
    }
    const bool set0 = kind == GPU_NATIVE_SET0_LIT;
    Cur& k = g_cur[set0];
    const uint32_t n = nvert;
    if ((kind != GPU_NATIVE_SET2 && !set0) || !k.ok ||
        len < sizeof(GpuNativeHead) + n * sizeof(GpuNativeSkinVertex) + (n + 31) / 32 * 4)
        return false;
    g_last = &k;
    if (k.cfg != xsgcfg::Version()) BuildConst(k, set0);
    if (k.pal != g_pal) {
        k.pal = g_pal;
        k.c.cfg2[3] = k.c.cfg3[0] = int32_t((g_pal % kPalSlots) * GPU_SKIN_PAL_NQW);
        k.serial = 0;
    }
    const GpuNativeHead& h = *reinterpret_cast<const GpuNativeHead*>(payload);
    const GpuNativeSkinVertex* sv = reinterpret_cast<const GpuNativeSkinVertex*>(payload + sizeof h);
    const uint32_t* adc = reinterpret_cast<const uint32_t*>(sv + n);
    d->variant = k.variant;
    d->b = &k.b;
    d->n = 0;
    g_nset0lit += set0;
    g_nbatch++;
    g_nvert += n;
    static const bool check = xsgcfg::CStr("debug.gpu_prof") && std::atoi(xsgcfg::CStr("debug.gpu_prof"));
    if (check) CheckBones(k.group, sv, n);
    static std::vector<float> last;
    const float* pp = g_want ? History(k, set0, h, sv, n, last) : nullptr;
    // the triangles the GS draws: those that end at a vertex without ADC
    uint32_t off = 0;
    for (uint32_t i = 0; i < n; i += 32) off += uint32_t(__builtin_popcount(adc[i >> 5] & (i ? ~0u : ~3u)));
    if (n < 3 || off >= n - 2 || (k.group != 4 && !g_pal)) { g_nculled += off; return true; }
    const uint32_t ntri = n - 2 - off;
    g_ntri += ntri;
    g_nculled += off;
    if (!off && n <= kWhole) {
        d->index = uint32_t(kArena / 2);
    } else {
        uint16_t* w = reinterpret_cast<uint16_t*>(Put(ntri * 3, 2, &d->index));
        for (uint32_t i = 2; i < n; ++i)
            if (!(adc[i >> 5] >> (i & 31) & 1)) {
                w[0] = uint16_t(i - 2);
                w[1] = uint16_t(i - 1);
                w[2] = uint16_t(i);
                w += 3;
            }
    }
    d->n = ntri * 3;
    const uint32_t vs = uint32_t(VertexSize());
    uint8_t* vp = Put(n, vs, &d->vertex);
    static_assert(offsetof(GpuVertex, pp) == sizeof(GpuNativeSkinVertex), "the message's vertex is the GPU's");
    if (!g_want) std::memcpy(vp, sv, size_t(n) * vs);
    else
        for (uint32_t i = 0; i < n; ++i) {
            std::memcpy(vp + size_t(i) * vs, &sv[i], sizeof sv[i]);
            std::memcpy(vp + size_t(i) * vs + offsetof(GpuVertex, pp), pp ? pp + size_t(i) * 4 : sv[i].p, 16);
        }
    return true;
}

uint32_t ConstIn(std::vector<Const>& v, uint32_t serial) {
    Cur& k = *g_last;
    if (k.serial != serial) {
        k.serial = serial;
        k.index = uint32_t(v.size());
        v.push_back(k.c);
    }
    return k.index;
}

bool Set0Prev(const GpuNativeHead& b, const float m[4][4], const GpuNativeVertex* v, uint32_t n, GpuNativeVertex* out, float mprev[4][4]) {
    g_nset0++;
    if (!g_want) return false;
    Hist& h = g_hist0[Key(b.key, b.occ)];
    bool ok = false;
    if (h.frame && h.frame != b.frame && b.frame - h.frame <= kMaxAge && h.p.size() == size_t(n) * 3) {
        ok = true;
        g_nset0prev++;
        std::memcpy(mprev, h.m, 64);
        for (uint32_t i = 0; i < n; ++i) std::memcpy(out[i].pad, &h.p[size_t(i) * 3], 12);
    }
    if (h.frame != b.frame) {
        h.frame = b.frame;
        std::memcpy(h.m, m, 64);
        h.p.resize(size_t(n) * 3);
        for (uint32_t i = 0; i < n; ++i) std::memcpy(&h.p[size_t(i) * 3], v[i].p, 12);
    }
    return ok;
}

void Begin(Vulkan::CommandBuffer& cmd, const Vulkan::Buffer& buf, VkDeviceSize at, VkDeviceSize size, const Vulkan::Buffer* palettes) {
    cmd.set_storage_buffer(0, 2, buf, at, size);
    cmd.set_storage_buffer(0, 3, palettes ? *palettes : *g_palbuf);
    cmd.set_index_buffer(*g_arenabuf, 0, VK_INDEX_TYPE_UINT16);
}
const Vulkan::Buffer& Arena() { return *g_arenabuf; }

void Bind(Vulkan::CommandBuffer& cmd, bool late, bool mid) {
    cmd.set_program(mid ? late ? g_mid_late : g_mid : late ? g_late : g_prog);
    cmd.set_primitive_topology(VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST);
    cmd.set_vertex_binding(0, *g_arenabuf, 0, VertexSize());
    cmd.set_vertex_attrib(0, 0, VK_FORMAT_R32G32B32A32_SFLOAT, offsetof(GpuVertex, p));
    cmd.set_vertex_attrib(1, 0, VK_FORMAT_R32G32B32A32_SFLOAT, offsetof(GpuVertex, n));
    cmd.set_vertex_attrib(2, 0, VK_FORMAT_R32G32B32A32_SFLOAT, offsetof(GpuVertex, c));
    cmd.set_vertex_attrib(3, 0, VK_FORMAT_R32G32B32A32_UINT, offsetof(GpuVertex, b));
    cmd.set_vertex_attrib(4, 0, VK_FORMAT_R32G32B32A32_SFLOAT, offsetof(GpuVertex, w));
    cmd.set_vertex_attrib(5, 0, VK_FORMAT_R32G32B32A32_SFLOAT, g_want ? offsetof(GpuVertex, pp) : offsetof(GpuVertex, p));
}

void ShadowConst(Const& c, const float m[4][4], const float scale[4], const float offset[4]) {
    std::memcpy(c.m, m, 64);
    std::memcpy(c.scale, scale, 16);
    std::memcpy(c.offset, offset, 16);
    c.cfg[3] &= ~(2 | 4 | 8);   // no mirror (folded into m), no motion history
    c.cfg[2] = 0;
}

void ResolveMv(Vulkan::CommandBuffer& cmd, Vulkan::Image& out, Vulkan::Image& color, Vulkan::Image& depth,
               const Vulkan::ImageHandle& mv, const Vulkan::Buffer& gs, int scale, float zmul, bool own, int gw, int mx) {
    if (!gw) gw = int(out.get_width()) / scale;
    g_rawmv = mv;
    const uint32_t w = out.get_width(), h = out.get_height();
    if (!g_mv || g_mv->get_width() != w || g_mv->get_height() != h) {
        auto ci = Vulkan::ImageCreateInfo::immutable_2d_image(w, h, VK_FORMAT_R16G16_SFLOAT);
        ci.usage = VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
        ci.initial_layout = VK_IMAGE_LAYOUT_UNDEFINED;
        g_mv = g_dev->create_image(ci);
        cmd.image_barrier(*g_mv, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_2_NONE, 0,
                          VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT);
    } else {
        cmd.image_barrier(*g_mv, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,
                          VK_ACCESS_2_MEMORY_READ_BIT, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
                          VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT);
    }
    cmd.barrier(VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT,
                VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_STORAGE_READ_BIT | VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT);
    cmd.set_program(g_mvprog);
    cmd.set_texture(0, 0, color.get_view(), Vulkan::StockSampler::NearestClamp);
    cmd.set_texture(0, 1, depth.get_view(), Vulkan::StockSampler::NearestClamp);
    cmd.set_texture(0, 2, mv->get_view(), Vulkan::StockSampler::NearestClamp);
    cmd.set_storage_buffer(0, 5, gs);
    cmd.set_storage_texture(0, 3, out.get_view());
    cmd.set_storage_texture(0, 4, g_mv->get_view());
    struct { int32_t w, h, view; float full; int32_t s; float zmul; int32_t own, gw, mx; } pc = {
        int32_t(w), int32_t(h), g_view ? 1 : 0, g_view_full * float(scale), scale, zmul, own ? 1 : 0, gw, mx};
    cmd.push_constants(&pc, 0, sizeof pc);
    cmd.dispatch((w + 7) / 8, (h + 7) / 8, 1);
    cmd.barrier(VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT,
                VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_READ_BIT);
}

const Vulkan::ImageHandle& MvImage() { return g_mv; }

static void DumpMv(Vulkan::Image& img, VkImageLayout layout, const std::string& prefix) {
    auto& dev = *g_dev;
    const uint32_t w = img.get_width(), h = img.get_height();
    Vulkan::BufferCreateInfo bi = {};
    bi.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT;
    bi.domain = Vulkan::BufferDomain::CachedHost;
    bi.size = VkDeviceSize(w) * h * 4;
    auto buf = dev.create_buffer(bi);
    auto cmd = dev.request_command_buffer();
    cmd->image_barrier(img, layout, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,
                       VK_ACCESS_2_MEMORY_WRITE_BIT, VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_READ_BIT);
    cmd->copy_image_to_buffer(*buf, img, 0, {}, {w, h, 1}, 0, 0, {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1});
    cmd->image_barrier(img, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, layout, VK_PIPELINE_STAGE_2_COPY_BIT, 0,
                       VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_READ_BIT);
    cmd->barrier(VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_HOST_BIT,
                 VK_ACCESS_HOST_READ_BIT);
    Vulkan::Fence fence;
    dev.submit(cmd, &fence);
    fence->wait();
    const uint16_t* hv = static_cast<const uint16_t*>(dev.map_host_buffer(*buf, Vulkan::MEMORY_ACCESS_READ_BIT));
    auto half = [](uint16_t x) {
        const uint32_t s = (x >> 15) & 1, e = (x >> 10) & 31, m = x & 1023;
        float f = e == 0 ? std::ldexp(float(m), -24) : e == 31 ? INFINITY : std::ldexp(float(m | 1024), int(e) - 25);
        return s ? -f : f;
    };
    std::vector<float> f(size_t(w) * h * 2);
    for (size_t i = 0; i < f.size(); ++i) f[i] = half(hv[i]);
    static const bool dump = xsgcfg::CStr("debug.native_mv_dump") && std::atoi(xsgcfg::CStr("debug.native_mv_dump"));
    if (std::FILE* fp = dump ? std::fopen((prefix + "mv.f32").c_str(), "wb") : nullptr) {
        uint32_t hdr[2] = {w, h};
        std::fwrite(hdr, 4, 2, fp);
        std::fwrite(f.data(), 4, f.size(), fp);
        std::fclose(fp);
    }
    std::vector<uint8_t> rgb(size_t(w) * h * 3);
    double sum = 0, maxl = 0;
    uint64_t nz = 0;
    for (size_t i = 0; i < size_t(w) * h; ++i) {
        const float x = f[2 * i], y = f[2 * i + 1], len = std::sqrt(x * x + y * y);
        float c[3] = {0.25f, 0.25f, 0.25f};
        if (len >= 0.05f) {
            ++nz;
            sum += len;
            maxl = std::max(maxl, double(len));
            const float hue = std::atan2(y, x) / 6.2831853f + 0.5f, v = 0.25f + 0.75f * std::min(len / (16.0f * 4), 1.0f);
            for (int k = 0; k < 3; ++k) {
                float t = std::fabs(std::fmod(hue + (k == 0 ? 0.0f : k == 1 ? 2.0f / 3 : 1.0f / 3), 1.0f) * 6.0f - 3.0f) - 1.0f;
                c[k] = std::min(1.0f, std::max(0.0f, t)) * v;
            }
        }
        for (int k = 0; k < 3; ++k) rgb[i * 3 + k] = uint8_t(c[k] * 255.0f + 0.5f);
    }
    stbi_write_png((prefix + "mv.png").c_str(), int(w), int(h), 3, rgb.data(), int(w * 3));
    std::fprintf(stderr, "[native]   motion vectors %ux%u: %llu non-zero samples, mean %.2f px, max %.2f px -> %smv.{png,f32}\n", w,
                 h, (unsigned long long)nz, nz ? sum / double(nz) : 0.0, maxl, prefix.c_str());
}

void ShotMv(const std::string& prefix) {
    if (g_mv) DumpMv(*g_mv, VK_IMAGE_LAYOUT_GENERAL, prefix);
    if (g_rawmv) DumpMv(*g_rawmv, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, prefix + "raw");
}

void Vsync(uint32_t frame) {
    if (frame % 600 == 0)
        std::fprintf(stderr,
                     "[native] vsync %u: set 2: %llu batches, %llu vertices, %llu triangles (%llu ADC/facing-culled), "
                     "%llu with history, %llu off-palette bones, %llu set-0 lit batches; set 0: %llu/%llu with history; "
                     "history %zu+%zu entries in %zu+%zu buckets\n",
                     frame, (unsigned long long)g_nbatch, (unsigned long long)g_nvert, (unsigned long long)g_ntri,
                     (unsigned long long)g_nculled, (unsigned long long)g_nprev, (unsigned long long)g_nbadbone,
                     (unsigned long long)g_nset0lit,
                     (unsigned long long)g_nset0prev, (unsigned long long)g_nset0, g_hist0.size(), g_hist2.size(),
                     g_hist0.bucket_count(), g_hist2.bucket_count());
    if (g_want && frame % 60 == 0) {
        for (auto* m : {&g_hist0, &g_hist2}) m->Prune(frame, 120);
    }
}

}  // namespace xsgskin
