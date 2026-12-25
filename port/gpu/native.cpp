/*
 * xsg-gpu native renderer: set-0 strip batches (VU1 loop 0x0c18) drawn by our
 * own Vulkan pipeline at XSG_GPU_NATIVE_SCALE and composited live over the
 * paraLLEl-GS frame.  See native.h and port/docs/NATIVE_RENDERER.md.
 */
#include "native.h"
#include "ui/pointer.h"
#include "menu/cfg.h"
#include "native_skin.h"
#include "native_mid.h"
#include "native_sky.h"
#include "native_fx.h"
#include "native_prof.h"
#include "gs_addr.h"

#include "gpu_ipc.h"
#include "device.hpp"
#include "gs_interface.hpp"
#include "ps2host/gs.h"
#include "thread_id.hpp"

#define STB_IMAGE_WRITE_STATIC
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"

#include <emmintrin.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdarg>
#include <cmath>
#include <array>
#include <deque>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>
#include <mutex>
#include <tuple>
#include <set>
#include <string>
#include <thread>
#include <sys/stat.h>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace xsgnative {
namespace {

const uint32_t kVert[] = {
#include "native.vert.inc"
};
const uint32_t kFrag[] = {
#include "native.frag.inc"
};
const uint32_t kStripLate[] = {
#include "native_strip_late.frag.inc"
};
const uint32_t kComp[] = {
#include "composite.comp.inc"
};
const uint32_t kCompLate[] = {
#include "composite_late.comp.inc"
};
const uint32_t kLateZ[] = {
#include "native_late.comp.inc"
};
const uint32_t kMidVert[] = {
#include "native_strip_mid.vert.inc"
};
const uint32_t kMidFrag[] = {
#include "native_strip_mid.frag.inc"
};
const uint32_t kMidLate[] = {
#include "native_strip_late_mid.frag.inc"
};
const uint32_t kMidComp[] = {
#include "native_mid.comp.inc"
};
const uint32_t kMidCompLate[] = {
#include "native_mid_late.comp.inc"
};
const uint32_t kMidClass[] = {
#include "native_mid_class.comp.inc"
};

void Log(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
void Log(const char* fmt, ...) {
    char b[1024];
    va_list ap;
    va_start(ap, fmt);
    std::vsnprintf(b, sizeof b, fmt, ap);
    va_end(ap);
    std::fprintf(stderr, "[native] %s\n", b);
}

inline uint32_t Bits(uint64_t v, int lo, int n) { return uint32_t((v >> lo) & ((1ull << n) - 1)); }     // (1ull: FBMSK is 32 wide)

/* ---------------------------------------------------------------- GS state from the GIF stream */
enum : uint32_t {
    R_PRIM = 0x00, R_TEX0_1 = 0x06, R_CLAMP_1 = 0x08, R_TEX1_1 = 0x14, R_XYOFFSET_1 = 0x18, R_PRMODECONT = 0x1a,
    R_PRMODE = 0x1b, R_TEXA = 0x3b, R_FOGCOL = 0x3d, R_SCISSOR_1 = 0x40, R_ALPHA_1 = 0x42, R_TEST_1 = 0x47,
    R_FRAME_1 = 0x4c, R_ZBUF_1 = 0x4e,
};

Vulkan::Device* g_dev;
uint64_t g_reg[256];
uint32_t g_last_vsync, g_vsyncs;
bool g_same;   // nothing a batch's GS state is made of (Snap) has changed since the last one's was taken

/* Whole frames copied inside GS memory (TRXDIR 2), by destination frame buffer: the source
   buffer and the vsync interval of the copy.  Some scenes draw into the usual double buffer and
   show a copy (ev2450's MC_EVE22 copies fbp 112 to 336 every frame, after an afterimage blend):
   the buffer on display then has no native batches of its own, and every frame was the 1x GS
   image (#3).  DisplayList follows the copy to the batches of its source. */
struct FbCopy { uint32_t src, vsync; };
std::map<uint32_t, FbCopy> g_fb_copy;

/* Our own copy of GS local memory, fed by the host->local IMAGE transfers in
   the GIF stream (BITBLTBUF/TRXPOS/TRXREG/TRXDIR), with the software GS's
   swizzle.  Textures are decoded from it when a batch arrives, so a texture
   slot the game re-uploads for every material still decodes right.  It does
   not see local->local copies or render-to-texture. */
ps2host::gs::Memory g_mem;
uint32_t g_upload_gen;
/* Per 8 KB GS page: the upload generation that last wrote it (conservative
   page ranges), so a texture is re-hashed only when its pages changed and
   re-decoded only when their content changed (characters re-upload the same
   texture slots for every material). */
uint32_t g_page_gen[512];
/* Pages [first, first + count) that a (base block, buffer width, PSM, rows) area may touch. */
void PageRange(uint32_t bp, uint32_t bw, uint32_t psm, uint32_t rows, uint32_t* first, uint32_t* count) {
    using namespace ps2host::gs;
    uint32_t pw = 64, ph = 32;
    if (psm == PSMCT16 || psm == PSMCT16S || psm == 0x32 || psm == 0x3a) ph = 64;
    else if (psm == PSMT8) { pw = 128; ph = 64; }
    else if (psm == PSMT4) { pw = 128; ph = 128; }
    const uint32_t ppr = std::max(1u, bw * 64 / pw);
    *first = bp / 32;
    *count = std::min(512u, ((rows + ph - 1) / ph + 1) * ppr + 1);
}
struct Xfer {
    bool on = false;
    uint32_t dbp, dbw, psm, x0, y0, w, h, x, y;
    uint64_t pend = 0;   // leftover bits (24-bit pixels straddle bytes)
    int pend_bits = 0;
    /* The current row's pixels not yet in the mirror: one WriteRun per row (its SSE
       paths need eight pixels or more), not one per qword. */
    uint32_t row[2048];
    uint32_t rown = 0, rx = 0, ry = 0;
    size_t whole = 0;            // the bytes of an upload of whole blocks: collected in data, then an Upload (0: written as it comes)
    std::vector<uint8_t> data;
    bool dirty = false;          // pixels were written, and their blocks' g_block_id is of before
};
Xfer g_xfer;

void XferFlush(Xfer& t) {
    if (!t.rown) return;
    const uint32_t x = (t.x0 + t.rx) & 2047, y = (t.y0 + t.ry) & 2047;
    if (x + t.rown <= 2048) g_mem.WriteRun(t.dbp, t.dbw, x, y, t.psm, t.row, t.rown);
    else
        for (uint32_t k = 0; k < t.rown; ++k) g_mem.Write(t.dbp, t.dbw, (x + k) & 2047, y, t.psm, t.row[k]);
    t.rown = 0;
}

/* A run of IMAGE qwords: the format's unpacking chosen once, the pixels appended straight to
   the row while they stay inside it (XferQword per qword was ~10 % of the main thread, #3/#4). */
void XferQword(Xfer& t, const uint8_t* q);
void XferRun(Xfer& t, const uint8_t* q, uint32_t nq) {
    using namespace ps2host::gs;
    const int n = t.psm == PSMCT32 || t.psm == PSMZ32 ? 4 : (t.psm == PSMT8 || t.psm == PSMT8H) ? 16
                : (t.psm == PSMT4 || t.psm == PSMT4HL || t.psm == PSMT4HH) ? 32
                : (t.psm == PSMCT24 || t.psm == PSMZ24) ? 0 : 8;
    for (uint32_t k = 0; k < nq; ++k, q += 16) {
        if (!t.on) return;
        if (!n || t.pend_bits || t.w - t.x < uint32_t(n) || t.rown + n > 2048) { XferQword(t, q); continue; }
        if (!t.rown) { t.rx = t.x; t.ry = t.y; }
        uint32_t* o = t.row + t.rown;
        if (n == 4) std::memcpy(o, q, 16);
        else if (n == 8) for (int i = 0; i < 8; ++i) o[i] = uint32_t(q[2 * i]) | uint32_t(q[2 * i + 1]) << 8;
        else if (n == 16) for (int i = 0; i < 16; ++i) o[i] = q[i];
        else for (int i = 0; i < 16; ++i) { o[2 * i] = q[i] & 15; o[2 * i + 1] = q[i] >> 4; }
        t.rown += uint32_t(n);
        t.x += uint32_t(n);
        if (t.x >= t.w) { XferFlush(t); t.x = 0; if (++t.y >= t.h) t.on = false; }
    }
}

void XferQword(Xfer& t, const uint8_t* q) {
    if (!t.on) return;
    using namespace ps2host::gs;
    const int bpp = t.psm == PSMCT32 || t.psm == PSMZ32 ? 32 : t.psm == PSMCT24 || t.psm == PSMZ24 ? 24
                  : (t.psm == PSMT8 || t.psm == PSMT8H) ? 8 : (t.psm == PSMT4 || t.psm == PSMT4HL || t.psm == PSMT4HH) ? 4 : 16;
    // Unpack the qword's pixels, then store them a row run at a time (WriteRun).
    uint32_t px[32];
    int n = 0;
    if (bpp == 32) {
        std::memcpy(px, q, 16);
        n = 4;
    } else if (bpp == 16) {
        for (int i = 0; i < 8; ++i) px[i] = uint32_t(q[2 * i]) | uint32_t(q[2 * i + 1]) << 8;
        n = 8;
    } else if (bpp == 8) {
        for (int i = 0; i < 16; ++i) px[i] = q[i];
        n = 16;
    } else if (bpp == 4) {
        for (int i = 0; i < 16; ++i) { px[2 * i] = q[i] & 15; px[2 * i + 1] = q[i] >> 4; }
        n = 32;
    } else {   // 24 bits: pixels straddle qwords
        for (int i = 0; i < 16; ++i) {
            t.pend |= uint64_t(q[i]) << t.pend_bits;
            t.pend_bits += 8;
            if (t.pend_bits >= 24) {
                px[n++] = uint32_t(t.pend & 0xffffff);
                t.pend >>= 24;
                t.pend_bits -= 24;
            }
        }
    }
    for (int i = 0; i < n && t.on;) {
        const uint32_t run = std::min<uint32_t>(uint32_t(n - i), t.w - t.x);
        if (!t.rown) { t.rx = t.x; t.ry = t.y; }
        if (t.rown + run > 2048) { XferFlush(t); t.rx = t.x; t.ry = t.y; }
        std::memcpy(t.row + t.rown, px + i, run * 4);
        t.rown += run;
        i += int(run);
        t.x += run;
        if (t.x >= t.w) { XferFlush(t); t.x = 0; if (++t.y >= t.h) t.on = false; }
    }
}

/* The mirror by blocks (256 bytes).  The game sends every texture again for every frame, 2 MB a vsync and nearly
   always the same, and all that is asked is whether a texture is still the one decoded before.  So a block has a
   number that stands for its content (the hash of the upload that wrote it and its place there), and an upload is
   kept as it came until somebody reads what it wrote (Settle): most are replaced by the next one first. */
uint64_t g_block_id[16384];
uint16_t g_block_up[16384];   // the block is still to be written, from this Upload (0: g_mem has it)
bool g_page_known[512];       // PageHash's hash of the page's block numbers is up to date
uint16_t g_block_k[16384];    // ... which of its blocks
/* A texture as the game sent it, kept with a copy in GPU memory: it sends the same ones again for every frame, 2 MB a
   vsync, through the same few places.  Both GSes take it from here (native_fx.cpp Gif), and nothing is copied. */
struct Known {
    std::unique_ptr<uint8_t[]> data;
    Vulkan::BufferHandle gpu;
    uint32_t size = 0, used = 0;   // the vsync it last came
    uint32_t refs = 0;             // the uploads that point at it
};
constexpr uint32_t kKnown = 4096;  // smaller ones are not worth it
std::unordered_map<uint64_t, Known> g_known;
uint64_t g_known_bytes;
const Known* g_known_now;          // the one the image data just tracked is
struct Upload {
    uint32_t dbp, dbw, psm, x0, y0, w, h;
    const uint8_t* data;        // in `known`, or `own`
    Known* known;
    std::vector<uint8_t> own;
    std::vector<uint16_t> at;   // its blocks, row by row
    size_t left = 0;            // those still to be written
};
std::vector<Upload> g_uploads(1);
std::vector<uint16_t> g_upload_free;

/* A block's size in pixels. */
void BlockSize(uint32_t psm, uint32_t* w, uint32_t* h) {
    using namespace ps2host::gs;
    const bool c16 = psm == PSMCT16 || psm == PSMCT16S || psm == PSMZ16 || psm == PSMZ16S;
    *w = psm == PSMT4 ? 32 : c16 || psm == PSMT8 ? 16 : 8;
    *h = psm == PSMT8 || psm == PSMT4 ? 16 : 8;
}
uint32_t BlockAt(uint32_t bp, uint32_t bw, uint32_t x, uint32_t y, uint32_t psm) {
    uint32_t nib;
    return (ps2host::gs::Memory::Address(bp, bw, x, y, psm, &nib) & 0x3fffff) >> 8;
}

/* n a multiple of 64.  Four 128-bit accumulators, each taking 16 bytes per step as (data ^ key).lo32 *
   (data ^ key).hi32 summed 64-bit wide (the xxh3 accumulate step; no dependency between steps but the add),
   folded at the end. */
uint64_t HashBytes(const uint8_t* p, size_t n) {
    const __m128i* q = reinterpret_cast<const __m128i*>(p);
    const __m128i key[4] = {_mm_set_epi32(0x165667b1, int(0x9e3779f9), int(0xc2b2ae3d), 0x27d4eb4f),
                            _mm_set_epi32(int(0x85ebca77), int(0xc2b2ae63), 0x1b873593, int(0xcc9e2d51)),
                            _mm_set_epi32(0x61c88647, int(0xb5297a4d), 0x68e31da4, int(0x9e3779b1)),
                            _mm_set_epi32(int(0xff51afd7), int(0xed558ccd), int(0xc4ceb9fe), 0x1a85ec53)};
    __m128i a[4] = {key[1], key[2], key[3], key[0]};
    for (size_t i = 0; i < n / 16; i += 4)
        for (int k = 0; k < 4; ++k) {
            const __m128i d = _mm_loadu_si128(q + i + k);
            const __m128i x = _mm_xor_si128(d, key[k]);
            // lo32 * hi32 of each 64-bit half, plus the data itself swapped (so a zero half still counts)
            a[k] = _mm_add_epi64(a[k], _mm_add_epi64(_mm_mul_epu32(x, _mm_srli_epi64(x, 32)), _mm_shuffle_epi32(d, 0x4e)));
            a[k] = _mm_xor_si128(a[k], _mm_srli_epi64(a[k], 29));   // carry position into the high bits
        }
    uint64_t l[8];
    for (int k = 0; k < 4; ++k) _mm_storeu_si128(reinterpret_cast<__m128i*>(l + 2 * k), a[k]);
    uint64_t h = 0;
    for (int k = 0; k < 8; ++k) h = (h ^ (l[k] + (h << 6) + (h >> 2))) * 0x100000001b3ull;
    return h;
}

void DropUpload(uint32_t u) {
    g_uploads[u].left = 0;
    if (g_uploads[u].known) g_uploads[u].known->refs--;
    g_uploads[u].known = nullptr;
    g_upload_free.push_back(uint16_t(u));
}
/* One block of an upload into the mirror; the upload goes with its last. */
void WriteBlock(uint32_t b) {
    const uint32_t u = g_block_up[b];
    if (!u) return;
    Upload& up = g_uploads[u];
    uint32_t bw, bh, px[32];
    BlockSize(up.psm, &bw, &bh);
    const uint32_t across = up.w / bw, bytes = 256 / bh;   // of a block's row
    const uint32_t bx = g_block_k[b] % across, by = g_block_k[b] / across;
    for (uint32_t r = 0; r < bh; ++r) {
        const uint8_t* q = up.data + (size_t(by * bh + r) * across + bx) * bytes;
        if (bw == 32) for (uint32_t i = 0; i < 16; ++i) { px[2 * i] = q[i] & 15; px[2 * i + 1] = q[i] >> 4; }
        else if (bytes == bw) for (uint32_t i = 0; i < 16; ++i) px[i] = q[i];
        else if (bw == 16) for (uint32_t i = 0; i < 16; ++i) px[i] = uint32_t(q[2 * i]) | uint32_t(q[2 * i + 1]) << 8;
        else std::memcpy(px, q, 32);
        g_mem.WriteRun(up.dbp, up.dbw, up.x0 + bx * bw, up.y0 + by * bh + r, up.psm, px, bw);
    }
    g_block_up[b] = 0;
    if (!--up.left) DropUpload(u);
}
/* All that is left of one. */
void WriteUpload(uint32_t u) {
    Upload& up = g_uploads[u];
    if (up.left < up.at.size()) {
        for (size_t k = 0; k < up.at.size() && up.left; ++k)
            if (g_block_up[up.at[k]] == u) WriteBlock(up.at[k]);
        return;
    }
    static Xfer t;
    t.on = true;
    t.dbp = up.dbp; t.dbw = up.dbw; t.psm = up.psm; t.x0 = up.x0; t.y0 = up.y0; t.w = up.w; t.h = up.h;
    t.x = t.y = 0;
    XferRun(t, up.data, uint32_t(size_t(up.at.size()) * 256 / 16));
    XferFlush(t);
    for (uint16_t b : up.at) g_block_up[b] = 0;
    DropUpload(u);
}
void Settle(uint32_t page, uint32_t count) {
    for (uint32_t i = 0; i < count; ++i)
        for (uint32_t b = ((page + i) & 511) * 32, e = b + 32; b < e; ++b)
            if (g_block_up[b]) WriteUpload(g_block_up[b]);
}
/* fn(block) for every block an upload touches. */
template <typename F>
void EachBlock(const Xfer& t, F fn) {
    uint32_t bw, bh;
    BlockSize(t.psm, &bw, &bh);
    for (uint32_t y = t.y0 & ~(bh - 1); y < t.y0 + t.h; y += bh)
        for (uint32_t x = t.x0 & ~(bw - 1); x < t.x0 + t.w; x += bw) fn(BlockAt(t.dbp, t.dbw, x & 2047, y & 2047, t.psm));
}

/* An upload of whole blocks is complete. */
void UploadDone(Xfer& t, const uint8_t* data) {
    t.on = false;
    const uint64_t content = HashBytes(data, t.whole);
    const uint64_t h = content ^ (uint64_t(t.w) << 32 | t.psm) * 0x9e3779b97f4a7c15ull;
    Known* known = nullptr;
    if (t.whole >= kKnown) {
        known = &g_known[content ^ t.whole];
        if (!known->data) {
            known->size = uint32_t(t.whole);
            known->data.reset(new uint8_t[t.whole]);
            std::memcpy(known->data.get(), data, t.whole);
            Vulkan::BufferCreateInfo bi = {};
            bi.domain = StreamDomain(*g_dev, true);
            bi.size = t.whole;
            bi.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
            known->gpu = g_dev->create_buffer(bi, data);
            g_known_bytes += t.whole;
        }
        known->used = g_vsyncs;
        g_known_now = known;
    }
    auto id = [h](size_t k) { return (h + k) * 0x9e3779b97f4a7c15ull ^ h >> 32; };
    static std::vector<uint16_t> at;
    at.clear();
    bool same = true;
    EachBlock(t, [&](uint32_t b) {
        same = same && g_block_id[b] == id(at.size());
        at.push_back(uint16_t(b));
    });
    if (same) return;
    if (g_upload_free.empty()) {
        g_upload_free.push_back(uint16_t(g_uploads.size()));
        g_uploads.emplace_back();
    }
    const uint32_t u = g_upload_free.back();
    g_upload_free.pop_back();
    for (size_t k = 0; k < at.size(); ++k) {
        const uint32_t b = at[k];
        if (const uint32_t o = g_block_up[b]; o && !--g_uploads[o].left) DropUpload(o);
        g_block_up[b] = uint16_t(u);
        g_block_k[b] = uint16_t(k);
        g_block_id[b] = id(k);
        g_page_known[b >> 5] = false;
    }
    Upload& up = g_uploads[u];
    up.dbp = t.dbp; up.dbw = t.dbw; up.psm = t.psm; up.x0 = t.x0; up.y0 = t.y0; up.w = t.w; up.h = t.h;
    up.known = known;
    if (known) known->refs++;
    else up.own.assign(data, data + t.whole);
    up.data = known ? known->data.get() : up.own.data();
    up.at.swap(at);
    up.left = up.at.size();
}
/* IMAGE data for the upload under way. */
void XferData(const uint8_t* q, uint32_t nq) {
    Xfer& t = g_xfer;
    if (!t.on) return;
    g_same = false;
    if (!t.whole) {
        t.dirty = true;
        XferRun(t, q, nq);
        return;
    }
    if (t.data.empty() && size_t(nq) * 16 >= t.whole) { UploadDone(t, q); return; }   // all of it, as nearly always
    t.data.insert(t.data.end(), q, q + std::min(size_t(nq) * 16, t.whole - t.data.size()));
    if (t.data.size() != t.whole) return;
    UploadDone(t, t.data.data());
    g_known_now = nullptr;   // (this was only the end of it)
}
/* Before the mirror is asked anything (and before the next upload): an unfinished upload counts as far as it got. */
void XferSync() {
    Xfer& t = g_xfer;
    if (t.on && t.whole) {
        t.whole = 0;
        if (t.data.empty()) return;
        EachBlock(t, WriteBlock);
        t.dirty = true;
        XferRun(t, t.data.data(), uint32_t(t.data.size() / 16));
    }
    if (!t.dirty) return;
    t.dirty = false;
    XferFlush(t);
    EachBlock(t, [](uint32_t b) {
        g_block_id[b] = HashBytes(g_mem.data() + size_t(b) * 256, 256);
        g_page_known[b >> 5] = false;
    });
}
/* TRXDIR 0: the registers say where it goes. */
void XferStart(Xfer& t) {
    using namespace ps2host::gs;
    uint32_t bw, bh;
    BlockSize(t.psm, &bw, &bh);
    const uint32_t bits = t.psm == PSMCT32 || t.psm == PSMZ32 ? 32 : t.psm == PSMT8 ? 8 : t.psm == PSMT4 ? 4 : bw == 16 ? 16 : 0;
    const bool blocks = bits && !((t.x0 | t.w) & (bw - 1)) && !((t.y0 | t.h) & (bh - 1)) && t.x0 + t.w <= t.dbw * 64 && t.y0 + t.h <= 2048;
    t.whole = blocks ? size_t(t.w) * t.h * bits / 8 : 0;
    if (t.whole > (4u << 20)) t.whole = 0;
    t.data.clear();
    if (!t.whole) EachBlock(t, WriteBlock);
}

struct PathParse {
    uint32_t left = 0;      // qwords (PACKED/REGLIST) or IMAGE qwords still to come
    uint32_t flg = 0, nreg = 0, idx = 0;
    uint64_t regs = 0;
    bool skip = false;      // the tag writes no register tracked here (vertex data): its qwords are skipped
};
/* A PACKED / REGLIST tag reaches a register this tracker reads: PRIM (0), TEX0 (6, 7),
   CLAMP (8, 9); PACKED also A+D (0xe).  Others only set vertex registers nothing reads. */
bool TagTracked(uint32_t flg, uint32_t nreg, uint64_t regs) {
    for (uint32_t k = 0; k < nreg; ++k) {
        const uint32_t d = uint32_t(regs >> (4 * k)) & 15;
        if (d == 0 || (d >= 6 && d <= 9) || (flg == 0 && d == 0xe)) return true;
    }
    return false;
}
PathParse g_path[4];

/* The GS's CLUT buffer: 512 halfword slots (a 32-bit entry: low half at slot b, high at
   b + 256), loaded from local memory when TEX0 / TEX2 is written with CLD asking for it, as the
   GS does.  Indexed textures read their colours from here, not from memory at decode time (the
   game reloads a palette's memory while textures loaded from it are still drawn). */
struct ClutBuf {
    uint16_t slot[512] = {};
    uint32_t cbp0 = ~0u, cbp1 = ~0u;
    uint64_t hash = 1;   // of slot[], for the texture caches
} g_cbuf;
void ClutLoad(uint64_t tex0) {
    using namespace ps2host::gs;
    const uint32_t psm = Bits(tex0, 20, 6);
    const bool eight = psm == PSMT8 || psm == PSMT8H, four = psm == PSMT4 || psm == PSMT4HL || psm == PSMT4HH;
    if (!eight && !four) return;
    const uint32_t cld = Bits(tex0, 61, 3), cbp = Bits(tex0, 37, 14);
    switch (cld) {
    case 0: return;
    case 1: break;
    case 2: g_cbuf.cbp0 = cbp; break;
    case 3: g_cbuf.cbp1 = cbp; break;
    case 4: if (cbp == g_cbuf.cbp0) return; g_cbuf.cbp0 = cbp; break;
    case 5: if (cbp == g_cbuf.cbp1) return; g_cbuf.cbp1 = cbp; break;
    default: return;
    }
    XferSync();
    const uint32_t cpsm = Bits(tex0, 51, 4), csa = Bits(tex0, 56, 5);
    const uint32_t fmt = cpsm == 0 ? PSMCT32 : cpsm;
    const bool c32 = fmt == PSMCT32 || fmt == PSMCT24;
    const uint32_t count = eight ? 256 : 16;
    const uint32_t base = eight ? 0 : (c32 ? (csa & 15) : csa) * 16;
    /* The palette's entries as read from the mirror, cached while its pages
       saw no upload: most loads re-read an unchanged palette, and the swizzled
       reads were ~6% of xsg-gpu's thread in battle effects. */
    struct ClutRaw { uint64_t key = ~0ull; uint32_t gen = 0; uint32_t raw[256]; };
    static ClutRaw cache[64];
    const uint64_t key = uint64_t(cbp) | uint64_t(fmt) << 14 | uint64_t(eight) << 20;
    const uint32_t cp = cbp / 32;
    const uint32_t gen = std::max(g_page_gen[cp & 511], g_page_gen[(cp + 1) & 511]);
    /* The same palette into the same slots as the load before: nothing changes. */
    static uint64_t last_key = ~0ull;
    static uint32_t last_gen, last_base;
    if (key == last_key && gen == last_gen && base == last_base && !g_xfer.on) return;
    last_key = key;
    last_gen = gen;
    last_base = base;
    ClutRaw& c = cache[(key * 0x9E3779B97F4A7C15ull) >> 58];
    if (c.key != key || c.gen != gen || g_xfer.on) {   // (an upload in progress: its pages are still changing)
        // Uploaded again, as they are for every material, it is mostly one of those before: by its blocks (16 x 16 at
        // most: four).
        static std::unordered_map<uint64_t, std::array<uint32_t, 256>> seen;
        uint64_t id = key >> 14;
        for (uint32_t b = 0; b < (eight ? 4u : 1u); ++b) {
            id = (id ^ g_block_id[(cbp + b) & 16383]) * 0x9e3779b97f4a7c15ull;
            id ^= id >> 29;
        }
        if (seen.size() > 2048) seen.clear();
        std::array<uint32_t, 256>* known = nullptr;
        bool made = true;
        if (!g_xfer.on) {
            const auto [it, fresh] = seen.try_emplace(id);
            known = &it->second;
            made = fresh;
        }
        if (!made) std::memcpy(c.raw, known->data(), count * 4);
        else {
            for (uint32_t b = 0; b < 4; ++b) WriteBlock((cbp + b) & 16383);
            for (uint32_t i = 0; i < count; ++i) {
                uint32_t x, y, nib = 0;
                if (eight) { const uint32_t p = (i & 0xE7) | ((i & 0x08) << 1) | ((i & 0x10) >> 1); x = p % 16; y = p / 16; }
                else { x = i % 8; y = i / 8; }
                const uint32_t ad = Memory::Address(cbp, 1, x, y, fmt, &nib) & 0x3fffff;
                std::memcpy(&c.raw[i], g_mem.data() + ad, 4);
            }
            if (known) std::memcpy(known->data(), c.raw, count * 4);
        }
        c.key = key;
        c.gen = gen;
    }
    for (uint32_t i = 0; i < count; ++i) {
        const uint32_t raw = c.raw[i];
        const uint32_t b = (base + i) & 511;
        if (c32) {
            g_cbuf.slot[b & 255] = uint16_t(raw);
            g_cbuf.slot[(b & 255) + 256] = uint16_t(raw >> 16);
        } else {
            g_cbuf.slot[b] = uint16_t(raw);
        }
    }
    // 1 KB of CLUT as 128 qwords in four independent lanes (one FNV chain over 512 entries was
    // latency-bound: ~2 % of the thread in scenes that switch palettes per batch)
    uint64_t l[4] = {1469598103934665603ull, 0x9e3779b97f4a7c15ull, 0xc2b2ae3d27d4eb4full, 0x165667b19e3779f9ull};
    for (int i = 0; i < 128; i += 4)
        for (int k = 0; k < 4; ++k) {
            uint64_t v;
            std::memcpy(&v, reinterpret_cast<const uint8_t*>(g_cbuf.slot) + size_t(i + k) * 8, 8);
            l[k] = (l[k] ^ v) * 1099511628211ull;
            l[k] ^= l[k] >> 31;
        }
    uint64_t h = 0;
    for (int k = 0; k < 4; ++k) h = (h ^ (l[k] + (h << 6) + (h >> 2))) * 0x100000001b3ull;
    g_cbuf.hash = h | 1;
}

void SetReg(uint32_t a, uint64_t v) {
    a &= 0xff;
    if (a == 0x06 || a == 0x07) {   // TEX0: the CLUT load it asks for
        const uint64_t was = g_cbuf.hash;
        const bool same = g_reg[a] == v;
        g_reg[a] = v;
        ClutLoad(v);
        if (!same || g_cbuf.hash != was) g_same = false;
        return;
    }
    if (a == 0x16 || a == 0x17) {   // TEX2: PSM and the CLUT fields of TEX0, then its load
        const uint64_t m = (0x3full << 20) | (~0ull << 37);
        g_reg[a - 0x10] = (g_reg[a - 0x10] & ~m) | (v & m);
        g_reg[a] = v;
        ClutLoad(g_reg[a - 0x10]);
        g_same = false;
        return;
    }
    // (PRIM: a batch has its own, in its tag; the position registers and TRXDIR draw or copy whatever is in them)
    if ((g_reg[a] != v && a != R_PRIM && (a < 0x01 || a > 0x03) && a != 0x0a) || a == 0x04 || a == 0x05 || a == 0x0c || a == 0x0d || a == 0x53)
        g_same = false;
    g_reg[a] = v;
    if (a == 0x53 && (v & 3) == 2) {   // TRXDIR 2: local->local; a whole frame (512 x >= 448 from 0,0) is followed
        const uint64_t bb = g_reg[0x50], pos = g_reg[0x51], reg = g_reg[0x52];
        const uint32_t sbp = Bits(bb, 0, 14), sbw = Bits(bb, 16, 6), spsm = Bits(bb, 24, 6);
        const uint32_t dbp = Bits(bb, 32, 14), dbw = Bits(bb, 48, 6), dpsm = Bits(bb, 56, 6);
        const bool whole = Bits(pos, 0, 11) == 0 && Bits(pos, 16, 11) == 0 && Bits(pos, 32, 11) == 0 && Bits(pos, 48, 11) == 0 &&
                           Bits(reg, 0, 12) >= 512 && Bits(reg, 32, 12) >= 448 && sbw == dbw && spsm == dpsm;
        if (whole && sbp % 32 == 0 && dbp % 32 == 0 && sbp != dbp) g_fb_copy[dbp / 32] = {sbp / 32, g_vsyncs};
        else if (dbp % 32 == 0) g_fb_copy.erase(dbp / 32);
    }
    if (a == 0x53) {   // TRXDIR: a host->local transfer starts
        Xfer& t = g_xfer;
        XferSync();
        const uint64_t bb = g_reg[0x50], pos = g_reg[0x51], reg = g_reg[0x52];
        t.dbp = Bits(bb, 32, 14);
        t.dbw = Bits(bb, 48, 6);
        t.psm = Bits(bb, 56, 6);
        t.x0 = Bits(pos, 32, 11);
        t.y0 = Bits(pos, 48, 11);
        t.w = Bits(reg, 0, 12);
        t.h = Bits(reg, 32, 12);
        t.x = t.y = 0;
        t.pend = 0;
        t.pend_bits = 0;
        t.on = (v & 3) == 0 && t.w && t.h;
        if (t.on) {
            g_upload_gen++;
            uint32_t p0, np;
            PageRange(t.dbp, t.dbw, t.psm, t.y0 + t.h, &p0, &np);
            for (uint32_t i = 0; i < np; ++i) g_page_gen[(p0 + i) & 511] = g_upload_gen;
            XferStart(t);
        }
    }
}

/* Screen-space native batches (GPU_NATIVE_SCREEN_BEGIN..END, defined after Push). */
bool g_scr_on;                       // inside a window: PATH1 output of a program without a native form
bool g_scr_cap;                      // the current PATH1 packet is being captured
void ScrTag(PathParse& p, uint64_t lo, uint64_t hi);
void ScrReg(uint32_t d, uint64_t v, uint64_t hiw, bool packed);
void ScrEnd();

void GifQword(PathParse& p, const uint8_t* q) {
    uint64_t lo, hi;
    std::memcpy(&lo, q, 8);
    std::memcpy(&hi, q + 8, 8);
    if (!p.left && g_scr_cap) ScrEnd();   // a new tag ends the packet being captured
    if (!p.left) {
        const uint32_t nloop = Bits(lo, 0, 15), pre = Bits(lo, 46, 1);
        p.flg = Bits(lo, 58, 2);
        p.nreg = Bits(lo, 60, 4);
        if (!p.nreg) p.nreg = 16;
        p.regs = hi;
        p.idx = 0;
        if (pre && p.flg == 0) SetReg(R_PRIM, Bits(lo, 47, 11));
        if (p.flg == 0) p.left = nloop * p.nreg;
        else if (p.flg == 1) p.left = (nloop * p.nreg + 1) / 2;
        else p.left = nloop;
        p.skip = p.flg < 2 && !TagTracked(p.flg, p.nreg, p.regs);
        if (g_scr_on && &p == &g_path[1] && p.flg < 2 && p.left) ScrTag(p, lo, hi);
        return;
    }
    p.left--;
    if (p.flg >= 2) {   // IMAGE
        XferData(q, 1);
        return;
    }
    if (p.skip || p.flg || p.regs != 0xe) g_same = false;   // vertices that are no native batch's: the GS draws
    if (g_scr_cap && &p == &g_path[1]) {   // the vertices of a captured packet (before the tracker moves idx)
        auto reg = [&](uint32_t i) { return uint32_t(p.regs >> (4 * (i % p.nreg))) & 15; };
        if (p.flg == 0) {
            ScrReg(reg(p.idx), lo, hi, true);
            if (p.skip) p.idx = (p.idx + 1) % p.nreg;
        } else {
            ScrReg(reg(p.idx), lo, 0, false);
            ScrReg(reg(p.idx + 1), hi, 0, false);
            if (p.skip) p.idx = (p.idx + 2) % p.nreg;
        }
        if (!p.left) {   // the packet's last qword: its batch is complete (state writes below still apply)
            if (!p.skip) {
                auto one2 = [&](uint64_t v, uint64_t hiw, bool packed) {
                    const uint32_t d = uint32_t(p.regs >> (4 * p.idx)) & 15;
                    p.idx = (p.idx + 1) % p.nreg;
                    if (packed) {
                        if (d == 0xe) SetReg(uint32_t(hiw & 0xff), v);
                        else if (d == 0x0) SetReg(R_PRIM, v & 0x7ff);
                        else if (d >= 0x6 && d <= 0x9) SetReg(d, v);
                    } else if (d != 0xe && d != 0xf) {
                        SetReg(d, v);
                    }
                };
                if (p.flg == 0) one2(lo, hi, true);
                else { one2(lo, 0, false); one2(hi, 0, false); }
            }
            ScrEnd();
            return;
        }
    }
    if (p.skip) return;
    auto one = [&](uint64_t v, uint64_t hiw, bool packed) {
        const uint32_t d = uint32_t(p.regs >> (4 * p.idx)) & 15;
        p.idx = (p.idx + 1) % p.nreg;
        if (packed) {
            if (d == 0xe) SetReg(uint32_t(hiw & 0xff), v);
            else if (d == 0x0) SetReg(R_PRIM, v & 0x7ff);
            else if (d >= 0x6 && d <= 0x9) SetReg(d, v);
        } else if (d != 0xe && d != 0xf) {
            SetReg(d, v);
        }
    };
    if (p.flg == 0) one(lo, hi, true);
    else { one(lo, 0, false); one(hi, 0, false); }
}

/* ---------------------------------------------------------------- batches */
struct Tex {
    uint32_t w = 1, h = 1;
    std::vector<uint32_t> px{0xffffffffu};   // until it is a GPU image (g_teximg): then empty
    uint32_t used = 0;                       // the vsync a batch last asked for it
    bool solid = false;                      // every texel's alpha is 0x80 (1.0), for all we know
    // or, instead of px: what the GPU decodes it from (MakeTextures), its pages of GS memory when the batch arrived
    Vulkan::BufferHandle raw;
    uint64_t tex0 = 0, texa = 0;
    uint32_t base = 0;                       // where in GS memory they begin
    std::vector<uint32_t> clut;
};
/* The decoded textures, by TEX0, TEXA and content (SnapState).  Hash tables, not trees: two lookups
   per textured batch (#3, busy scenes). */
struct K3 {
    uint64_t a, b, c;
    bool operator==(const K3& o) const { return a == o.a && b == o.b && c == o.c; }
};
struct H3 {
    size_t operator()(const K3& k) const {
        uint64_t h = k.a * 0x9e3779b97f4a7c15ull ^ (k.b + 0x632be59bd9b4e019ull) * 0xff51afd7ed558ccdull ^
                     k.c * 0xc4ceb9fe1a85ec53ull;
        return size_t(h ^ (h >> 29));
    }
};
std::unordered_map<K3, std::shared_ptr<Tex>, H3> g_texcache;
uint64_t g_texbytes;   // of the textures in it, as GPU images
void TrimTextures(uint32_t now);
/* The scene camera (GPU_NATIVE_CAMERA) the batches arriving after it were built with;
   inv: its inverse (row vectors: clip = p * vp, so world = clip * inv). */
struct Camera { float vp[4][4], inv[4][4], scale[4], offset[4]; bool valid; };
std::shared_ptr<const Camera> g_cam;   // the current one (null: none yet)

bool Invert4(const float m[4][4], float out[4][4]) {
    double a[4][8];
    for (int r = 0; r < 4; ++r)
        for (int c = 0; c < 8; ++c) a[r][c] = c < 4 ? m[r][c] : (c - 4 == r ? 1.0 : 0.0);
    for (int c = 0; c < 4; ++c) {
        int piv = c;
        for (int r = c + 1; r < 4; ++r) if (std::fabs(a[r][c]) > std::fabs(a[piv][c])) piv = r;
        if (std::fabs(a[piv][c]) < 1e-20) return false;
        if (piv != c) for (int k = 0; k < 8; ++k) std::swap(a[c][k], a[piv][k]);
        const double d = a[c][c];
        for (int k = 0; k < 8; ++k) a[c][k] /= d;
        for (int r = 0; r < 4; ++r)
            if (r != c && a[r][c] != 0.0) {
                const double f = a[r][c];
                for (int k = 0; k < 8; ++k) a[r][k] -= f * a[c][k];
            }
    }
    for (int r = 0; r < 4; ++r)
        for (int c = 0; c < 4; ++c) out[r][c] = float(a[r][c + 4]);
    return true;
}
void Mul4(const float a[4][4], const float b[4][4], float o[4][4]) {   // row vectors: p * (a * b)
    for (int r = 0; r < 4; ++r)
        for (int c = 0; c < 4; ++c) o[r][c] = a[r][0] * b[0][c] + a[r][1] * b[1][c] + a[r][2] * b[2][c] + a[r][3] * b[3][c];
}

/* What a run of batches is drawn with: the GS state (PRIM from their GIF tag, the registers of that context), its
   texture and the scene camera.  40-50 batches of a model follow each other with the same one. */
struct State {
    std::shared_ptr<Tex> tex;
    std::shared_ptr<const Camera> cam;           // the scene camera they were built with (shadows), or null
    std::shared_ptr<const std::array<uint16_t, 512>> clut;   // vram_tex, indexed: the CLUT buffer when it was drawn
    std::shared_ptr<xsgsky::Sky> sky;            // it is one (native_sky.h), or null
    bool vram_tex = false;                       // the texture is GS-rendered: decoded from the GS memory at Live
    uint64_t prim = 0, tex0 = 0, clamp = 0, tex1 = 0, xyoff = 0, texa = 0, fogcol = 0, scissor = 0, alpha = 0, test = 0, frame = 0, zbuf = 0;
    bool operator==(const State& o) const {
        return tex == o.tex && cam == o.cam && clut == o.clut && sky == o.sky && vram_tex == o.vram_tex && !std::memcmp(&prim, &o.prim, 12 * 8);
    }
};
/* A batch, as the shaders read it (native.vert Rows).  obj: the object id (actor + 1; GPU_NATIVE_OBJECT), 0 none, with
   kCasts; the set-2 pass << 16 (0 tag 1011, 1 specular strip (1012), 2 env strip (1010)); kScreen. */
struct Row { uint32_t state, consts, first, obj; };
constexpr uint32_t kCasts = 0x8000, kScreen = 0x40000;   // it casts a real shadow and receives none (shadow.comp); GS vertices
/* The constants of set-0 strips (native.vert Geo). */
struct Geo { float m[4][4], scale[4], offset[4], cscale[4], uv[4], fog[4], mprev[4][4], prev[4]; };
/* VkDrawIndexedIndirectCommand, or VkDrawIndirectCommand and a spare word. */
struct Cmd { uint32_t n, instances, a, b, c; };
enum Kind : uint32_t { kStrip, kList, kSkin };   // set 0 as it is, as triangles; set 2 and the lit loops (native_skin.vert)
struct Run { uint32_t state, first, n; Kind kind; };
/* What a batch is: the same one in another picture has the same (Between).  Its draw key and occurrence, its vertices, the first one's
   place (where that says anything: set 0). */
struct Id { uint32_t key, occ, nvert; float p[3]; };
/* What the draws of an in-between picture have beside a game picture's (native.vert MID). */
struct Mid {
    float t = 0;
    Vulkan::BufferHandle palettes;
    std::vector<int32_t> old;   // per row
};
constexpr int32_t kNoOld = INT32_MIN, kLoneA = INT32_MIN + 1, kLoneB = INT32_MIN + 2;
struct FbFrame {
    std::vector<State> states;
    std::vector<Row> rows;      // one per batch, and its draw
    std::vector<Id> ids;        // ... and what it is (g_keep)
    const Mid* mid = nullptr;
    std::vector<Cmd> cmds;
    std::vector<Run> runs;      // of them
    // The batches that came after deferred effects (Late) are not in `runs`.  A place: how many effects lie before them, the
    // first of `late`, up to the next place's.
    struct Place { uint32_t effects, run; };
    std::vector<Run> late;
    std::vector<Place> places;
    uint64_t deferrals = 0;     // xsgfx::Deferrals() when the last batch came
    std::vector<Geo> geos;
    std::vector<xsgskin::Const> skins;
    uint32_t vsync = ~0u, serial = 0;
    double when = 0;            // the game's frame (xsg_frame): how far the clouds have come
    xsgskin::Mark mark;         // where the arena was when it began
};
std::map<uint32_t, FbFrame> g_fb;

/* ---------------------------------------------------------------- Vulkan */
Vulkan::Program *g_prog, *g_strip_late;              // the strips; over the composite (DrawLate)
Vulkan::Program *g_comp, *g_comp_late, *g_late_z;    // composite.comp and its LATE variant, native_late.comp
Vulkan::Program *g_mid_strip, *g_mid_strip_late, *g_mid_comp, *g_mid_comp_late, *g_mid_class;   // of in-between pictures (MidInit)
bool g_keep;                        // game pictures are kept, for some in between (Shown)
Id g_id;                            // the batch arriving now
bool g_on, g_live = true;
int g_scale = 2;
int g_thr = 12;
std::set<uint32_t> g_shots;
std::string g_dir = "/tmp/xsg_native";
uint64_t g_nbatch, g_nvert, g_ntex, g_live_frames;
Vulkan::ImageHandle g_live_img;     // the composite of the displayed buffer, scale g_scale
uint32_t g_live_w, g_live_h;        // its frame-buffer size (pixels at 1x)
uint32_t g_live_mx;                 // widescreen: its side bands (1x pixels each side; the image is w + 2 mx wide)
Vulkan::ImageHandle g_hold_img;     // the last composite without an unreplayable post effect
uint32_t g_hold_w, g_hold_h, g_hold_mx;
/* Without the live path, batches are kept (and textured) only in the few vsyncs before a shot. */
bool Near() {
    if (g_live) return true;
    auto it = g_shots.upper_bound(g_last_vsync);
    return it != g_shots.end() && *it <= g_last_vsync + 3;
}

/* A state, as native.frag reads it. */
struct GpuState {
    float fogcol[4];   // w: ALPHA.FIX
    int32_t mode[4], wrap[4], region[4];
};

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
std::vector<uint32_t> DecodeTexture(const uint8_t* vram, uint64_t tex0, uint64_t texa, uint32_t* w, uint32_t* h,
                                    const uint16_t* cbuf = nullptr) {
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

struct Target {
    uint32_t w, h;                  // pixels at this scale
    std::vector<uint32_t> color;    // RGBA8
    std::vector<float> depth;       // 0 = nothing drawn
};
struct GpuTarget {
    uint32_t w, h;
    Vulkan::ImageHandle color, depth, mv;   // SHADER_READ_ONLY_OPTIMAL after RenderGpu (mv: RG16F motion vectors)
    Vulkan::ImageHandle id;                 // R16 UNORM object ids (the mouse), SHADER_READ_ONLY_OPTIMAL
};
int g_obj;   // the object id of the batches arriving now (GPU_NATIVE_OBJECT)
uint32_t g_sky;   // ... and which sky they are (GPU_NATIVE_SKY), 0 none

struct Region {
    uint32_t fbp, fbw, fpsm, zbp, zpsm, w, h;
    float ofx, ofy, zscale;
    uint32_t mx = 0;   // widescreen: native-only columns on each side of the GS frame (1x pixels)
    uint32_t W() const { return w + 2 * mx; }   // the native target's width (1x pixels)
};

/* [display] widescreen: the margin that widens a 512-wide frame to the window's shape (SetWindow; the game's
   culling is widened by as much, runtime/settings.c xsg_widescreen_cull).  0 for anything but a full-width
   frame scissor (split views, other resolutions keep 4:3). */
uint32_t g_shape_mx;
int g_auto_scale = 3;
uint32_t WideMargin(const State& f, const Region& rg) {
    if (rg.w != 512 || Bits(f.scissor, 0, 11) != 0) return 0;
    return g_shape_mx;
}
int ScaleWanted() {
    const int s = xsgcfg::GetInt("renderer.native_scale");
    return s > 0 ? std::min(8, s) : g_auto_scale;   // auto: 0
}

Region MakeRegion(const State& f) {
    Region rg;
    rg.fbp = Bits(f.frame, 0, 9);
    rg.fbw = std::max(1u, Bits(f.frame, 16, 6));
    rg.fpsm = Bits(f.frame, 24, 6);
    rg.zbp = Bits(f.zbuf, 0, 9);
    rg.zpsm = Bits(f.zbuf, 24, 4);
    rg.w = std::min(Bits(f.scissor, 16, 11) + 1, rg.fbw * 64);
    rg.h = Bits(f.scissor, 48, 11) + 1;
    rg.ofx = float(Bits(f.xyoff, 0, 16)) / 16.0f;
    rg.ofy = float(Bits(f.xyoff, 32, 16)) / 16.0f;
    const uint32_t zpsm = 0x30 | rg.zpsm;
    rg.zscale = zpsm == 0x30 ? 1.0f / 4294967296.0f : (zpsm == 0x31 ? 1.0f / 16777216.0f : 1.0f / 65536.0f);
    return rg;
}

/* Textures as GPU images, kept across frames (keyed by the decoded Tex, which
   is itself cached per TEX0/TEXA/upload generation). */
std::unordered_map<const Tex*, std::pair<std::shared_ptr<Tex>, Vulkan::ImageHandle>> g_teximg;

/* Every two seconds: textures no batch asked for lately go, the sooner the more there are.  A scene
   change leaves a set behind that never comes back; what does come back is decoded again. */
void TrimTextures(uint32_t now) {
    if (now % 120) return;
    bool idle = false;   // (the ownership GS may still have some of this vsync's to read)
    for (auto it = g_known.begin(); it != g_known.end();) {
        if (it->second.refs || now - it->second.used < (g_known_bytes > (32ull << 20) ? 120u : 600u)) { ++it; continue; }
        if (!idle) xsgfx::Quiesce();
        idle = true;
        g_known_bytes -= it->second.size;
        it = g_known.erase(it);
    }
    const uint32_t keep = g_texbytes > (96ull << 20) ? 60 : 900;
    for (auto it = g_texcache.begin(); it != g_texcache.end();) {
        if (now - it->second->used <= keep) { ++it; continue; }
        g_texbytes -= std::min<uint64_t>(g_texbytes, uint64_t(it->second->w) * it->second->h * 4);
        it = g_texcache.erase(it);
    }
    for (auto it = g_teximg.begin(); it != g_teximg.end();)   // nothing but this map holds it any more
        it = it->second.first.use_count() <= 1 ? g_teximg.erase(it) : std::next(it);
}

/* Record the batches drawn into `rg` at `scale`; colour and depth end up
   readable by shaders and transfers (SHADER_READ_ONLY_OPTIMAL). */
/* Shadow-map mode for RenderGpu: every batch's object -> clip matrix becomes
   object -> world (the scene camera's inverse) -> light (lvp, orthographic, w = 1),
   into an S x S target whose depth grows toward the light; blended, colour-masked,
   reflected (mirror) and secondary character passes do not cast. */
struct ShadowMode { bool on = false; float lvp[4][4]; } g_shadow_mode;
Vulkan::Program* g_shadow;
const uint32_t kShadow[] = {
#include "shadow.comp.inc"
};
const float kShadowZo = 8388608.0f, kShadowZs = 8388608.0f * 0.98f;
Vulkan::Program* g_outline;
const uint32_t kOutline[] = {
#include "outline.comp.inc"
};
/* The mouse's picking: the object id under the pointer, read back a few frames later. */
struct PickRead { Vulkan::BufferHandle buf; Vulkan::Fence fence; };
std::vector<PickRead> g_picks;
/* live-record split ([debug] gpu_prof): where the command recording's CPU time goes (#4: 10 ms a
   frame on one Windows machine, 1.5 ms here) */
enum { RecGs, RecPassBufs, RecSx, Rec1x, RecImages, RecComp, RecShadow, RecFx, RecMv, RecPick, RecParts };
const char* kRecName[RecParts] = {"gs-frame", "pass-buffers", "scene-Sx", "scene-1x", "images", "composite", "shadow",
                                  "effects", "motion", "mouse"};
uint64_t g_rec_ns[RecParts], g_rec_n;
std::vector<Vulkan::BufferHandle> g_pick_pool;   // 4-byte read-back buffers, reused

/* The GS blend (A - B) * C + D (A/B/D: 0 Cs, 1 Cd, 2 zero; C the source alpha or FIX,
   which the fragment stage outputs as its alpha) as a Vulkan blend, src * Cs op dst * Cd.
   False for the forms a fixed-function blend cannot express (Cs * (1 + a) - Cd * a ...). */
bool BlendOf(uint32_t A, uint32_t B, uint32_t D, VkBlendFactor* sf, VkBlendFactor* df, VkBlendOp* op) {
    constexpr VkBlendFactor Z = VK_BLEND_FACTOR_ZERO, O = VK_BLEND_FACTOR_ONE, SA = VK_BLEND_FACTOR_SRC_ALPHA,
                            ISA = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    constexpr VkBlendOp ADD = VK_BLEND_OP_ADD, SUB = VK_BLEND_OP_SUBTRACT, RSUB = VK_BLEND_OP_REVERSE_SUBTRACT;
    auto set = [&](VkBlendFactor s, VkBlendFactor d, VkBlendOp o) { *sf = s; *df = d; *op = o; return true; };
    if (A == 3 || B == 3 || D == 3) return false;
    if (A == B) return D == 0 ? set(O, Z, ADD) : D == 1 ? set(Z, O, ADD) : set(Z, Z, ADD);     // D
    if (A == 0 && B == 1) return D == 1 ? set(SA, ISA, ADD) : D == 2 ? set(SA, SA, SUB) : false;   // (Cs - Cd) a + D
    if (A == 0 && B == 2) return D == 1 ? set(SA, O, ADD) : D == 2 ? set(SA, Z, ADD) : false;      // Cs a + D
    if (A == 1 && B == 0)                                                                          // (Cd - Cs) a + D
        return D == 0 ? set(ISA, SA, ADD) : D == 2 ? set(SA, SA, RSUB)
                      : set(SA, O, RSUB);   // + Cd: approximated as Cd - Cs a (as before)
    if (A == 1 && B == 2) return D == 0 ? set(O, SA, ADD) : D == 2 ? set(Z, SA, ADD) : false;      // Cd a + D
    if (A == 2 && B == 0) return D == 1 ? set(SA, O, RSUB) : D == 0 ? set(ISA, Z, ADD) : set(Z, Z, ADD);   // D - Cs a
    if (A == 2 && B == 1) return D == 1 ? set(Z, ISA, ADD) : D == 0 ? set(O, SA, SUB) : set(Z, Z, ADD);    // D - Cd a
    return false;
}

/* Render targets reused across frames.  RenderGpu used to create its four attachments for every
   pass of every frame; drivers give attachments dedicated allocations, and under Windows each one
   is a kernel allocation of zeroed memory: at native scale 4 with SSAA that was hundreds of MB a
   frame and most of the 5-9 ms "scene-Sx" + "shadow" record time on an RTX 4070 Ti (#4).  An image
   goes back into use 4 frame-context advances after its last use: Granite has waited for that
   frame's fence by then (3 frames in flight, 4 headless).  Advances paraLLEl-GS makes on its own
   are not counted, which only delays reuse. */
uint64_t g_frame_epoch = 8;
struct PoolImage { Vulkan::ImageHandle img; uint64_t used; };
std::map<std::tuple<uint32_t, uint32_t, VkFormat, VkImageUsageFlags>, std::vector<PoolImage>> g_rt_pool;
/* While there are pictures between the game's, both kinds use the same ones, one picture after the other: each begins with a barrier
   against everything before it. */
struct OnePool {
    struct Have { std::vector<Vulkan::ImageHandle> img; size_t used = 0; uint64_t last = 0; };
    std::map<std::tuple<uint32_t, uint32_t, VkFormat, VkImageUsageFlags>, Have> all;
    bool on = false;
    void Begin(Vulkan::CommandBuffer& cmd) {
        cmd.barrier(VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_WRITE_BIT, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,
                    VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT);
        on = true;
        for (auto& h : all) h.second.used = 0;
    }
    Vulkan::ImageHandle Next(const Vulkan::ImageCreateInfo& ci) {
        Have& h = all[{ci.width, ci.height, ci.format, ci.usage}];
        h.last = g_frame_epoch;
        if (h.used == h.img.size()) h.img.push_back(g_dev->create_image(ci));
        return h.img[h.used++];
    }
    void Trim() {   // another size since, or no such pictures any more
        for (auto it = all.begin(); it != all.end();) it = g_frame_epoch > it->second.last + 240 ? all.erase(it) : std::next(it);
    }
} g_one_pool;
Vulkan::ImageHandle PooledTarget(const Vulkan::ImageCreateInfo& ci) {
    if (g_one_pool.on) return g_one_pool.Next(ci);
    static const bool on = !(xsgcfg::CStr("debug.rt_pool") && *xsgcfg::CStr("debug.rt_pool") && !std::atoi(xsgcfg::CStr("debug.rt_pool")));
    if (!on) return g_dev->create_image(ci);   // [debug] rt_pool = 0: a new image every pass (the old way)
    auto& v = g_rt_pool[{ci.width, ci.height, ci.format, ci.usage}];
    for (PoolImage& p : v)
        if (g_frame_epoch >= p.used + 4) { p.used = g_frame_epoch; return p.img; }
    if (v.size() >= 16) return g_dev->create_image(ci);   // frames recorded with no advance (minimized): not kept
    v.push_back({g_dev->create_image(ci), g_frame_epoch});
    return v.back().img;
}
void TrimPool() {   // sizes not used for a while (a resolution change) give their memory back
    g_one_pool.Trim();
    for (auto it = g_rt_pool.begin(); it != g_rt_pool.end();) {
        auto& v = it->second;
        v.erase(std::remove_if(v.begin(), v.end(), [](const PoolImage& p) { return g_frame_epoch > p.used + 240; }), v.end());
        it = v.empty() ? g_rt_pool.erase(it) : std::next(it);
    }
}

GpuState MakeGpuState(const State& s) {
    GpuState g = {};
    for (int k = 0; k < 3; ++k) g.fogcol[k] = float(Bits(s.fogcol, 8 * k, 8));
    g.fogcol[3] = float(Bits(s.alpha, 32, 8));
    const bool tme = Bits(s.prim, 4, 1), fge = Bits(s.prim, 5, 1);
    g.mode[0] = int(Bits(s.tex0, 35, 2) | Bits(s.tex0, 34, 1) << 2 | uint32_t(tme) << 3 | uint32_t(fge) << 4);
    g.mode[1] = int(Bits(s.test, 0, 1) | Bits(s.test, 1, 3) << 1 | Bits(s.test, 12, 2) << 4 | Bits(s.test, 16, 3) << 6);
    g.mode[2] = int(Bits(s.test, 4, 8));
    VkBlendFactor sf, df;
    VkBlendOp op;
    if (Bits(s.prim, 6, 1)) {
        g.mode[3] = int(Bits(s.alpha, 4, 2));
        if (BlendOf(Bits(s.alpha, 0, 2), Bits(s.alpha, 2, 2), Bits(s.alpha, 6, 2), &sf, &df, &op) && sf == VK_BLEND_FACTOR_SRC_ALPHA &&
            (df == VK_BLEND_FACTOR_ONE || df == VK_BLEND_FACTOR_ZERO))
            g.mode[3] |= 4;
        if (Bits(s.alpha, 4, 2) != 1 && BlendOf(Bits(s.alpha, 0, 2), Bits(s.alpha, 2, 2), Bits(s.alpha, 6, 2), &sf, &df, &op))
            g.mode[3] |= Bits(s.zbuf, 32, 1) ? 8 | 16 : 16;
    }
    // Addressing and filtering are done in the shader, the GS way (CLAMP, TEX1.MMAG).
    g.wrap[0] = int(Bits(s.clamp, 0, 2));
    g.wrap[1] = int(Bits(s.clamp, 2, 2));
    g.wrap[2] = int(Bits(s.tex1, 5, 1));
    g.wrap[3] = int(std::min(10u, Bits(s.tex0, 26, 4)) | std::min(10u, Bits(s.tex0, 30, 4)) << 4);
    for (int k = 0; k < 4; ++k) g.region[k] = int(Bits(s.clamp, 4 + 10 * k, 10));
    return g;
}

/* The casters of a frame, drawn from the light: the characters (set 2) only; the scenery's own shading is baked into
   its textures, and a room's ceiling would otherwise shadow everything under it. */
struct ShadowDraws {
    std::vector<Row> rows;
    std::vector<Cmd> cmds;
    std::vector<Run> runs;
    std::vector<xsgskin::Const> skins;
    std::vector<int32_t> old;
};
bool Casts(const FbFrame& f, const Run& r) {
    const State& s = f.states[r.state];
    return r.kind == kSkin && s.cam && !Bits(s.prim, 6, 1) && Bits(s.frame, 32, 32) != 0xffffffffu;
}
bool Casts(const FbFrame& f, const Row& w) { return !(w.obj >> 16 & 3) && !(f.skins[w.consts].cfg[3] & 2); }   // no mirror image
void MakeShadowDraws(const FbFrame& f, const Region& rg, ShadowDraws& sd) {
    sd.rows.clear();
    sd.cmds.clear();
    sd.runs.clear();
    sd.skins.clear();
    sd.old.clear();
    const float scale[4] = {float(rg.w) * 0.5f, float(rg.h) * 0.5f, kShadowZs, 0.0f};
    const float offset[4] = {float(rg.w) * 0.5f, float(rg.h) * 0.5f, kShadowZo, 0.0f};
    for (const Run& r : f.runs) {
        if (!Casts(f, r)) continue;
        const uint32_t first = uint32_t(sd.rows.size());
        uint32_t from = ~0u;
        for (uint32_t k = r.first; k < r.first + r.n; ++k) {
            Row w = f.rows[k];
            if (!Casts(f, w)) continue;
            if (w.consts != from) {
                from = w.consts;
                sd.skins.push_back(f.skins[from]);
                float a[4][4], m[4][4];
                Mul4(sd.skins.back().m, f.states[r.state].cam->inv, a);
                Mul4(a, g_shadow_mode.lvp, m);
                xsgskin::ShadowConst(sd.skins.back(), m, scale, offset);
            }
            w.consts = uint32_t(sd.skins.size() - 1);
            Cmd q = f.cmds[k];
            q.c = uint32_t(sd.rows.size());
            sd.rows.push_back(w);
            sd.cmds.push_back(q);
            if (f.mid) sd.old.push_back(f.mid->old[k] > kLoneB ? f.mid->old[k] : kNoOld);
        }
        if (sd.rows.size() > first) sd.runs.push_back({r.state, first, uint32_t(sd.rows.size()) - first, r.kind});
    }
}

void MakeTextures(Vulkan::CommandBuffer& cmd, const FbFrame& f);
/* What a run's draws do with the targets, beside the shaders.  Dynamic state where the device has it (CMakeLists.txt):
   two-pass characters change it with every batch, and a pipeline bound for each took longer than everything else. */
struct Fixed {
    bool blend = false, zwrite = false;
    VkBlendFactor sf = VK_BLEND_FACTOR_ONE, df = VK_BLEND_FACTOR_ZERO;
    VkBlendOp op = VK_BLEND_OP_ADD;
    VkCompareOp zcmp = VK_COMPARE_OP_ALWAYS;
    uint32_t mask = 0;   // four bits per target
};
struct FixedState {
    Vulkan::CommandBuffer& cmd;
    const VolkDeviceTable& vk;
    const uint32_t targets;
    const bool dynamic;
    Fixed now;
    bool first = true;
    FixedState(Vulkan::CommandBuffer& c, uint32_t n)
        : cmd(c), vk(g_dev->get_device_table()), targets(n),
          dynamic([] {
              const auto& e = g_dev->get_device_features().xsg_dynamic3_features;
              return e.extendedDynamicState3ColorBlendEnable && e.extendedDynamicState3ColorBlendEquation && e.extendedDynamicState3ColorWriteMask;
          }()) {
        if (dynamic) cmd.set_xsg_dynamic(true);
        else cmd.set_depth_test(true, true);
    }
    void Set(const Fixed& f) {
        if (!dynamic) {
            cmd.set_blend_enable(f.blend);
            if (f.blend) {
                cmd.set_blend_factors(f.sf, f.df);
                cmd.set_blend_op(f.op);
            }
            cmd.set_depth_test(true, f.zwrite);
            cmd.set_depth_compare(f.zcmp);
            cmd.set_color_write_mask(f.mask);
            return;
        }
        const VkCommandBuffer cb = cmd.get_command_buffer();
        if (first) vk.vkCmdSetDepthTestEnable(cb, VK_TRUE);
        if (first || f.zwrite != now.zwrite) vk.vkCmdSetDepthWriteEnable(cb, f.zwrite);
        if (first || f.zcmp != now.zcmp) vk.vkCmdSetDepthCompareOp(cb, f.zcmp);
        if (first || f.blend != now.blend) {
            const VkBool32 on[3] = {f.blend, f.blend, f.blend};
            vk.vkCmdSetColorBlendEnableEXT(cb, 0, targets, on);
        }
        const bool eq = f.blend && (f.sf != now.sf || f.df != now.df || f.op != now.op);
        if (first || eq) {
            const VkColorBlendEquationEXT e = {f.sf, f.df, f.op, f.sf, f.df, f.op};
            const VkColorBlendEquationEXT all[3] = {e, e, e};
            vk.vkCmdSetColorBlendEquationEXT(cb, 0, targets, all);
        }
        if (first || f.mask != now.mask) {
            const VkColorComponentFlags m[3] = {f.mask & 15, f.mask >> 4 & 15, f.mask >> 8 & 15};
            vk.vkCmdSetColorWriteMaskEXT(cb, 0, targets, m);
        }
        const Fixed was = now;
        now = f;
        if (!f.blend && !first) now.sf = was.sf, now.df = was.df, now.op = was.op;   // (the equation set last)
        first = false;
    }
};

/* What the draws of a frame read, in one buffer: nothing is bound between the draws of a run, and a run is one call. */
struct DrawData {
    enum { Rows, States, Geos, Skins, Cmds, Olds, Parts };
    Vulkan::BufferHandle buf;   // null: it could not be mapped
    VkDeviceSize at[Parts] = {}, size[Parts] = {};
};
enum class Pass { Scene, Shadow, Late };
std::vector<Vulkan::DeferredPipelineCompile>* g_collect;   // BuildPipelines: DrawRuns puts its pipelines here and draws nothing

/* Runs of a frame's batches, inside a render pass with `targets` colour attachments. */
void DrawRuns(Vulkan::CommandBuffer& cmdr, const FbFrame& f, const Region& rg, int scale, const DrawData& data, const std::vector<Cmd>& cmds,
              const Run* begin, const Run* end, uint32_t targets, Pass kind, unsigned* odd_blend_out) {
    auto* cmd = &cmdr;
    auto& dev = *g_dev;
    const bool shadow = kind == Pass::Shadow, late = kind == Pass::Late;
    cmd->set_opaque_state();
    cmd->set_cull_mode(VK_CULL_MODE_NONE);
    FixedState fixed(*cmd, targets);
    unsigned odd_blend = 0;
    const bool draw = data.buf && xsgskin::Live(f.mark);
    const bool mid = f.mid != nullptr;
    auto bind = [&](int b, int part) { cmd->set_storage_buffer(0, b, *data.buf, data.at[part], data.size[part]); };
    if (draw) {
        bind(0, DrawData::Rows);
        bind(4, DrawData::States);
        bind(5, DrawData::Geos);
        xsgskin::Begin(*cmd, *data.buf, data.at[DrawData::Skins], data.size[DrawData::Skins], mid ? f.mid->palettes.get() : nullptr);
        if (mid) {
            bind(8, DrawData::Olds);
            cmd->set_storage_buffer(0, 9, xsgskin::Arena());
        }
        const struct { float target[4], zscale, scale, t; } pass = {
            {rg.ofx - float(rg.mx), rg.ofy, 1.0f / float(rg.W()), 1.0f / float(rg.h)}, rg.zscale, float(scale), mid ? f.mid->t : 0.0f};
        cmd->push_constants(&pass, 0, mid ? sizeof pass : offsetof(decltype(pass), t));
    }
    const VkPhysicalDeviceFeatures& feat = dev.get_device_features().enabled_features;
    const bool multi = feat.multiDrawIndirect && feat.drawIndirectFirstInstance;
    int bound = -1;                 // whose program and vertices are: 0 strips, 1 characters, 2 a sky
    const Tex* tex = nullptr;       // the texture bound
    VkRect2D scissor = {{-1, 0}, {0, 0}};
    for (const Run* at_run = begin; at_run < end && draw; ++at_run) {
        const Run& r = *at_run;
        const State* s = &f.states[r.state];
        if (r.kind == kSkin) {   // native_skin.vert, indexed triangle lists
            if (bound != 1) xsgskin::Bind(*cmd, late, mid);
            bound = 1;
        } else {
            const bool sky = s->sky && !shadow;
            if (sky) xsgsky::Bind(*cmd, *s->sky, s->cam ? s->cam->vp : nullptr, s->cam ? s->cam->inv : nullptr, f.when, scale, mid, late);
            if (bound != 0 || sky) {
                if (!sky) cmd->set_program(mid ? late ? g_mid_strip_late : g_mid_strip : late ? g_strip_late : g_prog);
                cmd->set_vertex_binding(0, xsgskin::Arena(), 0, sizeof(GpuNativeVertex));
                cmd->set_vertex_attrib(0, 0, VK_FORMAT_R32G32B32A32_SFLOAT, offsetof(GpuNativeVertex, p));
                cmd->set_vertex_attrib(1, 0, VK_FORMAT_R32G32B32A32_SFLOAT, offsetof(GpuNativeVertex, c));
                cmd->set_vertex_attrib(2, 0, VK_FORMAT_R32_SFLOAT, offsetof(GpuNativeVertex, t));
                cmd->set_vertex_attrib(3, 0, VK_FORMAT_R32G32B32_SFLOAT, offsetof(GpuNativeVertex, pad));
            }
            bound = sky ? 2 : 0;
            cmd->set_primitive_topology(r.kind == kList ? VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST : VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP);
        }
        // ALPHA: (A - B) * C >> 7 + D; A/B/D 0 Cs 1 Cd 2 zero, C 0 As 1 Ad 2 FIX.
        const uint32_t A = Bits(s->alpha, 0, 2), B = Bits(s->alpha, 2, 2), C = Bits(s->alpha, 4, 2), D = Bits(s->alpha, 6, 2);
        Fixed fx;
        if (Bits(s->prim, 6, 1)) {
            if (C != 1 && BlendOf(A, B, D, &fx.sf, &fx.df, &fx.op)) fx.blend = true;
            else odd_blend += r.n;
        }
        const bool blended = fx.blend;
        // Depth: ZTE/ZTST from TEST, ZMSK from ZBUF.
        const bool zte = Bits(s->test, 16, 1);
        const uint32_t ztst = Bits(s->test, 17, 2);
        const bool zmsk = Bits(s->zbuf, 32, 1);
        fx.zwrite = shadow || !zmsk;
        fx.zcmp = shadow ? VK_COMPARE_OP_GREATER_OR_EQUAL
                : !zte || ztst == 1 ? VK_COMPARE_OP_ALWAYS : ztst == 0 ? VK_COMPARE_OP_NEVER
                : ztst == 2 ? VK_COMPARE_OP_GREATER_OR_EQUAL : VK_COMPARE_OP_GREATER;
        if (shadow) fx.blend = false;
        // Motion vectors: written by opaque draws that write colour (translucent layers keep what is under them).
        // object ids (the mouse's picking and outlines): with the motion vectors, opaque draws only
        // FRAME.FBMSK per channel (a channel whose 8 bits are all masked is not written): the
        // stealth suit's alpha-only mark pass (FBMSK 0x00ffffff) wrote its colour over the
        // character, which then vanished in MC_ELS01 (#3).  Motion and ids only with colour.
        const uint32_t fmsk = Bits(s->frame, 32, 32);
        const uint32_t cmask = ((fmsk & 0xffu) != 0xffu ? 1u : 0u) | ((fmsk >> 8 & 0xffu) != 0xffu ? 2u : 0u) |
                               ((fmsk >> 16 & 0xffu) != 0xffu ? 4u : 0u) | ((fmsk >> 24 & 0xffu) != 0xffu ? 8u : 0u);
        const bool rgbw = (cmask & 7) != 0;
        fx.mask = cmask | (rgbw && !blended ? 0x10 | 0x300 : 0);
        // (the composite's alpha is the GS's: a blend leaves it, and so does a batch that would leave a part of it)
        if (late && (blended || fmsk >> 24)) fx.mask &= ~8u;
        fixed.Set(fx);
        // Texture.
        if (s->tex.get() != tex) {
            tex = s->tex.get();
            auto it = g_teximg.find(tex);
            if (it == g_teximg.end()) {
                auto ti = Vulkan::ImageCreateInfo::immutable_2d_image(s->tex->w, s->tex->h, VK_FORMAT_R8G8B8A8_UNORM);
                Vulkan::ImageInitialData init = {s->tex->px.data(), 0, 0};
                it = g_teximg.emplace(tex, std::make_pair(s->tex, dev.create_image(ti, &init))).first;
                std::vector<uint32_t>().swap(s->tex->px);   // the image has them (hundreds of MB of copies in the field)
            }
            cmd->set_texture(0, 1, it->second.second->get_view(), Vulkan::StockSampler::NearestClamp);
        }
        // GS scissor, in this target's pixels.
        const int sx0 = int(Bits(s->scissor, 0, 11)), sx1 = int(Bits(s->scissor, 16, 11));
        const int sy0 = int(Bits(s->scissor, 32, 11)), sy1 = int(Bits(s->scissor, 48, 11));
        VkRect2D sc;
        sc.offset = {(sx0 + int(rg.mx)) * scale, sy0 * scale};
        sc.extent = {uint32_t(std::max(0, std::min(sx1 + 1, int(rg.w)) - sx0) * scale),
                     uint32_t(std::max(0, std::min(sy1 + 1, int(rg.h)) - sy0) * scale)};
        // widescreen: the full-width frame scissor opens onto the side bands too
        if (rg.mx && sx0 == 0 && sx1 + 1 >= int(rg.w)) {
            sc.offset.x = 0;
            sc.extent.width = rg.W() * scale;
        }
        if (shadow) sc = {{0, 0}, {rg.w, rg.h}};
        if (std::memcmp(&sc, &scissor, sizeof sc)) cmd->set_scissor(sc);
        scissor = sc;
        if (g_collect) {
            g_collect->emplace_back();
            cmd->extract_pipeline_state(g_collect->back());
            continue;
        }
        const VkDeviceSize at = data.at[DrawData::Cmds] + VkDeviceSize(r.first) * sizeof(Cmd);
        if (!multi)   // (no desktop GPU of the last ten years)
            for (uint32_t k = r.first; k < r.first + r.n; ++k) {
                const Cmd& q = cmds[k];
                if (r.kind == kSkin) cmd->draw_indexed(q.n, 1, q.a, int32_t(q.b), q.c);
                else cmd->draw(q.n, 1, q.a, q.b);
            }
        else if (r.kind == kSkin) cmd->draw_indexed_indirect(*data.buf, at, r.n, sizeof(Cmd));
        else cmd->draw_indirect(*data.buf, at, r.n, sizeof(Cmd));
    }
    if (fixed.dynamic) cmd->set_xsg_dynamic(false);
    if (odd_blend_out) *odd_blend_out = odd_blend;
}

/* split: without the batches that come after deferred effects (DrawLate), for which data_out gets the draws' buffer. */
GpuTarget RenderGpu(Vulkan::CommandBuffer& cmdr, const FbFrame& f, const Region& rg, int scale,
                    unsigned* odd_blend_out, bool split = false, DrawData* data_out = nullptr) {
    GpuTarget t;
    t.w = rg.W() * scale;
    t.h = rg.h * scale;
    auto& dev = *g_dev;
    auto* cmd = &cmdr;
    MakeTextures(*cmd, f);
    auto ci = Vulkan::ImageCreateInfo::render_target(t.w, t.h, VK_FORMAT_R8G8B8A8_UNORM);
    ci.usage |= VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
    ci.initial_layout = VK_IMAGE_LAYOUT_UNDEFINED;
    t.color = PooledTarget(ci);
    auto di = Vulkan::ImageCreateInfo::render_target(t.w, t.h, VK_FORMAT_D32_SFLOAT);
    di.usage |= VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
    di.initial_layout = VK_IMAGE_LAYOUT_UNDEFINED;
    t.depth = PooledTarget(di);
    if (xsgskin::MvWanted()) {
        auto mi = Vulkan::ImageCreateInfo::render_target(t.w, t.h, VK_FORMAT_R16G16_SFLOAT);
        mi.usage |= VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
        mi.initial_layout = VK_IMAGE_LAYOUT_UNDEFINED;
        t.mv = PooledTarget(mi);
    }
    auto ii = Vulkan::ImageCreateInfo::render_target(t.w, t.h, VK_FORMAT_R16_UNORM);
    ii.usage |= VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
    ii.initial_layout = VK_IMAGE_LAYOUT_UNDEFINED;
    t.id = PooledTarget(ii);
    cmd->image_barrier(*t.id, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                       VK_PIPELINE_STAGE_2_NONE, 0, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                       VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT);
    if (t.mv)
        cmd->image_barrier(*t.mv, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                           VK_PIPELINE_STAGE_2_NONE, 0, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                           VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT);
    auto& color = t.color;
    auto& depth = t.depth;
    const uint64_t pb_t0 = xsgprof::g_on ? xsgprof::Now() : 0;
    const bool shadow = g_shadow_mode.on;
    static ShadowDraws sd;
    if (shadow) MakeShadowDraws(f, rg, sd);
    const std::vector<Row>& rows = shadow ? sd.rows : f.rows;
    const std::vector<Cmd>& cmds = shadow ? sd.cmds : f.cmds;
    const std::vector<Run>& runs = shadow ? sd.runs : f.runs;
    const std::vector<xsgskin::Const>& skins = shadow ? sd.skins : f.skins;
    static std::vector<GpuState> gst;
    gst.clear();
    for (const State& s : f.states) gst.push_back(MakeGpuState(s));
    const VkDeviceSize align = std::max<VkDeviceSize>(256, dev.get_gpu_properties().limits.minStorageBufferOffsetAlignment);
    static const std::vector<int32_t> none;
    const std::vector<int32_t>& old = !f.mid ? none : shadow ? sd.old : f.mid->old;
    const struct { const void* p; VkDeviceSize n; } part[DrawData::Parts] = {{rows.data(), rows.size() * sizeof(Row)},
        {gst.data(), gst.size() * sizeof(GpuState)}, {f.geos.data(), f.geos.size() * sizeof(Geo)},
        {skins.data(), skins.size() * sizeof(xsgskin::Const)}, {cmds.data(), cmds.size() * sizeof(Cmd)}, {old.data(), old.size() * 4}};
    DrawData data;
    VkDeviceSize total = 0;
    for (int k = 0; k < DrawData::Parts; ++k) {
        data.at[k] = total;
        data.size[k] = std::max<VkDeviceSize>(part[k].n, 16);
        total += (data.size[k] + align - 1) / align * align;
    }
    Vulkan::BufferCreateInfo ubi = {};
    ubi.domain = StreamDomain(dev, true);
    ubi.size = total;
    ubi.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT;
    data.buf = dev.create_buffer(ubi);
    uint8_t* const umap = data.buf ? static_cast<uint8_t*>(dev.map_host_buffer(*data.buf, Vulkan::MEMORY_ACCESS_WRITE_BIT)) : nullptr;
    if (umap) {
        for (int k = 0; k < DrawData::Parts; ++k)
            if (part[k].n) std::memcpy(umap + data.at[k], part[k].p, size_t(part[k].n));
        dev.unmap_host_buffer(*data.buf, Vulkan::MEMORY_ACCESS_WRITE_BIT);
    } else {
        // a buffer Granite could only place in unmappable memory: draw nothing rather than draw garbage (#4)
        Log("vsync %u: a per-pass buffer could not be mapped; native draws skipped", g_last_vsync);
        data.buf.reset();
    }
    if (xsgprof::g_on) g_rec_ns[RecPassBufs] += xsgprof::Now() - pb_t0;   // part of scene-Sx / scene-1x

    cmd->image_barrier(*color, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                       VK_PIPELINE_STAGE_2_NONE, 0, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                       VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT);
    cmd->image_barrier(*depth, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
                       VK_PIPELINE_STAGE_2_NONE, 0, VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT,
                       VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT);
    Vulkan::RenderPassInfo rp;
    rp.num_color_attachments = t.mv ? 3 : 2;
    rp.color_attachments[0] = &color->get_view();
    rp.color_attachments[1] = &t.id->get_view();
    if (t.mv) rp.color_attachments[2] = &t.mv->get_view();
    rp.depth_stencil = &depth->get_view();
    rp.clear_attachments = t.mv ? 7 : 3;
    rp.store_attachments = rp.clear_attachments;
    rp.op_flags = Vulkan::RENDER_PASS_OP_CLEAR_DEPTH_STENCIL_BIT | Vulkan::RENDER_PASS_OP_STORE_DEPTH_STENCIL_BIT;
    rp.clear_depth_stencil.depth = 0.0f;
    cmd->begin_render_pass(rp);
    DrawRuns(cmdr, f, rg, scale, data, cmds, runs.data(), runs.data() + runs.size(), rp.num_color_attachments,
             shadow ? Pass::Shadow : Pass::Scene, odd_blend_out);
    if (!split && !shadow && !f.late.empty())
        DrawRuns(cmdr, f, rg, scale, data, cmds, f.late.data(), f.late.data() + f.late.size(), rp.num_color_attachments, Pass::Scene, nullptr);
    if (data_out) *data_out = data;
    cmd->end_render_pass();
    cmd->image_barrier(*t.id, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                       VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                       VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_2_COPY_BIT,
                       VK_ACCESS_2_SHADER_SAMPLED_READ_BIT | VK_ACCESS_2_TRANSFER_READ_BIT);
    if (t.mv)
        cmd->image_barrier(*t.mv, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                           VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                           VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_2_COPY_BIT,
                           VK_ACCESS_2_SHADER_SAMPLED_READ_BIT | VK_ACCESS_2_TRANSFER_READ_BIT);
    cmd->image_barrier(*color, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                       VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                       VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_2_COPY_BIT,
                       VK_ACCESS_2_SHADER_SAMPLED_READ_BIT | VK_ACCESS_2_TRANSFER_READ_BIT);
    cmd->image_barrier(*depth, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                       VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT, VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
                       VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_2_COPY_BIT,
                       VK_ACCESS_2_SHADER_SAMPLED_READ_BIT | VK_ACCESS_2_TRANSFER_READ_BIT);
    return t;
}

/* Copy an RGBA8 / D32 image (SHADER_READ_ONLY_OPTIMAL) to the host; waits. */
template <typename T>
std::vector<T> Readback(Vulkan::Image& img, VkImageAspectFlags aspect, VkImageLayout layout) {
    auto& dev = *g_dev;
    const uint32_t w = img.get_width(), h = img.get_height();
    Vulkan::BufferCreateInfo bi = {};
    bi.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT;
    bi.domain = Vulkan::BufferDomain::CachedHost;
    bi.size = VkDeviceSize(w) * h * 4;
    auto buf = dev.create_buffer(bi);
    auto cmd = dev.request_command_buffer();
    const VkImageLayout xfer = img.get_layout(VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
    cmd->image_barrier(img, layout, xfer, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,
                       VK_ACCESS_2_MEMORY_WRITE_BIT, VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_READ_BIT);
    cmd->copy_image_to_buffer(*buf, img, 0, {}, {w, h, 1}, 0, 0, {aspect, 0, 0, 1});
    cmd->image_barrier(img, xfer, layout, VK_PIPELINE_STAGE_2_COPY_BIT, 0,
                       VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_READ_BIT);
    cmd->barrier(VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_HOST_BIT,
                 VK_ACCESS_HOST_READ_BIT);
    Vulkan::Fence fence;
    dev.submit(cmd, &fence);
    fence->wait();
    std::vector<T> out(size_t(w) * h);
    std::memcpy(out.data(), dev.map_host_buffer(*buf, Vulkan::MEMORY_ACCESS_READ_BIT), out.size() * 4);
    return out;
}

Target Render(const FbFrame& f, const Region& rg, int scale) {
    auto cmd = g_dev->request_command_buffer();
    unsigned odd = 0;
    GpuTarget g = RenderGpu(*cmd, f, rg, scale, &odd);
    g_dev->submit(cmd);
    Target t;
    t.w = g.w;
    t.h = g.h;
    t.color = Readback<uint32_t>(*g.color, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    t.depth = Readback<float>(*g.depth, VK_IMAGE_ASPECT_DEPTH_BIT, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    Log("  %ux: %zu batches drawn (%u with an unsupported blend drawn opaque)", unsigned(scale), f.rows.size(), odd);
    return t;
}

void WritePng(const std::string& path, uint32_t w, uint32_t h, const std::vector<uint32_t>& rgba) {
    std::vector<uint8_t> rgb(size_t(w) * h * 3);
    for (size_t i = 0; i < size_t(w) * h; ++i) {
        rgb[i * 3] = uint8_t(rgba[i]);
        rgb[i * 3 + 1] = uint8_t(rgba[i] >> 8);
        rgb[i * 3 + 2] = uint8_t(rgba[i] >> 16);
    }
    stbi_write_png(path.c_str(), int(w), int(h), 3, rgb.data(), int(w * 3));
}

int ChanDiff(uint32_t a, uint32_t b) {
    int m = 0;
    for (int k = 0; k < 24; k += 8) m = std::max(m, std::abs(int((a >> k) & 255) - int((b >> k) & 255)));
    return m;
}

/* The frame buffer on display (DISPFB of the enabled read circuit). */
uint32_t DisplayFbp(ParallelGS::GSInterface& gs) {
    const auto& priv = gs.get_priv_register_state();
    auto P = [&](uint32_t off) { return priv.qwords_lo[(off >> 4) * 2]; };
    const uint64_t pmode = P(0x00);
    const int circ = (pmode & 1) ? 1 : (pmode & 2) ? 2 : 1;
    uint64_t dispfb = P(circ == 1 ? 0x70 : 0x90), display = P(circ == 1 ? 0x80 : 0xA0);
    if (circ == 1 && dispfb == 0 && display == 0) dispfb = P(0x90);
    return uint32_t(dispfb & 0x1ff);
}

/* The native batches of the displayed buffer (empty when it has none). */
uint32_t g_good_vsync = 0;   // the last vsync whose composite had no unreplayable post effect

/* Whether the displayed GS frame (512x448 CT32 from FBP) is mostly one colour that is not black:
   at least 75 % of a sample of its pixels within 12 per channel of the most common (coarse)
   colour. The gray left on screen during an event reload is a slight gradient, plus the radar. */
bool FlatFrame(ParallelGS::GSInterface& gs, uint32_t fbp) {
    gs.flush();
    const uint8_t* vram = static_cast<const uint8_t*>(gs.map_vram_read(0, 4u << 20));
    const size_t off = size_t(fbp) * 8192, words = 512 * 448;
    if (!vram || off + words * 4 > (4u << 20)) return false;
    const uint32_t* w = reinterpret_cast<const uint32_t*>(vram + off);
    std::unordered_map<uint32_t, uint32_t> count;
    uint32_t n = 0, best = 0, best_v = 0;
    for (size_t i = 0; i < words; i += 61, ++n) {
        const uint32_t v = w[i] & 0xf0f0f0, c = ++count[v];
        if (c > best) { best = c; best_v = v; }
    }
    const int r0 = int(best_v & 0xff) + 8, g0 = int((best_v >> 8) & 0xff) + 8, b0 = int((best_v >> 16) & 0xff) + 8;
    if (r0 + g0 + b0 < 64) return false;   // black: a fade, not a held scene
    uint32_t near = 0;
    for (size_t i = 0; i < words; i += 61) {
        const uint32_t v = w[i];
        const int r = int(v & 0xff), g = int((v >> 8) & 0xff), b = int((v >> 16) & 0xff);
        near += std::abs(r - r0) <= 12 && std::abs(g - g0) <= 12 && std::abs(b - b0) <= 12;
    }
    return near * 4 >= n * 3;
}

/* The frame on display, if native batches were drawn into it. */
FbFrame* DisplayList(ParallelGS::GSInterface& gs, uint32_t* fbp_out) {
    uint32_t fbp = DisplayFbp(gs);
    if (auto c = g_fb_copy.find(fbp); c != g_fb_copy.end() && g_vsyncs - c->second.vsync <= 4) {
        auto own = g_fb.find(fbp);   // its own recent batches win (it is drawn into again)
        if (own == g_fb.end() || own->second.states.empty() || g_vsyncs - own->second.vsync > 4) fbp = c->second.src;
    }
    *fbp_out = fbp;
    auto it = g_fb.find(fbp);
    // A frame more than a few vsyncs old is stale (the game stopped drawing 3D into it).
    if (it == g_fb.end() || it->second.states.empty() || g_vsyncs - it->second.vsync > 4) return nullptr;
    return &it->second;
}

/* The picture on display is the last of its scene: where one goes on, the next is drawn by the time this one is seen. */
bool SceneEnds(ParallelGS::GSInterface& gs) {
    uint32_t fbp;
    const FbFrame* const list = DisplayList(gs, &fbp);
    return list && std::none_of(g_fb.begin(), g_fb.end(), [&](const auto& f) { return !f.second.states.empty() && int32_t(f.second.vsync - list->vsync) > 0; });
}

xsgfx::Surface Surf(const Region& rg) { return {rg.fbp, rg.fbw, rg.fpsm, rg.zbp, rg.zpsm, rg.w, rg.h}; }

/* GPU timestamps of the live passes, read once Granite has resolved them. */
std::deque<std::array<Vulkan::QueryPoolHandle, 4>> g_ts;
/* "post" split on the GPU: composite, shadow, effects replay, PMODE, motion+mouse */
enum { PostComp, PostShadow, PostFx, PostPmode, PostMv, PostParts };
const char* kPostName[PostParts] = {"composite", "shadow", "effects", "pmode", "motion+mouse"};
std::deque<std::array<Vulkan::QueryPoolHandle, PostParts + 1>> g_pts;
double g_post_ms[PostParts];
uint64_t g_post_n;
void ProfGpu() {
    const double tick = double(g_dev->get_gpu_properties().limits.timestampPeriod) * 1e-6;
    while (!g_ts.empty() && g_ts.front()[3]->is_signalled()) {
        auto& t = g_ts.front();
        double ms[3];
        for (int k = 0; k < 3; ++k) {
            ms[k] = double(t[k + 1]->get_timestamp_ticks() - t[k]->get_timestamp_ticks()) * tick;
            xsgprof::g_gpu_ms[k] += ms[k];
        }
        if (ms[0] + ms[1] + ms[2] > 8.0)
            Log("[prof] vsync %u: slow live pass on the GPU: Sx %.1f, 1x %.1f, post %.1f ms", g_last_vsync, ms[0], ms[1], ms[2]);
        xsgprof::g_gpu_n++;
        g_ts.pop_front();
    }
    while (g_ts.size() > 64) g_ts.pop_front();
    while (!g_pts.empty() && g_pts.front()[PostParts]->is_signalled()) {
        auto& t = g_pts.front();
        for (int k = 0; k < PostParts; ++k)
            g_post_ms[k] += double(t[k + 1]->get_timestamp_ticks() - t[k]->get_timestamp_ticks()) * tick;
        g_post_n++;
        g_pts.pop_front();
    }
    while (g_pts.size() > 64) g_pts.pop_front();
}

/* Shadows: the key light (the brightest of a character's three lights, taken from
   object to world space), an orthographic shadow map fitted around the characters,
   rendered from the same batches (RenderGpu in shadow mode), then shadow.comp. */
void ShadowPass(Vulkan::CommandBuffer& cmd, const FbFrame& f, const Region& rg,
                const Vulkan::Image& depth, const Vulkan::Image& ids, const Vulkan::Image& out, const Vulkan::Image& czimg, int strength) {
    float L[3] = {0, 0, 0};
    bool have_light = false;
    std::vector<std::array<float, 3>> pos;
    std::shared_ptr<const Camera> cam;
    for (const Run& run : f.runs)
      for (uint32_t k = run.first; k < run.first + run.n; ++k) {
        const State& s = f.states[run.state];
        if (run.kind != kSkin || !s.cam) break;
        if (!Casts(f, f.rows[k])) continue;
        const xsgskin::Const& b = f.skins[f.rows[k].consts];
        float w[4][4];
        Mul4(b.m, s.cam->inv, w);
        pos.push_back({w[3][0], w[3][1], w[3][2]});
        cam = s.cam;
        if (have_light) continue;
        int best = -1;
        float bl = 0;
        for (int k = 0; k < 3; ++k) {
            const float l = b.lcol[k][0] + b.lcol[k][1] + b.lcol[k][2];
            const float n2 = b.lmat[0][k] * b.lmat[0][k] + b.lmat[1][k] * b.lmat[1][k] + b.lmat[2][k] * b.lmat[2][k];
            if (l > bl && n2 > 1e-8f) { bl = l; best = k; }
        }
        if (best < 0) continue;
        const float lo[3] = {b.lmat[0][best], b.lmat[1][best], b.lmat[2][best]};
        for (int c = 0; c < 3; ++c) L[c] = lo[0] * w[0][c] + lo[1] * w[1][c] + lo[2] * w[2][c];
        const float n = std::sqrt(L[0] * L[0] + L[1] * L[1] + L[2] * L[2]);
        if (n > 1e-6f && std::isfinite(n)) {
            for (float& v : L) v /= n;
            have_light = true;
        }
      }
    if (!have_light || pos.empty() || !cam) return;
    double cx = 0, cy = 0, cz = 0;
    for (auto& q : pos) { cx += q[0]; cy += q[1]; cz += q[2]; }
    const int nc = int(pos.size());
    const float c[3] = {float(cx / nc), float(cy / nc), float(cz / nc)};
    // One light for the whole scene.  Every character carries its own light set (the
    // player party and the enemies differ), so taking any one batch's light made the
    // shadow direction depend on which character came first.  The shadow light is the
    // world's vertical (the game's key lights are overhead) leaned by shadow_angle toward
    // a fixed world azimuth (shadow_azimuth): a sun that does not move between camera
    // cuts or characters.
    {
        const float up = L[1] >= 0 ? 1.0f : -1.0f;
        const double ang = std::max(0, std::min(85, xsgcfg::GetInt("renderer.shadow_angle"))) * 3.14159265 / 180.0;
        const double az = xsgcfg::GetInt("renderer.shadow_azimuth") * 3.14159265 / 180.0;
        L[0] = float(std::sin(ang) * std::cos(az));
        L[1] = float(up * std::cos(ang));
        L[2] = float(std::sin(ang) * std::sin(az));
    }
    float R = 0;
    for (auto& q : pos)
        R = std::max(R, std::sqrt((q[0] - c[0]) * (q[0] - c[0]) + (q[1] - c[1]) * (q[1] - c[1]) + (q[2] - c[2]) * (q[2] - c[2])));
    R += float(std::max(1, xsgcfg::GetInt("debug.shadow_margin"))) * 0.1f;
    // the light's basis: r = up x L, u = L x r
    float up[3] = {0, 1, 0};
    if (std::fabs(L[1]) > 0.95f) { up[0] = 1; up[1] = 0; }
    float r[3] = {up[1] * L[2] - up[2] * L[1], up[2] * L[0] - up[0] * L[2], up[0] * L[1] - up[1] * L[0]};
    const float rn = std::sqrt(r[0] * r[0] + r[1] * r[1] + r[2] * r[2]);
    for (float& v : r) v /= rn;
    const float u[3] = {L[1] * r[2] - L[2] * r[1], L[2] * r[0] - L[0] * r[2], L[0] * r[1] - L[1] * r[0]};
    ShadowMode& sm = g_shadow_mode;
    for (int k = 0; k < 3; ++k) {
        sm.lvp[k][0] = r[k] / R;
        sm.lvp[k][1] = u[k] / R;
        sm.lvp[k][2] = L[k] / (2.0f * R);
        sm.lvp[k][3] = 0;
    }
    sm.lvp[3][0] = -(c[0] * r[0] + c[1] * r[1] + c[2] * r[2]) / R;
    sm.lvp[3][1] = -(c[0] * u[0] + c[1] * u[1] + c[2] * u[2]) / R;
    sm.lvp[3][2] = -(c[0] * L[0] + c[1] * L[1] + c[2] * L[2]) / (2.0f * R);
    sm.lvp[3][3] = 1;
    const uint32_t S = 2048;
    Region srg = rg;
    srg.w = S;
    srg.h = S;
    srg.ofx = 0;
    srg.ofy = 0;
    srg.mx = 0;
    srg.zscale = 1.0f / 16777216.0f;
    sm.on = true;
    GpuTarget st = RenderGpu(cmd, f, srg, 1, nullptr);
    sm.on = false;
    static uint32_t logn;
    if (logn++ % 600 == 0)
        Log("shadows: light (%.2f %.2f %.2f), %d characters, centre (%.2f %.2f %.2f) radius %.2f", L[0], L[1], L[2], nc,
            c[0], c[1], c[2], R);
    cmd.set_program(g_shadow);
    cmd.set_texture(0, 0, depth.get_view(), Vulkan::StockSampler::NearestClamp);
    cmd.set_texture(0, 1, st.depth->get_view(), Vulkan::StockSampler::NearestClamp);
    cmd.set_storage_texture(0, 2, out.get_view());
    cmd.set_storage_texture(0, 4, czimg.get_view());
    cmd.set_texture(0, 5, ids.get_view(), Vulkan::StockSampler::NearestClamp);
    struct {
        float inv[4][4], lvp[4][4], cscale[4], coffset[4], origin[2], zmul, strength;
        int32_t w, h, s, size;
        float bias, pad_[3];
    } pc = {};
    std::memcpy(pc.inv, cam->inv, 64);
    std::memcpy(pc.lvp, sm.lvp, 64);
    std::memcpy(pc.cscale, cam->scale, 16);
    std::memcpy(pc.coffset, cam->offset, 16);
    pc.origin[0] = rg.ofx - float(rg.mx);
    pc.origin[1] = rg.ofy;
    pc.zmul = 1.0f / rg.zscale;
    pc.strength = std::min(100, strength) * 0.01f;
    pc.w = int32_t(rg.W());
    pc.h = int32_t(rg.h);
    pc.s = g_scale;
    pc.size = int32_t(S);
    pc.bias = std::max(1, xsgcfg::GetInt("debug.shadow_bias")) * 1e-5f;
    std::memcpy(cmd.allocate_constant_data(0, 3, sizeof pc), &pc, sizeof pc);
    cmd.dispatch((rg.W() * g_scale + 7) / 8, (rg.h * g_scale + 7) / 8, 1);
    cmd.barrier(VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT,
                VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_2_COPY_BIT,
                VK_ACCESS_2_SHADER_STORAGE_READ_BIT | VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT | VK_ACCESS_2_TRANSFER_READ_BIT);
}

/* Batches that come after deferred effects, k-th to last of f.late, over the composite `color` with the effects so far.  scene:
   the batches before (SHADER_READ_ONLY_OPTIMAL, as RenderGpu leaves it), whose depth and object ids go on.  z, kind: composite.comp's. */
void DrawLate(Vulkan::CommandBuffer& cmd, const FbFrame& f, const Region& rg, const DrawData& data, size_t k, size_t last,
              const Vulkan::Image& color, const GpuTarget& scene, const Vulkan::Image& z, const Vulkan::Image& kind) {
    constexpr auto Compute = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, Output = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;
    constexpr auto Tests = VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT;
    constexpr auto Read = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    cmd.barrier(Compute, VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT | Output,
                VK_ACCESS_2_SHADER_STORAGE_READ_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT);
    cmd.image_barrier(*scene.depth, Read, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL, Compute, 0, Tests,
                      VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT);
    cmd.image_barrier(*scene.id, Read, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, Compute, 0, Output,
                      VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT);
    Vulkan::RenderPassInfo rp;
    rp.num_color_attachments = 2;
    rp.color_attachments[0] = &color.get_view();
    rp.color_attachments[1] = &scene.id->get_view();
    rp.load_attachments = rp.store_attachments = 3;
    rp.depth_stencil = &scene.depth->get_view();
    rp.op_flags = Vulkan::RENDER_PASS_OP_LOAD_DEPTH_STENCIL_BIT | Vulkan::RENDER_PASS_OP_STORE_DEPTH_STENCIL_BIT;
    cmd.begin_render_pass(rp);
    cmd.set_storage_texture(0, 6, z.get_view());
    cmd.set_storage_texture(0, 7, kind.get_view());
    DrawRuns(cmd, f, rg, int(color.get_height() / rg.h), data, f.cmds, f.late.data() + k, f.late.data() + last, 2, Pass::Late, nullptr);
    cmd.end_render_pass();
    cmd.image_barrier(*scene.depth, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL, Read, Tests, VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
                      Compute, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
    cmd.image_barrier(*scene.id, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, Read, Output, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                      Compute | VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT | VK_ACCESS_2_TRANSFER_READ_BIT);
    cmd.barrier(Output, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT, Compute | VK_PIPELINE_STAGE_2_COPY_BIT,
                VK_ACCESS_2_SHADER_STORAGE_READ_BIT | VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT | VK_ACCESS_2_TRANSFER_READ_BIT);
    cmd.barrier(VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, 0, Compute, 0);   // (z and kind were read there)
    if (g_collect) return;
    cmd.set_program(g_late_z);
    cmd.set_texture(0, 0, scene.depth->get_view(), Vulkan::StockSampler::NearestClamp);
    cmd.set_storage_texture(0, 1, z.get_view());
    cmd.set_storage_texture(0, 2, kind.get_view());
    const float zmul = 1.0f / rg.zscale;
    cmd.push_constants(&zmul, 0, sizeof zmul);
    cmd.dispatch((color.get_width() + 7) / 8, (color.get_height() + 7) / 8, 1);
    cmd.barrier(Compute, VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT, Compute, VK_ACCESS_2_SHADER_STORAGE_READ_BIT | VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT);
}

/* The textures of these batches that a GS drew into (render targets the scene samples), from its memory now. */
void GsTextures(Vulkan::CommandBuffer& cmd, FbFrame& f, ParallelGS::GSInterface& gs) {
    struct Made { std::shared_ptr<Tex> t; uint32_t vsync; };
    static std::map<std::tuple<uint64_t, uint64_t, const void*>, Made> made;   // kept: the same few, frame after frame
    bool flushed = false;
    for (State& s : f.states) {
        if (!s.vram_tex) continue;
        const uint64_t t0 = RegionTex0(s.tex0, s.clamp);
        Made& m = made[{t0, s.texa, s.clut.get()}];
        if (!m.t) m = {std::make_shared<Tex>(), g_vsyncs - 1};
        if (m.vsync != g_vsyncs) {
            m.vsync = g_vsyncs;
            if (!flushed) gs.flush();
            flushed = true;
            uint32_t clut[256] = {};
            if (s.clut) ClutColours(s.tex0, s.texa, s.clut->data(), clut);
            auto& img = g_teximg[m.t.get()];
            img.first = m.t;
            xsgfx::DecodeTexture(cmd, gs.get_vram_buffer(), t0, s.texa, clut, img.second);
        }
        s.tex = m.t;
    }
    for (auto it = made.begin(); it != made.end();) it = g_vsyncs - it->second.vsync > 120 ? made.erase(it) : std::next(it);
}

uint64_t g_late_n[3];   // live composites with native batches after deferred effects, those batches, the places they are drawn in

/* What a composite starts from beside its draws: the GS's part of the picture (xsgfx::Planes) and its effects.  A game picture's are
   those of the frame buffer as it is now; an in-between one's come from the two pictures around it. */
struct Source {
    const Vulkan::Buffer* planes = nullptr;
    bool own = true;
    bool replay = false;                              // the frame has a post phase that can be redone
    ParallelGS::GSInterface* gs = nullptr;
    const Vulkan::Buffer* older = nullptr;            // in between: the older picture's part, and
    const xsgfx::Kept* fx = nullptr;                  // the effects as they are then
};
struct Composite { Vulkan::ImageHandle out, z; GpuTarget scene; };
/* [debug] gpu_prof: when the parts of a live composite were done, on the CPU and on the GPU. */
struct Marks {
    uint64_t rec_t = 0;
    Vulkan::QueryPoolHandle ts[4];
    std::array<Vulkan::QueryPoolHandle, PostParts + 1> pts;
    void Rec(int part) {
        const uint64_t n = xsgprof::Now();
        g_rec_ns[part] += n - rec_t;
        rec_t = n;
    }
};

/* The draws at scale g_scale, with the GS's part, shadows, effects and the circuits' blend: the picture but for the mouse's outlines. */
Composite Compose(Vulkan::CommandBuffer& cmdr, const FbFrame& f, const Region& rg, const Source& src, Marks* marks) {
    auto* cmd = &cmdr;
    auto& dev = *g_dev;
    const bool own = src.own, mid = f.mid != nullptr;
    auto rec = [&](int part) { if (marks) marks->Rec(part); };
    auto stamp = [&](Vulkan::QueryPoolHandle& to) { to = cmd->write_timestamp(VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT); };
    auto pmark = [&](int i) { if (marks) stamp(marks->pts[i]); };
    // The 1x render only feeds the colour rule; with the exact ownership plane only Sx is drawn.
    const bool overlay = src.fx ? xsgfx::Overlay(*src.fx) : xsgfx::Overlay(rg.fbp);
    const bool late = own && !f.late.empty() && overlay;
    DrawData draws;
    GpuTarget ns = RenderGpu(*cmd, f, rg, g_scale, nullptr, late, &draws);
    rec(RecSx);
    if (marks) stamp(marks->ts[1]);
    GpuTarget n1 = own ? ns : g_scale > 1 ? RenderGpu(*cmd, f, rg, 1, nullptr) : ns;
    rec(Rec1x);
    if (marks) stamp(marks->ts[2]);
    auto oi = Vulkan::ImageCreateInfo::immutable_2d_image(ns.w, ns.h, VK_FORMAT_R8G8B8A8_UNORM);
    oi.usage = VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
    oi.initial_layout = VK_IMAGE_LAYOUT_UNDEFINED;
    oi.usage |= VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    oi.layout = Vulkan::ImageLayout::General;   // storage, copies and the present blit all use GENERAL
    if (late) oi.usage |= VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
    auto out = mid ? PooledTarget(oi) : dev.create_image(oi);
    auto zi = Vulkan::ImageCreateInfo::immutable_2d_image(ns.w, ns.h, VK_FORMAT_R32_UINT);
    zi.usage = VK_IMAGE_USAGE_STORAGE_BIT;
    zi.initial_layout = VK_IMAGE_LAYOUT_UNDEFINED;
    zi.layout = Vulkan::ImageLayout::General;
    auto zimg = g_one_pool.on ? PooledTarget(zi) : dev.create_image(zi);
    Vulkan::ImageHandle kind;   // what a sample is to the late batches (composite.comp)
    if (late) kind = PooledTarget(zi);
    rec(RecImages);
    cmd->image_barrier(*out, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_2_NONE, 0,
                       VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT);
    cmd->image_barrier(*zimg, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_2_NONE, 0,
                       VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT);
    if (late) {
        cmd->image_barrier(*kind, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_2_NONE, 0,
                           VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT);
        cmd->set_storage_texture(0, 8, kind->get_view());
    }
    cmd->set_program(mid ? late ? g_mid_comp_late : g_mid_comp : late ? g_comp_late : g_comp);
    cmd->set_texture(0, 0, ns.color->get_view(), Vulkan::StockSampler::NearestClamp);
    cmd->set_texture(0, 1, ns.depth->get_view(), Vulkan::StockSampler::NearestClamp);
    cmd->set_storage_buffer(0, 4, *src.planes);
    cmd->set_storage_texture(0, 5, out->get_view());
    cmd->set_storage_texture(0, 6, zimg->get_view());
    if (mid) {
        cmd->set_storage_buffer(0, 7, *src.older);
        const struct { int32_t w, h, s, mx; float zmul, t; } pc = {int32_t(rg.w), int32_t(rg.h), g_scale, int32_t(rg.mx), 1.0f / rg.zscale, f.mid->t};
        cmd->push_constants(&pc, 0, sizeof pc);
    } else {
        cmd->set_texture(0, 2, n1.color->get_view(), Vulkan::StockSampler::NearestClamp);
        cmd->set_texture(0, 3, n1.depth->get_view(), Vulkan::StockSampler::NearestClamp);
        const struct { int32_t w, h, s, thr; float zmul; int32_t own, mx; } pc = {int32_t(rg.w), int32_t(rg.h), g_scale, g_thr,
                                                                                 1.0f / rg.zscale, own ? 1 : 0, int32_t(rg.mx)};
        cmd->push_constants(&pc, 0, sizeof pc);
    }
    pmark(0);
    cmd->dispatch((ns.w + 7) / 8, (ns.h + 7) / 8, 1);
    cmd->barrier(VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT,
                 VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_2_COPY_BIT,
                 VK_ACCESS_2_SHADER_STORAGE_READ_BIT | VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT | VK_ACCESS_2_TRANSFER_READ_BIT);
    rec(RecComp);
    pmark(1);
    // Shadows from the key light ([renderer] shadows): shadow map + receiver, before the effects.
    if (const int strength = xsgcfg::GetInt("renderer.shadows"); strength > 0 && g_shadow)
        ShadowPass(*cmd, f, rg, *ns.depth, *ns.id, *out, *zimg, strength);
    rec(RecShadow);
    pmark(2);
    // Effects after the scenery (native_fx.cpp), then the PMODE circuit blend, at scale g_scale.
    auto replay = [&](const xsgfx::Late* l) {
        if (src.fx) xsgfx::Replay(*cmd, *src.fx, g_scale, rg.w, rg.h, *out, *zimg, rg.mx, l);
        else xsgfx::Replay(*cmd, rg.fbp, g_scale, rg.w, rg.h, *out, *zimg, rg.mx, l);
    };
    if (late) {
        xsgfx::Late l{*kind, {}, [&](size_t k) {
            const size_t end = k + 1 < f.places.size() ? f.places[k + 1].run : f.late.size();
            DrawLate(*cmd, f, rg, draws, f.places[k].run, end, *out, ns, *zimg, *kind);
        }};
        for (const FbFrame::Place& p : f.places) l.at.push_back(p.effects);
        if (!mid) {
            g_late_n[0]++;
            for (const Run& r : f.late) g_late_n[1] += r.n;
            g_late_n[2] += l.at.size();
        }
        replay(&l);
    } else if (src.replay || overlay) {
        replay(nullptr);
    }
    pmark(3);
    if (src.fx) xsgfx::Pmode(*cmd, *src.fx, g_scale, rg.W(), rg.h, *out, *zimg);
    else xsgfx::Pmode(*cmd, *src.gs, g_scale, rg.W(), rg.h, *out, *zimg);
    pmark(4);
    rec(RecFx);
    cmd->barrier(VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT,
                 VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_STORAGE_READ_BIT | VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT);
    return {out, zimg, ns};
}

/* After a game picture's composite: which of the GS's pixels in `planes` it drew over something native (owner 2), so that they stay
   where they are in the pictures between; under the others it may be anywhere by then. */
void TellApart(Vulkan::CommandBuffer& cmd, const Vulkan::Image& depth, const Vulkan::Buffer& planes, const Region& rg) {
    cmd.set_program(g_mid_class);
    cmd.set_texture(0, 1, depth.get_view(), Vulkan::StockSampler::NearestClamp);
    cmd.set_storage_buffer(0, 4, planes);
    const struct { int32_t w, h, s, mx; float zmul, t; } pc = {int32_t(rg.w), int32_t(rg.h), g_scale, int32_t(rg.mx), 1.0f / rg.zscale, 0};
    cmd.push_constants(&pc, 0, sizeof pc);
    cmd.dispatch((rg.w + 7) / 8, (rg.h + 7) / 8, 1);
    cmd.barrier(VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
                VK_ACCESS_2_SHADER_STORAGE_READ_BIT);
}

/* The mouse on a game picture (port/docs/MOUSE.md): the objects to be outlined, and where the pointer is. */
struct Pointed {
    int sel = 0, hov = 0, x = 0, y = 0;
    uint32_t hmask[8] = {};
    bool on = false, any = false;                     // it is on the picture; there are objects it may be over
};
Pointed PointedNow(const Region& rg) {
    Pointed p;
    xsgui::PointerOutlineIds(&p.sel, &p.hov);
    xsgui::PointerHoverable(p.hmask);
    for (uint32_t w : p.hmask) p.any |= w != 0;
    // the pointer may lie in the widescreen margins (rg.mx columns either side of the GS frame)
    p.on = xsgui::PointerGame(&p.x, &p.y) && p.x >= -int(rg.mx) && p.y >= 0 && p.x < int(rg.w + rg.mx) && p.y < int(rg.h);
    return p;
}
/* Outlines around the hovered and the selected object, over a finished picture. */
void Outline(Vulkan::CommandBuffer& cmd, const Pointed& p, const Region& rg, const Vulkan::Image& id, const Vulkan::Image& out) {
    if (!(p.sel || p.hov || (p.any && p.on)) || !g_outline) return;
    cmd.barrier(VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT,
                VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_STORAGE_READ_BIT | VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT);
    cmd.set_program(g_outline);
    cmd.set_texture(0, 0, id.get_view(), Vulkan::StockSampler::NearestClamp);
    cmd.set_storage_texture(0, 1, out.get_view());
    // the hovered object is found by the shader itself at the pointer's pixel (no read-back
    // delay), among the actors the game allows; the game's own choice (hov) otherwise.
    // Colours: the menu's kWarn (244,196,98) selected, kCyan (118,214,255) hovered; no pulse
    struct { int32_t a[4]; float cs[4], ch[4]; int32_t ptr[4]; uint32_t hm[8]; } op = {
        {p.sel, p.hov, std::max(2, g_scale), 0},
        {0.957f, 0.769f, 0.384f, 0.90f},
        {0.463f, 0.839f, 1.0f, 0.85f},
        {p.on ? (p.x + int(rg.mx)) * g_scale + g_scale / 2 : -1, p.on ? p.y * g_scale + g_scale / 2 : -1, 0, 0}, {}};
    std::memcpy(op.hm, p.hmask, sizeof op.hm);
    cmd.push_constants(&op, 0, sizeof op);
    cmd.dispatch((out.get_width() + 7) / 8, (out.get_height() + 7) / 8, 1);
}
Pointed g_pointed;                                    // as of the last vsync (g_keep)
/* Held where both threads would use the same: the targets, the textures' images, what the passes keep from one time to the next. */
std::mutex g_draw_lock;
}  // namespace

/* A game picture as it was put together, for those between it and the next. */
struct Picture {
    uint32_t vsync = 0;                               // the vblank it came up at
    uint32_t made = 0;                                // xsg_frame when it was drawn
    bool whole = false;                               // all of it could be drawn, and can be again: else only `img`
    FbFrame f;
    Region rg = {};
    Vulkan::BufferHandle planes;
    std::shared_ptr<const xsgfx::Kept> fx;
    Vulkan::ImageHandle img;                          // as shown; null: the GS's own
};
namespace {
std::shared_ptr<Picture> g_made;                      // the last one Live put together (g_keep)
std::shared_ptr<Picture> g_last_picture;              // the one on display

/* Live path: draw the displayed buffer's native batches at 1x and g_scale and
   composite them over the paraLLEl-GS frame on the GPU (composite.comp). */
void Live(ParallelGS::GSInterface& gs) {
    uint32_t fbp;
    static uint32_t last_fbp = ~0u, last_gen = ~0u;
    // A picture the game has made of earlier ones, without a scene of its own (a pause, a fade-out, a battle's opening), or one
    // that is still on display long after it was drawn.
    uint32_t w, h, mx;
    if (auto still = xsgfx::Still(gs, DisplayFbp(gs), g_scale, g_shape_mx, &w, &h, &mx)) {
        if (still.get() == g_live_img.get()) return;
        g_live_img = g_hold_img = std::move(still);
        g_live_w = g_hold_w = w;
        g_live_h = g_hold_h = h;
        g_live_mx = g_hold_mx = mx;
        g_good_vsync = g_last_vsync;
        last_fbp = ~0u;
        return;
    }
    FbFrame* const list = DisplayList(gs, &fbp);
    if (!list) {
        // A field frame with no native batches whose GS frame is one flat colour (the clear
        // colour, plus the radar): the game stopped drawing 3D but did not clear (an event
        // item pickup reloading the scene). On a PS2 the last scene stays on screen; here
        // the GS frame never had it, so it showed solid gray (#3). Keep the last composite.
        if (g_hold_img && g_last_vsync - g_good_vsync < 180 && FlatFrame(gs, fbp)) {
            g_live_img = g_hold_img;
            g_live_w = g_hold_w;
            g_live_h = g_hold_h;
            g_live_mx = g_hold_mx;
            return;
        }
        g_live_img.reset();
        {   // why: the buffer on display has no (recent) batches; which buffers have them (once per change)
            const auto& priv = gs.get_priv_register_state();
            char b[384];
            int n = std::snprintf(b, sizeof b, "display fbp %u (PMODE %#llx); batches:", fbp,
                                  (unsigned long long)priv.qwords_lo[0]);
            for (const auto& [f, fb] : g_fb)
                if (!fb.states.empty() && g_vsyncs - fb.vsync < 60 && n < int(sizeof b) - 32)
                    n += std::snprintf(b + n, sizeof b - n, " fbp %u (%zu, %u vsyncs ago)", f, fb.rows.size(), g_vsyncs - fb.vsync);
            static std::string last;
            std::string key(b);
            for (char& ch : key) if (ch >= '0' && ch <= '9') ch = '#';   // the same situation, other counts
            if (key != last && std::strstr(b, "ago)")) { last = key; Log("vsync %u: no composite: %s", g_last_vsync, b); }
        }
        return;
    }
    // At 30 fps the same frame is on display for two vsyncs: keep its composite.
    const uint32_t gen = list->vsync;
    if (g_live_img && fbp == last_fbp && gen == last_gen) return;
    last_fbp = fbp;
    last_gen = gen;
    Region rg = MakeRegion(list->states[0]);
    if (rg.w < rg.fbw * 64)   // the first of two views side by side (ov12, two players): the picture is both
        for (const State& s : list->states)
            if (Bits(s.scissor, 0, 11) == rg.w && Bits(s.frame, 0, 9) == rg.fbp) {
                rg.w = std::min(Bits(s.scissor, 16, 11) + 1, rg.fbw * 64);
                break;
            }
    rg.mx = WideMargin(list->states[0], rg);
    // A post-processed frame the replay cannot redo: the paraLLEl-GS frame (1x).
    // The GS frame lacks what the native batches draw (the 3D scene), so it is no
    // fallback: hold the last good composite for up to three seconds (a battle's
    // opening transition reads the frame back, and its frames between may have no
    // native batches at all), then composite over the GS frame as it is.
    const char* why = "";
    xsgfx::Post post = xsgfx::PostState(fbp, &why);
    uint32_t& good_vsync = g_good_vsync;
    bool good = true;
    if (post == xsgfx::Post::Unsupported) {
        static std::string last_why;
        /* Holding stands in for a transition that rewrites the frame (a transfer into it, a
           battle's opening); for any other effect the native scene is still being drawn, and a
           held frame froze the picture while the game went on (ev2490, 1.2 s, #3): bridge a few
           vsyncs, then draw the scene without the effect. */
        const uint32_t max_hold = std::strstr(why, "transfer into the frame") ? 180 : 6;
        const bool hold = g_hold_img && g_last_vsync - good_vsync < max_hold;
        if (last_why != why) {
            Log("vsync %u: post effect not replayable (%s; started by %s): %s", g_last_vsync, why,
                xsgfx::PostTrigger(fbp), hold ? "holding the last frame" : "drawn without it");
            last_why = why;
        }
        if (hold) {
            g_live_img = g_hold_img;
            g_live_w = g_hold_w;
            g_live_h = g_hold_h;
            g_live_mx = g_hold_mx;
            xsgfx::Made(fbp, gs, g_hold_img, g_scale, g_hold_w, g_hold_h, g_hold_mx);
            return;
        }
        post = xsgfx::Post::None;
        good = false;
    } else {
        good_vsync = g_last_vsync;
    }
    const uint64_t prof_rec0 = xsgprof::g_on ? xsgprof::Now() : 0;
    Marks at;
    Marks* const marks = xsgprof::g_on ? &at : nullptr;
    at.rec_t = prof_rec0;
    auto rec = [&](int part) { if (marks) marks->Rec(part); };
    auto& dev = *g_dev;
    auto cmd = dev.request_command_buffer();
    if (marks) at.ts[0] = cmd->write_timestamp(VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT);
    // The GS frame (without the deferred effects, which are replayed below), and the textures a GS drew.
    Vulkan::BufferHandle gsb;
    const bool own = xsgfx::Planes(*cmd, Surf(rg), gs, &gsb, g_keep);
    GsTextures(*cmd, *list, gs);
    rec(RecGs);
    Source src;
    src.planes = gsb.get();
    src.own = own;
    src.replay = post == xsgfx::Post::Replay;
    src.gs = &gs;
    if (g_keep) g_one_pool.Begin(*cmd);
    Composite done = Compose(*cmd, *list, rg, src, marks);
    g_one_pool.on = false;
    Vulkan::ImageHandle& out = done.out;
    GpuTarget& ns = done.scene;
    if (g_keep) {
        g_made = std::make_shared<Picture>();
        g_made->whole = own && list->ids.size() == list->rows.size();
        g_made->made = g_last_vsync - 1 - (g_vsyncs - list->vsync);
        g_made->img = out;
        g_made->rg = rg;
        if (g_made->whole) {
            g_made->f = *list;
            g_made->planes = gsb;
            g_made->fx = xsgfx::Keep(fbp, gs);
            TellApart(*cmd, *ns.depth, *gsb, rg);
        }
    }
    // Motion vectors last, so they see the final composite (+ XSG_GPU_MV_VIEW).
    if (ns.mv)
        xsgskin::ResolveMv(*cmd, *out, *ns.color, *ns.depth, ns.mv, *gsb, g_scale, 1.0f / rg.zscale, own, int(rg.w),
                           int(rg.mx));
    rec(RecMv);
    // The mouse (port/docs/MOUSE.md): outlines around the hovered / selected objects, and the
    // object id under the pointer (read back below, a few frames later).
    {
        const Pointed at = g_pointed = PointedNow(rg);
        static const bool mlog = std::getenv("XSG_MOUSE_LOG") != nullptr;
        if (mlog) {
            static int ls = -1, lh = -1, lo = -1;
            if (at.sel != ls || at.hov != lh || g_obj != lo)
                ls = at.sel, lh = at.hov, lo = g_obj, Log("mouse: outline %d / %d, object now %d, pointer %d,%d", at.sel, at.hov, g_obj, at.x, at.y);
        }
        Outline(*cmd, at, rg, *ns.id, *out);
        if (at.on && g_picks.size() < 8) {
            PickRead pr;
            if (!g_pick_pool.empty()) {
                pr.buf = std::move(g_pick_pool.back());
                g_pick_pool.pop_back();
            } else {
                Vulkan::BufferCreateInfo pb = {};
                pb.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT;
                pb.domain = Vulkan::BufferDomain::CachedHost;
                pb.size = 4;
                pr.buf = dev.create_buffer(pb);
            }
            // the id target is sampled above (SHADER_READ_ONLY); a copy reads it as TRANSFER_SRC
            cmd->image_barrier(*ns.id, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                               VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_2_COPY_BIT, 0,
                               VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_READ_BIT);
            const int32_t px = (at.x + int(rg.mx)) * g_scale + g_scale / 2, py = at.y * g_scale + g_scale / 2;
            cmd->copy_image_to_buffer(*pr.buf, *ns.id, 0, {px, py, 0}, {1, 1, 1}, 0, 0, {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1});
            cmd->barrier(VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_HOST_BIT,
                         VK_ACCESS_2_HOST_READ_BIT);
            g_picks.push_back(std::move(pr));
        }
    }
    cmd->image_barrier(*out, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_GENERAL,
                       VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT,
                       VK_PIPELINE_STAGE_2_BLIT_BIT | VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_READ_BIT);
    if (xsgprof::g_on) {
        rec(RecPick);
        g_rec_n++;
        at.pts[5] = cmd->write_timestamp(VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT);
        g_pts.push_back(at.pts);
        at.ts[3] = cmd->write_timestamp(VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT);
        g_ts.push_back({at.ts[0], at.ts[1], at.ts[2], at.ts[3]});
        xsgprof::g_ns[xsgprof::LiveRecord] += xsgprof::Now() - prof_rec0;
    }
    {
        xsgprof::Scope ps(xsgprof::LiveSubmit);
        if (!g_picks.empty() && !g_picks.back().fence) dev.submit(cmd, &g_picks.back().fence);
        else dev.submit(cmd);
    }
    // the oldest finished pick read: the object under the pointer
    while (!g_picks.empty() && g_picks.front().fence && g_picks.front().fence->wait_timeout(0)) {
        const uint16_t* v = static_cast<const uint16_t*>(dev.map_host_buffer(*g_picks.front().buf, Vulkan::MEMORY_ACCESS_READ_BIT));
        if (v) xsgui::PointerSetPick(int(*v) & 0x7fff);
        dev.unmap_host_buffer(*g_picks.front().buf, Vulkan::MEMORY_ACCESS_READ_BIT);
        g_pick_pool.push_back(std::move(g_picks.front().buf));
        g_picks.erase(g_picks.begin());
    }
    if (g_picks.size() >= 8) g_picks.erase(g_picks.begin());   // never finished: drop
    ProfGpu();
    g_live_img = out;
    g_live_w = rg.w;
    g_live_h = rg.h;
    g_live_mx = rg.mx;
    xsgfx::Made(fbp, gs, out, g_scale, rg.w, rg.h, rg.mx);
    if (good) {
        g_hold_img = out;
        g_hold_w = rg.w;
        g_hold_h = rg.h;
        g_hold_mx = rg.mx;
    }
    g_live_frames++;
}

}  // namespace

/* ---------------------------------------------------------------- in-between pictures ([display] frame_rate)
   NATIVE_RENDERER.md §11.  Two game pictures of one shot, and what there is at a time between them, drawn like a game picture is: the
   newer one's batches, each where it is on its way from its place in the older one, and what only the older has. */
struct Between {
    std::shared_ptr<const Picture> a, b;   // the older, the newer
    std::string cut;                       // not one shot, or it cannot be told: why nothing is drawn between them

    struct Cam {
        xsgmid::View a, b;
        xsgmid::Motion way;
        xsgmid::Mat unseen_a, unseen_b;    // clip -> world
        std::shared_ptr<Camera> now;
        xsgmid::Mat vp;                    // `now`
        const Camera *older, *newer;
        uint32_t rows = 0;                 // batches drawn with it
    };
    std::vector<Cam> cams;
    int main = -1;                         // the scene's
    /* The constants of some of the draws: where those are. */
    struct Part {
        const Geo *ga = nullptr, *gb = nullptr;
        const xsgskin::Const *sa = nullptr, *sb = nullptr;
        uint32_t at = 0;                   // in f.geos, f.skins
        int cam = -1;                      // -1: none known, the matrices are mixed as they are
        bool screen = false;               // GS vertices (kScreen)
        xsgmid::Motion way;
    };
    std::vector<Part> parts;
    std::vector<std::array<uint32_t, 2>> palettes;
    std::shared_ptr<xsgfx::Pair> fx;
    FbFrame f;
    Mid mid;
    uint32_t matched = 0, lone_a = 0, lone_b = 0;
    double turn = 0, move = 0, lens = 1;   // the scene camera's way: degrees, the world's units, how much it zooms
    double shift = 0;                      // how far the scenery goes on the screen (the middle one of its batches), in 1x pixels

    Between(std::shared_ptr<const Picture> older, std::shared_ptr<const Picture> newer, double before, int jump);
    void Set(double t, const Eye* eye = nullptr);
    Vulkan::ImageHandle Draw(double t, const Eye* eye);
    xsgfx::Seen From(bool older) const;
private:
    void Batches();
};

namespace {

/* Its scene cameras, those that are the same counted once, and which each state has (-1: none). */
void CamerasOf(const FbFrame& f, std::vector<const Camera*>& cams, std::vector<int>& of) {
    of.assign(f.states.size(), -1);
    for (size_t s = 0; s < f.states.size(); ++s) {
        const Camera* const c = f.states[s].cam.get();
        if (!c) continue;
        size_t k = 0;
        while (k < cams.size() && cams[k] != c && std::memcmp(cams[k]->vp, c->vp, sizeof c->vp)) ++k;
        if (k == cams.size()) cams.push_back(c);
        of[s] = int(k);
    }
}

}  // namespace

Between::Between(std::shared_ptr<const Picture> older, std::shared_ptr<const Picture> newer, double before, int jump)
    : a(std::move(older)), b(std::move(newer)) {
    if (jump > 0) { cut = "the camera was set anew"; return; }
    if (!a->whole || !b->whole) { cut = "a picture that cannot be drawn again"; return; }
    if (a->rg.w != b->rg.w || a->rg.h != b->rg.h || a->rg.mx != b->rg.mx || a->img->get_width() != b->img->get_width()) { cut = "another size"; return; }
    if (!xsgskin::Live(a->f.mark)) { cut = "too old"; return; }
    Batches();
    if (!cut.empty()) return;
    // A cut: the camera is suddenly elsewhere.  Fast cameras are fast in the picture before as well; one that starts as
    // fast as that shows a game picture once more, no more.
    const double most = before < 0 ? 48 : 12 + 3 * before;
    if (main >= 0) shift = std::max(shift, turn * 3.14159265358979 / 180 * cams[size_t(main)].b.fx / cams[size_t(main)].b.s * cams[size_t(main)].now->scale[0]);
    if (jump < 0 && shift > most) cut = "the camera jumps";
    if (jump < 0 && std::fabs(std::log(lens)) > 0.15) cut = "another lens";
    if (!cut.empty()) return;
    fx = xsgfx::Match(a->fx, b->fx, main < 0 ? xsgfx::Seen() : [&] {   // (a's pixels where b's camera has them)
        Set(1);
        return From(true);
    }());
    if (xsgfx::Apart(*fx)) cut = "an effect over all of one";
}

/* Everything that is to be drawn, but for where it is (Set). */
void Between::Batches() {
    const FbFrame &fa = a->f, &fb = b->f;
    std::vector<const Camera*> ca, cb;
    std::vector<int> cam_a, cam_b;     // per state
    CamerasOf(fa, ca, cam_a);
    CamerasOf(fb, cb, cam_b);
    std::vector<uint8_t> kind_a(fa.rows.size()), kind_b(fb.rows.size());
    auto kinds = [](const FbFrame& f, std::vector<uint8_t>& kind) {
        for (const auto* runs : {&f.runs, &f.late})
            for (const Run& r : *runs) std::fill_n(kind.begin() + r.first, r.n, uint8_t(r.kind));
    };
    kinds(fa, kind_a);
    kinds(fb, kind_b);

    // each camera's older self: the one with its number, which is the order they were set in
    std::vector<int> as(ca.size(), -1);   // a's cameras -> ours
    for (size_t k = 0; k < cb.size(); ++k) {
        Cam c;
        const size_t o = std::min(k, ca.size() - 1);
        if (ca.empty() || !xsgmid::Split(cb[k]->vp, &c.b) || !xsgmid::Split(ca[o]->vp, &c.a) ||
            !xsgmid::Invert(xsgmid::From(cb[k]->vp), &c.unseen_b) || !xsgmid::Invert(xsgmid::From(ca[o]->vp), &c.unseen_a)) {
            cut = "a camera that cannot be taken apart";
            return;
        }
        c.older = ca[o], c.newer = cb[k];
        c.way = xsgmid::Motion(c.a.at, c.b.at);
        c.now = std::make_shared<Camera>(*cb[k]);
        if (as[o] < 0) as[o] = int(k);
        cams.push_back(std::move(c));
    }
    for (const Row& r : fb.rows)
        if (const int c = cam_b[r.state]; c >= 0) cams[size_t(c)].rows++;
    for (size_t k = 0; k < cams.size(); ++k)
        if (main < 0 || cams[k].rows > cams[size_t(main)].rows) main = int(k);
    if (main >= 0) {
        const Cam& c = cams[size_t(main)];
        turn = c.way.Turn() * 180 / 3.14159265358979;
        move = c.way.Way();
        lens = c.b.fx / c.a.fx;
    }

    // where the constants' draws are, in the world (or in clip space, without a camera)
    using xsgmid::Mat;
    auto worlds = [&](const FbFrame& f, const std::vector<int>& cam, bool older, std::vector<Mat>& geo, std::vector<Mat>& skin, const std::vector<uint8_t>& kind) {
        std::vector<bool> g(f.geos.size()), s(f.skins.size());
        geo.resize(f.geos.size());
        skin.resize(f.skins.size());
        for (size_t k = 0; k < f.rows.size(); ++k) {
            const Row& r = f.rows[k];
            const bool sk = kind[k] == kSkin;
            auto&& done = (sk ? s : g)[r.consts];
            if (done) continue;
            done = true;
            const Mat m = xsgmid::From(sk ? f.skins[r.consts].m : f.geos[r.consts].m);
            int c = cam[r.state];
            if (c >= 0 && older) c = as[size_t(c)];
            (sk ? skin : geo)[r.consts] = c < 0 ? m : xsgmid::Mul(m, older ? cams[size_t(c)].unseen_a : cams[size_t(c)].unseen_b);
        }
    };
    std::vector<Mat> geo_a, geo_b, skin_a, skin_b;
    worlds(fa, cam_a, true, geo_a, skin_a, kind_a);
    worlds(fb, cam_b, false, geo_b, skin_b, kind_b);

    // Which batch is which: by draw key, pass and object.  Of several with the same (a row of lamps, the rings of a spell) the ones that
    // are drawn at one place belong together, so the places are paired first: those whose batches have the least way to go.
    // What cannot be told is left alone rather than sent across the screen to something else.
    struct Entry { uint64_t key; uint32_t row; };
    auto entries = [](const FbFrame& f, const std::vector<uint8_t>& kind) {
        std::vector<Entry> v(f.rows.size());
        for (uint32_t k = 0; k < v.size(); ++k)
            v[k] = {uint64_t(f.ids[k].key) << 32 | uint64_t(f.rows[k].obj & ~kCasts) << 1 | (kind[k] == kSkin), k};
        std::sort(v.begin(), v.end(), [](const Entry& x, const Entry& y) { return x.key != y.key ? x.key < y.key : x.row < y.row; });
        return v;
    };
    const std::vector<Entry> ea = entries(fa, kind_a), eb = entries(fb, kind_b);
    // where each one's first vertex is in the world (a character's: the place of all of it)
    auto points = [](const FbFrame& f, const std::vector<uint8_t>& kind, const std::vector<Mat>& geo, const std::vector<Mat>& skin) {
        std::vector<std::array<float, 3>> v(f.rows.size());
        for (size_t k = 0; k < v.size(); ++k) {
            const Mat& w = (kind[k] == kSkin ? skin : geo)[f.rows[k].consts];
            const float* p = f.ids[k].p;
            for (int c = 0; c < 3; ++c) v[k][size_t(c)] = float(w.m[0][c] * p[0] + w.m[1][c] * p[1] + w.m[2][c] * p[2] + w.m[3][c]);
        }
        return v;
    };
    const auto pa = points(fa, kind_a, geo_a, skin_a), pb = points(fb, kind_b, geo_b, skin_b);
    auto way = [&](uint32_t older, uint32_t newer) {
        double d = 0;
        for (size_t c = 0; c < 3; ++c) d += (double(pa[older][c]) - pb[newer][c]) * (double(pa[older][c]) - pb[newer][c]);
        return std::isfinite(d) ? std::sqrt(d) : 1e30;
    };
    /* fn(first and last of ea, of eb) for every key both have */
    auto each_key = [&](auto&& fn) {
        for (size_t i = 0, j = 0; i < ea.size() && j < eb.size();) {
            if (ea[i].key != eb[j].key) { ea[i].key < eb[j].key ? ++i : ++j; continue; }
            size_t i1 = i, j1 = j;
            while (i1 < ea.size() && ea[i1].key == ea[i].key) ++i1;
            while (j1 < eb.size() && eb[j1].key == ea[i].key) ++j1;
            fn(i, i1, j, j1);
            i = i1, j = j1;
        }
    };
    struct Both { double way = 0; uint32_t n = 0; };
    std::unordered_map<uint64_t, Both> places;             // kind, constants of a and of b
    auto place_of = [&](uint32_t older, uint32_t newer) {
        return uint64_t(kind_b[newer] == kSkin) << 63 | uint64_t(fa.rows[older].consts) << 32 | fb.rows[newer].consts;
    };
    constexpr size_t kMany = 1024;                         // of one key: rather by their number
    each_key([&](size_t i, size_t i1, size_t j, size_t j1) {
        if ((i1 - i == 1 && j1 - j == 1) || (i1 - i) * (j1 - j) > kMany || fb.rows[eb[j].row].obj & kScreen) return;
        for (size_t u = i; u < i1; ++u)
            for (size_t k = j; k < j1; ++k) {
                Both& b = places[place_of(ea[u].row, eb[k].row)];
                b.way += way(ea[u].row, eb[k].row);
                b.n++;
            }
    });
    std::vector<std::pair<uint64_t, Both>> by_way(places.begin(), places.end());
    for (auto& p : by_way) p.second.way /= p.second.n;
    std::sort(by_way.begin(), by_way.end(), [](const auto& x, const auto& y) {
        return x.second.way != y.second.way ? x.second.way < y.second.way : x.second.n != y.second.n ? x.second.n > y.second.n : x.first < y.first;
    });
    std::unordered_set<uint64_t> has_a, has_b, belong;
    /* Of several alike, one that is another size, or would have turned far, is rather another one. */
    auto likely = [&](bool skin, size_t older, size_t newer) {
        const Mat &x = (skin ? skin_a : geo_a)[older], &y = (skin ? skin_b : geo_b)[newer];
        for (int k = 0; k < 3; ++k) {
            const double s = std::hypot(std::hypot(x.m[k][0], x.m[k][1]), x.m[k][2]), t = std::hypot(std::hypot(y.m[k][0], y.m[k][1]), y.m[k][2]);
            if (!(s < 1.25 * t && t < 1.25 * s)) return false;
        }
        return xsgmid::Motion(x, y).Turn() < 0.7;
    };
    for (const auto& [place, both] : by_way) {
        const uint64_t a = place >> 32, b = (place >> 63) << 32 | uint32_t(place);
        const bool first = !has_a.count(a) && !has_b.count(b);
        if (both.way > 0.001 && (!first || !likely(place >> 63, a & 0x7fffffff, uint32_t(place)))) continue;   // (the same place set twice is one)
        has_a.insert(a), has_b.insert(b);
        belong.insert(place);
    }
    std::vector<int32_t> pair(fb.rows.size(), -1);
    std::vector<bool> taken(fa.rows.size());
    each_key([&](size_t i, size_t i1, size_t j, size_t j1) {
        const bool screen = fb.rows[eb[j].row].obj & kScreen;
        if ((i1 - i == 1 && j1 - j == 1) || (screen && i1 - i == j1 - j)) {
            const uint64_t place = place_of(ea[i].row, eb[j].row);
            if (!screen && has_a.count(place >> 32) && has_b.count((place >> 63) << 32 | uint32_t(place)) && !belong.count(place)) return;   // of two others
            for (size_t k = 0; k < j1 - j; ++k) pair[eb[j + k].row] = int32_t(ea[i + k].row);
            return;
        }
        if (screen) return;
        std::vector<bool> gone(i1 - i);
        const bool many = (i1 - i) * (j1 - j) > kMany;
        for (size_t k = j; k < j1; ++k)
            for (size_t u = i; u < i1; ++u)
                if (!gone[u - i] && (many ? fa.ids[ea[u].row].occ == fb.ids[eb[k].row].occ : belong.count(place_of(ea[u].row, eb[k].row)) != 0)) {
                    gone[u - i] = true;
                    pair[eb[k].row] = int32_t(ea[u].row);
                    break;
                }
    });
    auto world = [](const FbFrame& f, uint32_t k, const std::vector<uint8_t>& kind, const std::vector<Mat>& geo, const std::vector<Mat>& skin) -> const Mat& {
        return (kind[k] == kSkin ? skin : geo)[f.rows[k].consts];
    };

    // the draws
    f.states = fb.states;
    f.rows = fb.rows;
    f.cmds = fb.cmds;
    f.runs = fb.runs;
    f.late = fb.late;
    f.places = fb.places;
    f.mark = a->f.mark;
    f.mid = &mid;
    for (size_t s = 0; s < f.states.size(); ++s) if (cam_b[s] >= 0) f.states[s].cam = cams[size_t(cam_b[s])].now;
    mid.old.assign(f.rows.size(), kNoOld);
    std::unordered_map<uint64_t, uint32_t> have_part, have_palette;
    auto palette = [&](uint32_t older, uint32_t newer) {
        const auto [it, fresh] = have_palette.try_emplace(uint64_t(older) << 32 | newer, uint32_t(palettes.size()));
        if (fresh) palettes.push_back({older, newer});
        return int32_t(it->second * xsgskin::kPalette);
    };
    /* ... and their constants: from both pictures, or from the one that has them, with the other's camera (kLone) */
    auto part = [&](bool skin, int cam, int32_t oa, int32_t ob, bool screen) {
        const uint64_t key = uint64_t(uint32_t(oa + 1)) << 32 | uint64_t(skin) << 31 | uint32_t(ob + 1);
        const auto [it, fresh] = have_part.try_emplace(key, uint32_t(skin ? f.skins.size() : f.geos.size()));
        if (!fresh) return it->second;
        Part p;
        p.at = it->second;
        p.cam = cam;
        p.screen = screen;
        const std::vector<Mat>&wa = skin ? skin_a : geo_a, &wb = skin ? skin_b : geo_b;
        const Mat &x = oa >= 0 ? wa[size_t(oa)] : wb[size_t(ob)], &y = ob >= 0 ? wb[size_t(ob)] : wa[size_t(oa)];
        if (cam >= 0) p.way = xsgmid::Motion(x, y);
        const Cam* const c0 = cam >= 0 ? &cams[size_t(cam)] : nullptr;
        const Mat other = c0 ? xsgmid::Mul(y, xsgmid::From((oa < 0 ? c0->older : c0->newer)->vp)) : y;
        if (skin) {
            if (oa >= 0) p.sa = &fa.skins[size_t(oa)];
            if (ob >= 0) p.sb = &fb.skins[size_t(ob)];
            xsgskin::Const c = p.sb ? *p.sb : *p.sa;
            const uint32_t now = uint32_t(c.cfg2[3]);
            if (c.cfg[0] != 4) c.cfg2[3] = palette(p.sa ? uint32_t(p.sa->cfg2[3]) : now, now);
            xsgmid::To(other, c.pm);
            f.skins.push_back(c);
        } else {
            if (oa >= 0) p.ga = &fa.geos[size_t(oa)];
            if (ob >= 0) p.gb = &fb.geos[size_t(ob)];
            Geo g = p.gb ? *p.gb : *p.ga;
            xsgmid::To(other, g.mprev);
            if (screen && c0) std::memcpy(g.scale, c0->newer->scale, 16), std::memcpy(g.offset, c0->newer->offset, 16);
            for (int k = 0; k < 4 && screen && !c0; ++k)
                for (int i = 0; i < 4; ++i) g.m[k][i] = g.mprev[k][i] = k == i;   // (they stay where they are on the screen)
            f.geos.push_back(g);
        }
        parts.push_back(p);
        return it->second;
    };
    for (uint32_t k = 0; k < fb.rows.size(); ++k) {
        const Row& r = fb.rows[k];
        const bool skin = kind_b[k] == kSkin, screen = r.obj & kScreen;
        int32_t o = pair[k];
        const int cam = cam_b[r.state];
        if (o >= 0 && !screen && cam >= 0) {
            // rather another thing: it would have gone most of the way to the camera, and the camera did not go with it
            const Mat &x = world(fa, uint32_t(o), kind_a, geo_a, skin_a), &y = world(fb, k, kind_b, geo_b, skin_b);
            const auto& eye = cams[size_t(cam)].b.at.m[3];
            const double way = std::hypot(std::hypot(x.m[3][0] - y.m[3][0], x.m[3][1] - y.m[3][1]), x.m[3][2] - y.m[3][2]);
            const double far = std::hypot(std::hypot(eye[0] - y.m[3][0], eye[1] - y.m[3][1]), eye[2] - y.m[3][2]);
            if (way > 0.7 * far && way > 3 * move + 1) o = -1;
        }
        if (o >= 0) {
            taken[size_t(o)] = true;
            matched++;
            const Row& q = fa.rows[size_t(o)];
            // (triangles left out of a strip: its vertices are not in the same order)
            const bool same = fa.ids[size_t(o)].nvert == fb.ids[k].nvert && kind_a[size_t(o)] == kind_b[k] && (skin || screen || kind_b[k] == kStrip);
            if (same) mid.old[k] = int32_t(q.first) - int32_t(r.first);
            f.rows[k].consts = part(skin, cam, screen ? -1 : int32_t(q.consts), int32_t(r.consts), screen);
        } else {
            lone_b++;
            if (!screen && cam >= 0) mid.old[k] = kLoneB;
            f.rows[k].consts = part(skin, cam, -1, int32_t(r.consts), screen);
        }
    }
    // what only the older picture has goes to the end; among the late ones when it was one
    std::vector<int> state_of(fa.states.size(), -1);
    for (const bool late : {false, true})
        for (const Run& run : late ? fa.late : fa.runs)
            for (uint32_t k = run.first; k < run.first + run.n; ++k) {
                const Row& r = fa.rows[k];
                const int cam = cam_a[r.state] < 0 ? -1 : as[size_t(cam_a[r.state])];
                if (taken[k] || cam < 0 || r.obj & kScreen) continue;
                lone_a++;
                int& s = state_of[r.state];
                if (s < 0) {
                    s = int(f.states.size());
                    f.states.push_back(fa.states[r.state]);
                    f.states.back().cam = cams[size_t(cam)].now;
                }
                const uint32_t n = uint32_t(f.rows.size());
                f.rows.push_back({uint32_t(s), part(run.kind == kSkin, cam, int32_t(r.consts), -1, false), r.first, r.obj});
                f.cmds.push_back(fa.cmds[k]);
                (run.kind == kSkin ? f.cmds.back().c : f.cmds.back().b) = n;
                mid.old.push_back(kLoneA);
                std::vector<Run>& to = late && !f.places.empty() ? f.late : f.runs;
                if (!to.empty() && to.back().state == uint32_t(s) && to.back().kind == run.kind && to.back().first + to.back().n == n) to.back().n++;
                else to.push_back({uint32_t(s), n, 1, run.kind});
            }
    if (matched * 2 < std::min(fa.rows.size(), fb.rows.size())) cut = "other things";

    // the scenery's way over the screen, from the first vertex of its batches
    std::vector<float> ways;
    const size_t step = std::max<size_t>(1, fb.rows.size() / 1000);
    for (uint32_t k = 0; k < fb.rows.size(); k += uint32_t(step)) {
        const int32_t o = pair[k];
        if (o < 0 || cam_b[fb.rows[k].state] != main || main < 0 || fb.rows[k].obj & kScreen || (kind_b[k] == kSkin && fb.skins[fb.rows[k].consts].cfg[0] != 4)) continue;
        auto on_screen = [&](const FbFrame& f, uint32_t row, const std::vector<uint8_t>& kind, const Camera& c, float* x, float* y) {
            const auto& m = kind[row] == kSkin ? f.skins[f.rows[row].consts].m : f.geos[f.rows[row].consts].m;
            const float* p = f.ids[row].p;
            float v[4];
            for (int i = 0; i < 4; ++i) v[i] = m[0][i] * p[0] + m[1][i] * p[1] + m[2][i] * p[2] + m[3][i];
            if (!(v[3] > 1e-6f)) return false;
            *x = v[0] / v[3] * c.scale[0], *y = v[1] / v[3] * c.scale[1];
            return std::fabs(*x) < 512 && std::fabs(*y) < 448;
        };
        float x0, y0, x1, y1;
        const Cam& c = cams[size_t(main)];
        const bool was = on_screen(fa, uint32_t(o), kind_a, *c.older, &x0, &y0), is = on_screen(fb, k, kind_b, *c.newer, &x1, &y1);
        if (was || is) ways.push_back(was && is ? std::hypot(x1 - x0, y1 - y0) : 512.0f);
    }
    if (!ways.empty()) {
        std::nth_element(ways.begin(), ways.begin() + ptrdiff_t(ways.size() / 2), ways.end());
        shift = ways[ways.size() / 2];
    }
}

xsgfx::Seen Between::From(bool older) const {
    xsgfx::Seen s;
    if (main < 0) return s;
    const Cam& c = cams[size_t(main)];
    s.on = true;
    const xsgmid::Mat m = xsgmid::Mul(older ? c.unseen_a : c.unseen_b, c.vp);
    std::memcpy(s.m, m.m, sizeof s.m);
    for (int k = 0; k < 3; ++k) s.scale[k] = c.now->scale[k], s.offset[k] = c.now->offset[k];
    s.offset[0] -= b->rg.ofx;
    s.offset[1] -= b->rg.ofy;
    return s;
}

/* Everything where it is at t. */
void Between::Set(double t, const Eye* eye) {
    using xsgmid::Mix;
    mid.t = float(t);
    f.when = a->f.when + (b->f.when - a->f.when) * t;
    for (Cam& c : cams) {
        xsgmid::View v = xsgmid::Between(c.a, c.b, c.way, t);
        xsgmid::Mat inv;
        // (whatever lies between that camera and the one of the draws stays as it is in the newer picture)
        if (eye && &c == &cams[size_t(main)] && xsgmid::Invert(xsgmid::From(eye->newer), &inv)) {
            v = c.b;
            v.at = xsgmid::Mul(xsgmid::Mul(c.b.at, inv), xsgmid::From(eye->now));
            v.fx *= eye->zoom;
            v.fy *= eye->zoom;
        }
        c.vp = xsgmid::Join(v);
        xsgmid::To(c.vp, c.now->vp);
        if (xsgmid::Invert(c.vp, &inv)) xsgmid::To(inv, c.now->inv);
    }
    auto place = [&](const Part& p, const float (&x)[4][4], const float (&y)[4][4], float (&to)[4][4]) {
        if (p.cam >= 0) { xsgmid::To(xsgmid::Mul(p.way.At(t), cams[size_t(p.cam)].vp), to); return; }
        for (int k = 0; k < 4; ++k)
            for (int i = 0; i < 4; ++i) to[k][i] = Mix(x[k][i], y[k][i], t);
    };
    auto mix = [&](const float* x, const float* y, float* to, int n) { for (int k = 0; k < n; ++k) to[k] = Mix(x[k], y[k], t); };
    for (const Part& p : parts) {
        if (p.screen) {
            Geo& g = f.geos[p.at];
            if (p.cam < 0) continue;
            const Cam& c = cams[size_t(p.cam)];
            xsgmid::To(xsgmid::Mul(c.unseen_b, c.vp), g.m);
            xsgmid::To(xsgmid::Mul(c.unseen_a, c.vp), g.mprev);
        } else if (p.sa || p.sb) {
            const xsgskin::Const &x = p.sa ? *p.sa : *p.sb, &y = p.sb ? *p.sb : *p.sa;
            xsgskin::Const& c = f.skins[p.at];
            place(p, x.m, y.m, c.m);
            if (&x == &y) continue;
            mix(x.lmat[0], y.lmat[0], c.lmat[0], 12);
            mix(x.lcol[0], y.lcol[0], c.lcol[0], 16);
            mix(x.diffuse, y.diffuse, c.diffuse, 4);
            mix(x.env, y.env, c.env, 4);
            mix(x.eye, y.eye, c.eye, 4);
            mix(x.c970, y.c970, c.c970, 4);
            for (int k = 0; k < 2; ++k) c.uvo[k] = xsgmid::MixWrap(x.uvo[k], y.uvo[k], t);
            c.mirror[2] = Mix(x.mirror[2], y.mirror[2], t);
            mix(x.e1004[0], y.e1004[0], c.e1004[0], 12);
            mix(x.c1009, y.c1009, c.c1009, 4);
            mix(x.fog, y.fog, c.fog, 4);
        } else {
            const Geo &x = p.ga ? *p.ga : *p.gb, &y = p.gb ? *p.gb : *p.ga;
            Geo& g = f.geos[p.at];
            place(p, x.m, y.m, g.m);
            if (&x == &y) continue;
            mix(x.cscale, y.cscale, g.cscale, 4);
            mix(x.fog, y.fog, g.fog, 4);
            for (int k = 0; k < 2; ++k) g.uv[k] = xsgmid::MixWrap(x.uv[k], y.uv[k], t);
        }
    }
}

/* [debug] gpu_prof: what they take on the GPU. */
struct { std::deque<std::array<Vulkan::QueryPoolHandle, 2>> ts; double ms = 0; uint32_t n = 0; } g_mid_prof;

Vulkan::ImageHandle Between::Draw(double t, const Eye* eye) {
    Set(t, eye);
    const xsgfx::Kept& effects = xsgfx::At(*fx, float(t), From(true), From(false));
    std::lock_guard<std::mutex> lock(g_draw_lock);
    if (b->img->get_width() != b->rg.W() * uint32_t(g_scale) || !xsgskin::Live(a->f.mark)) return {};
    auto cmd = g_dev->request_command_buffer();
    std::array<Vulkan::QueryPoolHandle, 2> ts;
    if (xsgprof::g_on) ts[0] = cmd->write_timestamp(VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT);
    g_one_pool.Begin(*cmd);
    mid.palettes = xsgskin::Palettes(*cmd, palettes, float(t));
    Source src;
    src.planes = b->planes.get();
    src.older = a->planes.get();
    src.fx = &effects;
    src.replay = true;
    const Composite done = Compose(*cmd, f, b->rg, src, nullptr);
    Outline(*cmd, g_pointed, b->rg, *done.scene.id, *done.out);
    g_one_pool.on = false;
    cmd->image_barrier(*done.out, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_GENERAL,
                       VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT,
                       VK_PIPELINE_STAGE_2_BLIT_BIT | VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_READ_BIT);
    if (xsgprof::g_on) {
        ts[1] = cmd->write_timestamp(VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT);
        auto& p = g_mid_prof;
        p.ts.push_back(ts);
        while (!p.ts.empty() && p.ts.front()[1]->is_signalled()) {
            p.ms += double(p.ts.front()[1]->get_timestamp_ticks() - p.ts.front()[0]->get_timestamp_ticks()) *
                    double(g_dev->get_gpu_properties().limits.timestampPeriod) * 1e-6;
            p.n++;
            p.ts.pop_front();
        }
    }
    g_dev->submit(cmd);
    return done.out;
}

std::shared_ptr<Between> MakeBetween(std::shared_ptr<const Picture> older, std::shared_ptr<const Picture> newer, double before, int jump) {
    return std::make_shared<Between>(std::move(older), std::move(newer), before, jump);
}
const char* Cut(const Between& b) { return b.cut.empty() ? nullptr : b.cut.c_str(); }
double Shift(const Between& b) { return b.shift; }
Vulkan::ImageHandle DrawBetween(Between& b, double t, const Eye* eye) { return b.Draw(t, eye); }
uint32_t Made(const Picture& p) { return p.made; }
bool EyeOf(const Picture& p, float at[4][4]) {
    std::vector<const Camera*> cams;
    std::vector<int> of;
    CamerasOf(p.f, cams, of);
    std::vector<uint32_t> rows(cams.size());
    for (const Row& r : p.f.rows) if (of[r.state] >= 0) rows[size_t(of[r.state])]++;
    if (rows.empty()) return false;
    xsgmid::View v;
    if (!xsgmid::Split(cams[size_t(std::max_element(rows.begin(), rows.end()) - rows.begin())]->vp, &v)) return false;
    xsgmid::To(v.at, at);
    return true;
}
std::shared_ptr<const Picture> LastPicture() { return g_last_picture && g_last_picture->whole ? g_last_picture : nullptr; }

namespace {

/* [debug] mid_test = DIR: every other game picture left out, and made again from its neighbours; how far that is from the real one, beside
   the older neighbour shown again.  mid_shots = v,..: those as pictures (the real one, ours, the older) in DIR. */
void Leave1(const std::shared_ptr<Picture> (&p)[3]) {
    static const std::string dir = xsgcfg::Get("debug.mid_test");
    static const std::set<uint32_t> shots = [] {
        std::set<uint32_t> s;
        for (const char* q = xsgcfg::CStr("debug.mid_shots"); q && *q;) {
            char* end;
            s.insert(uint32_t(std::strtoul(q, &end, 0)));
            if (end == q) break;
            q = *end ? end + 1 : end;
        }
        return s;
    }();
    static double before = -1, half = -1;   // (twice as far apart as the pictures shown one after the other)
    {
        const Between next(p[1], p[2], half, -1);
        half = next.cut.empty() ? next.shift : -1;
        if (!next.cut.empty()) Log("pair %u..%u: %s; turn %.2f move %.2f lens %.3f shift %.1f", p[1]->vsync, p[2]->vsync, next.cut.c_str(), next.turn, next.move, next.lens, next.shift);
    }
    const auto t0 = std::chrono::steady_clock::now();
    Between w(p[0], p[2], before, -1);
    before = w.cut.empty() ? w.shift : -1;
    const auto t1 = std::chrono::steady_clock::now();
    char head[256];
    std::snprintf(head, sizeof head, "%u (%u..%u) turn %.2f move %.2f lens %.3f shift %.1f, %u batches: %u matched, %u only older, %u only newer", p[1]->vsync,
                  p[0]->vsync, p[2]->vsync, w.turn, w.move, w.lens, w.shift, unsigned(p[2]->f.rows.size()), w.matched, w.lone_a, w.lone_b);
    if (!p[1]->img) return;
    std::vector<uint32_t> ours;
    const auto real = Readback<uint32_t>(*p[1]->img, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_GENERAL);
    const auto older = p[0]->img && p[0]->img->get_width() == p[1]->img->get_width() ? Readback<uint32_t>(*p[0]->img, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_GENERAL) : real;
    double ms = 0;
    if (w.cut.empty() && w.b->img->get_width() == p[1]->img->get_width()) {
        const auto t2 = std::chrono::steady_clock::now();
        auto img = w.Draw(double(p[1]->vsync - p[0]->vsync) / (p[2]->vsync - p[0]->vsync), nullptr);
        ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t2).count();
        if (img) ours = Readback<uint32_t>(*img, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_GENERAL);
    }
    auto off = [&](const std::vector<uint32_t>& x, double* mean, double* bad) {
        uint64_t sum = 0, n = 0;
        for (size_t i = 0; i < real.size(); ++i) {
            int most = 0;
            for (int c = 0; c < 24; c += 8) {
                const int d = std::abs(int(x[i] >> c & 255) - int(real[i] >> c & 255));
                sum += uint64_t(d);
                most = std::max(most, d);
            }
            n += most > 24;
        }
        *mean = double(sum) / (3.0 * double(real.size()));
        *bad = 100.0 * double(n) / double(real.size());
    };
    double m0, b0, m1 = -1, b1 = -1;
    off(older, &m0, &b0);
    if (!ours.empty()) off(ours, &m1, &b1);
    Log("mid %s; %s; error %.3f (%.2f %% over 24), repeating %.3f (%.2f %%); made in %.2f + %.2f ms%s%s", head, w.fx ? xsgfx::Describe(*w.fx).c_str() : "-", m1, b1, m0, b0,
        std::chrono::duration<double, std::milli>(t1 - t0).count(), ms, w.cut.empty() ? "" : "; CUT: ", w.cut.c_str());
    if (shots.count(p[1]->vsync)) {
        const std::string path = dir + "/mid_" + std::to_string(p[1]->vsync);
        const uint32_t iw = p[1]->img->get_width(), ih = p[1]->img->get_height();
        WritePng(path + "_real.png", iw, ih, real);
        if (!ours.empty()) WritePng(path + "_ours.png", iw, ih, ours);
        WritePng(path + "_older.png", iw, ih, older);
    }
}

/* After Live: the picture on display, when it is a new one. */
void Shown() {
    std::shared_ptr<Picture> p;
    if (g_made && g_made->img.get() == g_live_img.get()) p = std::move(g_made);
    g_made.reset();
    if (!p) {
        if (g_last_picture && g_last_picture->img.get() == g_live_img.get()) return;
        p = std::make_shared<Picture>();
        p->img = g_live_img;
    }
    p->vsync = g_last_vsync;
    g_last_picture = p;
    static const bool test = !xsgcfg::Get("debug.mid_test").empty();
    static std::shared_ptr<Picture> last[3];
    if (!test) return;
    last[0] = std::move(last[1]);
    last[1] = std::move(last[2]);
    last[2] = std::move(p);
    if (last[0]) Leave1(last);
}

void Shot(uint32_t vsync, ParallelGS::GSInterface& gs) {
    if (const char* t = xsgcfg::CStr("debug.dump_tex"); t && *t) {   // TEX0 values (hex, comma list) -> PNGs
        gs.flush();
        const uint8_t* vram = static_cast<const uint8_t*>(gs.map_vram_read(0, 4u << 20));
        for (const char* q = t; *q;) {
            char* end;
            const uint64_t tex0 = std::strtoull(q, &end, 16);
            if (end == q) break;
            uint32_t w, h;
            auto px = DecodeTexture(vram, tex0, 0, &w, &h);
            for (auto& c : px) c |= 0xff000000u;
            char name[256];
            std::snprintf(name, sizeof name, "%s/tex_%06u_%llx.png", g_dir.c_str(), vsync, (unsigned long long)tex0);
            WritePng(name, w, h, px);
            Log("  texture %llx -> %s", (unsigned long long)tex0, name);
            q = *end ? end + 1 : end;
        }
    }
    uint32_t fbp;
    const FbFrame* const list = DisplayList(gs, &fbp);
    if (!list) { Log("vsync %u: no native batches for the displayed FBP 0x%x", vsync, fbp); return; }
    const Region rg = MakeRegion(list->states[0]);
    const uint32_t zpsm = 0x30 | rg.zpsm;
    Log("vsync %u: %zu batches to the displayed FBP 0x%x, %ux%u, FBW %u PSM 0x%x, ZBP 0x%x ZPSM 0x%x, "
        "XYOFFSET (%.1f, %.1f)",
        vsync, list->rows.size(), fbp, rg.w, rg.h, rg.fbw, rg.fpsm, rg.zbp, zpsm, rg.ofx, rg.ofy);

    gs.flush();
    std::vector<uint8_t> vram(4u << 20);
    std::memcpy(vram.data(), gs.map_vram_read(0, 4u << 20), vram.size());
    Target n1 = Render(*list, rg, 1);
    Target ns = g_scale > 1 ? Render(*list, rg, g_scale) : n1;
    Log("  %zu texture images (%llu decoded so far)", g_teximg.size(), (unsigned long long)g_ntex);

    // The paraLLEl-GS frame and depth at 1x.
    std::vector<uint32_t> gsc(size_t(rg.w) * rg.h), gsz(gsc.size());
    for (uint32_t y = 0; y < rg.h; ++y) {
        xsggs::ReadRow(vram.data(), rg.fbp, rg.fbw, y, rg.fpsm, 0, rg.w, &gsc[size_t(y) * rg.w]);
        xsggs::ReadRow(vram.data(), rg.zbp, rg.fbw, y, zpsm, 0, rg.w, &gsz[size_t(y) * rg.w]);
    }
    for (uint32_t& c : gsc) c = xsggs::FromRaw(c, rg.fpsm);
    for (uint32_t& z : gsz) z = xsggs::ZFromRaw(z, zpsm);
    const float zmul = 1.0f / rg.zscale;
    bool own;
    const std::vector<uint32_t> planes = xsgfx::ReadPlanes(Surf(rg), gs, &own);
    const uint32_t* ownv = planes.data() + 2 * gsc.size();
    // The same rule as composite.comp, on the CPU (ownership plane, or the old colour rule).
    auto composite = [&](const Target& t, int s, uint64_t* covered, uint64_t* used) {
        std::vector<uint32_t> out(size_t(t.w) * t.h);
        for (uint32_t y = 0; y < t.h; ++y)
            for (uint32_t x = 0; x < t.w; ++x) {
                const uint32_t gx = x / s, gy = y / s;
                const size_t gi = size_t(gy) * rg.w + gx, ti = size_t(y) * t.w + x;
                uint32_t c = gsc[gi];
                const float d = t.depth[ti];
                if (d > 0.0f) {
                    ++*covered;
                    const double zn = double(d) * zmul, zg = double(gsz[gi]);
                    const double eps = std::max(64.0, zg * 2e-4);
                    bool ok = zn + eps >= zg;
                    if (own) ok = ownv[gi] != 0;
                    else if (ok && n1.depth[gi] > 0.0f) ok = ChanDiff(n1.color[gi], gsc[gi]) <= g_thr;
                    if (ok) { c = t.color[ti] | 0xff000000u; ++*used; }
                }
                out[ti] = c;
            }
        return out;
    };
    mkdir(g_dir.c_str(), 0755);
    char p[600];
    auto path = [&](const char* what) {
        std::snprintf(p, sizeof p, "%s/native_%06u_%s.png", g_dir.c_str(), vsync, what);
        return std::string(p);
    };
    WritePng(path("gs_1x"), rg.w, rg.h, gsc);
    if (own) {
        std::vector<uint32_t> oimg(gsc.size());
        uint64_t n = 0;
        for (size_t i = 0; i < gsc.size(); ++i) { oimg[i] = ownv[i] ? 0xffffffu : (gsc[i] >> 2) & 0x3f3f3f; n += ownv[i]; }
        WritePng(path("owner_1x"), rg.w, rg.h, oimg);
        Log("  ownership: native owns %llu of %zu px", (unsigned long long)n, gsc.size());
    }
    {
        const char* why = "";
        const xsgfx::Post post = xsgfx::PostState(fbp, &why);
        if (post != xsgfx::Post::None)
            Log("  post phase: %zu draws, %s%s; started by %s", xsgfx::PostCount(fbp),
                post == xsgfx::Post::Replay ? "replayed at native scale" : "NOT replayable: ", why, xsgfx::PostTrigger(fbp));
        uint64_t hv[4];
        std::vector<uint32_t> vimg;
        if (post == xsgfx::Post::Replay && xsgfx::Validate1x(Surf(rg), gs, gsc, hv, &vimg)) {
            WritePng(path("replay_1x"), rg.w, rg.h, vimg);
            Log("  replay at 1x on the pre-effect GS frame vs paraLLEl-GS: exact %llu, <=2 %llu, <=8 %llu, >8 %llu",
                (unsigned long long)hv[0], (unsigned long long)hv[1], (unsigned long long)hv[2], (unsigned long long)hv[3]);
        }
    }
    WritePng(path("native_only_1x"), n1.w, n1.h, n1.color);
    uint64_t cov1 = 0, use1 = 0;
    auto c1 = composite(n1, 1, &cov1, &use1);
    WritePng(path("comp_1x"), n1.w, n1.h, c1);
    // The 1x composite against the paraLLEl-GS frame, over the whole frame.
    uint64_t hc[4] = {};
    for (size_t i = 0; i < gsc.size(); ++i) {
        const int dd = ChanDiff(c1[i], gsc[i]);
        hc[dd == 0 ? 0 : dd <= 2 ? 1 : dd <= 8 ? 2 : 3]++;
    }
    // 1x diff: native-only vs GS where native covers. Exact / within 2 / within 8 / worse,
    // all covered pixels (h) and those where the GS depth is the native surface's (hz:
    // nothing non-native in front of it).
    uint64_t h[4] = {}, hz[4] = {};
    std::vector<uint32_t> dimg(gsc.size());
    for (size_t i = 0; i < gsc.size(); ++i) {
        if (!(n1.depth[i] > 0.0f)) { dimg[i] = (gsc[i] >> 2) & 0x3f3f3f; continue; }
        const int dd = ChanDiff(n1.color[i], gsc[i]);
        const int bin = dd == 0 ? 0 : dd <= 2 ? 1 : dd <= 8 ? 2 : 3;
        h[bin]++;
        const double zn = double(n1.depth[i]) * zmul, zg = double(gsz[i]);
        if (std::fabs(zn - zg) <= std::max(64.0, zg * 2e-4)) hz[bin]++;
        const uint32_t v = uint32_t(std::min(255, dd * 8));
        dimg[i] = dd == 0 ? 0x004000u : v | (v << 8) | (v << 16);
    }
    WritePng(path("diff_1x"), rg.w, rg.h, dimg);
    Log("  1x: native covers %llu px, composite takes %llu; vs paraLLEl-GS where covered: exact %llu, <=2 %llu, "
        "<=8 %llu, >8 %llu",
        (unsigned long long)cov1, (unsigned long long)use1, (unsigned long long)h[0], (unsigned long long)h[1],
        (unsigned long long)h[2], (unsigned long long)h[3]);
    Log("  1x: where the GS depth is the native surface's: exact %llu, <=2 %llu, <=8 %llu, >8 %llu",
        (unsigned long long)hz[0], (unsigned long long)hz[1], (unsigned long long)hz[2], (unsigned long long)hz[3]);
    Log("  1x composite vs paraLLEl-GS, whole frame (%zu px): exact %llu, <=2 %llu, <=8 %llu, >8 %llu", gsc.size(),
        (unsigned long long)hc[0], (unsigned long long)hc[1], (unsigned long long)hc[2], (unsigned long long)hc[3]);
    if (g_scale > 1) {
        uint64_t cov = 0, use = 0;
        auto cs = composite(ns, g_scale, &cov, &use);
        char what[32];
        std::snprintf(what, sizeof what, "comp_%dx", g_scale);
        WritePng(path(what), ns.w, ns.h, cs);
        std::snprintf(what, sizeof what, "native_only_%dx", g_scale);
        WritePng(path(what), ns.w, ns.h, ns.color);
        Log("  %dx: native covers %llu samples, composite takes %llu", g_scale, (unsigned long long)cov,
            (unsigned long long)use);
    }
    // What the window shows: the live GPU composite of this vsync.
    if (g_live && g_live_img) {
        auto live = Readback<uint32_t>(*g_live_img, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_GENERAL);
        char what[32];
        std::snprintf(what, sizeof what, "live_%dx", g_scale);
        WritePng(path(what), g_live_img->get_width(), g_live_img->get_height(), live);
        // Box-downsampled to 1x, against the paraLLEl-GS frame.
        const int s = g_scale;
        const uint32_t lw = g_live_img->get_width() / s, lm = lw > rg.w ? (lw - rg.w) / 2 : 0;
        if (lm) {   // widescreen: the whole picture box-downsampled too
            std::vector<uint32_t> wide(size_t(lw) * rg.h);
            for (uint32_t y = 0; y < rg.h; ++y)
                for (uint32_t x = 0; x < lw; ++x) {
                    uint32_t acc[3] = {};
                    for (int j = 0; j < s; ++j)
                        for (int i = 0; i < s; ++i) {
                            const uint32_t c = live[size_t(y * s + j) * lw * s + x * s + i];
                            for (int k = 0; k < 3; ++k) acc[k] += (c >> (8 * k)) & 255;
                        }
                    uint32_t c = 0xff000000u;
                    for (int k = 0; k < 3; ++k) c |= ((acc[k] + s * s / 2) / (s * s)) << (8 * k);
                    wide[size_t(y) * lw + x] = c;
                }
            WritePng(path("live_wide_1x"), lw, rg.h, wide);
        }
        std::vector<uint32_t> down(gsc.size());
        uint64_t hl[4] = {};
        for (uint32_t y = 0; y < rg.h; ++y)
            for (uint32_t x = 0; x < rg.w; ++x) {
                uint32_t acc[3] = {};
                for (int j = 0; j < s; ++j)
                    for (int i = 0; i < s; ++i) {
                        const uint32_t c = live[size_t(y * s + j) * lw * s + (x + lm) * s + i];
                        for (int k = 0; k < 3; ++k) acc[k] += (c >> (8 * k)) & 255;
                    }
                uint32_t c = 0xff000000u;
                for (int k = 0; k < 3; ++k) c |= ((acc[k] + s * s / 2) / (s * s)) << (8 * k);
                down[size_t(y) * rg.w + x] = c;
                const int dd = ChanDiff(c, gsc[size_t(y) * rg.w + x]);
                hl[dd == 0 ? 0 : dd <= 2 ? 1 : dd <= 8 ? 2 : 3]++;
            }
        WritePng(path("live_down_1x"), rg.w, rg.h, down);
        Log("  live %dx composite, box-downsampled to 1x vs paraLLEl-GS: exact %llu, <=2 %llu, <=8 %llu, >8 %llu", s,
            (unsigned long long)hl[0], (unsigned long long)hl[1], (unsigned long long)hl[2], (unsigned long long)hl[3]);
    }
    if (g_live) {
        std::snprintf(p, sizeof p, "%s/native_%06u_", g_dir.c_str(), vsync);
        xsgskin::ShotMv(p);
    }
    Log("  images: %s/native_%06u_*.png", g_dir.c_str(), vsync);
}

/* A pipeline is built when it is first drawn with.  On a PC that has none of these yet (the first start, a new version or
   driver) that is 50 to 250 ms for each, and the first scene stood still for half a second.  So a thread builds them
   while the logo and the title are shown.  Which ones there are DrawRuns itself says: it is given a frame with a run of
   every kind, and hands over its pipelines instead of drawing. */
void BuildPipelines(bool in_between, std::function<void()> then = {}) {
    auto made = std::make_shared<std::vector<Vulkan::DeferredPipelineCompile>>();
    auto& todo = *made;
    auto cmd = g_dev->request_command_buffer();
    std::vector<Vulkan::Program*> compute = xsgfx::Programs();
    if (in_between) compute = {g_mid_comp, g_mid_comp_late, g_mid_class, xsgskin::MidProgram()};
    else compute.insert(compute.end(), {g_comp, g_comp_late, g_late_z, g_shadow, g_outline});
    for (Vulkan::Program* p : compute) {
        cmd->set_program(p);
        todo.emplace_back();
        cmd->extract_pipeline_state(todo.back());
    }
    FbFrame f;
    Mid mid;
    if (in_between) {
        mid.old.push_back(kNoOld);
        mid.palettes = xsgskin::Palettes(*cmd, {}, 0);
        f.mid = &mid;
    }
    f.mark = xsgskin::Now();
    // (ALPHA, ZMSK: what blending there is in the game; dynamic state makes one pipeline of them all)
    const struct { uint64_t alpha; bool blend, zmsk; } kinds[] = {
        {0, false, false}, {0x44, true, false}, {0x44, true, true}, {0x48, true, true}, {0x68, true, true}, {0x42, true, true}};
    for (const auto& k : kinds) {
        State s;
        s.tex = std::make_shared<Tex>();
        s.prim = uint64_t(k.blend) << 6;
        s.alpha = k.alpha;
        s.test = 5ull << 16;   // GEQUAL
        s.zbuf = uint64_t(k.zmsk) << 32;
        f.states.push_back(std::move(s));
    }
    f.states.push_back(f.states[0]);
    f.states.back().sky = xsgsky::Sample();
    f.rows.push_back({});
    f.cmds.push_back({});
    for (uint32_t s = 0; s < f.states.size(); ++s)
        for (Kind k : {kStrip, kList, kSkin}) f.runs.push_back({s, 0, 1, k});
    f.late = f.runs;
    Region rg = {};
    rg.w = rg.h = 8;
    rg.zscale = 1.0f;
    g_collect = &todo;
    DrawData data;
    const GpuTarget scene = RenderGpu(*cmd, f, rg, 1, nullptr, true, &data);
    Vulkan::ImageHandle over[3];
    for (int i = 0; i < 3; ++i) {
        auto ci = Vulkan::ImageCreateInfo::immutable_2d_image(8, 8, i ? VK_FORMAT_R32_UINT : VK_FORMAT_R8G8B8A8_UNORM);
        ci.usage = VK_IMAGE_USAGE_STORAGE_BIT | (i ? 0 : VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT);
        ci.initial_layout = VK_IMAGE_LAYOUT_GENERAL;
        ci.layout = Vulkan::ImageLayout::General;
        over[i] = g_dev->create_image(ci);
    }
    DrawLate(*cmd, f, rg, data, 0, f.late.size(), *over[0], scene, *over[1], *over[2]);
    g_collect = nullptr;
    g_dev->submit_discard(cmd);
    std::set<std::pair<const void*, uint64_t>> seen;   // (a program's pipelines go by their hash)
    todo.erase(std::remove_if(todo.begin(), todo.end(), [&](const auto& p) { return !seen.insert({p.program, p.hash}).second; }), todo.end());
    std::thread([dev = g_dev, made, then = std::move(then)] {
        const auto& todo = *made;
        Util::register_thread_index(0);   // (it records nothing: only so that Granite does not complain)
        const auto t0 = std::chrono::steady_clock::now();
        for (const auto& p : todo) {
            const auto how = Vulkan::CommandBuffer::CompileMode::AsyncThread;
            if (p.program->get_shader(Vulkan::ShaderStage::Compute)) Vulkan::CommandBuffer::build_compute_pipeline(dev, p, how);
            else Vulkan::CommandBuffer::build_graphics_pipeline(dev, p, how);
        }
        Log("%zu pipelines ready after %.0f ms", todo.size(), std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count());
        if (then) then();
    }).detach();
}

/* The programs of in-between pictures, when they are first wanted. */
std::atomic<bool> g_mid_ready{false};
void MidInit() {
    if (g_mid_strip) return;
    Vulkan::ResourceLayout vl, fl, cl;
    vl.input_mask = 15;
    vl.sets[0].storage_buffer_mask = 1 | 4 | 8 | 32 | 256 | 512;
    vl.push_constant_size = 28;
    fl.output_mask = 7;
    fl.sets[0].storage_buffer_mask = 4 | 16 | 32;
    fl.sets[0].sampled_image_mask = 2;
    fl.push_constant_size = 28;
    for (int i = 0; i < 10; ++i) vl.sets[0].meta[i].array_size = fl.sets[0].meta[i].array_size = cl.sets[0].meta[i].array_size = 1;
    auto* vs = g_dev->request_shader(kMidVert, sizeof kMidVert, &vl);
    g_mid_strip = g_dev->request_program(vs, g_dev->request_shader(kMidFrag, sizeof kMidFrag, &fl));
    fl.sets[0].storage_image_mask = 64 | 128;
    g_mid_strip_late = g_dev->request_program(vs, g_dev->request_shader(kMidLate, sizeof kMidLate, &fl));
    cl.push_constant_size = 24;
    cl.sets[0].sampled_image_mask = 2;
    cl.sets[0].storage_buffer_mask = 16;
    g_mid_class = g_dev->request_program(g_dev->request_shader(kMidClass, sizeof kMidClass, &cl));
    cl.sets[0].sampled_image_mask = 3;
    cl.sets[0].storage_buffer_mask = 16 | 128;
    cl.sets[0].storage_image_mask = 32 | 64;
    g_mid_comp = g_dev->request_program(g_dev->request_shader(kMidComp, sizeof kMidComp, &cl));
    cl.sets[0].storage_image_mask |= 256;
    g_mid_comp_late = g_dev->request_program(g_dev->request_shader(kMidCompLate, sizeof kMidCompLate, &cl));
    xsgskin::MidInit();
    xsgsky::MidInit();
    BuildPipelines(true, [] { g_mid_ready = true; });
}
/* Whether pictures are kept from now on. */
bool g_keep_asked;
void KeepWanted() {
    static const bool test = !xsgcfg::Get("debug.mid_test").empty();
    const bool want = g_on && (g_keep_asked || test) && !xsgskin::MvWanted();
    if (want) MidInit();
    g_keep = want && g_mid_ready;
    if (!g_keep) g_last_picture.reset();
}

bool g_ready;   // pipelines, the skin and fx state and the ownership GS exist
bool InitResources();

}  // namespace

/* The device; the resources are made when the renderer is first turned on
   (here or from the menu, Apply), or with `later` when it first has something to draw (Wake). */
bool Init(Vulkan::Device* dev, bool later) {
    g_dev = dev;
    g_scale = ScaleWanted();
    const char* e = xsgcfg::CStr("renderer.native");
    if (!(e && *e && std::strcmp(e, "0") != 0)) return false;
    xsgprof::Init();
    if (!later && !InitResources()) return false;
    g_on = true;
    return true;
}
bool Wake() { return !g_on || g_ready || InitResources(); }

bool SetWindow(int w, int h) {
    static unsigned ver = ~0u;
    static int limit;   // side bands at most this wide, 1x pixels: 86 is 16:9, 256 24:9 (the scenes were staged for 4:3)
    if (ver != xsgcfg::Version()) {
        ver = xsgcfg::Version();
        const std::string v = xsgcfg::Get("display.widescreen");
        limit = !xsgcfg::GetBool("display.widescreen") ? 0 : v == "auto" ? 256 : 86;
    }
    if (w <= 0 || h <= 0) return false;
    const int mx = int(std::ceil((double(w) / h * 384.0 - 512.0) * 0.5 - 0.01));   // 384: 512 at 4:3
    g_shape_mx = uint32_t(std::clamp(mx, 0, limit));
    const int s = std::clamp(int(std::ceil(h / 448.0 - 0.15)), 1, 8);
    const bool changed = s != g_auto_scale;
    g_auto_scale = s;
    return changed && ScaleWanted() != g_scale;
}
int WideW() { return g_on ? 512 + 2 * int(g_shape_mx) : 512; }

/* Live settings ([renderer] native, native_scale) after a menu change.  Turned on
   mid-game, the renderer has not followed the GS stream: its upload mirror and the
   ownership GS start from the main GS's memory, its register mirror refills from
   the game's next packets (the composite can be off for a frame). */
void Apply(ParallelGS::GSInterface& gs) {
    std::unique_lock<std::mutex> drawing(g_draw_lock, std::defer_lock);
    if (g_keep) drawing.lock();
    if (const int s = ScaleWanted(); s != g_scale) {   // the composites on hand are of the old one
        g_scale = s;
        g_live_img.reset();
        g_hold_img.reset();
    }
    const bool want = xsgcfg::GetBool("renderer.native");
    if (want == g_on) return;
    if (!want) {
        g_on = false;
        g_live_img.reset();
        g_hold_img.reset();
        Log("off (menu)");
        return;
    }
    if (!g_ready && !InitResources()) { Log("cannot turn on: resource setup failed"); return; }
    gs.flush();
    const uint8_t* v = static_cast<const uint8_t*>(gs.map_vram_read(0, 4u << 20));
    g_xfer.on = g_xfer.dirty = false;
    g_xfer.rown = 0;
    std::memcpy(g_mem.data(), v, 4u << 20);
    for (uint32_t b = 0; b < 16384; ++b) {
        if (const uint32_t u = g_block_up[b]; u && !--g_uploads[u].left) DropUpload(u);
        g_block_up[b] = 0;
        g_block_id[b] = HashBytes(g_mem.data() + size_t(b) * 256, 256);
    }
    std::fill(std::begin(g_page_known), std::end(g_page_known), false);
    g_upload_gen++;
    for (auto& pg : g_page_gen) pg = g_upload_gen;
    xsgfx::SeedOwn(v);
    g_on = true;
    Log("on (menu): scale %dx, state seeded from the GS", g_scale);
}

namespace {
bool InitResources() {
    Vulkan::Device* dev = g_dev;
    xsgprof::Init();
    if (const char* s = xsgcfg::CStr("debug.native_live"); s && *s) g_live = std::atoi(s) != 0;
    if (const char* s = xsgcfg::CStr("debug.native_thr"); s && *s) g_thr = std::atoi(s);
    if (const char* s = xsgcfg::CStr("debug.native_dir"); s && *s) g_dir = s;
    if (const char* s = xsgcfg::CStr("debug.native_shot"))
        for (const char* q = s; *q;) {
            char* end;
            unsigned long v = std::strtoul(q, &end, 0);
            if (end == q) break;
            g_shots.insert(uint32_t(v));
            q = *end ? end + 1 : end;
        }
    // (the characters' layout, native_skin.cpp: a pass changes program without binding anything again)
    Vulkan::ResourceLayout vl, fl, cl;
    vl.input_mask = 15;
    vl.sets[0].storage_buffer_mask = 1 | 4 | 8 | 32;
    vl.push_constant_size = 24;
    fl.output_mask = 7;
    fl.sets[0].storage_buffer_mask = 4 | 16 | 32;
    fl.sets[0].sampled_image_mask = 2;
    fl.push_constant_size = 24;
    for (int i = 0; i < 6; ++i) vl.sets[0].meta[i].array_size = fl.sets[0].meta[i].array_size = 1;
    auto* vs = dev->request_shader(kVert, sizeof kVert, &vl);
    auto* fs = dev->request_shader(kFrag, sizeof kFrag, &fl);
    g_prog = dev->request_program(vs, fs);
    fl.sets[0].storage_image_mask = 64 | 128;
    fl.sets[0].meta[6].array_size = fl.sets[0].meta[7].array_size = 1;
    g_strip_late = dev->request_program(vs, dev->request_shader(kStripLate, sizeof kStripLate, &fl));
    cl.sets[0].sampled_image_mask = 0xf;
    cl.sets[0].storage_buffer_mask = 1u << 4;
    cl.sets[0].storage_image_mask = (1u << 5) | (1u << 6);
    for (int i = 0; i < 7; ++i) cl.sets[0].meta[i].array_size = 1;
    cl.push_constant_size = 32;
    auto* cs = dev->request_shader(kComp, sizeof kComp, &cl);
    g_comp = dev->request_program(cs);
    cl.sets[0].storage_image_mask |= 1u << 8;
    cl.sets[0].meta[8].array_size = 1;
    g_comp_late = dev->request_program(dev->request_shader(kCompLate, sizeof kCompLate, &cl));
    {
        Vulkan::ResourceLayout zl;
        zl.sets[0].sampled_image_mask = 1;
        zl.sets[0].storage_image_mask = 2 | 4;
        for (int i = 0; i < 3; ++i) zl.sets[0].meta[i].array_size = 1;
        zl.push_constant_size = 4;
        g_late_z = dev->request_program(dev->request_shader(kLateZ, sizeof kLateZ, &zl));
    }
    {
        Vulkan::ResourceLayout sl;
        sl.sets[0].sampled_image_mask = 3 | 32;
        sl.sets[0].storage_image_mask = 4 | 16;
        sl.sets[0].uniform_buffer_mask = 8;
        for (int i = 0; i < 6; ++i) sl.sets[0].meta[i].array_size = 1;
        g_shadow = dev->request_program(dev->request_shader(kShadow, sizeof kShadow, &sl));
    }
    {   // the mouse's object outlines (outline.comp)
        Vulkan::ResourceLayout ol;
        ol.sets[0].sampled_image_mask = 1;
        ol.sets[0].storage_image_mask = 2;
        for (int i = 0; i < 2; ++i) ol.sets[0].meta[i].array_size = 1;
        ol.push_constant_size = 96;
        g_outline = dev->request_program(dev->request_shader(kOutline, sizeof kOutline, &ol));
    }
    if (!xsgskin::Init(dev)) return false;
    xsgsky::Init(dev);
    xsgprof::Mem("the native renderer's own buffers");
    xsgfx::Init(dev);
    Log("on: set-0 strip batches, scale %dx, live %s, %zu shot vsyncs -> %s", g_scale, g_live ? "on" : "off",
        g_shots.size(), g_dir.c_str());
    g_ready = g_prog != nullptr && g_comp != nullptr;
    if (g_ready) BuildPipelines(false);
    return g_ready;
}
}  // namespace

bool On() { return g_on; }
bool Keeping() { return g_keep; }
void KeepPictures(bool on) { g_keep_asked = on; }

void Gif(uint32_t path, const uint8_t* data, uint32_t len, ParallelGS::GSInterface& gs) {
    PathParse& p = g_path[path & 3];
    // qword by qword together with the effect parser, so its draws see the uploads before them
    // the GIF state tracker, per qword ahead of the effect parser (a plain function pointer: per 16 bytes)
    xsgfx::Gif(path, data, len, gs, [](void* c, const uint8_t* q) { GifQword(*static_cast<PathParse*>(c), q); }, &p,
               [](void* c, const uint8_t* q, uint32_t nq) -> uint32_t {
                   PathParse& pp = *static_cast<PathParse*>(c);
                   if (!pp.left || pp.flg < 2 || pp.left < nq) return 0;
                   XferData(q, nq);
                   pp.left -= nq;
                   return nq;
               },
               [](void* c, uint32_t nq) {
                   PathParse& pp = *static_cast<PathParse*>(c);
                   if (!pp.skip || pp.left < nq || g_scr_cap) return false;
                   pp.left -= nq;
                   return true;
               });
}

namespace {
/* The GS state a batch draws with (PRIM from its GIF tag, the registers of that
   context), and its texture. */
uint64_t PageHash(uint32_t page);
uint64_t PrimOf(const uint32_t* tagw) {
    const uint64_t tag = uint64_t(tagw[0]) | uint64_t(tagw[1]) << 32;
    const uint64_t prim = Bits(tag, 46, 1) ? Bits(tag, 47, 11) : g_reg[R_PRIM];
    return g_reg[R_PRMODECONT] & 1 ? prim : (prim & 7) | (g_reg[R_PRMODE] & 0x7f8);
}
int Context(const uint32_t* tagw) { return Bits(PrimOf(tagw), 9, 1); }
void SnapRegs(State& s, const uint32_t* tagw) {
    const uint64_t prim = PrimOf(tagw);
    const int c = Bits(prim, 9, 1);
    s.prim = prim;
    s.tex0 = g_reg[R_TEX0_1 + c];
    s.clamp = g_reg[R_CLAMP_1 + c];
    s.tex1 = g_reg[R_TEX1_1 + c];
    s.xyoff = g_reg[R_XYOFFSET_1 + c];
    s.scissor = g_reg[R_SCISSOR_1 + c];
    s.alpha = g_reg[R_ALPHA_1 + c];
    s.test = g_reg[R_TEST_1 + c];
    s.frame = g_reg[R_FRAME_1 + c];
    s.zbuf = g_reg[R_ZBUF_1 + c];
    s.texa = g_reg[R_TEXA];
    s.fogcol = g_reg[R_FOGCOL];
    static auto white = std::make_shared<Tex>();
    s.tex = white;
    s.cam = g_cam;
}
/* A texture as the mirror has it now.  Its pages are kept and the GPU decodes them before the frame is drawn: a cut to
   another shot brings fifty textures of 19-25 million texels, and one after the other on the CPU they took 70 ms. */
void TakeTexture(Tex& t, uint64_t tex0, uint64_t texa) {
    using namespace ps2host::gs;
    const uint32_t psm = Bits(tex0, 20, 6), tbw = std::max(1u, Bits(tex0, 14, 6));
    const bool eight = psm == PSMT8 || psm == PSMT8H, indexed = eight || psm == PSMT4 || psm == PSMT4HL || psm == PSMT4HH;
    if (!indexed && psm != PSMCT32 && psm != PSMCT24 && psm != PSMCT16 && psm != PSMCT16S) {
        t.px = DecodeMirrorTexture(tex0, texa, &t.w, &t.h);
        return;
    }
    t.w = 1u << std::min(10u, Bits(tex0, 26, 4));
    t.h = 1u << std::min(10u, Bits(tex0, 30, 4));
    uint32_t p0, np;
    PageRange(Bits(tex0, 0, 14), tbw, psm, t.h, &p0, &np);
    if (t.w > tbw * 64) np = 512;   // wider than its buffer: rows run on into later pages
    p0 &= 511;
    XferSync();
    Settle(p0, np);
    Vulkan::BufferCreateInfo bi = {};
    bi.domain = StreamDomain(*g_dev, true);
    bi.size = VkDeviceSize(np) * 8192;
    bi.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
    t.raw = g_dev->create_buffer(bi);
    uint8_t* to = t.raw ? static_cast<uint8_t*>(g_dev->map_host_buffer(*t.raw, Vulkan::MEMORY_ACCESS_WRITE_BIT)) : nullptr;
    if (!to) {
        t.raw.reset();
        t.px = DecodeMirrorTexture(tex0, texa, &t.w, &t.h);
        return;
    }
    const uint32_t up = std::min(np, 512 - p0);   // to the end of memory, and round it
    std::memcpy(to, g_mem.data() + size_t(p0) * 8192, size_t(up) * 8192);
    std::memcpy(to + size_t(up) * 8192, g_mem.data(), size_t(np - up) * 8192);
    g_dev->unmap_host_buffer(*t.raw, Vulkan::MEMORY_ACCESS_WRITE_BIT);
    t.px.clear();
    t.tex0 = tex0;
    t.texa = texa;
    t.base = p0 * 8192;
    const uint32_t ta0 = Bits(texa, 0, 8), ta1 = Bits(texa, 32, 8);
    const bool aem = Bits(texa, 15, 1);
    if (indexed) {
        t.clut.assign(256, 0);
        ClutColours(tex0, texa, g_cbuf.slot, t.clut.data());
        uint32_t other = 0;
        for (uint32_t i = 0; i < (eight ? 256u : 16u); ++i) other |= t.clut[i] ^ 0x80000000u;
        t.solid = !(other >> 24);
    } else {
        t.solid = psm != PSMCT32 && ta0 == 0x80 && !aem && (psm == PSMCT24 || ta1 == 0x80);
    }
}
/* The images of a frame's new textures. */
void MakeTextures(Vulkan::CommandBuffer& cmd, const FbFrame& f) {
    for (const State& s : f.states) {
        Tex& t = *s.tex;
        if (!t.raw) continue;
        auto& img = g_teximg[&t];
        img.first = s.tex;
        xsgfx::DecodeTexture(cmd, *t.raw, t.tex0, t.texa, t.clut.data(), img.second, t.base, true);
        t.raw.reset();
        std::vector<uint32_t>().swap(t.clut);
    }
}
void Snap(State& s, const uint32_t* tagw) {
    xsgprof::Scope ps(xsgprof::BatchSnap);
    SnapRegs(s, tagw);
    if (Bits(s.prim, 4, 1)) {
        // (TEX0, TEXA) -> the newest generation of its pages and their content hash.
        struct Ver { uint32_t gen; uint64_t hash; };
        static std::unordered_map<K3, Ver, H3> ver;
        if (ver.size() > 4096) ver.clear();
        const uint64_t t0 = RegionTex0(s.tex0, s.clamp) & ((1ull << 61) - 1);
        uint32_t p0, np, gen = 0;
        PageRange(Bits(t0, 0, 14), std::max(1u, Bits(t0, 14, 6)), Bits(t0, 20, 6), 1u << std::min(10u, Bits(t0, 30, 4)), &p0, &np);
        const uint32_t cpage = Bits(t0, 37, 14) / 32;
        for (uint32_t i = 0; i < np; ++i) gen = std::max(gen, g_page_gen[(p0 + i) & 511]);
        gen = std::max(gen, std::max(g_page_gen[cpage & 511], g_page_gen[(cpage + 1) & 511]));
        Ver& vv = ver[K3{t0, s.texa, 0}];
        XferSync();
        if (!vv.hash || vv.gen != gen) {
            uint64_t h = 1469598103934665603ull;
            auto mix = [&](uint32_t page) { h = (h ^ PageHash(page & 511)) * 1099511628211ull; };
            for (uint32_t i = 0; i < np; ++i) mix(p0 + i);
            (void)cpage;
            vv.gen = gen;
            vv.hash = h | 1;
        }
        const bool indexed = Bits(t0, 20, 6) >= 0x13;   // its colours: the CLUT buffer now
        const K3 key{t0, s.texa, vv.hash ^ (indexed ? g_cbuf.hash * 31 : 0)};
        auto it = g_texcache.find(key);
        if (it == g_texcache.end()) {
            auto t = std::make_shared<Tex>();
            xsgprof::Scope ps(xsgprof::TexDecode);
            TakeTexture(*t, t0, s.texa);
            it = g_texcache.emplace(key, t).first;
            g_texbytes += uint64_t(t->w) * t->h * 4;
            g_ntex++;
        }
        s.tex = it->second;
        s.tex->used = uint32_t(g_vsyncs);
        s.vram_tex = xsgfx::GsRenderedTexture(t0);
        if (s.vram_tex && indexed) {
            // One snapshot per CLUT content: the live pass decodes each (TEX0, snapshot) once a
            // frame, and a scene that switches palettes back and forth (A, B, A, ...) between
            // batches otherwise gets a new snapshot, and a new decode, per switch (#3: the
            // A.G.W.S. cutscene decoded 18 Mpx a frame for 4 distinct textures).
            static std::unordered_map<uint64_t, std::shared_ptr<const std::array<uint16_t, 512>>> snaps;
            if (snaps.size() > 256 && !snaps.count(g_cbuf.hash)) snaps.clear();
            auto& c = snaps[g_cbuf.hash];
            if (!c) {
                auto n = std::make_shared<std::array<uint16_t, 512>>();
                std::memcpy(n->data(), g_cbuf.slot, sizeof(uint16_t) * 512);
                c = n;
            }
            s.clut = c;
        }
        if (g_sky && !s.vram_tex)
            s.sky = xsgsky::Take(g_sky, t0, s.clamp, key.c, [&](uint32_t* w, uint32_t* h) { return DecodeMirrorTexture(t0, s.texa, w, h); });
    }
}
/* A content hash per 8 KB page of the mirror: of its blocks' numbers. */
uint64_t PageHash(uint32_t page) {
    static uint64_t hash[512];
    if (g_page_known[page]) return hash[page];
    uint64_t h = 1469598103934665603ull;
    for (const uint64_t *id = g_block_id + page * 32, *e = id + 32; id < e; ++id) {
        h = (h ^ *id) * 0x9e3779b97f4a7c15ull;
        h ^= h >> 29;
    }
    hash[page] = h;
    g_page_known[page] = true;
    return h;
}

/* The frame that is drawn into this frame buffer now: the first batch of one clears the last. */
FbFrame& FrameOf(uint64_t frame) {
    FbFrame& f = g_fb[Bits(frame, 0, 9)];
    if (f.vsync == g_vsyncs) return f;
    f.states.clear();
    f.rows.clear();
    f.ids.clear();
    f.cmds.clear();
    f.runs.clear();
    f.geos.clear();
    f.skins.clear();
    f.late.clear();
    f.places.clear();
    f.vsync = g_vsyncs;
    static uint32_t serial;
    f.serial = ++serial;
    f.mark = xsgskin::Now();
    return f;
}
/* A state's place in the frame: the last one's when it is the same. */
uint32_t Place(FbFrame& f, State&& s) {
    for (size_t k = f.states.size(); k-- > 0 && k + 4 > f.states.size();)
        if (f.states[k] == s) return uint32_t(k);
    f.states.push_back(std::move(s));
    return uint32_t(f.states.size() - 1);
}
/* The frame a batch with this GIF tag is drawn into, and its state there.  Taken anew only when something it is made
   of was written since the last batch (g_same); one kept for each context, for the two-pass programs. */
struct Taken { FbFrame* f; uint32_t state, prim; bool plain; } g_taken[2];
/* Its texture leaves the vertices' alpha as it is: TCC says so, or MODULATE by 1.0 everywhere. */
bool Plain(const State& s) {
    if (!Bits(s.prim, 4, 1) || !Bits(s.tex0, 34, 1)) return true;
    return !s.vram_tex && s.tex->solid && Bits(s.tex0, 35, 2) == 0 && Bits(s.clamp, 0, 2) < 2 && Bits(s.clamp, 2, 2) < 2;
}
FbFrame& StateFor(const uint32_t* tagw, uint32_t* state, bool* plain = nullptr) {
    const uint32_t prim = tagw[1] >> 14 & 0xfff;   // PRE, PRIM
    if (!g_same) g_taken[0].f = g_taken[1].f = nullptr;
    Taken& t = g_taken[prim >> 10 & 1];
    if (!t.f || t.prim != prim || !(prim & 1)) {
        State s;
        Snap(s, tagw);
        t.f = &FrameOf(s.frame);
        t.prim = prim;
        t.plain = Plain(s);
        t.state = Place(*t.f, std::move(s));
        g_same = true;
    }
    *state = t.state;
    if (plain) *plain = t.plain;
    return *t.f;
}
/* Native batches after deferred effects.  The effects the GS draws over native batches are taken from it and replayed over the
   composite (native_fx.cpp Defer), and batches that follow some of them have to lie over those: they are drawn when the
   replay has come to their place.  Nearly every frame with characters has some: their drop shadows are such effects.
   A place is a render pass over the whole picture, and nearly all frames have one.  Some meshes come in pieces, though, each
   followed by its shine (ev2110: 700 a frame).  Between what is opaque and effects that are tested against depth, depth decides
   which lies in front, whichever is drawn first (but for an effect that hangs free before a surface drawn later): such
   a batch begins no place, and neither does the second strip of a character.
   Whether a batch arriving now is a late one. */
bool Late(FbFrame& f, uint32_t state, uint32_t obj) {
    if (const uint64_t d = xsgfx::Deferrals(); d != f.deferrals && !(obj >> 16 & 3)) {
        const State& s = f.states[state];
        const uint32_t fbp = Bits(s.frame, 0, 9), last = f.places.empty() ? 0 : f.places.back().effects;
        const bool solid = !Bits(s.prim, 6, 1) && !Bits(s.zbuf, 32, 1) && Bits(s.test, 16, 1) && Bits(s.test, 17, 2) >= 2;
        const uint32_t n = xsgfx::Deferred(fbp);
        if (solid && xsgfx::Deferred(fbp, true) <= last) return last != 0;   // (what comes next is asked again)
        f.deferrals = d;
        if (n > last && f.places.size() < 8) f.places.push_back({n, uint32_t(f.late.size())});
    }
    return !f.places.empty();
}
/* A batch at the end of a frame's: n indices from `first`, for vertices from `vertex` on (kSkin), or n vertices. */
void Add(FbFrame& f, Kind kind, uint32_t state, uint32_t consts, uint32_t n, uint32_t first, uint32_t vertex, uint32_t obj) {
    static const bool on = !(xsgcfg::CStr("debug.fx_order") && std::atoi(xsgcfg::CStr("debug.fx_order")) == 0);   // 0: all of them first
    const uint32_t k = uint32_t(f.rows.size());
    const bool late = on && Late(f, state, obj);
    std::vector<Run>& runs = late ? f.late : f.runs;
    f.rows.push_back({state, consts, vertex, uint32_t(g_obj) | obj});
    if (g_keep) f.ids.push_back(g_id);
    f.cmds.push_back(kind == kSkin ? Cmd{n, 1, first, vertex, k} : Cmd{n, 1, vertex, k, 0});
    if (runs.size() > (late ? f.places.back().run : 0) && runs.back().state == state && runs.back().kind == kind) runs.back().n++;
    else runs.push_back({state, k, 1, kind});
}
void AddSkin(const uint32_t* tagw, const xsgskin::Draw& d, uint32_t pass) {
    uint32_t state;
    FbFrame& f = StateFor(tagw, &state);
    if (d.n) Add(f, kSkin, state, xsgskin::ConstIn(f.skins, f.serial), d.n, d.index, d.vertex, kCasts | pass << 16);
}
/* The constants of the set-0 strips arriving now, and where the frame that has them has them. */
struct { GpuNativeBatch b; Geo g; uint32_t serial = 0, index = 0; bool ok = false; } g_strip;
uint32_t GeoIn(FbFrame& f) {
    if (g_strip.serial != f.serial) {
        g_strip.serial = f.serial;
        g_strip.index = uint32_t(f.geos.size());
        f.geos.push_back(g_strip.g);
    }
    return g_strip.index;
}
xsgskin::Draw g_env;                 // a six-kick set-2 batch waiting for its env pass state
bool g_env_pending;

/* native_fx: the next `ntags` PATH1 GIF tags are this batch's output (drawn in
   the marker colour by the ownership GS), and the frame buffer it draws into. */
void FxNative(const uint32_t* tagw, uint32_t ntags) {
    if (ntags) {
        bool plain = false;
        uint32_t state;
        if (ntags == 1 && Near()) StateFor(tagw, &state, &plain);   // (taken here already: the batch is added right after)
        xsgfx::NativeNext(ntags, plain);
    }
    const uint64_t tg = uint64_t(tagw[0]) | uint64_t(tagw[1]) << 32;
    const uint64_t pr = Bits(tg, 46, 1) ? Bits(tg, 47, 11) : g_reg[R_PRIM];
    xsgfx::NativeFbp(Bits(g_reg[R_FRAME_1 + Bits(pr, 9, 1)], 0, 9), Bits(g_reg[R_ZBUF_1 + Bits(pr, 9, 1)], 0, 9));
}

/* ---------------------------------------------------------------- screen-space batches
   A VU1 program the native renderer has no form for (sets other than 0 and 2, set 0's other
   loops) runs on the interpreter, and what it draws used to reach only the GS: whole cutscenes
   (the Elsa's ev2110-ev2131) were the 1x image (#3).  Its PATH1 packets arrive between
   GPU_NATIVE_SCREEN_BEGIN and END.  An opaque, depth-tested triangle packet drawn into a frame
   buffer that is on display becomes a native batch from its own vertices: the GS's 12.4 X/Y
   (what native.vert snaps every batch to anyway), Z, colour, fog and S/Q, T/Q with w = 1/Q so the
   texture stays perspective-correct.  It is marked native for the ownership GS like any batch.
   Blended packets stay on the GS (the deferred effects take them where native drew). */
struct ScrState {
    State s;
    std::vector<GpuNativeVertex> tri;   // its triangles
    uint32_t type = 0;            // PRIM type: 3 list, 4 strip, 5 fan
    bool flat = false, fst = false, fog_xyz = false;
    float tw = 1, th = 1;         // texture size (UV -> normalised)
    uint32_t rl = 0;              // REGLIST registers still to come in the packet
    float rgba[4] = {128, 128, 128, 128};
    float st[2] = {0, 0}, q = 1, q_held = 1, uv[2] = {0, 0}, fog = 0;
    GpuNativeVertex v[3];         // the GS vertex queue
    uint32_t nq = 0;              // vertices in it (fan: v[0] is the first)
} g_scr;
std::map<uint32_t, uint32_t> g_shown;   // frame buffer -> the last vsync it (or a copy of it) was on display
uint64_t g_scr_n[8];   // tags seen in a window: 0 all, 1 not triangles, 2 blended, 3 no Z test, 4 no vertices, 5 not shown, 6 taken

void ScrTag(PathParse& p, uint64_t lo, uint64_t hi) {
    if (!Near()) return;
    g_scr_n[0]++;
    uint64_t prim = Bits(lo, 46, 1) ? Bits(lo, 47, 11) : g_reg[R_PRIM];
    if (!(g_reg[R_PRMODECONT] & 1)) prim = (prim & 7) | (g_reg[R_PRMODE] & 0x7f8);
    const uint32_t type = uint32_t(prim & 7), c = Bits(prim, 9, 1);
    bool vtx = false;
    for (uint32_t k = 0; k < p.nreg; ++k) {
        const uint32_t d = uint32_t(hi >> (4 * k)) & 15;
        vtx |= d == 4 || d == 5 || d == 0xc || d == 0xd;
    }
    if (!vtx) { g_scr_n[4]++; return; }
    if (type < 3 || type > 5) { g_scr_n[1]++; return; }                   // triangles only
    if (Bits(prim, 6, 1)) { g_scr_n[2]++; return; }                      // no blending
    if (!Bits(g_reg[R_TEST_1 + c], 16, 1)) { g_scr_n[3]++; return; }      // 3D: depth-tested
    const uint32_t fbp = Bits(g_reg[R_FRAME_1 + c], 0, 9);
    auto sh = g_shown.find(fbp);
    if (sh == g_shown.end() || g_vsyncs - sh->second > 120) {   // not a buffer that is shown
        g_scr_n[5]++;
        static std::set<uint32_t> told;
        if (told.size() < 32 && told.insert(fbp).second) {
            std::string sh_list;
            for (const auto& [f, v] : g_shown) sh_list += " " + std::to_string(f) + "@" + std::to_string(g_vsyncs - v);
            Log("vsync %u: screen packets into fbp %u (FRAME %#llx ZBUF %#llx), not shown; shown:%s", g_last_vsync, fbp,
                (unsigned long long)g_reg[R_FRAME_1 + c], (unsigned long long)g_reg[R_ZBUF_1 + c], sh_list.c_str());
        }
        return;
    }
    g_scr_n[6]++;
    const uint32_t tagw[4] = {uint32_t(lo), uint32_t(lo >> 32), uint32_t(hi), uint32_t(hi >> 32)};
    FxNative(tagw, 1);
    ScrState& st = g_scr;
    st.s = State();
    Snap(st.s, tagw);
    st.tri.clear();
    st.type = type;
    st.flat = !Bits(prim, 3, 1);
    st.fst = Bits(prim, 8, 1);
    const uint64_t t0 = g_reg[R_TEX0_1 + c];
    st.tw = float(1u << std::min(10u, Bits(t0, 26, 4)));
    st.th = float(1u << std::min(10u, Bits(t0, 30, 4)));
    st.rl = p.flg == 1 ? Bits(lo, 0, 15) * p.nreg : 0;
    st.nq = 0;
    g_scr_cap = true;
}

void ScrKick(float x, float y, float z, float f, bool draw) {
    ScrState& st = g_scr;
    GpuNativeVertex nv{};
    nv.p[0] = x; nv.p[1] = y; nv.p[2] = z;
    float w = 1.0f, s0 = st.st[0], t0 = st.st[1];
    if (st.fst) { s0 = st.uv[0] / st.tw; t0 = st.uv[1] / st.th; }
    else if (st.q > 1e-20f && std::isfinite(st.q)) { w = 1.0f / st.q; s0 *= w; t0 *= w; }
    nv.p[3] = s0;
    nv.t = t0;
    nv.pad[0] = w;
    nv.pad[1] = f;
    std::memcpy(nv.c, st.rgba, 16);
    // the GS vertex queue: list (every three), strip (the last three), fan (the first and the last two)
    if (st.type == 3) {
        st.v[st.nq++] = nv;
        if (st.nq < 3) return;
        st.nq = 0;
    } else if (st.type == 4) {
        if (st.nq < 3) st.v[st.nq++] = nv;
        else { st.v[0] = st.v[1]; st.v[1] = st.v[2]; st.v[2] = nv; }
        if (st.nq < 3) return;
    } else {
        if (st.nq < 3) st.v[st.nq++] = nv;
        else { st.v[1] = st.v[2]; st.v[2] = nv; }
        if (st.nq < 3) return;
    }
    if (!draw) return;
    for (int k = 0; k < 3; ++k) {
        GpuNativeVertex t = st.v[k];
        if (st.flat) std::memcpy(t.c, st.v[2].c, 16);   // flat: the last vertex's colour
        st.tri.push_back(t);
    }
}

void ScrReg(uint32_t d, uint64_t v, uint64_t hiw, bool packed) {
    ScrState& st = g_scr;
    if (!packed) {
        if (st.rl == 0) return;   // REGLIST padding
        st.rl--;
    }
    auto f32 = [](uint32_t u) { float f; std::memcpy(&f, &u, 4); return f; };
    switch (d) {
    case 0x1:   // RGBAQ
        if (packed) {
            st.rgba[0] = float(v & 0xff); st.rgba[1] = float((v >> 32) & 0xff);
            st.rgba[2] = float(hiw & 0xff); st.rgba[3] = float((hiw >> 32) & 0xff);
            st.q = st.q_held;
        } else {
            for (int k = 0; k < 4; ++k) st.rgba[k] = float((v >> (8 * k)) & 0xff);
            st.q = f32(uint32_t(v >> 32));
        }
        break;
    case 0x2:   // ST (PACKED: Q is held for the next RGBAQ)
        st.st[0] = f32(uint32_t(v));
        st.st[1] = f32(uint32_t(v >> 32));
        if (packed) st.q_held = f32(uint32_t(hiw));
        break;
    case 0x3:   // UV
        st.uv[0] = float(v & 0x3fff) / 16.0f;
        st.uv[1] = float((v >> (packed ? 32 : 16)) & 0x3fff) / 16.0f;
        break;
    case 0xa:   // FOG
        st.fog = float(packed ? (hiw >> 36) & 0xff : (v >> 56) & 0xff);
        break;
    case 0x4: case 0xc: {   // XYZF2 / XYZF3
        float x, y, z, f;
        bool adc = false;
        if (packed) {
            x = float(v & 0xffff) / 16.0f; y = float((v >> 32) & 0xffff) / 16.0f;
            z = float((hiw >> 4) & 0xffffff); f = float((hiw >> 36) & 0xff); adc = (hiw >> 47) & 1;
        } else {
            x = float(v & 0xffff) / 16.0f; y = float((v >> 16) & 0xffff) / 16.0f;
            z = float((v >> 32) & 0xffffff); f = float((v >> 56) & 0xff);
        }
        st.fog = f;
        ScrKick(x, y, z, f, d == 0x4 && !adc);
        break;
    }
    case 0x5: case 0xd: {   // XYZ2 / XYZ3
        float x, y, z;
        bool adc = false;
        if (packed) {
            x = float(v & 0xffff) / 16.0f; y = float((v >> 32) & 0xffff) / 16.0f;
            z = float(uint32_t(hiw)); adc = (hiw >> 47) & 1;
        } else {
            x = float(v & 0xffff) / 16.0f; y = float((v >> 16) & 0xffff) / 16.0f; z = float(uint32_t(v >> 32));
        }
        ScrKick(x, y, z, st.fog, d == 0x5 && !adc);
        break;
    }
    default:
        break;
    }
}

void ScrEnd() {
    g_scr_cap = false;
    ScrState& st = g_scr;
    if (st.tri.empty()) return;
    const uint32_t n = uint32_t(st.tri.size());
    g_nbatch++;
    g_nvert += n;
    FbFrame& f = FrameOf(st.s.frame);
    Geo g = {};
    for (int k = 0; k < 4; ++k) g.scale[k] = g.cscale[k] = 1.0f;
    if (f.geos.empty() || std::memcmp(&f.geos.back(), &g, sizeof g)) f.geos.push_back(g);
    uint32_t first;
    std::memcpy(xsgskin::Put(n, sizeof(GpuNativeVertex), &first), st.tri.data(), n * sizeof(GpuNativeVertex));
    const uint32_t state = Place(f, std::move(st.s));
    if (g_keep) {   // no draw key: how many of the same state and texture came before it
        const State& s = f.states[state];
        const uint64_t k = (s.prim ^ s.tex0 * 0x9e3779b97f4a7c15ull ^ s.test * 0xff51afd7ed558ccdull) * 0xc4ceb9fe1a85ec53ull;
        g_id = {uint32_t(k >> 32), 0, n, {}};
        for (size_t i = 0; i < f.ids.size(); ++i) g_id.occ += f.ids[i].key == g_id.key && f.rows[i].obj & kScreen;
    }
    Add(f, kList, state, uint32_t(f.geos.size() - 1), n, 0, first, kScreen);
}
}  // namespace

void Batch(uint32_t kind, uint32_t nvert, const uint8_t* payload, uint32_t len) {
    xsgprof::Scope ps(xsgprof::Batch);
    if (kind == GPU_NATIVE_SCREEN_BEGIN || kind == GPU_NATIVE_SCREEN_END) {
        if (g_scr_cap) ScrEnd();
        g_scr_on = g_on && kind == GPU_NATIVE_SCREEN_BEGIN;
        return;
    }
    if (kind == GPU_NATIVE_OBJECT) {   // the object (actor + 1) of the batches that follow
        g_obj = int(nvert);
        if (g_sky) g_sky = 0, g_same = false;
        return;
    }
    if (kind == GPU_NATIVE_SKY) {
        g_sky = nvert;
        g_same = false;
        return;
    }
    if (kind == GPU_NATIVE_CAMERA) {
        g_obj = 0;   // a new scene pass: no object until its models mark theirs
        if (len < sizeof(GpuNativeCamera)) return;
        const GpuNativeCamera* c = reinterpret_cast<const GpuNativeCamera*>(payload);
        auto cam = std::make_shared<Camera>();
        std::memcpy(cam->vp, c->vp, 64);
        std::memcpy(cam->scale, c->scale, 16);
        std::memcpy(cam->offset, c->offset, 16);
        cam->valid = Invert4(cam->vp, cam->inv);
        g_cam = cam->valid ? cam : nullptr;
        g_same = false;
        return;
    }
    if (kind == GPU_NATIVE_CULLED) {   // nothing of it to draw, but the scene is drawn into this buffer
        if (len < 32 || !g_on) return;
        const uint32_t* tag = reinterpret_cast<const uint32_t*>(payload);
        g_env_pending = false;
        for (uint32_t k = 0; k < std::min(nvert, 2u); ++k) FxNative(tag + 4 * k, 0);
        if (!Near()) return;
        FbFrame& f = FrameOf(g_reg[R_FRAME_1 + Context(tag)]);
        if (!f.states.empty()) return;
        f.states.emplace_back();   // the frame's first batch says what it looks like (MakeRegion)
        SnapRegs(f.states.back(), tag);
        g_same = false;
        return;
    }
    if (kind == GPU_NATIVE_SET2_ENV) {   // the env pass's A+D state has been kicked: snapshot it now
        if (!g_env_pending) return;
        g_env_pending = false;
        if (!g_on) return;
        FxNative(g_env.b->tag1010, 1);   // the env pass packet is kicked next
        if (Near()) AddSkin(g_env.b->tag1010, g_env, 2);
        return;
    }
    if (kind == GPU_NATIVE_CONST_STRIP) {
        g_strip.ok = len >= sizeof g_strip.b;
        if (!g_strip.ok) return;
        std::memcpy(&g_strip.b, payload, sizeof g_strip.b);
        g_strip.g = {};
        std::memcpy(&g_strip.g, payload, offsetof(GpuNativeBatch, tag));   // (the same up to there)
        static_assert(offsetof(GpuNativeBatch, tag) == offsetof(Geo, mprev), "Geo begins as GpuNativeBatch does");
        g_strip.serial = 0;
        return;
    }
    if (!g_on) {   // off, or it could not be set up: nobody draws or clears a frame.  What is only sent when it changes is kept
        if (kind == GPU_NATIVE_CONST_SKIN || kind == GPU_NATIVE_SET2_PALETTE) xsgskin::Message(kind, nvert, payload, len, nullptr);
        return;
    }
    if (g_keep && len >= sizeof(GpuNativeHead)) {
        const GpuNativeHead& h = *reinterpret_cast<const GpuNativeHead*>(payload);
        g_id = {h.key, h.occ, nvert, {}};
        if (kind != GPU_NATIVE_SET2 && len >= sizeof h + 12) std::memcpy(g_id.p, payload + sizeof h, 12);   // (P comes first in either vertex)
    }
    if (kind != GPU_NATIVE_SET0_STRIP) {
        xsgskin::Draw d;
        {
            xsgprof::Scope ps(xsgprof::BatchSkin);
            if (!xsgskin::Message(kind, nvert, payload, len, &d)) {
                if (kind != GPU_NATIVE_CONST_SKIN) g_env_pending = false;
                return;
            }
        }
        g_env_pending = false;
        g_nbatch++;
        g_nvert += nvert;
        // Two-pass programs kick one packet with both tags (1011, 1012).
        FxNative(d.b->tag1011, d.variant == 2 ? 2 : 1);
        if (d.variant == 2) FxNative(d.b->tag1012, 0);   // pass 2's frame buffer (context 2) too
        if (d.variant == 3) { g_env = d; g_env_pending = true; }
        if (!Near()) return;
        AddSkin(d.b->tag1011, d, 0);
        if (d.variant == 2) AddSkin(d.b->tag1012, d, 1);
        return;
    }
    if (!g_strip.ok || nvert < 1 || len < sizeof(GpuNativeHead) + nvert * sizeof(GpuNativeVertex) + (nvert + 31) / 32 * 4) return;
    g_nbatch++;
    g_nvert += nvert;
    FxNative(g_strip.b.tag, 1);
    const GpuNativeHead& h = *reinterpret_cast<const GpuNativeHead*>(payload);
    const GpuNativeVertex* pv = reinterpret_cast<const GpuNativeVertex*>(payload + sizeof h);
    static const bool want = xsgskin::MvWanted();
    static std::vector<GpuNativeVertex> hv;   // with last frame's positions
    if (want) {
        hv.assign(pv, pv + nvert);
        Geo g = g_strip.g;
        std::memset(g.mprev, 0, sizeof g.mprev);
        g.prev[0] = xsgskin::Set0Prev(h, g.m, pv, nvert, hv.data(), g.mprev) ? 1.0f : 0.0f;
        if (std::memcmp(&g, &g_strip.g, sizeof g)) g_strip.serial = 0;
        g_strip.g = g;
    }
    if (!Near()) return;
    uint32_t state;
    FbFrame& f = StateFor(g_strip.b.tag, &state);
    f.when = h.frame;
    // The GS draws no strip triangle whose last vertex has ADC set: the program sets it for
    // a vertex outside the clip guard band and the two after it (it has no clipper), so a
    // triangle crossing the camera never reaches the GS. Drawn here it can cover the whole
    // screen (#3: the Mission Key close-up, solid gray). Such batches become a triangle list.
    static const bool adc_on = xsgcfg::GetInt("debug.native_adc") != 0;   // 0: A/B test switch
    const uint32_t* adc = reinterpret_cast<const uint32_t*>(pv + nvert);
    if (want) pv = hv.data();
    uint32_t off = 0;
    for (uint32_t i = 0; i < nvert && adc_on; i += 32) off += uint32_t(__builtin_popcount(adc[i >> 5] & (i ? ~0u : ~3u)));
    uint32_t n = nvert, first;
    if (!off) {
        std::memcpy(xsgskin::Put(n, sizeof *pv, &first), pv, n * sizeof *pv);
    } else {
        n = nvert < 2 + off ? 0 : (nvert - 2 - off) * 3;
        if (!n) return;
        uint8_t* w = xsgskin::Put(n, sizeof *pv, &first);
        for (uint32_t i = 2; i < nvert; ++i)
            if (!(adc[i >> 5] >> (i & 31) & 1)) {
                std::memcpy(w, &pv[i - 2], 3 * sizeof *pv);
                w += 3 * sizeof *pv;
            }
    }
    Add(f, off ? kList : kStrip, state, GeoIn(f), n, 0, first, 0);
}

void Vsync(uint32_t frame, ParallelGS::GSInterface& gs, bool show) {
    g_last_vsync = frame;
    g_obj = 0;   // batches of the next frame carry no object id until a model marks one
    g_sky = 0;
    xsgsky::Vsync();
    {
        xsgprof::Scope ps(xsgprof::FxVsync);
        xsgfx::Vsync(frame, gs);   // first: it closes the post phase of the frame just drawn
    }
    {
        xsgprof::Scope ps(xsgprof::Other);
        xsgskin::Vsync(frame);
    }
    {   // the buffers on display (and the sources of whole-frame copies of them): screen batches draw into these
        const uint32_t f = DisplayFbp(gs);
        g_shown[f] = g_vsyncs;
        if (auto c = g_fb_copy.find(f); c != g_fb_copy.end() && g_vsyncs - c->second.vsync <= 4) g_shown[c->second.src] = g_vsyncs;
        if (g_shown.size() > 16) g_shown.clear();
    }
    std::unique_lock<std::mutex> drawing(g_draw_lock, std::defer_lock);
    if (g_keep) drawing.lock();
    // Under a native menu nothing is put together but the last picture of the scene, and what the game makes of that: what is there
    // when the menu closes.
    const bool changed = xsgfx::Covered(!show, DisplayFbp(gs));
    if (g_live && (show || changed || SceneEnds(gs))) Live(gs);
    if (g_keep) {
        drawing.unlock();
        Shown();
        drawing.lock();
    }
    if (g_shots.count(frame)) Shot(frame, gs);
    if (frame % 600 == 0 && xsgprof::g_on)
        Log("vsync %u: screen tags %llu: %llu not triangles, %llu blended, %llu no Z test, %llu no vertices, %llu not shown, %llu taken",
            frame, (unsigned long long)g_scr_n[0], (unsigned long long)g_scr_n[1], (unsigned long long)g_scr_n[2],
            (unsigned long long)g_scr_n[3], (unsigned long long)g_scr_n[4], (unsigned long long)g_scr_n[5], (unsigned long long)g_scr_n[6]);
    if (frame % 600 == 0)
        Log("vsync %u: %llu batches, %llu vertices, %llu live composites so far (%llu with batches after deferred effects: %llu, "
            "in %llu places)", frame, (unsigned long long)g_nbatch, (unsigned long long)g_nvert, (unsigned long long)g_live_frames,
            (unsigned long long)g_late_n[0], (unsigned long long)g_late_n[1], (unsigned long long)g_late_n[2]);
    // Texture images whose decoded texture only the image cache still holds are gone.
    if (xsgprof::g_on && frame % 600 == 0 && g_rec_n) {
        char b[512];
        int o = std::snprintf(b, sizeof b, "[prof] live-record per frame (%llu):", (unsigned long long)g_rec_n);
        for (int i = 0; i < RecParts; ++i) {
            o += std::snprintf(b + o, sizeof b - o, " %s %.2f", kRecName[i], double(g_rec_ns[i]) * 1e-6 / double(g_rec_n));
            g_rec_ns[i] = 0;
        }
        g_rec_n = 0;
        Log("%s ms", b);
        if (g_mid_prof.n) {   // (g_draw_lock is held here)
            Log("[prof] pictures in between (%u): %.2f ms on the GPU each", g_mid_prof.n, g_mid_prof.ms / g_mid_prof.n);
            g_mid_prof.ms = 0, g_mid_prof.n = 0;
        }
        if (g_post_n) {
            o = std::snprintf(b, sizeof b, "[prof] post on the GPU per frame (%llu):", (unsigned long long)g_post_n);
            for (int i = 0; i < PostParts; ++i) {
                o += std::snprintf(b + o, sizeof b - o, " %s %.2f", kPostName[i], g_post_ms[i] / double(g_post_n));
                g_post_ms[i] = 0;
            }
            g_post_n = 0;
            Log("%s ms", b);
        }
    }
    TrimTextures(uint32_t(g_vsyncs));
    KeepWanted();
    if (g_fb.size() > 8) g_fb.clear();
    g_vsyncs++;
    g_same = false;
    xsgprof::Vsync(frame);
}

const Vulkan::ImageHandle& LiveImage(uint32_t* fb_w, uint32_t* fb_h, uint32_t* margin) {
    *fb_w = g_live_w;
    *fb_h = g_live_h;
    if (margin) *margin = g_live_mx;
    return g_live_img;
}

int Scale() { return g_scale; }

std::vector<uint32_t> DecodeMirrorTexture(uint64_t tex0, uint64_t texa, uint32_t* w, uint32_t* h) {
    XferSync();
    uint32_t p0, np;
    const uint32_t tbw = std::max(1u, Bits(tex0, 14, 6));
    PageRange(Bits(tex0, 0, 14), tbw, Bits(tex0, 20, 6), 1u << std::min(10u, Bits(tex0, 30, 4)), &p0, &np);
    if ((1u << std::min(10u, Bits(tex0, 26, 4))) > tbw * 64) np = 512;   // wider than its buffer: rows run on into later pages
    Settle(p0, np);
    return DecodeTexture(g_mem.data(), tex0, texa, w, h, g_cbuf.slot);
}
uint64_t RegionTex0(uint64_t tex0, uint64_t clamp) {
    for (int k = 0; k < 2; ++k) {   // U, V: their mode, MIN or MSK, MAX or FIX, and TW or TH
        const uint32_t mode = Bits(clamp, 2 * k, 2), lo = Bits(clamp, 4 + 20 * k, 10), hi = Bits(clamp, 14 + 20 * k, 10);
        const int at = 26 + 4 * k;
        if (mode < 2) continue;
        uint32_t size = Bits(tex0, at, 4);
        while ((mode == 2 ? hi : lo | hi) >> size) ++size;
        tex0 = (tex0 & ~(15ull << at)) | uint64_t(size) << at;
    }
    return tex0;
}
uint64_t ClutHash() { return g_cbuf.hash; }
void ClutColours(uint64_t tex0, uint64_t texa, uint32_t out[256]) { ClutColours(tex0, texa, g_cbuf.slot, out); }
uint32_t MirrorGen() { return g_upload_gen; }
uint32_t TextureGen(uint64_t tex0) {
    uint32_t p0, np, gen = 0;
    PageRange(Bits(tex0, 0, 14), std::max(1u, Bits(tex0, 14, 6)), Bits(tex0, 20, 6), 1u << std::min(10u, Bits(tex0, 30, 4)), &p0, &np);
    for (uint32_t i = 0; i < np; ++i) gen = std::max(gen, g_page_gen[(p0 + i) & 511]);
    const uint32_t cpage = Bits(tex0, 37, 14) / 32;
    return std::max(gen, std::max(g_page_gen[cpage & 511], g_page_gen[(cpage + 1) & 511]));
}
uint64_t TextureHash(uint64_t tex0) {
    XferSync();
    uint32_t p0, np;
    PageRange(Bits(tex0, 0, 14), std::max(1u, Bits(tex0, 14, 6)), Bits(tex0, 20, 6), 1u << std::min(10u, Bits(tex0, 30, 4)), &p0, &np);
    uint64_t h = 1469598103934665603ull;
    for (uint32_t i = 0; i < np; ++i) h = (h ^ PageHash((p0 + i) & 511)) * 1099511628211ull;
    return h;
}
uint32_t TextureGenMin(uint64_t tex0) {
    uint32_t p0, np, gen = ~0u;
    PageRange(Bits(tex0, 0, 14), std::max(1u, Bits(tex0, 14, 6)), Bits(tex0, 20, 6), 1u << std::min(10u, Bits(tex0, 30, 4)), &p0, &np);
    for (uint32_t i = 0; i < np; ++i) gen = std::min(gen, g_page_gen[(p0 + i) & 511]);
    return np ? gen : 0;
}
uint32_t PageGen(uint32_t page) { return g_page_gen[page & 511]; }
uint32_t UploadGen() { return g_upload_gen; }
bool KnownImage(const uint8_t** data, uint64_t* gpu) {
    const Known* k = g_known_now;
    g_known_now = nullptr;
    if (!k || !k->gpu) return false;
    *data = k->data.get();
    *gpu = k->gpu->get_device_address();
    return true;
}
std::vector<uint32_t> DecodeVramTexture(const uint8_t* vram, uint64_t tex0, uint64_t texa, uint32_t* w, uint32_t* h) {
    return DecodeTexture(vram, tex0, texa, w, h);
}

Vulkan::BufferDomain StreamDomain(const Vulkan::Device& dev, bool prefer_device) {
    static int bar = -1;   // 1: a large host-visible VRAM heap
    if (bar < 0) {
        const VkPhysicalDeviceMemoryProperties& mp = dev.get_memory_properties();
        VkDeviceSize best = 0;
        for (uint32_t i = 0; i < mp.memoryTypeCount; ++i) {
            const VkMemoryPropertyFlags f = mp.memoryTypes[i].propertyFlags;
            if ((f & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT) && (f & VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT))
                best = std::max(best, mp.memoryHeaps[mp.memoryTypes[i].heapIndex].size);
        }
        bar = best > (1ull << 30) ? 1 : 0;
        if (const char* s = xsgcfg::CStr("debug.rebar"); s && *s) bar = std::atoi(s) != 0;
        Log("host-visible VRAM heap %llu MiB: streamed buffers in %s", (unsigned long long)(best >> 20),
            bar ? "VRAM (Resizable BAR)" : "host memory (no Resizable BAR)");
    }
    if (!bar) return Vulkan::BufferDomain::Host;
    return prefer_device ? Vulkan::BufferDomain::LinkedDeviceHostPreferDevice : Vulkan::BufferDomain::LinkedDeviceHost;
}

void FrameAdvance() {
    std::unique_lock<std::mutex> drawing(g_draw_lock, std::defer_lock);
    if (g_keep) drawing.lock();
    if (++g_frame_epoch % 120 == 0) TrimPool();
}

}  // namespace xsgnative
