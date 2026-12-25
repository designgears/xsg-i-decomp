/*
 * xsg-gpu native renderer: effects at high resolution, exact ownership, GS
 * draw trace.  See native_fx.h and port/docs/NATIVE_RENDERER.md §7.
 */
#include "native_fx.h"
#include "menu/cfg.h"
#include "native.h"
#include "native_prof.h"
#include "gs_addr.h"

#include "context.hpp"
#include "device.hpp"
#include "gs_interface.hpp"
#include "ps2host/gs.h"
#include "thread_id.hpp"

#include <emmintrin.h>
#include <array>
#include <algorithm>
#include <bitset>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <condition_variable>
#include <deque>
#include <functional>
#include <map>
#include <mutex>
#include <thread>
#include <memory>
#include <set>
#include <string>
#include <tuple>
#include <unordered_map>
#include <vector>

namespace xsgfx {
namespace {

const uint32_t kFx[] = {
#include "native_fx.comp.inc"
};
const uint32_t kFxLate[] = {
#include "native_fx_late.comp.inc"
};
const uint32_t kPlanes[] = {
#include "gs_planes.comp.inc"
};
const uint32_t kTexture[] = {
#include "gs_texture.comp.inc"
};

void Log(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
void Log(const char* fmt, ...) {
    char b[2048];
    va_list ap;
    va_start(ap, fmt);
    std::vsnprintf(b, sizeof b, fmt, ap);
    va_end(ap);
    std::fprintf(stderr, "[fx] %s\n", b);
}

inline uint32_t Bits(uint64_t v, int lo, int n) { return uint32_t(v >> lo) & uint32_t((1ull << n) - 1); }

/* ---------------------------------------------------------------- state */
Vulkan::Device* g_dev;
Vulkan::Program *g_prog, *g_late;                 // native_fx.comp, and its LATE variant
Vulkan::Program *g_planes, *g_texture;            // gs_planes.comp, and its TEXTURE variant
std::unique_ptr<ParallelGS::GSInterface> g_own;   // the ownership GS (on the main GS's device)
bool g_own_on = true;
/* Bytes that grow without zero-filling: the ownership stream is appended a qword at a time, so the
   append is a bounds test and a copy (std::vector::resize for 16 bytes was ~4 % of the thread). */
class Bytes {
public:
    Bytes() = default;
    Bytes(Bytes&& o) noexcept : p_(o.p_), n_(o.n_), cap_(o.cap_) { o.p_ = nullptr; o.n_ = o.cap_ = 0; }
    Bytes& operator=(Bytes&& o) noexcept { if (this != &o) { std::free(p_); p_ = o.p_; n_ = o.n_; cap_ = o.cap_; o.p_ = nullptr; o.n_ = o.cap_ = 0; } return *this; }
    Bytes(const Bytes&) = delete;
    Bytes& operator=(const Bytes&) = delete;
    ~Bytes() { std::free(p_); }
    size_t size() const { return n_; }
    size_t capacity() const { return cap_; }
    bool empty() const { return !n_; }
    uint8_t* data() { return p_; }
    const uint8_t* data() const { return p_; }
    void clear() { n_ = 0; }
    void swap(Bytes& o) { std::swap(p_, o.p_); std::swap(n_, o.n_); std::swap(cap_, o.cap_); }
    void reserve(size_t c) {
        if (c <= cap_) return;
        void* q = std::realloc(p_, c);
        if (!q) std::abort();
        p_ = static_cast<uint8_t*>(q);
        cap_ = c;
    }
    void resize(size_t n) {
        if (n > cap_) reserve(std::max(n, cap_ * 2 + 4096));
        n_ = n;
    }
    void append(const void* src, size_t len) {
        if (n_ + len > cap_) reserve(std::max(n_ + len, cap_ * 2 + 4096));
        std::memcpy(p_ + n_, src, len);
        n_ += len;
    }
private:
    uint8_t* p_ = nullptr;
    size_t n_ = 0, cap_ = 0;
};
Bytes g_obuf;                                       // pending ownership-GS data of the current message
uint32_t g_frame;                                  // vsync interval being drawn
std::vector<uint32_t> g_trace;
bool Tracing() {
    for (uint32_t t : g_trace)
        if (g_frame == t || g_frame == t + 1) return true;
    return false;
}

/* Marker: FOGCOL; the GS writes (F*C + (255-F)*FOGCOL) >> 8 with F = 0. */
const uint32_t kMarker = 0x5be713;   // FOGCOL (B, G, R) = 0x5b, 0xe7, 0x13
uint32_t MarkerOut() {
    uint32_t m = 0;
    for (int k = 0; k < 24; k += 8) m |= ((((kMarker >> k) & 255) * 255) >> 8) << k;
    return m;
}

struct GpuPrim {
    float xy[3][4];
    float col[3][4];
    float q[4];
    float fog[4];       // F per vertex; w: FOGCOL (bits)
    uint32_t z[4];
    uint32_t kind[4];
    uint32_t tex[4];
    uint32_t st[4];
    uint32_t fb[4];
    int32_t sc[4];
    int32_t tsz[4];
};
static_assert(sizeof(GpuPrim) == 4 * (12 + 12 + 4 * 9), "std430 layout");

struct Tex {
    uint32_t w, h;
    std::vector<uint32_t> px;
    uint64_t tex0 = 0, texa = 0;
    bool from_snap = false;   // decoded at Replay from the trigger-time GS memory
    std::array<uint32_t, 256> clut;           // ... with these colours (indexed formats)
    uint32_t replay = 0;                      // ... for this ReplayList
    Vulkan::ImageHandle img;
    std::shared_ptr<struct Held> held;        // it is a picture of ours; the rest only if that cannot be had
};
/* A copy the game makes of a part of the frame, x, y, w, h, into another buffer (HeldCopy): when the first `at` primitives are drawn. */
struct Copied {
    uint32_t at;
    int x, y, w, h, dx, dy;
    std::shared_ptr<struct Held> to;
};

struct PostFrame {
    uint32_t nat_frame = ~0u;      // vsync interval of its native batches
    bool active = false;           // post phase running (until vsync)
    bool done = false;             // post phase of a finished frame
    bool bad = false;
    std::string why, trigger;
    uint64_t texels = 0;
    uint32_t fbw = 8, psm = 0, zbp = 0, zpsm = 0;
    bool snapped = false;                     // g_snap[fbp] holds the pre-effect VRAM
    uint32_t trig_gen = 0;                    // upload generation at the trigger
    std::set<uint32_t> post_drawn;            // other FBPs the GS drew into after the trigger
    std::map<std::tuple<uint64_t, uint64_t, uint64_t>, std::shared_ptr<Tex>> snap_tex;   // one decode per texture
    uint32_t nat_zbp[4], nzbp = 0;            // Z buffers of its native batches (the composite decodes them)
    std::vector<GpuPrim> prims;
    std::vector<std::shared_ptr<Tex>> texs;   // per prim (null: none / frame)
    uint32_t loose = 0;                       // Deferred
    bool still = false;                       // all that is drawn into a buffer without native batches (StillDraw)
    std::shared_ptr<Held> pic;                // what the native batches and all this make (g_post)
    std::vector<std::shared_ptr<Tex>> held;   // the textures that are pictures of ours
    std::vector<Copied> copies;
};
std::map<uint32_t, PostFrame> g_post;

/* What a frame buffer of the GS's holds, as a picture of ours (NATIVE_RENDERER.md §13).  The game does not draw its scene anew for
   every picture it shows: it pauses, fades out or tears up one it has, with copies of whole buffers and sprites that
   read them.  The GS has those pictures too, but 4:3 and at 1x. */
struct Held {
    uint32_t w = 512, h = 448, mx = 0;        // as native.h LiveImage's, at scale s
    int s = 0;
    Vulkan::ImageHandle img;                  // the colours and the GS's alpha, GENERAL; null: not put together yet, or lost
    std::unique_ptr<PostFrame> todo;          // how it is made: what the GS drew over `from` (null: over black)
    std::shared_ptr<Held> from;               // without `todo`: as good as this one
    Vulkan::ImageHandle fit;                  // img for a window of another shape, or another scale
    uint32_t fit_mx = 0;
    int fit_s = 0;
};
struct Content {
    enum How { Batches, Still, Copy } how = Batches;   // how it came to be, the last time
    std::shared_ptr<Held> pic;                // null: not known, or nothing of ours
    uint32_t frame = ~0u;                     // the vsync interval that was in
    bool native = false;                      // there is something of ours to be seen in it
    float seen = 0;                           // (not yet: how much of it was drawn from pictures of ours, in pixels)
    std::bitset<32 * 28> other;               // the 16 x 16 pixels that something else covers
    uint32_t of = ~0u, at = 0;                // Copy: of this buffer in the middle of its scene, after so many of its deferred effects
};
std::map<uint32_t, Content> g_content;        // per FBP
std::vector<uint32_t> g_rt_want;              // render targets the snapshots of this moment lack (Record)
bool g_covered;                               // one of the native menus lies over the picture (Covered)
bool Known(const Held& h) { return h.img || h.todo || (h.from && Known(*h.from)); }
bool HeldOn() {
    static const bool on = !(xsgcfg::CStr("debug.fx_held") && std::atoi(xsgcfg::CStr("debug.fx_held")) == 0);   // 0: as before there was this
    return on;
}
/* Deferred effects (the battle's sparks, barriers, glows): blended draws into a buffer that
   native batches drew into this frame, recorded and redrawn at S× over the composite instead of
   left to the 1x GS (whose pixels would take the scene behind them down to 1x).  The ownership GS
   does not draw them (their vertex kicks lose their drawing bit there), so the native pixels under
   them stay owned; the composite takes the GS colour inside their boxes from the ownership GS,
   which has the scene without them.  Per FBP; nat_frame as g_post's. */
std::map<uint32_t, PostFrame> g_ov;
struct OvBox { float x0, y0, x1, y1; };
struct VetoList { uint32_t frame = ~0u; std::vector<OvBox> boxes; };
/* Per FBP: the triangles (sprites as two) of GS draws gated by DATE that read a copy of a frame
   (Draw), the frame they were drawn in; Planes hands the pixels they cover back to the GS. */
struct FrTris { uint32_t frame = ~0u; std::vector<std::array<float, 6>> tris; };
std::map<uint32_t, FrTris> g_fr_tris;
struct CopyDst { uint32_t bp, blocks, frame; };
std::vector<CopyDst> g_copy_dst;   // this frame's GS-side (local -> local) copies (SetReg TRXDIR 2)
bool OverlapsCopy(uint64_t tex0);   // below
std::map<uint32_t, std::vector<OvBox>> g_ov_box;
bool g_kick_rw;      // the vertex kick being parsed can be rewritten for the ownership GS
bool g_defer_kick;   // ... and it was deferred: rewrite it so the ownership GS does not draw
/* The near half of the game's soft focus (DefocusMainType02 and 03): the frame is copied into another buffer, there all that lies behind
   the focus is blackened by its depth, and the rest is blended back over the frame, some times over.  Per FBP that has such a copy in this
   vsync interval: whose it is, the depth it is left from on, and the number of post draws with the last of the blends (NearTint). */
struct NearCopy { uint32_t of; uint32_t z = 0; size_t at = 0; };
std::map<uint32_t, NearCopy> g_near;
uint64_t g_ndefer;
uint64_t g_nrefuse[8];   // blended draws over native content not deferred: 0 not rewritable, 1 point/line, 2 texture, 3 record
/* The memory of both GSes at the post-phase trigger, per FBP: 4 MB buffers on the GPU of which only
   the pages the frame needs are copied; kept across frames so they are not reallocated. */
struct SnapVram {
    Vulkan::BufferHandle main, own;
};
std::map<uint32_t, SnapVram> g_snap;
std::set<uint32_t> g_drawn;      // FBPs drawn this interval
std::set<uint32_t> g_rendered;   // FBPs the GS has ever drawn into (render targets)
std::map<uint32_t, uint32_t> g_rt_read;
std::map<uint32_t, uint32_t> g_rt_gen;    // render-target FBP -> upload generation when the GS last drew into it   // render-target FBP -> frame an effect last read it as a texture

/* ---------------------------------------------------------------- GIF parse with vertices */
struct Vtx {
    uint32_t x, y, z;     // 12.4 fixed, Z
    uint8_t r, g, b, a, f;
    float s, t, q;
    uint32_t u, v;
};

struct Gs {
    uint64_t reg[256] = {};
    uint8_t rgba[4] = {0x80, 0x80, 0x80, 0x80};
    float q = 1.0f, s = 0, t = 0;
    float iq = 1.0f;    // the Q a packed ST carries: RGBAQ's from the next packed RGBAQ on; 1 again at every GIF tag
    uint32_t u = 0, v = 0, fog = 0;
    Vtx vq[3];
    int nv = 0;
} g;

uint32_t g_native_next;   // PATH1 GIF tags still to come from the last native batch
bool g_native_plain;      // ... whose texture cannot be told in the ownership GS (NativeNext)
bool g_in_native, g_snap_req;
// A local->local copy during a post phase: its destination bytes, refreshed in the
// snapshots from the GS memory right after the copy (the effect samples them).
bool g_copy_req;
uint32_t g_copy_off, g_copy_len;
uint64_t g_ndraw, g_npost_frames, g_nbad, g_ncancel;
bool g_marked;         // the ownership GS has the marker's registers (OwnMark), not the game's

bool g_trace_def;   // the primitive being traced was deferred (g_ov)
/* trace: consecutive primitives with the same state */
struct Run {
    bool open = false;
    uint64_t key[12];
    uint32_t n = 0, path = 0;
    bool native = false;
    int x0, y0, x1, y1;
    float s0, t0, s1, t1;
    uint32_t c0;
} g_run;

void FlushRun() {
    Run& r = g_run;
    if (!r.open) return;
    r.open = false;
    const uint64_t prim = r.key[0], tex0 = r.key[1], frame = r.key[4], zbuf = r.key[5], test = r.key[6], alpha = r.key[7];
    Log("v%u p%u %s prim %u%s%s%s%s ctx%u x%u | FRAME fbp %#x fbw %u psm %#x msk %08x | ZBUF zbp %#x psm %#x msk %u | "
        "TEST %08x ALPHA %#llx | TEX0 tbp %#x tbw %u psm %#x %ux%u tcc %u tfx %u cbp %#x | CLAMP %#llx TEX1 %#llx | "
        "rect (%d,%d)-(%d,%d) uv (%.1f,%.1f)-(%.1f,%.1f) rgba %08x | FBA %u PABE %u DTHE %u COLCLAMP %u",
        g_frame, r.path, (prim >> 20) & 1 ? "DEF" : r.native ? "NAT" : "gs ", Bits(prim, 0, 3), Bits(prim, 4, 1) ? " TME" : "",
        Bits(prim, 6, 1) ? " ABE" : "", Bits(prim, 8, 1) ? " FST" : "", Bits(prim, 5, 1) ? " FGE" : "",
        Bits(prim, 9, 1), r.n, Bits(frame, 0, 9), Bits(frame, 16, 6), Bits(frame, 24, 6), Bits(frame, 32, 32),
        Bits(zbuf, 0, 9), Bits(zbuf, 24, 4), Bits(zbuf, 32, 1), uint32_t(test), (unsigned long long)alpha,
        Bits(tex0, 0, 14), Bits(tex0, 14, 6), Bits(tex0, 20, 6), 1u << Bits(tex0, 26, 4), 1u << Bits(tex0, 30, 4),
        Bits(tex0, 34, 1), Bits(tex0, 35, 2), Bits(tex0, 37, 14), (unsigned long long)r.key[2],
        (unsigned long long)r.key[3], r.x0, r.y0, r.x1, r.y1, r.s0, r.t0, r.s1, r.t1, r.c0, Bits(r.key[8], 0, 1),
        Bits(r.key[9], 0, 1), Bits(r.key[10], 0, 1), Bits(r.key[11], 0, 1));
}

void TraceDraw(uint32_t path, const Vtx* v, int n) {
    const uint64_t prim = g.reg[0x00];
    const int c = Bits(prim, 9, 1);
    const uint64_t xyoff = g.reg[0x18 + c];
    uint64_t key[12] = {(prim & 0x7ff) | (g_trace_def ? 1ull << 20 : 0), g.reg[0x06 + c] & ~(7ull << 61), g.reg[0x08 + c], g.reg[0x14 + c],
                        g.reg[0x4c + c], g.reg[0x4e + c], g.reg[0x47 + c], g.reg[0x42 + c], g.reg[0x4a + c],
                        g.reg[0x49], g.reg[0x45], g.reg[0x46]};
    Run& r = g_run;
    if (r.open && (r.path != path || r.native != g_in_native || std::memcmp(r.key, key, sizeof key))) FlushRun();
    int x0 = 1 << 30, y0 = 1 << 30, x1 = -(1 << 30), y1 = -(1 << 30);
    float s0 = 1e30f, t0 = 1e30f, s1 = -1e30f, t1 = -1e30f;
    const bool fst = Bits(prim, 8, 1);
    const float tw = float(1u << Bits(key[1], 26, 4)), th = float(1u << Bits(key[1], 30, 4));
    for (int i = 0; i < n; ++i) {
        const int x = (int(v[i].x) - int(Bits(xyoff, 0, 16))) / 16, y = (int(v[i].y) - int(Bits(xyoff, 32, 16))) / 16;
        x0 = std::min(x0, x); y0 = std::min(y0, y); x1 = std::max(x1, x); y1 = std::max(y1, y);
        const float s = fst ? v[i].u / 16.0f : v[i].s / v[i].q * tw, t = fst ? v[i].v / 16.0f : v[i].t / v[i].q * th;
        s0 = std::min(s0, s); t0 = std::min(t0, t); s1 = std::max(s1, s); t1 = std::max(t1, t);
    }
    if (!r.open) {
        r.open = true;
        std::memcpy(r.key, key, sizeof key);
        r.n = 0;
        r.path = path;
        r.native = g_in_native;
        r.x0 = x0; r.y0 = y0; r.x1 = x1; r.y1 = y1;
        r.s0 = s0; r.t0 = t0; r.s1 = s1; r.t1 = t1;
        r.c0 = uint32_t(v[n - 1].r) | uint32_t(v[n - 1].g) << 8 | uint32_t(v[n - 1].b) << 16 | uint32_t(v[n - 1].a) << 24;
    }
    r.n++;
    r.x0 = std::min(r.x0, x0); r.y0 = std::min(r.y0, y0); r.x1 = std::max(r.x1, x1); r.y1 = std::max(r.y1, y1);
    r.s0 = std::min(r.s0, s0); r.t0 = std::min(r.t0, t0); r.s1 = std::max(r.s1, s1); r.t1 = std::max(r.t1, t1);
}

void Bad(PostFrame& pf, const char* why) {
    if (!pf.bad) {
        pf.bad = true;
        pf.why = why;
        g_nbad++;
    }
}

/* Does [tbp, tbp + size) overlap the frame buffer at fbp (512 x 448 x 32 bits)? */
bool Overlaps(uint32_t tbp, uint32_t tsize_blocks, uint32_t fbp_blocks) {
    const uint32_t fb_blocks = 512 * 448 * 4 / 256;
    return tbp < fbp_blocks + fb_blocks && fbp_blocks < tbp + tsize_blocks;
}

/* ---- what the buffers hold (Held) ---- */
/* Frames with a scene read those pictures only where the GS's own do not reach: at 4:3 they are the PS2's to the pixel. */
bool Wide() { return xsgnative::WideW() > 512; }
/* The deferred effects of the frame that is being drawn into a buffer. */
PostFrame& OverlayNow(uint32_t fbp) {
    PostFrame& ov = g_ov[fbp];
    if (ov.nat_frame != g_frame) {
        ov = PostFrame();
        ov.nat_frame = g_frame;
        g_ov_box[fbp].clear();
    }
    return ov;
}
/* The picture that a texture read by a draw into buffer `into` is, if it is another buffer's and there is something of ours in it. */
std::shared_ptr<Held> HeldAt(uint64_t tex0, uint32_t into) {
    const uint32_t tbp = Bits(tex0, 0, 14);
    if (tbp % 32 || Bits(tex0, 14, 6) != 8 || Bits(tex0, 20, 6) > 1) return nullptr;
    const auto it = g_content.find(tbp / 32);
    if (it == g_content.end() || !it->second.native) return nullptr;
    Content& k = it->second;
    // A copy of the very frame that is being drawn, from the middle of its scene: characters that refract what is behind them have it
    // made, over the picture that is being faded out.  Hardly ever is it read for more than that, so it is only taken when it is.
    if (k.of == into && k.frame == g_frame) {
        std::vector<Copied>& to = OverlayNow(into).copies;   // (in the order they were made)
        to.insert(std::upper_bound(to.begin(), to.end(), k.at, [](uint32_t at, const Copied& c) { return at < c.at; }), {k.at, 0, 0, 512, 448, 0, 0, k.pic});
        k.of = ~0u;
    }
    return k.pic;
}
/* A buffer's picture is from now on what the GS draws over `from` (null: over black). */
void Begin(Content& k, std::shared_ptr<Held> from) {
    auto h = std::make_shared<Held>();
    h->from = std::move(from);
    h->todo = std::make_unique<PostFrame>();
    const int c = Bits(g.reg[0x00], 9, 1);
    PostFrame& st = *h->todo;
    st.still = true;
    st.nat_frame = g_frame;
    st.fbw = std::max(1u, Bits(g.reg[0x4c + c], 16, 6));
    st.psm = Bits(g.reg[0x4c + c], 24, 6);
    st.zbp = Bits(g.reg[0x4e + c], 0, 9);
    st.zpsm = Bits(g.reg[0x4e + c], 24, 4);
    st.trig_gen = xsgnative::MirrorGen();
    k.how = Content::Still;
    k.pic = std::move(h);
    k.frame = g_frame;
    k.native = k.pic->from != nullptr;
    k.seen = 0;
    k.other.reset();
}
/* Something else is written over the memory from block bp on. */
void Overwritten(uint32_t bp, uint32_t blocks, uint32_t but = ~0u) {
    for (auto& [d, k] : g_content)
        if (d != but && k.pic && Overlaps(bp, blocks, d * 32)) k.pic.reset(), k.native = false;
}
/* The post phase of the frame that is being drawn begins, with the draw or the copy that comes now. */
void StartPost(PostFrame& pf, uint32_t path) {
    const uint64_t prim = g.reg[0x00];
    const int c = Bits(prim, 9, 1);
    const uint64_t frame = g.reg[0x4c + c], tex0 = g.reg[0x06 + c];
    pf.active = true;
    pf.done = false;
    pf.bad = false;
    pf.why.clear();
    pf.prims.clear();
    pf.texs.clear();
    pf.snap_tex.clear();
    pf.held.clear();
    pf.copies.clear();
    pf.fbw = std::max(1u, Bits(frame, 16, 6));
    pf.psm = Bits(frame, 24, 6);
    pf.zbp = Bits(g.reg[0x4e + c], 0, 9);
    pf.zpsm = Bits(g.reg[0x4e + c], 24, 4);
    pf.trig_gen = xsgnative::MirrorGen();
    pf.post_drawn.clear();
    g_snap_req = true;
    g_npost_frames++;
    {
        char b[256];
        std::snprintf(b, sizeof b, "path %u prim %#x TEX0 %#llx ALPHA %#llx TEST %#llx FRAME %#llx", path,
                      uint32_t(prim & 0x7ff), (unsigned long long)tex0, (unsigned long long)g.reg[0x42 + c],
                      (unsigned long long)g.reg[0x47 + c], (unsigned long long)frame);
        pf.trigger = b;
    }
}
/* A copy inside the GS's memory.  exact: between buffers of one width and format. */
void HeldCopy(uint32_t path, uint32_t sbp, uint32_t dbp, uint32_t blocks, int sx, int sy, int dx, int dy, int w, int h, bool exact) {
    if (!HeldOn()) return;
    exact &= sbp % 32 == 0 && dbp % 32 == 0 && sbp != dbp;
    const uint32_t from = sbp / 32, to = dbp / 32;
    const bool whole = exact && !(sx | sy | dx | dy) && w >= 512 && h >= 448;
    std::shared_ptr<Held> pic;
    if (auto it = g_content.find(from); exact && it != g_content.end() && it->second.native) pic = it->second.pic;
    // the effects of the frame it is taken out of, if that is being drawn: the copy is made between them
    PostFrame* now = nullptr;
    if (auto it = g_post.find(from); pic && it != g_post.end() && it->second.active) now = &it->second;
    else if (pic && pic->todo && pic->todo->nat_frame == g_frame) now = pic->todo.get();
    const auto old = g_content.find(to);
    const std::shared_ptr<Held> under = !whole && old != g_content.end() && old->second.native ? old->second.pic : nullptr;
    if (auto it = g_post.find(from); Wide() && pic && under && !now && it != g_post.end() && it->second.nat_frame == g_frame) {
        StartPost(it->second, path);   // (a part of the new scene goes into the picture that hides it, a battle's opening)
        now = &it->second;
    }
    Overwritten(dbp, blocks);
    if (!whole && !under) return;
    if (whole && !pic) { g_content[to] = {Content::Copy, nullptr, g_frame}; return; }
    if (!whole && !(pic && now)) return;
    const auto scene = g_post.find(from);
    const bool mid = !now && scene != g_post.end() && scene->second.nat_frame == g_frame;
    if (now || mid) {
        auto made = std::make_shared<Held>();
        made->from = !whole ? under : now && now->still ? nullptr : pic;   // (should that frame never be put together, or the copy not be taken)
        if (now) now->copies.push_back({uint32_t(now->prims.size()), sx, sy, w, h, dx, dy, made});
        pic = std::move(made);
    }
    Content& k = g_content[to];
    if (whole) k = {Content::Copy, nullptr, g_frame};
    if (mid) k.of = from, k.at = Deferred(from);
    k.pic = std::move(pic);
    k.native = true;
}

/* A sprite over most of the screen that reads a buffer at nearly its own size, pixel for pixel. */
bool OwnSize(const Vtx* v, uint32_t type) {
    if (type != 6 || (g.reg[0x00] & 0x110) != 0x110) return false;   // (TME, FST)
    const float rw = std::fabs(float(v[1].x) - float(v[0].x)), rh = std::fabs(float(v[1].y) - float(v[0].y));
    const float tw = std::fabs(float(v[1].u) - float(v[0].u)), th = std::fabs(float(v[1].v) - float(v[0].v));
    return rw >= 0.9f * 512 * 16 && rh >= 0.9f * 448 * 16 && tw > 0 && th > 0 && std::fabs(rw / tw - 1.0f) < 0.05f && std::fabs(rh / th - 1.0f) < 0.05f;
}
// Bits of a primitive's TEST that the GS does not have.
constexpr uint32_t kFromZ = 1u << 19;   // only what is as near as its Z or nearer (native_fx.comp)
constexpr uint32_t kTint = 1u << 20;    // a soft focus that is not left out (SoftFocus)
/* The soft focus is blended back in a colour of its own, too: scenes are dimmed by it, or a light goes out on what is near.  Such a
   sprite is drawn, but without the blur: every sample reads itself.  (Not over a still picture: that has it already, and a game that
   waits there draws it again and again.) */
bool Tinted(const Vtx& v) { return v.r != 0x80 || v.g != 0x80 || v.b != 0x80; }
void TintOnly(GpuPrim& p) {
    for (int k = 0; k < 2; ++k) {
        p.xy[k][0] = k * 512.0f, p.xy[k][1] = k * 448.0f;
        p.xy[k][2] = p.xy[k][0] + 1.0f / 16, p.xy[k][3] = p.xy[k][1] + 1.0f / 16;   // (a little inside the sample)
    }
    p.st[0] &= ~(1u << 5);  // (nearest)
    p.st[3] |= kTint;
}

void Record(PostFrame& pf, uint32_t fbp, const Vtx* v, int n, uint32_t type, bool mirror_ok = false) {
    if (pf.bad) return;
    if (pf.prims.size() >= 32768) { Bad(pf, "more than 32768 post draws"); return; }
    const uint64_t prim = g.reg[0x00];
    const int c = Bits(prim, 9, 1);
    const uint64_t tex0 = g.reg[0x06 + c], frame = g.reg[0x4c + c], zbuf = g.reg[0x4e + c];
    const uint64_t xyoff = g.reg[0x18 + c], scissor = g.reg[0x40 + c];
    GpuPrim p;
    std::memset(&p, 0, sizeof p);
    const uint32_t gtype = type == 6 ? 6 : (type >= 3 && type <= 5) ? 3 : type;
    if (gtype != 6 && gtype != 3) {
        // Points and lines (battle target markers and beams, #3): one pixel wide on the GS.
        // Replayed as what the GS covers: a point as a 1x1 sprite, a line as a quad one pixel
        // across its minor axis (two triangles), each keeping its vertices' colours.
        if (type == 0 && n >= 1) {
            Vtx s[2] = {v[0], v[0]};
            s[0].x -= 8; s[0].y -= 8;
            s[1].x += 8; s[1].y += 8;
            Record(pf, fbp, s, 2, 6, mirror_ok);
            return;
        }
        if ((type == 1 || type == 2) && n >= 2) {
            const int dx = int(v[1].x) - int(v[0].x), dy = int(v[1].y) - int(v[0].y);
            const bool xmajor = std::abs(dx) >= std::abs(dy);
            Vtx a0 = v[0], a1 = v[0], b0 = v[1], b1 = v[1];
            if (xmajor) { a0.y -= 8; a1.y += 8; b0.y -= 8; b1.y += 8; }
            else { a0.x -= 8; a1.x += 8; b0.x -= 8; b1.x += 8; }
            const Vtx t0[3] = {a0, a1, b0}, t1[3] = {b0, a1, b1};
            Record(pf, fbp, t0, 3, 3, mirror_ok);
            Record(pf, fbp, t1, 3, 3, mirror_ok);
            return;
        }
        Bad(pf, "point/line primitive");
        return;
    }
    const bool fst = Bits(prim, 8, 1);
    for (int i = 0; i < n; ++i) {
        p.xy[i][0] = (float(v[i].x) - float(Bits(xyoff, 0, 16))) / 16.0f;
        p.xy[i][1] = (float(v[i].y) - float(Bits(xyoff, 32, 16))) / 16.0f;
        p.xy[i][2] = fst ? v[i].u / 16.0f : v[i].s;
        p.xy[i][3] = fst ? v[i].v / 16.0f : v[i].t;
        p.col[i][0] = v[i].r; p.col[i][1] = v[i].g; p.col[i][2] = v[i].b; p.col[i][3] = v[i].a;
        p.q[i] = v[i].q;
        p.fog[i] = v[i].f;
        p.z[i] = v[i].z;
    }
    {
        const uint32_t fc = uint32_t(g.reg[0x3d] & 0xffffff);
        std::memcpy(&p.fog[3], &fc, 4);
    }
    p.kind[0] = gtype;
    p.kind[1] = uint32_t(prim & 0x7ff);
    p.tex[0] = uint32_t(tex0);
    p.tex[1] = uint32_t(tex0 >> 32);
    p.tex[2] = uint32_t(g.reg[0x08 + c]);
    p.tex[3] = uint32_t(g.reg[0x08 + c] >> 32);
    p.st[0] = uint32_t(g.reg[0x14 + c]);
    p.st[1] = uint32_t(g.reg[0x42 + c]);
    p.st[2] = uint32_t(g.reg[0x42 + c] >> 32);
    p.st[3] = uint32_t(g.reg[0x47 + c]);
    p.fb[0] = Bits(frame, 32, 32);
    p.fb[1] = Bits(zbuf, 32, 1);
    p.fb[2] = Bits(g.reg[0x4a + c], 0, 1) | Bits(g.reg[0x49], 0, 1) << 1 | Bits(g.reg[0x46], 0, 1) << 2;
    p.fb[3] = Bits(zbuf, 24, 4);
    p.sc[0] = int(Bits(scissor, 0, 11));
    p.sc[1] = int(Bits(scissor, 32, 11));
    p.sc[2] = int(Bits(scissor, 16, 11));
    p.sc[3] = int(Bits(scissor, 48, 11));
    const uint32_t tw = std::min(10u, Bits(tex0, 26, 4)), th = std::min(10u, Bits(tex0, 30, 4));
    p.tsz[0] = int(1u << tw);
    p.tsz[1] = int(1u << th);
    p.tsz[2] = 512;
    p.tsz[3] = 448;
    std::shared_ptr<Tex> t;
    if (Bits(prim, 4, 1)) {
        const uint32_t tbp = Bits(tex0, 0, 14), tpsm = Bits(tex0, 20, 6), tbw = Bits(tex0, 14, 6);
        const uint32_t tblocks = std::max(1u, (1u << tw) * (1u << th) * 4 / 256);
        if (tbp == fbp * 32 && (tpsm == 0 || tpsm == 1) && tbw == pf.fbw) {
            p.kind[2] = 2;
            // Triangles that read the very pixel they draw, unfiltered (the characters' shadows test the mark their other
            // half left there): each sample its own.  The game aims at the middle of the 1x pixel, which at a larger
            // scale is the next sample: lines along every edge of the shadow's volume.
            if (gtype == 3 && !Bits(g.reg[0x14 + c], 5, 1)) {
                bool own = true;
                for (int i = 0; i < 3 && own; ++i) {
                    const float q = fst ? 1.0f : p.q[i], u = fst ? p.xy[i][2] : p.xy[i][2] / q * float(p.tsz[0]),
                                w = fst ? p.xy[i][3] : p.xy[i][3] / q * float(p.tsz[1]);
                    own = std::fabs(u - p.xy[i][0] - 0.5f) <= 0.51f && std::fabs(w - p.xy[i][1] - 0.5f) <= 0.51f;
                }
                for (int i = 0; i < 3 && own; ++i) {
                    p.xy[i][2] = (p.xy[i][0] + 1.0f / 16) / (fst ? 1.0f : float(p.tsz[0]));   // (a little inside the sample)
                    p.xy[i][3] = (p.xy[i][1] + 1.0f / 16) / (fst ? 1.0f : float(p.tsz[1]));
                    p.q[i] = 1.0f;
                }
            }
            if (!pf.still && OwnSize(v, type) && Tinted(v[1])) TintOnly(p);
        } else if (Overlaps(tbp, tblocks, pf.zbp * 32)) {
            Bad(pf, "Z buffer read as a texture");
            return;
        } else {
            // another buffer of the game's (the picture before this one, or a copy it made): ours, at full width and size
            const std::shared_ptr<Held> held = mirror_ok || !(pf.still || Wide()) ? nullptr : HeldAt(tex0, fbp);
            if (Tracing() && !mirror_ok) Log("v%u: fbp %#x reads bp %#x, %s", g_frame, fbp, tbp, held ? "a picture of ours" : "the GS's");
            for (uint32_t d : pf.post_drawn)
                if (!held && Overlaps(tbp, tblocks, d * 32)) { Bad(pf, "texture rendered by the GS after the effect started"); return; }
            // A render target read back (the previous frame for a motion blur): the upload
            // mirror never sees GS drawing, so take it from the GS memory at the trigger
            // (unless an upload replaced those pages since).
            bool rt = false;
            for (uint32_t d : g_rendered)
                if (!mirror_ok && Overlaps(tbp, tblocks, d * 32)) {
                    // Snapshots copy this target's pages from now on; this frame's was taken already, but nobody
                    // has drawn into them since (post_drawn): they are fetched now (Gif).
                    if (!g_rt_read.count(d)) g_rt_want.push_back(d);
                    g_rt_read[d] = g_frame;
                    rt = true;
                }
            const uint64_t rtex = xsgnative::RegionTex0(tex0, g.reg[0x08 + c]);   // as much of it as can be read
            if (pf.still && rt && !held) { Bad(pf, "a buffer of the GS's own"); return; }   // (there is no snapshot)
            if (held) {
                for (const auto& h : pf.held)
                    if (h->held == held && h->tex0 == rtex && h->texa == g.reg[0x3b]) t = h;
                if (!t) {
                    t = std::make_shared<Tex>();
                    t->w = 1u << std::min(10u, Bits(rtex, 26, 4));
                    t->h = 1u << std::min(10u, Bits(rtex, 30, 4));
                    t->tex0 = rtex;
                    t->texa = g.reg[0x3b];
                    t->from_snap = !pf.still && xsgnative::TextureGen(tex0) <= pf.trig_gen;
                    t->held = held;
                    pf.held.push_back(t);
                }
                p.kind[2] = 1;
                pf.prims.push_back(p);
                pf.texs.push_back(t);
                return;
            }
            if (rt && xsgnative::TextureGen(tex0) <= pf.trig_gen) {
                const bool indexed = ((tex0 >> 20) & 63) >= 0x13;
                auto& nt = pf.snap_tex[{rtex & ((1ull << 61) - 1), g.reg[0x3b], indexed ? xsgnative::ClutHash() : 0}];
                if (!nt) {
                    nt = std::make_shared<Tex>();
                    nt->w = 1u << std::min(10u, Bits(rtex, 26, 4));
                    nt->h = 1u << std::min(10u, Bits(rtex, 30, 4));
                    nt->tex0 = rtex;
                    nt->texa = g.reg[0x3b];
                    nt->from_snap = true;
                    if (indexed) xsgnative::ClutColours(tex0, nt->texa, nt->clut.data());
                }
                p.kind[2] = 1;
                pf.prims.push_back(p);
                pf.texs.push_back(nt);
                return;
            }
            static std::map<std::tuple<uint64_t, uint64_t, uint64_t>, std::shared_ptr<Tex>> cache;
            if (cache.size() > 256) cache.clear();
            // The same texture as the last primitive's, nothing uploaded since and the same CLUT: its
            // decode again.  (Hashing the texture's pages for every primitive -- up to 128 page lookups
            // and a map search each -- made 700 M PageHash calls in the Elsa cutscenes, ~4 % of the thread.)
            struct Last { uint64_t tex0 = ~0ull, texa = 0, clut = 0; uint32_t up = 0; std::shared_ptr<Tex> t; };
            static Last last;
            {
                const bool idx = ((tex0 >> 20) & 63) >= 0x13;
                const uint64_t ch = idx ? xsgnative::ClutHash() : 0;
                if (last.t && last.tex0 == rtex && last.texa == g.reg[0x3b] && last.up == xsgnative::UploadGen() && last.clut == ch &&
                    !cache.empty()) {
                    t = last.t;
                } else {
                    last.tex0 = rtex; last.texa = g.reg[0x3b]; last.up = xsgnative::UploadGen(); last.clut = ch; last.t.reset();
                }
            }
            if (!t) {
            // the texture's content (its pages' hashes; the game re-uploads the same effect
            // textures every frame, so neither the mirror's nor the pages' upload generation
            // keeps a decode), and the CLUT buffer for indexed formats
            const bool indexed = ((tex0 >> 20) & 63) >= 0x13;
            const auto key = std::make_tuple(rtex & ((1ull << 61) - 1), g.reg[0x3b],
                                             xsgnative::TextureHash(rtex) ^ (indexed ? xsgnative::ClutHash() * 31 : 0));
            auto it = cache.find(key);
            if (it == cache.end()) {
                pf.texels += uint64_t(1u << tw) << th;
                if (pf.texels > (24u << 20)) { Bad(pf, "too many texture decodes"); return; }
                auto nt = std::make_shared<Tex>();
                nt->px = xsgnative::DecodeMirrorTexture(rtex, g.reg[0x3b], &nt->w, &nt->h);
                it = cache.emplace(key, nt).first;
            }
            t = it->second;
            last.t = t;
            }
            p.kind[2] = 1;
        }
    }
    pf.prims.push_back(p);
    pf.texs.push_back(t);
}

/* A draw into a buffer without native batches in this vsync interval.  What the GS makes there of pictures of ours is recorded, and
   drawn again when it is shown, or read (PictureOf). */
void StillDraw(uint32_t fbp, const Vtx* v, int n, uint32_t type) {
    const uint64_t prim = g.reg[0x00];
    const int c = Bits(prim, 9, 1);
    const uint64_t frame = g.reg[0x4c + c], test = g.reg[0x47 + c], tex0 = g.reg[0x06 + c], xyoff = g.reg[0x18 + c], sc = g.reg[0x40 + c];
    const auto it = g_content.find(fbp);
    const bool going = it != g_content.end() && it->second.how == Content::Still && it->second.frame == g_frame;
    // only the depth is written (it is cleared at the start of every frame, of a pause as well): nothing new
    const bool never = Bits(test, 0, 1) && Bits(test, 1, 3) == 0, colour = (Bits(frame, 32, 32) & 0xffffff) != 0xffffff && !(never && !(Bits(test, 12, 2) & 1));
    if (!going && !colour) return;
    OvBox b = {1e9f, 1e9f, -1e9f, -1e9f};
    for (int i = 0; i < n; ++i) {
        const float x = (float(v[i].x) - float(Bits(xyoff, 0, 16))) / 16.0f, y = (float(v[i].y) - float(Bits(xyoff, 32, 16))) / 16.0f;
        b.x0 = std::min(b.x0, x); b.y0 = std::min(b.y0, y); b.x1 = std::max(b.x1, x); b.y1 = std::max(b.y1, y);
    }
    // a sprite over all of it (games draw to 511 as often as to 512) that leaves nothing of what was there
    const uint64_t al = g.reg[0x42 + c];
    const bool hides = colour && !(Bits(frame, 32, 32) & 0xffffff) && (never || !Bits(test, 0, 1) || Bits(test, 1, 3) == 1) && !Bits(test, 14, 1) &&
                       (!Bits(prim, 6, 1) || (Bits(al, 0, 8) & 0xcf) == 0 || (Bits(al, 0, 8) == 0x64 && Bits(al, 32, 8) == 0x80));
    const bool all = type == 6 && b.x0 <= 0 && b.y0 <= 0 && b.x1 >= 511 && b.y1 >= 447 && !Bits(sc, 0, 11) && Bits(sc, 16, 11) >= 511 &&
                     !Bits(sc, 32, 11) && Bits(sc, 48, 11) >= 447;
    const bool tex = Bits(prim, 4, 1), self = tex && Bits(tex0, 0, 14) == fbp * 32;
    const std::shared_ptr<Held> held = tex && !self ? HeldAt(tex0, fbp) : nullptr;
    Content& k = g_content[fbp];
    if (all && hides && !self) {
        if (tex && !held) { k = {Content::Still, nullptr, g_frame}; return; }   // another kind of picture: a movie, the title
        Begin(k, nullptr);
    } else if (!k.pic) {
        return;
    } else if (!going) {
        // (batches that have not been shown: this belongs to them, and the composite takes it from the GS)
        if (!k.native || (k.how == Content::Batches && !Known(*k.pic))) return;
        Begin(k, k.pic);
    }
    if (!k.native && tex && !self) {
        if (!held) { k.pic.reset(); return; }
        const float dx = float(int(v[1].x) - int(v[0].x)) / 16, dy = float(int(v[1].y) - int(v[0].y)) / 16;
        k.seen += type == 6 ? std::fabs(dx * dy)
                            : std::fabs(dx * float(int(v[2].y) - int(v[0].y)) - dy * float(int(v[2].x) - int(v[0].x))) / 32;
        k.native = k.seen >= 0.5f * 512 * 448;
    }
    if (type == 6 && hides && !held && !self && !all) {
        for (int y = std::max(0, int(std::ceil(b.y0 / 16))); y < std::min(28, int(b.y1 / 16)); ++y)
            for (int x = std::max(0, int(std::ceil(b.x0 / 16))); x < std::min(32, int(b.x1 / 16)); ++x) k.other.set(size_t(y * 32 + x));
        if (k.other.count() > k.other.size() * 3 / 4) { k.pic.reset(); k.native = false; return; }
    }
    PostFrame& st = *k.pic->todo;
    Record(st, fbp, v, n, type);
    if (!st.bad) return;
    if (g_covered) {        // (nobody sees it: the PS2's own menu, whose background would come up when ours closes)
        st.bad = false;
        return;
    }
    static std::string last;
    if (st.why != last) Log("v%u: a picture without native batches that cannot be drawn: %s", g_frame, st.why.c_str());
    last = st.why;
    k.pic.reset();
    k.native = false;
}

/* A draw into this buffer: the first or the second step of the near half of the soft focus (g_near), or something else in the place of that. */
void NearStep(uint32_t fbp, const Vtx* v, uint32_t type) {
    const uint64_t prim = g.reg[0x00];
    const int c = Bits(prim, 9, 1);
    if (const auto it = g_near.empty() ? g_near.end() : g_near.find(fbp); it != g_near.end()) {
        const uint64_t test = g.reg[0x47 + c];
        if (type == 6 && !(prim & 0x50) && !(v[1].r | v[1].g | v[1].b | v[1].a) && !Bits(test, 0, 1) && Bits(test, 16, 1) && Bits(test, 17, 2) >= 2) {
            it->second.z = v[1].z + (Bits(test, 17, 2) == 2);
            return;
        }
        g_near.erase(it);
    }
    if (type != 6 || (prim & 0x50) != 0x10) return;   // (TME, not ABE)
    const uint64_t tex0 = g.reg[0x06 + c];
    const uint32_t tbp = Bits(tex0, 0, 14);
    if (tbp % 32 || tbp == fbp * 32 || Bits(tex0, 14, 6) != 8 || Bits(tex0, 20, 6) > 1 || !OwnSize(v, type)) return;
    if (const auto it = g_post.find(tbp / 32); it != g_post.end() && it->second.nat_frame == g_frame) g_near[fbp] = {tbp / 32};
}
/* The copy that this draw blends back over the frame it was made of, its last step. */
NearCopy* NearFocus(uint32_t fbp, const Vtx* v, uint32_t type) {
    if (g_near.empty() || type != 6 || (g.reg[0x00] & 0x50) != 0x50) return nullptr;   // (TME, ABE)
    const uint32_t tbp = Bits(g.reg[0x06 + Bits(g.reg[0x00], 9, 1)], 0, 14);
    const auto it = g_near.find(tbp / 32);
    return tbp % 32 == 0 && it != g_near.end() && it->second.of == fbp && OwnSize(v, type) ? &it->second : nullptr;
}
/* The near half of the soft focus as the native layer draws it.  There is no copy of ours to read, and the GS's, 4:3 and at 1x, lay
   stretched over the wide picture as a second one.  The blur is left out as the far half's is (SoftFocus); the tint, blended over what
   does not change meanwhile, comes to one sprite that reads the frame itself (TintOnly). */
void NearTint(PostFrame& pf, uint32_t fbp, NearCopy& near_copy, const Vtx* v) {
    if (!Tinted(v[1]) || pf.bad) return;
    const int c = Bits(g.reg[0x00], 9, 1);
    if (near_copy.at && near_copy.at == pf.prims.size() && (pf.prims.back().st[1] & 0xff) == 0x64) {   // (Cs - Cd) * FIX + Cd, once more
        uint32_t& fix = pf.prims.back().st[2];
        fix = 128 - (128 - std::min(128u, fix & 0xff)) * (128 - std::min(128u, Bits(g.reg[0x42 + c], 32, 8))) / 128;
        return;
    }
    const uint64_t tex0 = g.reg[0x06 + c];
    g.reg[0x06 + c] = (tex0 & ~0xfffffull) | fbp * 32 | pf.fbw << 14;
    Record(pf, fbp, v, 2, 6);
    g.reg[0x06 + c] = tex0;
    if (pf.bad) return;
    GpuPrim& p = pf.prims.back();
    p.kind[3] = 1 + 0x80;   // (the copy is made with FBA)
    p.z[0] = p.z[1] = near_copy.z;
    p.st[3] = kFromZ | kTint;
    near_copy.at = pf.prims.size();
}

/* A blend that leaves the destination's colour as it is: (A - B) * 0 + Cd. */
bool BlendsNothing(uint64_t alpha) {
    return Bits(alpha, 6, 2) == 1 && (Bits(alpha, 0, 2) == Bits(alpha, 2, 2) || (Bits(alpha, 4, 2) == 2 && Bits(alpha, 32, 8) == 0));
}

void Draw(uint32_t path, const Vtx* v, int n, uint32_t type) {
    g_ndraw++;
    if (Tracing()) TraceDraw(path, v, n);
    if (g_in_native) return;
    const uint64_t prim = g.reg[0x00];
    const int c = Bits(prim, 9, 1);
    const uint64_t frame = g.reg[0x4c + c];
    const uint32_t fbp = Bits(frame, 0, 9);
    const bool writes = Bits(frame, 32, 32) != 0xffffffffu || !Bits(g.reg[0x4e + c], 32, 1);
    // The post frame of this FBP, if active.
    auto it = g_post.find(fbp);
    NearCopy* const near_copy = NearFocus(fbp, v, type);
    if (it != g_post.end() && it->second.active) {
        if (near_copy) NearTint(it->second, fbp, *near_copy, v);
        else Record(it->second, fbp, v, n, type);
        return;
    }
    if (writes) NearStep(fbp, v, type);
    if (writes) {
        // once per run of draws into one buffer (three tree look-ups per primitive otherwise)
        static uint32_t last_fbp = ~0u, last_gen, last_frame;
        if (fbp != last_fbp || xsgnative::MirrorGen() != last_gen || g_frame != last_frame) {
            last_fbp = fbp;
            last_gen = xsgnative::MirrorGen();
            last_frame = g_frame;
            g_drawn.insert(fbp);
            g_rendered.insert(fbp);
            g_rt_gen[fbp] = last_gen;
            Overwritten(fbp * 32, 512 * 448 * 4 / 256, fbp);
        }
        for (auto& [f, q] : g_post)
            if (q.active && f != fbp) q.post_drawn.insert(fbp);
    }
    // A GS draw textured from a GS-rendered buffer (a frame, or a copy of one) that is no post
    // effect: in the ownership GS it reads the marker colour wherever native content was copied,
    // so a refraction over a native character (the stealth suit in MC_ELS01, a frame copy drawn
    // inside the character's alpha mark) left the marker -- the composite then took native's
    // pixels and the effect vanished (#3).  The pixels its triangles cover go back to the GS
    // (Planes).  Only draws gated by the destination alpha test (DATE: the effect is confined
    // to a mark a native batch wrote) that read a copy the GS made of a buffer this frame; reads
    // of the frame itself (the characters' drop shadows) and render-to-texture buffers (blurs)
    // are replayed or drawn over native content as before.  [debug] fx_frame_read_box = 0 turns this off.
    static const bool fr_on = !(xsgcfg::CStr("debug.fx_frame_read_box") && std::atoi(xsgcfg::CStr("debug.fx_frame_read_box")) == 0);
    if (fr_on && writes && Bits(prim, 4, 1) && Bits(g.reg[0x47 + c], 14, 1) && Bits(g.reg[0x06 + c], 0, 14) != fbp * 32 &&
        OverlapsCopy(g.reg[0x06 + c])) {
        const uint64_t xyoff = g.reg[0x18 + c];
        float x[3], y[3];
        const int m = std::min(n, 3);
        for (int i = 0; i < m; ++i) {
            x[i] = (float(v[i].x) - float(Bits(xyoff, 0, 16))) / 16.0f;
            y[i] = (float(v[i].y) - float(Bits(xyoff, 32, 16))) / 16.0f;
        }
        FrTris& fl = g_fr_tris[fbp];
        if (fl.frame != g_frame) { fl.frame = g_frame; fl.tris.clear(); }
        if (fl.tris.size() < 16384) {
            if (type == 6 && m == 2) {   // sprite: two triangles
                fl.tris.push_back({x[0], y[0], x[1], y[0], x[0], y[1]});
                fl.tris.push_back({x[1], y[0], x[1], y[1], x[0], y[1]});
            } else if (m == 3) {
                fl.tris.push_back({x[0], y[0], x[1], y[1], x[2], y[2]});
            }
        }
    }
    if (it == g_post.end() || it->second.nat_frame != g_frame) {
        if (HeldOn()) StillDraw(fbp, v, n, type);
        return;
    }
    PostFrame& pf = it->second;
    // Trigger: a read of this buffer (or its Z) as a texture, or a draw over most of the screen.
    const uint64_t tex0 = g.reg[0x06 + c];
    // The draw's on-screen area (its vertices' box; sprites and strips alike).
    const uint64_t xyoff = g.reg[0x18 + c];
    float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
    for (int i = 0; i < n; ++i) {
        const float x = (float(v[i].x) - float(Bits(xyoff, 0, 16))) / 16.0f;
        const float y = (float(v[i].y) - float(Bits(xyoff, 32, 16))) / 16.0f;
        x0 = std::min(x0, x); y0 = std::min(y0, y); x1 = std::max(x1, x); y1 = std::max(y1, y);
    }
    const float area = std::max(0.0f, std::min(x1, 512.0f) - std::max(x0, 0.0f)) *
                       std::max(0.0f, std::min(y1, 448.0f) - std::max(y0, 0.0f));
    bool trig = false;
    if (Bits(prim, 4, 1)) {
        // A read of this buffer or its Z as a texture over at least half the screen (DOF
        // blur, distortions).  Small local reads (the field's afterimage strip) stay on the
        // GS: the ownership plane hands their pixels back to it.
        const uint32_t tbp = Bits(tex0, 0, 14);
        const uint32_t tw = std::min(10u, Bits(tex0, 26, 4)), th = std::min(10u, Bits(tex0, 30, 4));
        const uint32_t tblocks = std::max(1u, (1u << tw) * (1u << th) * 4 / 256);
        trig = (Overlaps(tbp, tblocks, fbp * 32) || Overlaps(tbp, tblocks, Bits(g.reg[0x4e + c], 0, 9) * 32)) &&
               area >= 0.5f * 512 * 448;
    }
    if (!trig && writes) {
        // A full-screen blended sprite (fades, flashes); opaque ones (clears) are not effects,
        // and neither is a blend that leaves the destination as it is ((A - B) * 0 + Cd).
        trig = type == 6 && Bits(prim, 6, 1) && !BlendsNothing(g.reg[0x42 + c]) && area >= 0.9f * 512 * 448;
    }
    if (!trig) return;
    StartPost(pf, path);
    if (near_copy) NearTint(pf, fbp, *near_copy, v);
    else Record(pf, fbp, v, n, type);
}

/* A blended draw over native content that stays on the GS: inside its box the composite keeps
   the main GS's colour (the ownership GS drew it over the marker).  Returns false. */
std::map<uint32_t, VetoList> g_ov_veto;   // per FBP, for the frame it was drawn in
bool Veto(uint32_t fbp, const Vtx* v, int n) {
    VetoList& vl = g_ov_veto[fbp];
    if (vl.frame != g_frame) { vl.frame = g_frame; vl.boxes.clear(); }
    const int c = Bits(g.reg[0x00], 9, 1);
    const uint64_t xyoff = g.reg[0x18 + c];
    OvBox b = {1e9f, 1e9f, -1e9f, -1e9f};
    for (int i = 0; i < n; ++i) {
        const float x = (float(v[i].x) - float(Bits(xyoff, 0, 16))) / 16.0f;
        const float y = (float(v[i].y) - float(Bits(xyoff, 32, 16))) / 16.0f;
        b.x0 = std::min(b.x0, x); b.y0 = std::min(b.y0, y); b.x1 = std::max(b.x1, x); b.y1 = std::max(b.y1, y);
    }
    auto& boxes = vl.boxes;
    if (!boxes.empty()) {
        OvBox& l = boxes.back();
        if ((b.x0 <= l.x1 + 2 && l.x0 <= b.x1 + 2 && b.y0 <= l.y1 + 2 && l.y0 <= b.y1 + 2) || boxes.size() >= 4096) {
            l.x0 = std::min(l.x0, b.x0); l.y0 = std::min(l.y0, b.y0); l.x1 = std::max(l.x1, b.x1); l.y1 = std::max(l.y1, b.y1);
            return false;
        }
    }
    boxes.push_back(b);
    return false;
}

/* [renderer] native_edge_fx (default 1): the characters' drop shadows (act_3.c DrawDropShadowSub*) replayed at native
   scale.  Each is a volume: its far faces take the alpha mark away where they are in front of the scene, its near faces
   read the frame and darken what still has it, which leaves the floor inside.  Live. */
bool EdgeFx() {
    // asked per primitive: the setting is read again only when the settings change
    static unsigned ver = ~0u;
    static bool on = true;
    if (ver != xsgcfg::Version()) {
        ver = xsgcfg::Version();
        const char* v = xsgcfg::CStr("renderer.native_edge_fx");
        on = !(v && *v == '0');
    }
    return on;
}

/* A blended draw that sets the frame's alpha, and neither colour nor Z.  The refracting characters begin with one over the
   whole screen: it takes the alpha bit from every pixel, the character's batches put it back on theirs, and a sprite over
   the whole screen that tests it (DATE) then tints those alone.  The ownership GS has to see the first of them as well: with
   the scene's 0x80 still everywhere the last one passed on every pixel, and none was the native layer's any more. */
bool AlphaOnly(int c) {
    const uint64_t frame = g.reg[0x4c + c], test = g.reg[0x47 + c];
    const bool z = !Bits(g.reg[0x4e + c], 32, 1) && !(Bits(test, 0, 1) && Bits(test, 1, 3) == 0 && Bits(test, 12, 2) == 1);   // (never, FB_ONLY)
    return Bits(g.reg[0x00], 6, 1) && !z && BlendsNothing(g.reg[0x42 + c]) && Bits(frame, 24, 6) == 0 && Bits(frame, 56, 8) != 0xff;
}

/* Defer this primitive (see g_ov)?  Records it when so. */
bool Defer(const Vtx* v, int n, uint32_t type) {
    static const bool on = !(xsgcfg::CStr("debug.fx_defer") && std::atoi(xsgcfg::CStr("debug.fx_defer")) == 0);
    if (!on || g_in_native || !g_own) return false;
    const uint64_t prim = g.reg[0x00];
    const int c = Bits(prim, 9, 1);
    const uint64_t frame = g.reg[0x4c + c];
    // an alpha-only primitive (the mask half of a frame-reading pair, below, and the sprite before them all that
    // sets the whole frame's alpha) is replayed even unblended
    const bool alpha_mark = EdgeFx() && (Bits(frame, 32, 32) & 0x00ffffffu) == 0x00ffffffu && type >= 3 && type <= 6;
    if (!Bits(prim, 6, 1) && !alpha_mark) return false;      // opaque: the ownership plane handles it
    if (Bits(frame, 32, 32) == 0xffffffffu) return false;
    const uint32_t fbp = Bits(frame, 0, 9);
    auto it = g_post.find(fbp);
    if (it == g_post.end() || it->second.nat_frame != g_frame || it->second.active) return false;
    // masked colour writes (the afterimage's alpha-bit marks) and destination-alpha tests depend on
    // exactly what the ownership GS has drawn: they stay on the GS (a pure alpha mark changes no colour)
    // ...except those of the characters' drop shadows: a sprite gives every pixel the alpha 0x80, then
    // pairs of strips follow, whose first half marks alpha and whose second reads the frame and tests it.
    // Replayed in order, so that the marks are in the native frame.  (Without the sprite the test failed
    // everywhere but on the characters, and the dark spot under their feet was missing.)
    if ((Bits(frame, 32, 32) & 0x00ffffffu) == 0x00ffffffu && !alpha_mark) return false;
    if ((Bits(frame, 32, 32) & 0x00ffffffu) && (Bits(frame, 32, 32) & 0x00ffffffu) != 0x00ffffffu) { g_nrefuse[4]++; return Veto(fbp, v, n); }
    if (Bits(g.reg[0x47 + c], 14, 1)) { g_nrefuse[4]++; return Veto(fbp, v, n); }
    if (!g_kick_rw) { g_nrefuse[0]++; return Veto(fbp, v, n); }
    if (type < 3 || type > 6) { g_nrefuse[1]++; return Veto(fbp, v, n); }   // points / lines stay on the GS
    if (Bits(prim, 4, 1)) {   // its texture must be decodable from the upload mirror
        const uint64_t tex0 = g.reg[0x06 + c];
        const uint32_t tbp = Bits(tex0, 0, 14);
        const uint32_t tw = std::min(10u, Bits(tex0, 26, 4)), th = std::min(10u, Bits(tex0, 30, 4));
        const uint32_t tblocks = std::max(1u, (1u << tw) * (1u << th) * 4 / 256);
        // a render target's pages only when an upload replaced them since the GS last drew there
        // The frame itself, exactly (its base, width and a 24/32-bit format): a frame read, which the
        // replay does at native resolution (Record, kind 2) -- the characters' drop shadows test
        // the frame's alpha that way, and on the GS they left every character pixel their volume
        // touched as blocky 1x pixels in the composite.
        const uint32_t tpsm = Bits(tex0, 20, 6), tbw = Bits(tex0, 14, 6);
        // Triangles only: the full-screen soft-focus sprites that read the frame stay on the GS as before
        // (the replay leaves the frame-sized feedback out, and with it the floor shadows' tone).
        // [renderer] native_edge_fx = 0 keeps the shadows on the GS.
        const bool frame_read = EdgeFx() && type >= 3 && type <= 5 && tbp == fbp * 32 && (tpsm == 0 || tpsm == 1) &&
                                tbw == std::max(1u, Bits(frame, 16, 6));
        // (its declared size, 512x512, reaches past the 448 rows into the next buffer; only the frame
        // is sampled, so a frame read skips the overlap checks)
        for (uint32_t d : g_rendered)
            if (!frame_read && Overlaps(tbp, tblocks, d * 32) && (d == fbp || xsgnative::PageGen(d) <= g_rt_gen[d])) {
                g_nrefuse[2]++;
                return Veto(fbp, v, n);
            }
        if (Overlaps(tbp, tblocks, Bits(g.reg[0x4e + c], 0, 9) * 32)) { g_nrefuse[2]++; return Veto(fbp, v, n); }
    }
    PostFrame& ov = OverlayNow(fbp);
    ov.fbw = std::max(1u, Bits(frame, 16, 6));
    ov.psm = Bits(frame, 24, 6);
    ov.zbp = Bits(g.reg[0x4e + c], 0, 9);
    ov.zpsm = Bits(g.reg[0x4e + c], 24, 4);
    ov.trig_gen = xsgnative::MirrorGen();
    const size_t before = ov.prims.size();
    Record(ov, fbp, v, n, type, true);
    if (ov.bad || ov.prims.size() == before) {   // could not record: this one stays on the GS
        if (Tracing() || g_nrefuse[3] < 5) Log("defer: not recorded (%s)", ov.why.c_str());
        g_nrefuse[3]++;
        ov.bad = false;
        ov.prims.resize(before);
        ov.texs.resize(before);
        return Veto(fbp, v, n);
    }
    if (!Bits(g.reg[0x47 + c], 16, 1) || Bits(g.reg[0x47 + c], 17, 2) < 2 || !Bits(g.reg[0x4e + c], 32, 1)) ov.loose = uint32_t(ov.prims.size());
    if (type == 6 && alpha_mark && Bits(g.reg[0x4e + c], 32, 1)) {   // no colour and no depth: nothing for the composite
        g_ndefer++;
        return true;
    }
    // its box (1x pixels), for the composite's choice of GS colour
    const uint64_t xyoff = g.reg[0x18 + c];
    OvBox b = {1e9f, 1e9f, -1e9f, -1e9f};
    for (int i = 0; i < n; ++i) {
        const float x = (float(v[i].x) - float(Bits(xyoff, 0, 16))) / 16.0f;
        const float y = (float(v[i].y) - float(Bits(xyoff, 32, 16))) / 16.0f;
        b.x0 = std::min(b.x0, x); b.y0 = std::min(b.y0, y); b.x1 = std::max(b.x1, x); b.y1 = std::max(b.y1, y);
    }
    auto& boxes = g_ov_box[fbp];
    // merged into the last box when they meet (strips, particle bursts): fewer boxes to test
    if (!boxes.empty()) {
        OvBox& l = boxes.back();
        if ((b.x0 <= l.x1 + 2 && l.x0 <= b.x1 + 2 && b.y0 <= l.y1 + 2 && l.y0 <= b.y1 + 2) || boxes.size() >= 4096) {
            l.x0 = std::min(l.x0, b.x0); l.y0 = std::min(l.y0, b.y0); l.x1 = std::max(l.x1, b.x1); l.y1 = std::max(l.y1, b.y1);
            g_ndefer++;
            return true;
        }
    }
    boxes.push_back(b);
    g_ndefer++;
    return true;
}

void Kick(uint32_t path, uint32_t x, uint32_t y, uint32_t z, bool draw) {
    Vtx nv;
    nv.x = x; nv.y = y; nv.z = z;
    nv.r = g.rgba[0]; nv.g = g.rgba[1]; nv.b = g.rgba[2]; nv.a = g.rgba[3];
    nv.f = uint8_t(g.fog);
    nv.s = g.s; nv.t = g.t; nv.q = g.q; nv.u = g.u; nv.v = g.v;
    const uint32_t type = Bits(g.reg[0x00], 0, 3);
    if (type == 7) return;
    const int need = type == 0 ? 1 : (type <= 2 || type == 6) ? 2 : 3;
    if (g.nv < 3) g.vq[g.nv++] = nv;
    if (g.nv < need) return;
    if (draw) {
        if (Defer(g.vq, need, type)) {
            g_defer_kick = !AlphaOnly(Bits(g.reg[0x00], 9, 1));
            g_ndraw++;
            if (Tracing()) { g_trace_def = true; TraceDraw(path, g.vq, need); g_trace_def = false; }
        } else {
            Draw(path, g.vq, need, type);
        }
    }
    switch (type) {
    case 2: g.vq[0] = g.vq[1]; g.nv = 1; break;
    case 4: g.vq[0] = g.vq[1]; g.vq[1] = g.vq[2]; g.nv = 2; break;
    case 5: g.vq[1] = g.vq[2]; g.nv = 2; break;
    default: g.nv = 0; break;
    }
}

void SetReg(uint32_t path, uint32_t a, uint64_t v) {
    a &= 0xff;
    switch (a) {
    case 0x00: g.reg[0] = v; g.nv = 0; return;
    case 0x01:
        g.rgba[0] = uint8_t(v); g.rgba[1] = uint8_t(v >> 8); g.rgba[2] = uint8_t(v >> 16); g.rgba[3] = uint8_t(v >> 24);
        { uint32_t qb = uint32_t(v >> 32); std::memcpy(&g.q, &qb, 4); }
        return;
    case 0x02: { uint32_t sb = uint32_t(v), tb = uint32_t(v >> 32); std::memcpy(&g.s, &sb, 4); std::memcpy(&g.t, &tb, 4); return; }
    case 0x03: g.u = Bits(v, 0, 14); g.v = Bits(v, 16, 14); return;
    case 0x0a: g.fog = Bits(v, 56, 8); return;
    case 0x04: case 0x0c: g.fog = Bits(v, 56, 8); Kick(path, Bits(v, 0, 16), Bits(v, 16, 16), Bits(v, 32, 24), a == 0x04); return;
    case 0x05: case 0x0d: Kick(path, Bits(v, 0, 16), Bits(v, 16, 16), uint32_t(v >> 32), a == 0x05); return;
    default: break;
    }
    g.reg[a] = v;
    if (a == 0x53) {
        const uint64_t bb = g.reg[0x50], pos = g.reg[0x51], rg = g.reg[0x52];
        if (Tracing()) {
            FlushRun();
            Log("v%u p%u TRXDIR %u: src bp %#x bw %u psm %#x (%u,%u) -> dst bp %#x bw %u psm %#x (%u,%u) %ux%u", g_frame,
                path, uint32_t(v & 3), Bits(bb, 0, 14), Bits(bb, 16, 6), Bits(bb, 24, 6), Bits(pos, 0, 11),
                Bits(pos, 16, 11), Bits(bb, 32, 14), Bits(bb, 48, 6), Bits(bb, 56, 6), Bits(pos, 32, 11),
                Bits(pos, 48, 11), Bits(rg, 0, 12), Bits(rg, 32, 12));
        }
        // A transfer into a buffer whose post phase runs cannot be replayed.
        for (auto& [fbp, pf] : g_post)
            if (pf.active && (v & 3) != 1 && Overlaps(Bits(bb, 32, 14), 1, fbp * 32)) Bad(pf, "transfer into the frame");
        if ((v & 3) == 2) {
            // GS-side copy: its destination is GS-made content the upload mirror lacks.
            const uint32_t dbp = Bits(bb, 32, 14), dbw = std::max(1u, Bits(bb, 48, 6)), dpsm = Bits(bb, 56, 6);
            const uint32_t rows = Bits(pos, 48, 11) + Bits(rg, 32, 12);
            const uint32_t bpp = dpsm == 0 || dpsm == 1 ? 4 : dpsm == 2 || dpsm == 0xa ? 2 : 4;
            g_rendered.insert(dbp / 32);
            g_rt_gen[dbp / 32] = xsgnative::MirrorGen();
            if (!g_copy_dst.empty() && g_copy_dst.front().frame != g_frame) g_copy_dst.clear();
            if (g_copy_dst.size() < 64) g_copy_dst.push_back({dbp, std::max(1u, dbw * 64 * rows * bpp / 256), g_frame});
            g_copy_off = (dbp * 256) & 0x3fffff;
            g_copy_len = std::min<uint32_t>((4u << 20) - g_copy_off, ((dbw * 64 * rows * bpp + 8191) / 8192 + 1) * 8192);
            for (auto& [fbp, pf] : g_post) g_copy_req |= pf.active && pf.snapped;
        }
        if ((v & 3) != 1) {
            const uint32_t dbp = Bits(bb, 32, 14), dbw = std::max(1u, Bits(bb, 48, 6)), dpsm = Bits(bb, 56, 6), rows = Bits(pos, 48, 11) + Bits(rg, 32, 12);
            const uint32_t bits = dpsm == 0x02 || dpsm == 0x0a ? 16 : dpsm == 0x13 ? 8 : dpsm == 0x14 ? 4 : 32;
            const uint32_t blocks = std::max(1u, dbw * 64 * rows * bits / 8 / 256);
            if ((v & 3) == 0) Overwritten(dbp, blocks);
            else HeldCopy(path, Bits(bb, 0, 14), dbp, blocks, int(Bits(pos, 0, 11)), int(Bits(pos, 16, 11)), int(Bits(pos, 32, 11)), int(Bits(pos, 48, 11)),
                          int(Bits(rg, 0, 12)), int(Bits(rg, 32, 12)), Bits(bb, 16, 6) == 8 && dbw == 8 && Bits(bb, 24, 6) == dpsm);
        }
    }
}

/* ---------------------------------------------------------------- ownership GS stream */
void OwnAd(uint32_t reg, uint64_t v) {
    uint8_t q[32] = {};
    const uint64_t tag = 1 | (1ull << 15) | (1ull << 60);   // NLOOP 1, EOP, PACKED, NREG 1
    const uint64_t regs = 0xe;
    std::memcpy(q, &tag, 8);
    std::memcpy(q + 8, &regs, 8);
    std::memcpy(q + 16, &v, 8);
    const uint64_t a = reg;
    std::memcpy(q + 24, &a, 8);
    g_obuf.append(q, 32);
}
/* Native output -> marker colour in the ownership GS: PRMODECONT, FOGCOL, FOG and DTHE for as long as native
   packets follow each other (thousands a frame), the game's own back before anything else is drawn. */
void OwnRegs(uint64_t cont, uint64_t fogcol, uint64_t fog, uint64_t dthe) {
    const uint64_t q[10] = {4 | (1ull << 15) | (1ull << 60), 0xe, cont, 0x1a, fogcol, 0x3d, fog, 0x0a, dthe, 0x45};
    g_obuf.append(q, sizeof q);
}
void OwnMark() {
    if (!g_marked) OwnRegs(1, kMarker, 0, 0);
    g_marked = true;
}
void OwnUnmark() {
    if (g_marked) OwnRegs(g.reg[0x1a], g.reg[0x3d], g.reg[0x0a], g.reg[0x45]);
    g_marked = false;
}
/* The ownership GS runs on its own thread; nothing on the main thread waits for it except the owner-plane reads
   (OwnSync).  Work items are GIF data (path 0-3), a flush (kOwnFlush) or a
   function (kOwnCall: the effect snapshot of its VRAM). */
constexpr uint32_t kOwnFlush = 0xff, kOwnCall = 0xfe;
/* Image data that has a copy in GPU memory (xsgnative::KnownImage): the GS that is given it copies from there. */
struct Image { const uint8_t* data = nullptr; uint32_t size = 0; uint64_t gpu = 0; };
thread_local Image g_image;   // the one this thread is giving its GS now
void Give(ParallelGS::GSInterface& gs, uint32_t path, const Image& im) {
    g_image = im;
    gs.gif_transfer(path, im.data, im.size);
    g_image = {};
}
struct Segment { uint32_t path; size_t end; Image image; };   // GIF data up to `end`, then the image
struct OwnItem {
    uint32_t first;            // 0: GIF data
    Bytes second;
    std::vector<Segment> segments;
    std::function<void()> fn;
    OwnItem(uint32_t p, Bytes&& d) : first(p), second(std::move(d)) {}
};
struct OwnWorker {
    std::thread th;
    std::mutex m;
    std::condition_variable cv, idle_cv;
    std::deque<OwnItem> q;
    std::vector<Bytes> pool;   // recycled buffers (a few: a drained backlog must not stay allocated)
    size_t queued = 0;         // bytes in q: the producer waits above kMaxQueued
    bool busy = false;
    static constexpr size_t kMaxQueued = size_t(32) << 20, kMaxPool = 8;
    void Run() {
        Util::register_thread_index(1);   // its own command pools: the main thread is 0
        std::unique_lock<std::mutex> l(m);
        for (;;) {
            cv.wait(l, [&] { return !q.empty(); });
            auto item = std::move(q.front());
            q.pop_front();
            queued -= item.second.size();
            busy = true;
            l.unlock();
            if (item.first == kOwnFlush) g_own->flush();
            else if (item.first == kOwnCall) item.fn();
            else {
                size_t at = 0;
                for (const Segment& g : item.segments) {
                    if (g.end > at) g_own->gif_transfer(g.path, item.second.data() + at, g.end - at);
                    if (g.image.data) Give(*g_own, g.path, g.image);
                    at = g.end;
                }
            }
            item.second.clear();
            l.lock();
            if (pool.size() < kMaxPool) pool.push_back(std::move(item.second));
            else Bytes().swap(item.second);
            busy = false;
            idle_cv.notify_all();   // Sync, and a producer held back by kMaxQueued
        }
    }
    void Push(uint32_t first, Bytes& data, std::vector<Segment>&& segments = {}) {
        Bytes next;
        {
            // Backpressure: when the ownership GS falls behind (fast-forward, a lockstep
            // controller, a slow GPU), the queue grew without bound -- 30 MB/s of heap until
            // the OOM killer stepped in.
            std::unique_lock<std::mutex> l(m);
            idle_cv.wait(l, [&] { return queued < kMaxQueued; });
            queued += data.size();
            q.emplace_back(first, std::move(data));
            q.back().segments = std::move(segments);
            if (!pool.empty()) { next = std::move(pool.back()); pool.pop_back(); }
        }
        cv.notify_one();
        data = std::move(next);
        data.clear();
    }
    void Call(std::function<void()> fn) {
        {
            std::lock_guard<std::mutex> l(m);
            q.emplace_back(kOwnCall, Bytes());
            q.back().fn = std::move(fn);
        }
        cv.notify_one();
    }
    void Sync() {
        std::unique_lock<std::mutex> l(m);
        idle_cv.wait(l, [&] { return q.empty() && !busy; });
    }
};
OwnWorker* g_worker;
std::vector<Segment> g_segments;   // of g_obuf.  Handed over in large pieces: the thread was woken for every texture, every change of path
void OwnHandOff() {
    if (g_segments.empty()) return;
    g_worker->Push(0, g_obuf, std::move(g_segments));
    g_segments.clear();
}
/* Before the main thread touches g_own (flush, VRAM reads): the worker is idle. */
void OwnSync() {
    xsgprof::Scope ps(xsgprof::OwnWait);
    if (g_worker) { OwnHandOff(); g_worker->Sync(); }
}
bool g_own_dirty;   // GIF data handed to g_own since its last flush
/* The end of a GIF message (or a cut in it): its ownership-GS data so far, and an image that comes next. */
void OwnFlush(uint32_t path, const Image& image = {}) {
    xsgprof::Scope ps(xsgprof::GifOwn);
    if (!g_own || (g_obuf.empty() && !image.data)) { g_obuf.clear(); return; }
    g_own_dirty = true;
    if (!g_worker) {
        if (!g_obuf.empty()) g_own->gif_transfer(path, g_obuf.data(), g_obuf.size());
        if (image.data) Give(*g_own, path, image);
        g_obuf.clear();
        return;
    }
    // Whole packets only (the client cuts messages on tag boundaries), so
    // messages of one path may be concatenated.
    if (!g_segments.empty() && g_segments.back().path == path && !g_segments.back().image.data) {
        g_segments.back().end = g_obuf.size();
        g_segments.back().image = image;
    } else {
        g_segments.push_back({path, g_obuf.size(), image});
    }
    if (g_obuf.size() >= (256u << 10)) OwnHandOff();
}

struct PathParse {
    uint32_t left = 0, flg = 0, nreg = 0, idx = 0, rl = 0;
    uint64_t regs = 0;
    bool eop = false;
} g_path[4];

/* One qword; `oq` gets the qword the ownership GS should see. */
void Qword(uint32_t path, PathParse& p, const uint8_t* q, uint8_t* oq) {
    std::memcpy(oq, q, 16);
    uint64_t lo, hi;
    std::memcpy(&lo, q, 8);
    std::memcpy(&hi, q + 8, 8);
    if (!p.left) {
        const uint32_t nloop = Bits(lo, 0, 15), pre = Bits(lo, 46, 1);
        g.iq = 1.0f;
        if (path == 1 && g_native_next) {
            g_native_next--;
            g_in_native = true;   // (a tag without EOP before it: still is)
            if (g_own) {
                OwnMark();
                if (pre) {
                    uint64_t l2 = lo;
                    l2 |= 1ull << (47 + 5);    // FGE
                    l2 &= ~(1ull << (47 + 6)); // ABE
                    std::memcpy(oq, &l2, 8);
                } else {
                    OwnAd(0x00, (g.reg[0x00] | 0x20) & ~0x40ull);
                }
            }
        } else if (!g_in_native) {
            OwnUnmark();
        }
        p.eop = Bits(lo, 15, 1);
        p.flg = Bits(lo, 58, 2);
        p.nreg = Bits(lo, 60, 4);
        if (!p.nreg) p.nreg = 16;
        p.regs = hi;
        p.idx = 0;
        if (pre && p.flg == 0) SetReg(path, 0x00, Bits(lo, 47, 11));
        if (p.flg == 0) p.left = nloop * p.nreg;
        else if (p.flg == 1) { p.left = (nloop * p.nreg + 1) / 2; p.rl = nloop * p.nreg; }
        else p.left = nloop;
        if (!p.left && p.eop && path == 1) g_in_native = false;
        return;
    }
    p.left--;
    if (p.flg < 2) {
        auto one = [&](uint64_t v, uint64_t hiw, bool packed) {
            const uint32_t d = uint32_t(p.regs >> (4 * p.idx)) & 15;
            p.idx = (p.idx + 1) % p.nreg;
            if (!packed) { if (d != 0xe && d != 0xf) SetReg(path, d, v); return; }
            switch (d) {
            case 0x0:
                SetReg(path, 0x00, v & 0x7ff);
                if (g_in_native && g_own) { uint64_t v2 = (v | 0x20) & ~0x40ull; std::memcpy(oq, &v2, 8); }
                break;
            case 0x1: {
                uint32_t qb;
                std::memcpy(&qb, &g.iq, 4);
                SetReg(path, 0x01, (v & 0xff) | (v >> 32 & 0xff) << 8 | (hiw & 0xff) << 16 | (hiw >> 32 & 0xff) << 24 |
                                       uint64_t(qb) << 32);
                break;
            }
            case 0x2: {
                SetReg(path, 0x02, v);
                uint32_t qb = uint32_t(hiw);
                std::memcpy(&g.iq, &qb, 4);   // (the characters' shadows send one RGBAQ, then ST and XYZ2 pairs: Q is 1 for
                break;                        // all of them, whatever lies where the STs would have it)
            }
            case 0x3: g.u = Bits(v, 0, 14); g.v = Bits(v, 32, 14); break;
            case 0x4:
                if (g_in_native && g_own) { uint64_t h2 = hiw & ~(0xffull << 36); std::memcpy(oq + 8, &h2, 8); }
                g.fog = Bits(hiw, 36, 8);
                g_kick_rw = true;
                Kick(path, Bits(v, 0, 16), Bits(v, 32, 16), Bits(hiw, 4, 24), !Bits(hiw, 47, 1));
                g_kick_rw = false;
                if (g_defer_kick) {   // deferred: the ownership GS takes the vertex without drawing (ADC)
                    g_defer_kick = false;
                    uint64_t h2;
                    std::memcpy(&h2, oq + 8, 8);
                    h2 |= 1ull << 47;
                    std::memcpy(oq + 8, &h2, 8);
                }
                break;
            case 0x5:
                g_kick_rw = true;
                Kick(path, Bits(v, 0, 16), Bits(v, 32, 16), uint32_t(hiw), !Bits(hiw, 47, 1));
                g_kick_rw = false;
                if (g_defer_kick) {
                    g_defer_kick = false;
                    uint64_t h2;
                    std::memcpy(&h2, oq + 8, 8);
                    h2 |= 1ull << 47;
                    std::memcpy(oq + 8, &h2, 8);
                }
                break;
            case 0xa: g.fog = Bits(hiw, 36, 8); break;
            case 0xe:
                g_kick_rw = (hiw & 0xff) == 0x04 || (hiw & 0xff) == 0x05;
                SetReg(path, uint32_t(hiw & 0xff), v);
                g_kick_rw = false;
                if (g_defer_kick) {   // XYZF2 / XYZ2 -> XYZF3 / XYZ3 for the ownership GS: no drawing
                    g_defer_kick = false;
                    const uint64_t h2 = (hiw & ~0xffull) | ((hiw & 0xff) + 8);
                    std::memcpy(oq + 8, &h2, 8);
                }
                // The ownership GS never answers a local->host transfer (only the main GS's FIFO is read).
                if ((hiw & 0xff) == 0x53 && (v & 3) == 1) { const uint64_t off = 3; std::memcpy(oq, &off, 8); }
                break;
            case 0xf: break;
            default: SetReg(path, d, v); break;
            }
        };
        if (p.flg == 0) one(lo, hi, true);
        else {
            one(lo, 0, false);
            if (p.rl) --p.rl;
            if (p.rl) { one(hi, 0, false); --p.rl; }
        }
    }
    if (!p.left && p.eop && path == 1) g_in_native = false;
}

/* A native batch's packet whole in the message, as nearly all are: one tag, a triangle strip of ST, RGBAQ, XYZF2.
   Its vertices reach the ownership GS with F = 0 (the marker); the parser only needs the state they leave behind.
   Returns the bytes taken, 0: not such a packet.  (Qword per quadword was a third of this thread.) */
uint32_t NativeStrip(const uint8_t* d, uint32_t len) {
    uint64_t lo, hi;
    std::memcpy(&lo, d, 8);
    std::memcpy(&hi, d + 8, 8);
    const uint32_t n = Bits(lo, 0, 15), size = 16 + n * 48;
    // NREG 3, PACKED, PRIM given (a strip), EOP
    if ((lo >> 58) != 0xc || !Bits(lo, 46, 1) || Bits(lo, 47, 3) != 4 || !Bits(lo, 15, 1) || (hi & 0xfff) != 0x412 || n < 2 || size > len)
        return 0;
    if (g_own) {
        OwnMark();
        const size_t at = g_obuf.size();
        g_obuf.resize(at + size);
        uint8_t* o = g_obuf.data() + at;
        const uint64_t l2 = (lo | 1ull << (47 + 5)) & ~(1ull << (47 + 6) | uint64_t(g_native_plain) << (47 + 4));   // FGE on, ABE off, TME
        std::memcpy(o, &l2, 8);
        std::memcpy(o + 8, &hi, 8);
        const __m128i f = _mm_set_epi32(~0xff0, -1, -1, -1);                  // XYZF2: F is bits 100..107
        for (uint32_t i = 16; i < size; i += 48) {
            _mm_storeu_si128(reinterpret_cast<__m128i*>(o + i), _mm_loadu_si128(reinterpret_cast<const __m128i*>(d + i)));
            _mm_storeu_si128(reinterpret_cast<__m128i*>(o + i + 16), _mm_loadu_si128(reinterpret_cast<const __m128i*>(d + i + 16)));
            _mm_storeu_si128(reinterpret_cast<__m128i*>(o + i + 32),
                             _mm_and_si128(_mm_loadu_si128(reinterpret_cast<const __m128i*>(d + i + 32)), f));
        }
    }
    g_native_next--;
    g.reg[0] = Bits(lo, 47, 11);
    for (uint32_t k = 0; k < 2; ++k) {   // the last two vertices stay in the queue
        const uint8_t* v = d + size - (2 - k) * 48;
        uint32_t c[4], x[4];
        std::memcpy(&g.s, v, 4);
        std::memcpy(&g.t, v + 4, 4);
        std::memcpy(&g.q, v + 8, 4);
        g.iq = g.q;
        std::memcpy(c, v + 16, 16);
        std::memcpy(x, v + 32, 16);
        for (int i = 0; i < 4; ++i) g.rgba[i] = uint8_t(c[i]);
        g.fog = (x[3] >> 4) & 0xff;
        Vtx& nv = g.vq[k];
        nv.x = x[0] & 0xffff; nv.y = x[1] & 0xffff; nv.z = (x[2] >> 4) & 0xffffff;
        nv.r = g.rgba[0]; nv.g = g.rgba[1]; nv.b = g.rgba[2]; nv.a = g.rgba[3];
        nv.f = uint8_t(g.fog);
        nv.s = g.s; nv.t = g.t; nv.q = g.q; nv.u = g.u; nv.v = g.v;
    }
    g.nv = 2;
    g_ndraw += n - 2;
    return size;
}

/* Pieces of a GS's memory as it is now into a snapshot, on the GPU: byte offset and size.  On the thread
   that owns `g`. */
using Pieces = std::vector<std::pair<uint32_t, uint32_t>>;
void CopyVram(ParallelGS::GSInterface& g, const Vulkan::Buffer& dst, const Pieces& pieces) {
    g.flush();
    auto cmd = g_dev->request_command_buffer();
    cmd->barrier(VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_WRITE_BIT, VK_PIPELINE_STAGE_2_COPY_BIT,
                 VK_ACCESS_2_TRANSFER_READ_BIT | VK_ACCESS_2_TRANSFER_WRITE_BIT);
    for (const auto& [at, size] : pieces) cmd->copy_buffer(dst, at, g.get_vram_buffer(), at, size);
    cmd->barrier(VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,
                 VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT);
    g_dev->submit(cmd);
}

Vulkan::BufferHandle DeviceBuffer(VkDeviceSize size, const void* init = nullptr) {
    Vulkan::BufferCreateInfo bi = {};
    bi.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT;
    bi.domain = Vulkan::BufferDomain::Device;
    bi.size = size;
    if (!init) bi.misc = Vulkan::BUFFER_MISC_ZERO_INITIALIZE_BIT;
    return g_dev->create_buffer(bi, init);
}

void Snapshot(ParallelGS::GSInterface& gs) {
    xsgprof::Scope ps(xsgprof::Snapshot);
    for (auto& [fbp, pf] : g_post) {
        if (!pf.active || pf.snapped) continue;
        pf.snapped = true;
        SnapVram& sv = g_snap[fbp];
        if (!sv.main) sv.main = DeviceBuffer(4u << 20);
        if (!sv.own && g_own) sv.own = DeviceBuffer(4u << 20);
        // A buffer's pages: 16 page rows (512 lines at 32 bits per pixel) of FBW pages.
        std::bitset<512> pages;
        auto add = [&, n = std::min(512u, pf.fbw * 16)](uint32_t page0) {
            for (uint32_t i = 0; i < n; ++i) pages.set((page0 + i) & 511);
        };
        auto runs = [&] {
            Pieces r;
            for (uint32_t i = 0; i < 512; ++i) {
                if (!pages[i]) continue;
                if (!r.empty() && r.back().first + r.back().second == i * 8192) r.back().second += 8192;
                else r.push_back({i * 8192, 8192});
            }
            pages.reset();
            return r;
        };
        // This buffer and its Z, and the render targets effects read as textures lately
        // (the previous frame of a motion blur, local-copy scratch).
        auto frame = [&, f = fbp, &pf = pf] {
            add(f);
            add(pf.zbp);
            for (uint32_t i = 0; i < pf.nzbp; ++i) add(pf.nat_zbp[i]);
        };
        frame();
        for (auto it = g_rt_read.begin(); it != g_rt_read.end();) {
            if (g_frame - it->second > 120) { it = g_rt_read.erase(it); continue; }
            add(it->first);
            ++it;
        }
        CopyVram(gs, *sv.main, runs());
        if (!g_own) continue;
        frame();   // (Z too: Planes takes it from here under the deferred effects)
        if (!g_worker) { CopyVram(*g_own, *sv.own, runs()); continue; }
        OwnHandOff();   // on the ownership thread, after the data before the trigger
        g_worker->Call([dst = sv.own, r = runs()] { CopyVram(*g_own, *dst, r); });
    }
}

/* Where the pixels of a page lie, for gs_planes.comp: the offsets of eight 64 x 64 formats, of PSMT8 and of PSMT4 (nibbles). */
const Vulkan::Buffer& PageTables() {
    static Vulkan::BufferHandle b;
    if (!b) {
        using ps2host::gs::Memory;
        std::vector<uint32_t> t;
        t.reserve(57344);
        uint32_t nib = 0;
        for (uint32_t psm : {0x00, 0x01, 0x02, 0x0a, 0x30, 0x31, 0x32, 0x3a})
            for (uint32_t i = 0; i < 4096; ++i) t.push_back(Memory::Address(0, 1, i % 64, i / 64, psm, &nib));
        for (uint32_t i = 0; i < 8192; ++i) t.push_back(Memory::Address(0, 2, i % 128, i / 128, 0x13, &nib));
        for (uint32_t i = 0; i < 16384; ++i) {
            const uint32_t a = Memory::Address(0, 2, i % 128, i / 128, 0x14, &nib);
            t.push_back(a * 2 + nib);
        }
        b = DeviceBuffer(t.size() * 4, t.data());
    }
    return *b;
}
/* A format's number there. */
uint32_t PlaneFormat(uint32_t psm) {
    switch (psm) {
    case 0x01: return 1;
    case 0x02: return 2;
    case 0x0a: return 3;
    case 0x30: return 4;
    case 0x31: return 5;
    case 0x32: return 6;
    case 0x3a: return 7;
    case 0x13: return 8;
    case 0x14: return 9;
    case 0x1b: return 10;
    case 0x24: return 11;
    case 0x2c: return 12;
    default: return 0;
    }
}

Vulkan::ImageHandle Storage(uint32_t w, uint32_t h, VkFormat fmt, const void* init) {
    auto ci = Vulkan::ImageCreateInfo::immutable_2d_image(w, h, fmt);
    ci.usage = VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT |
               VK_IMAGE_USAGE_SAMPLED_BIT;
    ci.initial_layout = VK_IMAGE_LAYOUT_GENERAL;
    ci.misc = 0;
    Vulkan::ImageInitialData d = {init, 0, 0};
    ci.layout = Vulkan::ImageLayout::General;
    return g_dev->create_image(ci, init ? &d : nullptr);
}

}  // namespace

bool Init(Vulkan::Device* dev) {
    g_dev = dev;
    if (const char* s = xsgcfg::CStr("debug.fx_trace"))
        for (const char* q = s; *q;) {
            char* end;
            unsigned long v = std::strtoul(q, &end, 0);
            if (end == q) break;
            g_trace.push_back(uint32_t(v));
            q = *end ? end + 1 : end;
        }
    if (const char* s = xsgcfg::CStr("debug.native_owner"); s && *s) g_own_on = std::atoi(s) != 0;
    if (g_own_on) {
        // On the frame's own device (CMakeLists.txt, xsg_pgs_manual_frames): the renderer advances the
        // frame contexts once a vsync, after Quiesce.  Its shaders are the main GS's, compiled already.
        g_own = std::make_unique<ParallelGS::GSInterface>();
        ParallelGS::GSOptions o = {};
        if (!g_own->init(dev, o)) g_own.reset();
        xsgprof::Mem("the ownership GS");
        if (!g_own) { Log("ownership GS: init failed"); g_own_on = false; }
        const char* th = xsgcfg::CStr("debug.owner_thread");
        if (g_own && !(th && *th && std::atoi(th) == 0)) {
            g_worker = new OwnWorker;
            g_worker->th = std::thread([] { g_worker->Run(); });
            g_worker->th.detach();
        }
    }
    Vulkan::ResourceLayout cl;
    cl.sets[0].storage_buffer_mask = (1u << 0) | (1u << 4);   // 4: the batch table
    cl.sets[0].storage_image_mask = (1u << 1) | (1u << 2);
    cl.sets[0].sampled_image_mask = 1u << 3;
    for (int i = 0; i < 5; ++i) cl.sets[0].meta[i].array_size = 1;
    cl.push_constant_size = 48;
    g_prog = dev->request_program(dev->request_shader(kFx, sizeof kFx, &cl));
    cl.sets[0].storage_image_mask |= 1u << 5;
    cl.sets[0].meta[5].array_size = 1;
    g_late = dev->request_program(dev->request_shader(kFxLate, sizeof kFxLate, &cl));
    Vulkan::ResourceLayout pl;
    pl.sets[0].storage_buffer_mask = 0x3f;
    for (int i = 0; i < 6; ++i) pl.sets[0].meta[i].array_size = 1;
    pl.push_constant_size = 44;
    g_planes = dev->request_program(dev->request_shader(kPlanes, sizeof kPlanes, &pl));
    Vulkan::ResourceLayout tl;
    tl.sets[0].storage_buffer_mask = 3;
    tl.sets[0].storage_image_mask = 1u << 2;
    tl.sets[0].uniform_buffer_mask = 1u << 3;
    for (int i = 0; i < 4; ++i) tl.sets[0].meta[i].array_size = 1;
    tl.push_constant_size = 36;
    g_texture = dev->request_program(dev->request_shader(kTexture, sizeof kTexture, &tl));
    Log("on: ownership %s (marker %06x), effect replay, %zu trace vsyncs", g_own ? (g_worker ? "exact (second GS, own thread)" : "exact (second GS)") : "off",
        MarkerOut(), g_trace.size());
    return true;
}

std::vector<Vulkan::Program*> Programs() { return {g_prog, g_late, g_planes, g_texture}; }

void Quiesce() {
    if (!g_own) return;
    OwnSync();
    if (g_own_dirty) g_own->flush();
    g_own_dirty = false;
}

void SeedOwn(const uint8_t* vram) {
    g_post.clear();
    g_content.clear();
    g_drawn.clear();
    if (!g_own) return;
    OwnSync();
    void* w = g_own->map_vram_write(0, 4u << 20);
    std::memcpy(w, vram, 4u << 20);
    g_own->end_vram_write(0, 4u << 20);
    g_own_dirty = true;
}

/* paraLLEl-GS (CMakeLists.txt) asks for the GPU address of the data it is about to copy into a staging buffer; 0: none. */
extern "C" uint64_t xsg_pgs_gpu_copy(const void* data, size_t size) {
    return data == g_image.data && size <= g_image.size ? g_image.gpu : 0;
}

void Gif(uint32_t path, const uint8_t* data, uint32_t len, ParallelGS::GSInterface& gs,
         void (*pre)(void* ctx, const uint8_t* q), void* ctx,
         uint32_t (*pre_image)(void* ctx, const uint8_t* q, uint32_t nq), bool (*pre_skip)(void* ctx, uint32_t nq)) {
    path &= 3;
    PathParse& p = g_path[path];
    uint32_t start = 0;
    uint8_t oq[16];
    const uint64_t t0 = xsgprof::g_on ? xsgprof::Now() : 0;
    if (g_obuf.capacity() < g_obuf.size() + len)   // one qword out per qword in: no growth inside the loop
        g_obuf.reserve(std::max(g_obuf.capacity() * 2, g_obuf.size() + len + (256u << 10)));
    if (p.left && !(path == 1 && g_in_native)) OwnUnmark();   // a packet begun before the last native ones goes on
    for (uint32_t i = 0; i + 16 <= len; i += 16) {
        if (!p.left && path == 1 && g_native_next && !g_in_native && pre_skip && g_trace.empty()) {
            if (const uint32_t n = NativeStrip(data + i, len - i)) {
                pre(ctx, data + i);
                if (!pre_skip(ctx, n / 16 - 1))
                    for (uint32_t k = 16; k < n; k += 16) pre(ctx, data + i + k);
                i += n - 16;
                continue;
            }
        }
        // IMAGE data (texture uploads, most of the GIF bytes): nothing here reads it, so a run
        // goes through in one piece -- the upload mirror, then the ownership stream (#3: the
        // per-qword path was the largest single cost of xsg-gpu's thread in busy scenes).
        if (p.left && p.flg >= 2 && (!pre || pre_image)) {
            const uint32_t nq = std::min<uint32_t>(p.left, (len - i) / 16);
            if (nq > 1 && (!pre || pre_image(ctx, data + i, nq) == nq)) {
                Image im;
                if (xsgnative::KnownImage(&im.data, &im.gpu) && path != 1) {
                    im.size = nq * 16;
                    if (i > start) gs.gif_transfer(path, data + start, i - start);
                    Give(gs, path, im);
                    start = i + nq * 16;
                    OwnFlush(path, im);
                } else {
                    g_obuf.append(data + i, size_t(nq) * 16);
                }
                p.left -= nq;
                i += (nq - 1) * 16;
                if (!p.left && p.eop && path == 1) g_in_native = false;
                continue;
            }
        }
        if (pre) pre(ctx, data + i);
        Qword(path, p, data + i, oq);
        if (g_snap_req) {
            g_snap_req = false;
            if (i > start) gs.gif_transfer(path, data + start, i - start);
            start = i;
            OwnFlush(path);
            Snapshot(gs);
            g_rt_want.clear();
        }
        if (!g_rt_want.empty()) {
            for (auto& [fbp, pf] : g_post)
                for (const uint32_t d : g_rt_want)
                    if (pf.active && pf.snapped) CopyVram(gs, *g_snap[fbp].main, {{d * 8192, std::min(pf.fbw * 16, 512 - d) * 8192}});
            g_rt_want.clear();
        }
        g_obuf.append(oq, 16);
        if (g_copy_req) {
            g_copy_req = false;
            gs.gif_transfer(path, data + start, i + 16 - start);   // through the copy
            start = i + 16;
            for (auto& [fbp, pf] : g_post)
                if (pf.active && pf.snapped) CopyVram(gs, *g_snap[fbp].main, {{g_copy_off, g_copy_len}});
        }
    }
    if (xsgprof::g_on) xsgprof::g_ns[xsgprof::GifFx] += xsgprof::Now() - t0;
    {
        xsgprof::Scope ps(xsgprof::GifMain);
        if (len > start) gs.gif_transfer(path, data + start, len - start);
    }
    OwnFlush(path);
}

void NativeNext(uint32_t ntags, bool plain) {
    g_native_next = ntags;
    g_native_plain = plain;
}

void NativeFbp(uint32_t fbp, uint32_t zbp) {
    PostFrame& pf = g_post[fbp];
    if (pf.nat_frame != g_frame) {
        pf = PostFrame();
        pf.nat_frame = g_frame;
        if (HeldOn()) {
            pf.pic = std::make_shared<Held>();
            g_content[fbp] = {Content::Batches, pf.pic, g_frame, true};
            Overwritten(fbp * 32, 512 * 448 * 4 / 256, fbp);
        }
    } else if (pf.active) {
        // The "effect" was mid-scene after all: the GS keeps it (the ownership
        // plane sees what it changed); start over at the next trigger.
        const uint32_t nf = pf.nat_frame;
        const PostFrame old = pf;
        pf = PostFrame();
        pf.nat_frame = nf;
        pf.pic = old.pic;
        std::memcpy(pf.nat_zbp, old.nat_zbp, sizeof pf.nat_zbp);
        pf.nzbp = old.nzbp;
        if (!old.copies.empty()) {
            PostFrame& ov = OverlayNow(fbp);
            for (const Copied& c : old.copies) ov.copies.push_back(c), ov.copies.back().at = uint32_t(ov.prims.size());
        }
        g_ncancel++;
    }
    bool seen = false;
    for (uint32_t i = 0; i < pf.nzbp; ++i) seen |= pf.nat_zbp[i] == zbp;
    if (!seen && pf.nzbp < 4) pf.nat_zbp[pf.nzbp++] = zbp;
}

void Vsync(uint32_t frame, ParallelGS::GSInterface& gs) {
    if (Tracing()) {
        FlushRun();
        const auto& pr = gs.get_priv_register_state();
        Log("v%u: vsync (%llu prims total) PMODE %#llx DISPFB1 %#llx DISPFB2 %#llx BGCOLOR %#llx", frame,
            (unsigned long long)g_ndraw, (unsigned long long)pr.qwords_lo[0], (unsigned long long)pr.qwords_lo[0x70 >> 3],
            (unsigned long long)pr.qwords_lo[0x90 >> 3], (unsigned long long)pr.qwords_lo[0xe0 >> 3]);
    }
    for (auto& [fbp, pf] : g_post)
        if (pf.active) { pf.active = false; pf.done = true; }
    g_drawn.clear();
    g_near.clear();
    if (g_own) {
        if (g_worker) { OwnHandOff(); Bytes none; g_worker->Push(kOwnFlush, none); }
        else g_own->flush();
        g_own_dirty = false;
    }
    if (frame % 600 == 0)
        Log("vsync %u: %llu deferred effect draws; refused: %llu not rewritable, %llu point/line, %llu texture, %llu record",
            frame, (unsigned long long)g_ndefer, (unsigned long long)g_nrefuse[0], (unsigned long long)g_nrefuse[1],
            (unsigned long long)g_nrefuse[2], (unsigned long long)g_nrefuse[3]);
    if (frame % 600 == 0)
        Log("vsync %u: %llu post phases (%llu cancelled by a later native batch, %llu not replayable)", frame,
            (unsigned long long)g_npost_frames, (unsigned long long)g_ncancel, (unsigned long long)g_nbad);
    g_frame = frame + 1;
}

const char* PostTrigger(uint32_t fbp) {
    auto it = g_post.find(fbp);
    return it == g_post.end() ? "" : it->second.trigger.c_str();
}

Post PostState(uint32_t fbp, const char** why) {
    auto it = g_post.find(fbp);
    if (it == g_post.end() || !it->second.done) return Post::None;
    if (why) *why = it->second.why.c_str();
    return it->second.bad ? Post::Unsupported : Post::Replay;
}

size_t PostCount(uint32_t fbp) {
    auto it = g_post.find(fbp);
    return it == g_post.end() ? 0 : it->second.prims.size();
}

namespace {
std::deque<std::vector<std::pair<Vulkan::QueryPoolHandle, Vulkan::QueryPoolHandle>>> g_copy_ts;
struct DispTs { Vulkan::QueryPoolHandle a, b; uint32_t prims, entries, bins, frame_read; };
std::deque<std::vector<DispTs>> g_disp_ts;
void ReplayList(Vulkan::CommandBuffer& cmd, uint32_t fbp, PostFrame& pf, int s, uint32_t w, uint32_t h,
                const Vulkan::Image& color, const Vulkan::Image& z, uint32_t mx, const Late* late = nullptr, Vulkan::ImageHandle* scratch = nullptr);

/* What a buffer holds, at scale s and, a full-width one, with side bands of mx; put together now if it has not been.  Null: it is lost
   (it was made from one that was never shown). */
Vulkan::ImageHandle PictureOf(Vulkan::CommandBuffer& cmd, Held& h, int s, uint32_t mx) {
    constexpr auto All = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
    constexpr auto Write = VK_ACCESS_2_MEMORY_WRITE_BIT, Any = VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT;
    if (h.todo) {
        const std::unique_ptr<PostFrame> todo = std::move(h.todo);   // (whatever asks for it meanwhile gets nothing)
        const std::shared_ptr<Held> from = std::move(h.from);
        const Held* like = from.get();
        Vulkan::ImageHandle base;
        if (from && !(base = PictureOf(cmd, *from, s, mx))) return {};
        for (const auto& t : todo->held) {
            if (std::any_of(todo->copies.begin(), todo->copies.end(), [&](const Copied& c) { return c.to == t->held; })) continue;
            if (!PictureOf(cmd, *t->held, s, mx)) return {};
            if (!like) like = t->held.get();
        }
        while (like && !like->img && like->from) like = like->from.get();
        if (like) h.w = like->w, h.h = like->h;
        h.s = s;
        h.mx = h.w == 512 ? mx : 0;
        h.img = Storage((h.w + 2 * h.mx) * s, h.h * s, VK_FORMAT_R8G8B8A8_UNORM, nullptr);
        const auto z = Storage((h.w + 2 * h.mx) * s, h.h * s, VK_FORMAT_R32_UINT, nullptr);
        cmd.barrier(All, Write, All, Any);
        const VkImageSubresourceLayers sub = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        if (base) cmd.copy_image(*h.img, *base, {}, {}, {h.img->get_width(), h.img->get_height(), 1}, sub, sub);
        else cmd.clear_image(*h.img, {});
        cmd.clear_image(*z, {});
        cmd.barrier(All, Write, All, Any);
        ReplayList(cmd, 0, *todo, s, h.w, h.h, *h.img, *z, h.mx);
        cmd.barrier(All, Write, All, Any);
        return h.img;
    }
    if (!h.img) return h.from ? PictureOf(cmd, *h.from, s, mx) : Vulkan::ImageHandle{};
    if (h.w != 512) mx = 0;
    if (h.s == s && h.mx == mx) return h.img;
    if (h.fit && h.fit_s == s && h.fit_mx == mx) return h.fit;
    // the window has another shape than when it was made (a pause): what both show, black beside it
    const int n = int(std::min(h.mx, mx)), W = int(h.w) + 2 * n;
    h.fit = Storage((h.w + 2 * mx) * s, h.h * s, VK_FORMAT_R8G8B8A8_UNORM, nullptr);
    h.fit_s = s, h.fit_mx = mx;
    cmd.barrier(All, Write, All, Any);
    cmd.clear_image(*h.fit, {});
    cmd.barrier(All, Write, All, Any);
    cmd.blit_image(*h.fit, *h.img, {(int(mx) - n) * s, 0, 0}, {W * s, int(h.h) * s, 1}, {(int(h.mx) - n) * h.s, 0, 0}, {W * h.s, int(h.h) * h.s, 1}, 0, 0, 0, 0, 1,
                   VK_FILTER_LINEAR);
    cmd.barrier(All, Write, All, Any);
    return h.fit;
}

/* Widescreen: triangles that carry a whole picture of the game's across the screen (the mesh a battle tears the field up with) are as
   wide as that is here, corners and texture alike.  first..end: those of one draw. */
bool WholePicture(const GpuPrim* p, size_t first, size_t end, float w, float h) {
    float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
    for (size_t i = first; i < end; ++i)
        for (const auto& v : p[i].xy) x0 = std::min(x0, v[0]), y0 = std::min(y0, v[1]), x1 = std::max(x1, v[0]), y1 = std::max(y1, v[1]);
    return x0 <= 1 && y0 <= 1 && x1 >= w - 1 && y1 >= h - 1;
}

/* The game's soft-focus feedback: the frame itself blended back full-screen at
   (nearly) its own size.  At 1x it is a faint glow; at native scale it shows as a
   doubled outline around every figure, so the native layer leaves it out (but for its tint: TintOnly). */
bool SoftFocus(const GpuPrim& p, float w, float h) {
    if (p.kind[0] != 6 || p.kind[2] != 2 || (p.st[3] & kTint)) return false;
    const float rw = std::fabs(p.xy[1][0] - p.xy[0][0]), rh = std::fabs(p.xy[1][1] - p.xy[0][1]);
    const float tw = std::fabs(p.xy[1][2] - p.xy[0][2]), th = std::fabs(p.xy[1][3] - p.xy[0][3]);
    return rw >= 0.9f * w && rh >= 0.9f * h && tw > 0 && th > 0 && std::fabs(rw / tw - 1.0f) < 0.05f && std::fabs(rh / th - 1.0f) < 0.05f;
}

/* scratch: the image for frame reads, kept from one time to the next by a caller whose commands wait for all before them; null: a new one. */
void ReplayList(Vulkan::CommandBuffer& cmd, uint32_t fbp, PostFrame& pf, int s, uint32_t w, uint32_t h,
                const Vulkan::Image& color, const Vulkan::Image& z, uint32_t mx, const Late* late, Vulkan::ImageHandle* scratch) {
    if (pf.prims.empty() && pf.copies.empty()) return;
    // The pictures of other buffers in it, before anything here is touched: some are put together only now, by this very function.
    std::unordered_map<const Held*, Vulkan::ImageHandle> pics;   // (null: made in this list, by a copy)
    for (const Copied& c : pf.copies) {
        pics[c.to.get()] = {};
        if (c.to->from && (c.w < int(w) || c.h < int(h))) pics[c.to->from.get()] = PictureOf(cmd, *c.to->from, s, mx);
    }
    for (const Tex* last = nullptr; const auto& t : pf.texs) {
        if (!t || !t->held || t.get() == last) continue;
        last = t.get();
        if (pics.count(t->held.get())) continue;
        if (auto img = PictureOf(cmd, *t->held, s, mx)) pics[t->held.get()] = std::move(img);
        else if (Tracing()) Log("v%u: a picture that is read is lost", g_frame);
    }
    if (!pics.empty()) cmd.barrier(VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_WRITE_BIT, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_READ_BIT);
    auto ours = [&](size_t i) { return i < pf.texs.size() && pf.texs[i] && pf.texs[i]->held && pics.count(pf.texs[i]->held.get()); };
    Vulkan::Program* const prog = late ? g_late : g_prog;
    auto& dev = *g_dev;
    static uint32_t replay;
    ++replay;
    if (pf.snapped)
        for (const auto& t : pf.texs)
            if (t && t->from_snap && t->replay != replay && !(t->held && pics.count(t->held.get()))) {
                t->replay = replay;
                DecodeTexture(cmd, *g_snap[fbp].main, t->tex0, t->texa, t->clut.data(), t->img);
            }
    // Widescreen: a sprite over the whole width under a full-width scissor (fade, flash, the
    // defocus blur's frame reads) is stretched across the side bands.  A frame read keeps its
    // texel-per-pixel mapping (its UVs are extended, and read the bands of the copy);
    // other textures are stretched.  A depth-tested primitive under a full-width scissor is part of
    // the 3D scene (translucent screens, glass, glows): its scissor opens onto the side bands, where
    // the game (culling widened) still sends what lies there; it used to end at the 4:3 edge (#3).
    // So are the effects' triangles without a depth test (the marks on things that can be shot show
    // through everything): textured with ST, while what is flat on the screen is made of sprites or
    // has UV.  Everything else stays in the centre (its scissor).
    static std::vector<GpuPrim> wide;
    const GpuPrim* prims = pf.prims.data();
    if (mx || !pics.empty() || pf.still) {
        wide = pf.prims;
        prims = wide.data();
    }
    // What the soft focus leaves of itself is its alpha, and the next picture may take this one in by that (a battle's opening).
    for (size_t i = 0; i < wide.size() && pf.still; ++i)
        if (GpuPrim& p = wide[i]; SoftFocus(p, float(w), float(h)) && !Bits(p.tex[1], 2, 1)) p.kind[1] &= ~16u, p.kind[2] = 0, p.fb[0] |= 0xffffff;
    // A picture of ours is read as the frame itself is: at scale s, and with its bands.
    for (size_t i = 0; i < wide.size() && !pics.empty(); ++i) {
        if (!ours(i)) continue;
        size_t end = i + 1;
        while (end < wide.size() && ours(end) && pf.texs[end] == pf.texs[i] && !std::memcmp(wide[end].kind, wide[i].kind, sizeof wide[i].kind) &&
               !std::memcmp(wide[end].st, wide[i].st, sizeof wide[i].st)) ++end;
        const Tex& t = *pf.texs[i];
        const bool mesh = mx && wide[i].kind[0] == 3 && WholePicture(wide.data(), i, end, float(w), float(h));
        const bool nearest = !Bits(wide[i].st[0], 5, 1), fst = Bits(wide[i].kind[1], 8, 1);
        for (; i < end; ++i) {
            GpuPrim& p = wide[i];
            p.kind[2] = 2;
            p.kind[3] = Bits(t.tex0, 20, 6) == 1 ? 1 + Bits(t.texa, 0, 8) : 0;   // CT24: the alpha is TEXA's
            for (int k = 0; k < (p.kind[0] == 6 ? 2 : 3); ++k) {
                const float q = fst ? 1.0f : (p.kind[0] == 6 ? p.q[1] : p.q[k]) / float(p.tsz[0]), r = fst ? 1.0f : q * float(p.tsz[0]) / float(p.tsz[1]);
                if (nearest) p.xy[k][2] += 0.5f / float(s) * q, p.xy[k][3] += 0.5f / float(s) * r;   // (the middle of the sample)
                if (!mesh) continue;
                const float mid = 0.5f * float(w), as = float(w + 2 * mx) / float(w);
                p.xy[k][0] = mid + (p.xy[k][0] - mid) * as;
                p.xy[k][2] = (mid + (p.xy[k][2] / q - mid) * as) * q;
                p.sc[0] = -int(mx);
                p.sc[2] = int(w + mx) - 1;
            }
        }
        --i;
    }
    if (mx) {
        const float m = float(mx), fw = float(w);
        for (size_t i = 0; i < wide.size(); ++i) {
            GpuPrim& p = wide[i];
            const float in = ours(i) ? 8 : 0;   // (the last picture is blended in a little smaller, and a little larger)
            if (p.sc[0] > 0 || p.sc[2] < int(w) - 1) continue;
            if (p.kind[0] != 3 && p.kind[0] != 6) continue;
            const int l = p.xy[0][0] <= p.xy[1][0] ? 0 : 1, r = 1 - l;
            if (p.kind[0] == 3 || p.xy[l][0] > in || p.xy[r][0] < fw - 1.0f - in) {   // (games draw to 511 as often as to 512)
                const uint32_t test = p.st[3];   // TEST: ZTE, and ZTST not ALWAYS
                const bool st = p.kind[0] == 3 && p.kind[2] != 2 && Bits(p.kind[1], 4, 1) && !Bits(p.kind[1], 8, 1);
                if (st || (Bits(test, 16, 1) && Bits(test, 17, 2) != 1)) {
                    p.sc[0] = -int(mx);
                    p.sc[2] = int(w + mx) - 1;
                }
                continue;
            }
            const float x0 = p.xy[l][0], x1 = p.xy[r][0];
            if (p.kind[2] == 2 && x1 > x0) {
                const float du = (p.xy[r][2] - p.xy[l][2]) / (x1 - x0);
                p.xy[l][2] += (-m - x0) * du;
                p.xy[r][2] += (fw + m - x1) * du;
            }
            p.xy[l][0] = -m;
            p.xy[r][0] = fw + m;
            p.sc[0] = -int(mx);
            p.sc[2] = int(w + mx) - 1;
            if (!pf.still) continue;   // (and to the last line: there is nothing under it but the picture before)
            const int u = p.xy[0][1] <= p.xy[1][1] ? 0 : 1;
            if (p.xy[u][1] <= 0 && p.xy[1 - u][1] == float(h) - 1 && p.kind[2] != 2) p.xy[1 - u][1] = float(h);
        }
    }
    Vulkan::BufferCreateInfo bi = {};
    bi.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
    bi.domain = xsgnative::StreamDomain(*g_dev);
    bi.size = pf.prims.size() * sizeof(GpuPrim);
    Vulkan::BufferHandle buf;
    if (bi.size) buf = dev.create_buffer(bi, prims);
    // The frame-read source: a copy of the surface, refreshed before each frame-reading primitive.
    Vulkan::ImageHandle copy;
    if (scratch && *scratch && (*scratch)->get_width() == (w + 2 * mx) * s && (*scratch)->get_height() == h * s) copy = *scratch;
    else copy = Storage((w + 2 * mx) * s, h * s, VK_FORMAT_R8G8B8A8_UNORM, nullptr);
    if (scratch) *scratch = copy;
    static Vulkan::ImageHandle white;
    if (!white) { const uint32_t px = 0xffffffffu; white = Storage(1, 1, VK_FORMAT_R8G8B8A8_UNORM, &px); }
    cmd.set_program(prog);
    // Rectangles written since the last barrier: a segment waits for the earlier ones only
    // where it overlaps them (GS order).  A barrier after every dispatch serialised effects of
    // thousands of small sprites (the battle transition's 8000 strips: 30-45 ms frames).
    struct Rect { int x0, y0, x1, y1; size_t prim; };
    // [debug] fx_batch = 0: one dispatch and a barrier per primitive (for A/B checks).
    // Exact overlap of two primitives' areas (1x space), separating axes: shapes that only touch
    // (a mesh's triangles sharing an edge; the top-left rule gives each edge pixel to one) do not.
    auto shape = [&](const GpuPrim& q, float (*v)[2]) -> int {
        if (q.kind[0] == 6) {
            // a sprite covers the whole GS pixels whose corner is in [mn, mx) (native_fx.comp): its
            // area is [ceil(mn), ceil(mx)) in pixel corners, which a pixel reaches half a pixel either side of
            const float x0 = std::ceil(std::min(q.xy[0][0], q.xy[1][0])) - 0.5f, x1 = std::ceil(std::max(q.xy[0][0], q.xy[1][0])) - 0.5f;
            const float y0 = std::ceil(std::min(q.xy[0][1], q.xy[1][1])) - 0.5f, y1 = std::ceil(std::max(q.xy[0][1], q.xy[1][1])) - 0.5f;
            v[0][0] = x0; v[0][1] = y0; v[1][0] = x1; v[1][1] = y0; v[2][0] = x1; v[2][1] = y1; v[3][0] = x0; v[3][1] = y1;
            return 4;
        }
        if (q.kind[0] != 3) return 0;
        for (int k = 0; k < 3; ++k) v[k][0] = q.xy[k][0], v[k][1] = q.xy[k][1];
        return 3;
    };
    static const bool batch_on = !(xsgcfg::CStr("debug.fx_batch") && std::atoi(xsgcfg::CStr("debug.fx_batch")) == 0);
    auto overlaps = [&](const GpuPrim& a, const GpuPrim& b) {
        if (!batch_on) return true;
        float va[4][2], vb[4][2];
        const int na = shape(a, va), nb = shape(b, vb);
        if (!na || !nb) return true;   // points, lines: by their rectangles
        auto separated = [&](float (*v)[2], int n) {
            for (int e = 0; e < n; ++e) {
                const float ax = -(v[(e + 1) % n][1] - v[e][1]), ay = v[(e + 1) % n][0] - v[e][0];
                if (ax == 0 && ay == 0) continue;
                float amin = 1e30f, amax = -1e30f, bmin = 1e30f, bmax = -1e30f;
                for (int k = 0; k < na; ++k) { const float d = va[k][0] * ax + va[k][1] * ay; amin = std::min(amin, d); amax = std::max(amax, d); }
                for (int k = 0; k < nb; ++k) { const float d = vb[k][0] * ax + vb[k][1] * ay; bmin = std::min(bmin, d); bmax = std::max(bmax, d); }
                const float eps = 1e-4f * (std::fabs(ax) + std::fabs(ay));
                if (amax <= bmin + eps || bmax <= amin + eps) return true;
            }
            return false;
        };
        return !separated(va, na) && !separated(vb, nb);
    };
    static std::vector<Rect> pending;
    pending.clear();
    // A segment: consecutive primitives with the same source, drawn by one binned dispatch (mode -3):
    // the surface in 64x64 bins, each 8x8 tile's workgroup running its samples through every
    // primitive whose box touches it in GS order, so overlap inside a segment needs no barrier.  Splitting at every
    // overlap (one dispatch and a barrier each) made a cutscene's 1200 overlapping primitives 1150
    // serialised dispatches (#3).  Between segments a barrier only where they overlap.
    struct SegE { uint32_t prim; int x0, y0, x1, y1; uint32_t zmax; };
    static std::vector<SegE> seg;
    seg.clear();
    const Vulkan::Image* seg_src = nullptr;
    bool seg_ov = false;   // primitives of the segment overlap each other
    const int W = int((w + 2 * mx) * s), H = int(h * s);
    const int ntx = (W + 63) / 64, nty = (H + 63) / 64;
    static std::vector<uint32_t> tcount, tfirst, touched;
    tcount.assign(size_t(ntx) * nty, 0);
    tfirst.resize(size_t(ntx) * nty);
    static std::vector<uint32_t> rows;   // uvec4s: bin headers, then the lists
    size_t prof_frame = 0, prof_tex = 0, prof_disp = 0, prof_barriers = 0, prof_copies = 0, prof_copy_px = 0;
    std::vector<std::pair<Vulkan::QueryPoolHandle, Vulkan::QueryPoolHandle>> prof_cts;   // GPU time of the copies
    std::vector<DispTs> prof_dts;                                                          // and of each dispatch
    auto barrier = [&] {
        cmd.barrier(VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT,
                    VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
                    VK_ACCESS_2_SHADER_STORAGE_READ_BIT | VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT);
        pending.clear();
        prof_barriers++;
    };
    auto bind = [&](const Vulkan::Image* src) {
        cmd.set_storage_buffer(0, 0, *buf);
        cmd.set_storage_texture(0, 1, color.get_view());
        cmd.set_storage_texture(0, 2, z.get_view());
        cmd.set_texture(0, 3, src->get_view(), Vulkan::StockSampler::NearestClamp);
        if (late) cmd.set_storage_texture(0, 5, late->kind.get_view());
    };
    struct PC { int32_t prim, s, w, h, ox, oy, mx, pad1; uint32_t pmode, bg, zmax, pad2; };
    // one binned dispatch of seg[b, e): the lists per 64x64 bin (native_fx.comp, mode -3)
    auto draw_binned = [&](size_t b, size_t e) {
        constexpr int T = 64;
        const int ntx = (W + T - 1) / T;
        // A triangle is listed only in the bins its shape meets, not every bin its box touches: a
        // long thin triangle's box spans many bins it never covers, and every 8x8 tile there ran its
        // setup for nothing (#3: a cutscene's 2700 translucent triangles, post 13 ms on an RTX 5060).
        auto meets = [&](const SegE& q, int tx, int ty) {
            const GpuPrim& pr = prims[q.prim];
            if (pr.kind[0] != 3) return true;
            // the bin in 1x pixels (the sample space of xy), a pixel's margin either side
            const float rx0 = float(tx * T) / float(s) - float(mx) - 1.0f, ry0 = float(ty * T) / float(s) - 1.0f;
            const float rx1 = float((tx + 1) * T) / float(s) - float(mx) + 1.0f, ry1 = float((ty + 1) * T) / float(s) + 1.0f;
            for (int ei = 0; ei < 3; ++ei) {
                const float* v0 = pr.xy[ei];
                const float* v1 = pr.xy[(ei + 1) % 3];
                const float* v2 = pr.xy[(ei + 2) % 3];
                const float ax = -(v1[1] - v0[1]), ay = v1[0] - v0[0];
                if (ax == 0 && ay == 0) continue;
                const float side = (v2[0] - v0[0]) * ax + (v2[1] - v0[1]) * ay;
                // the rectangle's corner farthest towards the triangle's side of this edge
                const float cx = (side >= 0 ? ax >= 0 : ax < 0) ? rx1 : rx0;
                const float cy = (side >= 0 ? ay >= 0 : ay < 0) ? ry1 : ry0;
                const float d = (cx - v0[0]) * ax + (cy - v0[1]) * ay;
                if (side >= 0 ? d < 0 : d > 0) return false;   // the whole bin lies outside this edge
            }
            return true;
        };
        touched.clear();
        size_t n = 0;
        for (size_t k = b; k < e; ++k) {
            const SegE& q = seg[k];
            for (int ty = q.y0 / T; ty <= (q.y1 - 1) / T; ++ty)
                for (int tx = q.x0 / T; tx <= (q.x1 - 1) / T; ++tx) {
                    if (!meets(q, tx, ty)) continue;
                    uint32_t& c = tcount[size_t(ty) * ntx + tx];
                    if (!c++) touched.push_back(uint32_t(ty * ntx + tx));
                    n++;
                }
        }
        // none of the segment's triangles meets a bin (all outside the surface): nothing to draw,
        // and a zero-sized buffer crashed Granite's allocator (#3, v0.1.32-33: xsg-gpu.exe+0x1e4b85)
        if (touched.empty()) return;
        rows.resize((touched.size() + n) * 4);
        uint32_t at = uint32_t(touched.size());
        for (size_t i = 0; i < touched.size(); ++i) {
            const uint32_t t = touched[i];
            uint32_t* r = &rows[i * 4];
            r[0] = (t % ntx) * T; r[1] = (t / ntx) * T; r[2] = at; r[3] = tcount[t];
            tfirst[t] = at;
            at += tcount[t];
            tcount[t] = 0;
        }
        for (size_t k = b; k < e; ++k) {
            const SegE& q = seg[k];
            const uint32_t b0 = uint32_t(q.x0) | uint32_t(q.y0) << 16, b1 = uint32_t(q.x1) | uint32_t(q.y1) << 16;
            for (int ty = q.y0 / T; ty <= (q.y1 - 1) / T; ++ty)
                for (int tx = q.x0 / T; tx <= (q.x1 - 1) / T; ++tx) {
                    if (!meets(q, tx, ty)) continue;
                    uint32_t* r = &rows[size_t(tfirst[size_t(ty) * ntx + tx]++) * 4];
                    r[0] = q.prim; r[1] = b0; r[2] = b1; r[3] = q.zmax;
                }
        }
        Vulkan::BufferCreateInfo tb = {};
        tb.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
        tb.domain = Vulkan::BufferDomain::Host;
        tb.size = rows.size() * 4;
        auto tbl = dev.create_buffer(tb, nullptr);
        std::memcpy(dev.map_host_buffer(*tbl, Vulkan::MEMORY_ACCESS_WRITE_BIT), rows.data(), tb.size);
        dev.unmap_host_buffer(*tbl, Vulkan::MEMORY_ACCESS_WRITE_BIT);
        cmd.set_storage_buffer(0, 4, *tbl);
        const uint32_t nb = uint32_t(touched.size()), nt = nb * 64;
        const PC pc = {-3, s, int32_t(w), int32_t(h), 0, int32_t(nb), int32_t(mx), 0, 0, 0, 0, 0};
        cmd.push_constants(&pc, 0, sizeof pc);
        Vulkan::QueryPoolHandle da;
        if (xsgprof::g_on) da = cmd.write_timestamp(VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT);
        cmd.dispatch(std::min(nt, 65535u), (nt + 65534) / 65535, 1);
        if (xsgprof::g_on) {
            uint32_t fr = 0;
            for (size_t k = b; k < e; ++k) fr += prims[seg[k].prim].kind[2] == 2;
            prof_dts.push_back({da, cmd.write_timestamp(VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT), uint32_t(e - b), uint32_t(n), nb, fr});
        }
        prof_disp++;
    };
    auto draw_one = [&](const SegE& q) {
        static Vulkan::BufferHandle dummy;
        if (!dummy) {
            Vulkan::BufferCreateInfo tb = {};
            tb.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
            tb.domain = Vulkan::BufferDomain::Device;
            tb.size = 16;
            dummy = dev.create_buffer(tb, nullptr);
        }
        cmd.set_storage_buffer(0, 4, *dummy);
        const PC pc = {int32_t(q.prim), s, int32_t(w), int32_t(h), q.x0, q.y0, int32_t(mx), 0, 0, 0, q.zmax, 0};
        cmd.push_constants(&pc, 0, sizeof pc);
        Vulkan::QueryPoolHandle da;
        if (xsgprof::g_on) da = cmd.write_timestamp(VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT);
        cmd.dispatch(uint32_t(q.x1 - q.x0 + 7) / 8, uint32_t(q.y1 - q.y0 + 7) / 8, 1);
        if (xsgprof::g_on)
            prof_dts.push_back({da, cmd.write_timestamp(VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT), 1,
                                uint32_t((q.x1 - q.x0) * (q.y1 - q.y0)), 0, prims[q.prim].kind[2] == 2 ? 1u : 0u});
        prof_disp++;
    };
    // [debug] fx_one_by_one: segments up to this size get a dispatch per primitive (was 32; the
    // drop shadows' segments of 5-30 small triangles were ~1800 dispatches a frame, #3)
    static const size_t kOneByOne = [] {
        const char* s = xsgcfg::CStr("debug.fx_one_by_one");
        return s && *s ? size_t(std::atoi(s)) : size_t(4);
    }();
    auto flush_seg = [&] {
        if (seg.empty()) return;
        // a barrier first when the segment overlaps what was drawn since the last one
        bool hit = pending.size() * seg.size() > 400000;
        for (size_t k = 0; k < seg.size() && !hit; ++k) {
            const SegE& a = seg[k];
            for (const Rect& q : pending)
                if (a.x0 < q.x1 && q.x0 < a.x1 && a.y0 < q.y1 && q.y0 < a.y1 && overlaps(prims[a.prim], prims[q.prim])) { hit = true; break; }
        }
        if (hit) barrier();
        bind(seg_src);
        if (!batch_on) {   // [debug] fx_batch = 0: a dispatch and a barrier per primitive
            for (size_t k = 0; k < seg.size(); ++k) {
                if (k) barrier();
                draw_one(seg[k]);
            }
        } else if (!seg_ov && seg.size() <= kOneByOne) {   // a few: a dispatch each; more: one binned dispatch
            for (const SegE& q : seg) draw_one(q);
        } else {
            draw_binned(0, seg.size());
        }
        for (const SegE& q : seg) pending.push_back({q.x0, q.y0, q.x1, q.y1, q.prim});
        if (pending.size() > 2048) barrier();
        seg.clear();
        seg_src = nullptr;
        seg_ov = false;
    };
    cmd.set_program(prog);
    // what `copy` lacks of `color`: everything at first, then what was drawn since the last copy
    static std::vector<std::array<int, 4>> drects;   // drawn since their last copy (s x samples)
    drects.assign(1, {0, 0, W, H});                   // the copy starts empty
    const GpuPrim* last_read = nullptr;   // the frame read just before (a run of one draw)
    size_t place = 0;                     // of late->at
    auto native = [&](size_t i) {         // the native batches that come before primitive i
        for (; late && place < late->at.size() && late->at[place] <= i; ++place) {
            flush_seg();
            late->draw(place);
            cmd.set_program(prog);
            pending.clear();
            drects.assign(1, {0, 0, W, H});
            last_read = nullptr;
        }
    };
    size_t copied = 0;                    // of pf.copies
    auto copies = [&](size_t i) {         // the game's that come before primitive i: what the frame is by now goes into another buffer
        for (; copied < pf.copies.size() && pf.copies[copied].at <= i; ++copied) {
            const Copied& c = pf.copies[copied];
            Held& to = *c.to;
            const int cw = std::min(c.w, int(w) - std::max(c.x, c.dx)), ch = std::min(c.h, int(h) - std::max(c.y, c.dy));
            if (cw <= 0 || ch <= 0) continue;
            const bool part = cw < int(w) || ch < int(h);
            const Vulkan::ImageHandle under = part && to.from ? pics[to.from.get()] : Vulkan::ImageHandle{};
            const int band = !c.x && !c.dx && cw == int(w) ? int(mx) : 0;   // all of its width: the side bands as well
            flush_seg();
            to.img = Storage((w + 2 * mx) * s, h * s, VK_FORMAT_R8G8B8A8_UNORM, nullptr);
            cmd.barrier(VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT, VK_PIPELINE_STAGE_2_COPY_BIT,
                        VK_ACCESS_2_TRANSFER_READ_BIT | VK_ACCESS_2_TRANSFER_WRITE_BIT);
            const VkImageSubresourceLayers sub = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
            if (under) {
                cmd.copy_image(*to.img, *under, {}, {}, {uint32_t(W), uint32_t(H), 1}, sub, sub);
                cmd.barrier(VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT);
            }
            cmd.copy_image(*to.img, color, {(c.dx + int(mx) - band) * s, c.dy * s, 0}, {(c.x + int(mx) - band) * s, c.y * s, 0},
                           {uint32_t((cw + 2 * band) * s), uint32_t(ch * s), 1}, sub, sub);
            cmd.barrier(VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_2_COPY_BIT,
                        VK_ACCESS_2_SHADER_SAMPLED_READ_BIT | VK_ACCESS_2_TRANSFER_READ_BIT);
            to.w = w, to.h = h, to.mx = mx, to.s = s;
            to.from.reset();
            pics[&to] = to.img;
            pending.clear();
            last_read = nullptr;
        }
    };
    for (size_t i = 0; i < pf.prims.size(); ++i) {
        native(i);
        copies(i);
        const GpuPrim& p = prims[i];
        const Vulkan::Image* src = white.get();
        // where its texels come from: 1 a texture, 2 the frame itself, 3 a picture of ours
        const uint32_t source = ours(i) ? 3 : p.kind[2];
        if (source == 2 && SoftFocus(p, float(w), float(h))) continue;
        // Bounding box in s x samples: the samples it can write lie in [bx0, bx1) x [by0, by1) (a
        // conservative box); whether two primitives whose boxes meet really overlap is decided on
        // their shapes (overlaps())
        float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
        const int nv = p.kind[0] == 6 ? 2 : 3;
        for (int k = 0; k < nv; ++k) {
            x0 = std::min(x0, p.xy[k][0]); y0 = std::min(y0, p.xy[k][1]);
            x1 = std::max(x1, p.xy[k][0]); y1 = std::max(y1, p.xy[k][1]);
        }
        x0 += float(mx);
        x1 += float(mx);
        const int bx0 = std::max(0, int(std::floor(x0 * s)) - 1), by0 = std::max(0, int(std::floor(y0 * s)) - 1);
        const int bx1 = std::min(W, int(std::ceil(x1 * s)) + s + 1);
        const int by1 = std::min(H, int(std::ceil(y1 * s)) + s + 1);
        if (bx1 <= bx0 || by1 <= by0) continue;
        const uint32_t zmax = p.fb[3] == 0 ? 0xffffffffu : (p.fb[3] == 1 ? 0xffffffu : 0xffffu);
        const SegE q = {uint32_t(i), bx0, by0, bx1, by1, zmax};
        prof_frame += source == 2;
        prof_tex += source == 1;
        // A frame read whose sampled area (its UV box, in s x samples, plus the filter's reach)
        // misses everything drawn since the last copy reads an up-to-date copy as it is: no
        // flush, copy or barriers.  The cutscene glows read the frame in hundreds of small
        // pieces that do not touch each other (#3: ev1080 / cf0540 post 7-18 ms a frame).
        // The copy is brought up to date only where this read samples: the rectangles drawn since
        // their last copy that meet its sampled box (in s x samples, plus the filter's reach) are
        // copied, clipped to the box.  The drop shadows read the frame ~1500 times a frame,
        // each right after its mask; copying the union of everything drawn since the last copy
        // moved megabytes per read (#3: ev1080 / cf0540 post 7-18 ms a frame on an RTX 5060).
        int sb[4] = {0, 0, W, H};
        bool boxed = false;
        if (source == 2) {
            float u0 = 1e9f, v0 = 1e9f, u1 = -1e9f, v1 = -1e9f;
            const bool fst = Bits(p.kind[1], 8, 1) != 0u;
            boxed = true;
            for (int k = 0; k < nv && boxed; ++k) {
                float u = p.xy[k][2], v = p.xy[k][3];
                if (!fst) {   // STQ: s/q, t/q times the texture size (perspective-correct values stay in the hull)
                    const float q = nv == 2 ? p.q[1] : p.q[k];
                    if (!(q > 1e-12f) || !std::isfinite(q)) { boxed = false; break; }
                    u = u / q * float(p.tsz[0]);
                    v = v / q * float(p.tsz[1]);
                }
                if (!std::isfinite(u) || !std::isfinite(v)) { boxed = false; break; }
                u0 = std::min(u0, u); v0 = std::min(v0, v); u1 = std::max(u1, u); v1 = std::max(v1, v);
            }
            if (boxed) {
                sb[0] = std::max(0, int(std::floor((u0 + float(mx) - 2.0f) * s)));
                sb[1] = std::max(0, int(std::floor((v0 - 2.0f) * s)));
                sb[2] = std::min(W, int(std::ceil((u1 + float(mx) + 2.0f) * s)));
                sb[3] = std::min(H, int(std::ceil((v1 + 2.0f) * s)));
                if (sb[2] <= sb[0] || sb[3] <= sb[1]) { sb[0] = sb[1] = 0; sb[2] = sb[3] = 0; }
            }
        }
        // The triangles of one frame-reading draw (a strip, the same texture and blend state as
        // the read before) read the frame as it was when the draw began: on the GS they go
        // through the texture cache, which sees the frame's new pixels only after a TEXFLUSH.
        // The shadows' strips read pixels their neighbours just wrote, and a copy per triangle
        // was ~1500 copies and dispatches a frame in the cutscenes (#3).  [debug] fx_read_runs = 0
        // refreshes before every triangle instead.
        static const bool read_runs = !(xsgcfg::CStr("debug.fx_read_runs") && std::atoi(xsgcfg::CStr("debug.fx_read_runs")) == 0);
        const bool same_run = read_runs && source == 2 && last_read && last_read->kind[1] == p.kind[1] &&
                              std::memcmp(last_read->tex, p.tex, sizeof p.tex) == 0 &&
                              std::memcmp(last_read->st, p.st, sizeof p.st) == 0 && std::memcmp(last_read->fb, p.fb, sizeof p.fb) == 0;
        last_read = source == 2 ? &p : nullptr;
        bool stale = false;
        if (source == 2 && !same_run)
            for (const auto& d : drects)
                if (d[0] < sb[2] && sb[0] < d[2] && d[1] < sb[3] && sb[1] < d[3]) { stale = true; break; }
        if (source == 2 && !stale) {
            src = copy.get();
        } else if (source == 2) {
            flush_seg();
            Vulkan::QueryPoolHandle cta;
            if (xsgprof::g_on) cta = cmd.write_timestamp(VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT);
            cmd.barrier(VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT,
                        VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_READ_BIT);
            const VkImageSubresourceLayers sub = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
            if (!boxed || drects.size() > 64) {   // the union, as before
                int u[4] = {INT32_MAX, INT32_MAX, INT32_MIN, INT32_MIN};
                for (const auto& d : drects) { u[0] = std::min(u[0], d[0]); u[1] = std::min(u[1], d[1]); u[2] = std::max(u[2], d[2]); u[3] = std::max(u[3], d[3]); }
                if (u[2] > u[0] && u[3] > u[1]) {
                    cmd.copy_image(*copy, color, {u[0], u[1], 0}, {u[0], u[1], 0}, {uint32_t(u[2] - u[0]), uint32_t(u[3] - u[1]), 1}, sub, sub);
                    prof_copies++;
                    prof_copy_px += size_t(u[2] - u[0]) * size_t(u[3] - u[1]);
                }
                drects.clear();
            } else {   // every rectangle drawn since its last copy (a group's masks, all at once)
                for (const auto& d : drects)
                    if (d[2] > d[0] && d[3] > d[1]) {
                        cmd.copy_image(*copy, color, {d[0], d[1], 0}, {d[0], d[1], 0}, {uint32_t(d[2] - d[0]), uint32_t(d[3] - d[1]), 1}, sub, sub);
                        prof_copies++;
                        prof_copy_px += size_t(d[2] - d[0]) * size_t(d[3] - d[1]);
                    }
                drects.clear();
            }
            cmd.barrier(VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
                        VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
            if (xsgprof::g_on) prof_cts.push_back({cta, cmd.write_timestamp(VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT)});
            pending.clear();
            src = copy.get();
        } else if (source == 1 && pf.texs[i]) {
            Tex& t = *pf.texs[i];
            if (!t.img) {
                if (t.px.empty()) { t.px.assign(1, 0); t.w = t.h = 1; }
                t.img = Storage(t.w, t.h, VK_FORMAT_R8G8B8A8_UNORM, t.px.data());
                std::vector<uint32_t>().swap(t.px);   // the image has them, for as long as the texture is kept
            }
            src = t.img.get();
        } else if (source == 3) {
            src = pics[pf.texs[i]->held.get()].get();
        }
        if (!drects.empty()) {   // merged into the last rectangle when it meets it
            auto& l = drects.back();
            if (bx0 <= l[2] && l[0] <= bx1 && by0 <= l[3] && l[1] <= by1) {
                l = {std::min(l[0], bx0), std::min(l[1], by0), std::max(l[2], bx1), std::max(l[3], by1)};
            } else {
                drects.push_back({bx0, by0, bx1, by1});
            }
        } else {
            drects.push_back({bx0, by0, bx1, by1});
        }
        // An untextured primitive samples nothing: it joins the open segment whatever that binds
        // (the drop shadows alternate untextured alpha masks with frame reads, and a new
        // segment per primitive was ~1800 dispatches a frame in the cutscenes, #3)
        const bool untex = Bits(p.kind[1], 4, 1) == 0u;
        if (untex && seg_src) src = seg_src;
        if (src != seg_src) flush_seg();
        seg_src = src;
        // (only decides between separate dispatches and binning, which a segment past 32 gets anyway)
        for (size_t k = 0; k < seg.size() && !seg_ov && seg.size() < 32; ++k) {
            const SegE& a = seg[k];
            seg_ov = a.x0 < q.x1 && q.x0 < a.x1 && a.y0 < q.y1 && q.y0 < a.y1 && overlaps(p, prims[a.prim]);
        }
        seg.push_back(q);
        if (source == 2 && stale) flush_seg();   // the next frame read needs it in the copy
    }
    native(pf.prims.size());
    copies(pf.prims.size());
    flush_seg();
    if (xsgprof::g_on && !prof_cts.empty()) g_copy_ts.push_back(std::move(prof_cts));
    if (xsgprof::g_on && !prof_dts.empty()) {
        g_disp_ts.push_back(std::move(prof_dts));
        static uint32_t nrep;
        while (!g_disp_ts.empty() && g_disp_ts.front().back().b->is_signalled()) {
            auto& v = g_disp_ts.front();
            const double tick = double(g_dev->get_gpu_properties().limits.timestampPeriod) * 1e-6;
            std::vector<std::pair<double, const DispTs*>> t;
            double sum = 0;
            for (auto& d : v) {
                const double ms = double(d.b->get_timestamp_ticks() - d.a->get_timestamp_ticks()) * tick;
                sum += ms;
                t.push_back({ms, &d});
            }
            if (sum > 4.0 && nrep++ % 60 == 0) {
                std::sort(t.begin(), t.end(), [](auto& x, auto& y) { return x.first > y.first; });
                char b[700];
                int o = std::snprintf(b, sizeof b, "[prof] effects dispatches: %zu, %.2f ms; slowest:", v.size(), sum);
                for (size_t k = 0; k < t.size() && k < 6; ++k)
                    o += std::snprintf(b + o, sizeof b - o, " %.2f ms (%u prims, %u frame-read, %u entries, %u bins);", t[k].first,
                                       t[k].second->prims, t[k].second->frame_read, t[k].second->entries, t[k].second->bins);
                Log("%s", b);
            }
            g_disp_ts.pop_front();
        }
        while (g_disp_ts.size() > 16) g_disp_ts.pop_front();
    }
    if (xsgprof::g_on && pf.prims.size() >= 500) {
        double ms = -1;   // the GPU time of an earlier frame's copies (its queries have resolved by now)
        while (!g_copy_ts.empty() && g_copy_ts.front().back().second->is_signalled()) {
            const double tick = double(g_dev->get_gpu_properties().limits.timestampPeriod) * 1e-6;
            ms = 0;
            for (auto& t : g_copy_ts.front()) ms += double(t.second->get_timestamp_ticks() - t.first->get_timestamp_ticks()) * tick;
            g_copy_ts.pop_front();
        }
        while (g_copy_ts.size() > 16) g_copy_ts.pop_front();
        Log("[prof] replay fbp %u: %zu prims (frame-read %zu, textured %zu), %zu dispatches, %zu barriers, %zu copies "
            "(%.1f Mpx), copies on the GPU %.2f ms", fbp, pf.prims.size(), prof_frame, prof_tex, prof_disp, prof_barriers,
            prof_copies, double(prof_copy_px) * 1e-6, ms);
    }
}
}  // namespace

/* The deferred effects of the frame the buffer last showed (g_ov), or null. */
static PostFrame* OverlayOf(uint32_t fbp) {
    auto it = g_ov.find(fbp);
    auto pt = g_post.find(fbp);
    if (it == g_ov.end() || pt == g_post.end() || (it->second.prims.empty() && it->second.copies.empty())) return nullptr;
    if (it->second.nat_frame != pt->second.nat_frame) return nullptr;
    return &it->second;
}

bool Overlay(uint32_t fbp) { return OverlayOf(fbp) != nullptr; }
uint32_t Deferred(uint32_t fbp, bool loose) {
    auto it = g_ov.find(fbp);
    return it == g_ov.end() || it->second.nat_frame != g_frame ? 0 : loose ? it->second.loose : uint32_t(it->second.prims.size());
}
uint64_t Deferrals() { return g_ndefer; }

namespace {
/* The texture lies in a copy the GS made of a buffer this frame (TRXDIR local -> local). */
bool OverlapsCopy(uint64_t tex0) {
    const uint32_t tbp = Bits(tex0, 0, 14);
    const uint32_t tw = std::min(10u, Bits(tex0, 26, 4)), th = std::min(10u, Bits(tex0, 30, 4));
    const uint32_t tblocks = std::max(1u, (1u << tw) * (1u << th) * 4 / 256);
    for (const CopyDst& d : g_copy_dst)
        if (d.frame == g_frame && tbp < d.bp + d.blocks && d.bp < tbp + tblocks) return true;
    return false;
}
}  // namespace

bool GsRenderedTexture(uint64_t tex0) {
    const uint32_t tbp = Bits(tex0, 0, 14);
    const uint32_t tw = std::min(10u, Bits(tex0, 26, 4)), th = std::min(10u, Bits(tex0, 30, 4));
    const uint32_t tblocks = std::max(1u, (1u << tw) * (1u << th) * 4 / 256);
    // GS-rendered while the page the GS drew into has not been uploaded over since (a large
    // atlas whose other pages are not re-uploaded every frame is not, after one effect).
    for (uint32_t d : g_rendered)
        if (Overlaps(tbp, tblocks, d * 32)) {
            auto it = g_rt_gen.find(d);
            if (it != g_rt_gen.end() && xsgnative::PageGen(d) <= it->second) return true;
        }
    return false;
}

void Replay(Vulkan::CommandBuffer& cmd, uint32_t fbp, int s, uint32_t w, uint32_t h, const Vulkan::Image& color,
            const Vulkan::Image& z, uint32_t mx, const Late* late) {
    if (PostFrame* ov = OverlayOf(fbp)) {   // the deferred effects first (they came before any post phase)
        ReplayList(cmd, fbp, *ov, s, w, h, color, z, mx, late);
        cmd.barrier(VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT,
                    VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_2_COPY_BIT,
                    VK_ACCESS_2_SHADER_STORAGE_READ_BIT | VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT | VK_ACCESS_2_TRANSFER_READ_BIT);
    }
    auto it = g_post.find(fbp);
    if (it == g_post.end() || !it->second.done || it->second.bad) return;
    ReplayList(cmd, fbp, it->second, s, w, h, color, z, mx);
}

namespace {
/* What Planes does with a pixel other than take the GS's (gs_planes.comp). */
constexpr uint8_t kMark = 1;    // under a deferred effect: the ownership GS has the scene without it
constexpr uint8_t kVeto = 2;    // ... but a blend the GS kept lies there too: the main GS's colour
constexpr uint8_t kGiven = 4;   // never the native layer's (g_fr_tris)

bool MaskBoxes(std::vector<uint8_t>& mask, const Surface& sf, const std::vector<OvBox>& boxes, uint8_t bit) {
    if (boxes.empty()) return false;
    if (mask.empty()) mask.assign(size_t(sf.w) * sf.h, 0);
    for (const OvBox& b : boxes) {
        const int x0 = std::max(0, int(std::floor(b.x0)) - 1), y0 = std::max(0, int(std::floor(b.y0)) - 1);
        const int x1 = std::min(int(sf.w), int(std::ceil(b.x1)) + 2), y1 = std::min(int(sf.h), int(std::ceil(b.y1)) + 2);
        for (int y = y0; y < y1; ++y)
            for (uint8_t *m = mask.data() + size_t(y) * sf.w + x0, *e = m + std::max(0, x1 - x0); m < e; ++m) *m |= bit;
    }
    return true;
}

void MaskTriangles(std::vector<uint8_t>& mask, const Surface& sf, const std::vector<std::array<float, 6>>& tris) {
    if (mask.empty()) mask.assign(size_t(sf.w) * sf.h, 0);
    for (const auto& tr : tris) {   // pixel centres inside the triangle (either winding)
        const float x0 = tr[0], y0 = tr[1], x1 = tr[2], y1 = tr[3], x2 = tr[4], y2 = tr[5];
        const float area = (x1 - x0) * (y2 - y0) - (x2 - x0) * (y1 - y0);
        if (std::fabs(area) < 1e-6f) continue;
        const int bx0 = std::max(0, int(std::floor(std::min({x0, x1, x2})))), by0 = std::max(0, int(std::floor(std::min({y0, y1, y2}))));
        const int bx1 = std::min(int(sf.w) - 1, int(std::ceil(std::max({x0, x1, x2})))), by1 = std::min(int(sf.h) - 1, int(std::ceil(std::max({y0, y1, y2}))));
        const float s = area > 0 ? 1.0f : -1.0f;
        for (int py = by0; py <= by1; ++py)
            for (int px = bx0; px <= bx1; ++px) {
                const float cx = px + 0.5f, cy = py + 0.5f;
                const float w0 = s * ((x1 - cx) * (y2 - cy) - (x2 - cx) * (y1 - cy));
                const float w1 = s * ((x2 - cx) * (y0 - cy) - (x0 - cx) * (y2 - cy));
                const float w2 = s * ((x0 - cx) * (y1 - cy) - (x1 - cx) * (y0 - cy));
                if (w0 >= 0 && w1 >= 0 && w2 >= 0) mask[size_t(py) * sf.w + px] |= kGiven;
            }
    }
}
}  // namespace

bool Planes(Vulkan::CommandBuffer& cmd, const Surface& sf, ParallelGS::GSInterface& gs, Vulkan::BufferHandle* out, bool keep) {
    auto it = g_post.find(sf.fbp);
    const bool snapped = it != g_post.end() && it->second.done && it->second.snapped;
    // An effect the replay could not record is drawn from the GS frame as it ended (with what the
    // game drew after the effect started, the battle HUD among it), not from before it (#3).
    const bool pre = snapped && !it->second.bad;
    PostFrame* const ov = g_own ? OverlayOf(sf.fbp) : nullptr;
    static std::vector<uint8_t> mask;
    mask.clear();
    // The colour under the deferred effects: not where a GS-kept blend lies nor over native content (the
    // composite's).  The depth: everywhere in the boxes -- the main GS's Z holds what the deferred draws
    // themselves wrote, and they would fail their own Z test against it (menu text: each glyph lies one above
    // its shadow, GREATER); the ownership GS drew everything else, the GS-kept blends too.  (In the Pleroma dock
    // a full-screen tint kept on the GS vetoed the whole frame, the dialogue window's alpha quad failed against
    // its own text's Z, and the text blended with the window's alpha: gray instead of white, #3.)
    if (ov && MaskBoxes(mask, sf, g_ov_box[sf.fbp], kMark) && g_ov_veto[sf.fbp].frame == ov->nat_frame)
        MaskBoxes(mask, sf, g_ov_veto[sf.fbp].boxes, kVeto);
    // only recent ones (the composite runs 3 frames behind the draws, a 30 fps frame one more): when the game stops drawing
    // the effect (the pause screen) the list is not cleared, and the last frame's triangles
    // handed their pixels to the GS for good -- a dark 1x silhouette of the cloaked character (#3)
    if (auto fr = g_fr_tris.find(sf.fbp); g_own && fr != g_fr_tris.end() && g_frame - fr->second.frame <= 4 && !fr->second.tris.empty())
        MaskTriangles(mask, sf, fr->second.tris);
    // Everything these read is submitted before `cmd` is.
    if (!pre) gs.flush();
    if (g_own) {
        OwnSync();   // the snapshot may still be running on the ownership thread
        if (g_own_dirty && (!pre || (ov && !snapped))) {
            g_own->flush();
            g_own_dirty = false;
        }
    }
    const size_t n = size_t(sf.w) * sf.h;
    static Vulkan::BufferHandle ours;
    if (!keep && (!ours || ours->get_create_info().size < n * 12)) ours = DeviceBuffer(n * 12);
    const Vulkan::BufferHandle planes = keep ? DeviceBuffer(n * 12) : ours;
    Vulkan::BufferHandle mb;
    if (!mask.empty()) {
        mask.resize((mask.size() + 3) & ~size_t(3));
        Vulkan::BufferCreateInfo bi = {};
        bi.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
        bi.domain = xsgnative::StreamDomain(*g_dev);
        bi.size = mask.size();
        mb = g_dev->create_buffer(bi, mask.data());
    }
    const Vulkan::Buffer& main = pre ? *g_snap[sf.fbp].main : gs.get_vram_buffer();
    const bool c16 = sf.psm == 0x02 || sf.psm == 0x0a;
    const struct { int32_t w, h; uint32_t fbp, bw, fmt, zbp, zfmt, flags, m0, m1, cmask; } pc = {
        int32_t(sf.w), int32_t(sf.h), sf.fbp, sf.fbw, PlaneFormat(sf.psm), sf.zbp, PlaneFormat(0x30 | (sf.zpsm & 0xf)),
        (g_own ? 1u : 0u) | (mb ? 2u : 0u), MarkerOut(), kMarker, c16 ? 0xf8f8f8u : 0xffffffu};
    cmd.barrier(VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_WRITE_BIT, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
                VK_ACCESS_2_SHADER_STORAGE_READ_BIT | VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT);
    cmd.set_program(g_planes);
    cmd.set_storage_buffer(0, 0, PageTables());
    cmd.set_storage_buffer(0, 1, main);
    cmd.set_storage_buffer(0, 2, !g_own ? main : pre ? *g_snap[sf.fbp].own : g_own->get_vram_buffer());
    cmd.set_storage_buffer(0, 3, !g_own ? main : snapped ? *g_snap[sf.fbp].own : g_own->get_vram_buffer());
    cmd.set_storage_buffer(0, 4, mb ? *mb : PageTables());
    cmd.set_storage_buffer(0, 5, *planes);
    cmd.push_constants(&pc, 0, sizeof pc);
    cmd.dispatch((sf.w + 7) / 8, (sf.h + 7) / 8, 1);
    // (all commands: what a GS draws next into the memory just read waits as well)
    cmd.barrier(VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,
                VK_ACCESS_2_MEMORY_READ_BIT);
    *out = planes;
    return g_own != nullptr;
}

std::vector<uint32_t> ReadPlanes(const Surface& sf, ParallelGS::GSInterface& gs, bool* own) {
    auto cmd = g_dev->request_command_buffer();
    Vulkan::BufferHandle b;
    *own = Planes(*cmd, sf, gs, &b);
    Vulkan::BufferCreateInfo bi = {};
    bi.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT;
    bi.domain = Vulkan::BufferDomain::CachedHost;
    bi.size = VkDeviceSize(sf.w) * sf.h * 12;
    auto rb = g_dev->create_buffer(bi);
    cmd->copy_buffer(*rb, 0, *b, 0, bi.size);
    cmd->barrier(VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_HOST_BIT, VK_ACCESS_HOST_READ_BIT);
    Vulkan::Fence fence;
    g_dev->submit(cmd, &fence);
    fence->wait();
    const uint32_t* v = static_cast<const uint32_t*>(g_dev->map_host_buffer(*rb, Vulkan::MEMORY_ACCESS_READ_BIT));
    return std::vector<uint32_t>(v, v + bi.size / 4);
}

void DecodeTexture(Vulkan::CommandBuffer& cmd, const Vulkan::Buffer& mem, uint64_t tex0, uint64_t texa, const uint32_t* clut,
                   Vulkan::ImageHandle& img, uint32_t base, bool mirror) {
    const uint32_t w = 1u << std::min(10u, Bits(tex0, 26, 4)), h = 1u << std::min(10u, Bits(tex0, 30, 4));
    const uint32_t psm = Bits(tex0, 20, 6), tbw = std::max(1u, Bits(tex0, 14, 6));
    if (!img) {
        auto ci = Vulkan::ImageCreateInfo::immutable_2d_image(w, h, VK_FORMAT_R8G8B8A8_UNORM);
        ci.usage = VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
        ci.initial_layout = VK_IMAGE_LAYOUT_UNDEFINED;
        ci.layout = Vulkan::ImageLayout::General;
        img = g_dev->create_image(ci);
    }
    cmd.barrier(VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_WRITE_BIT, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
                VK_ACCESS_2_SHADER_STORAGE_READ_BIT);
    cmd.image_barrier(*img, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, 0,
                      VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT);
    cmd.set_program(g_texture);
    cmd.set_storage_buffer(0, 0, PageTables());
    cmd.set_storage_buffer(0, 1, mem);
    cmd.set_storage_texture(0, 2, img->get_view());
    void* c = cmd.allocate_constant_data(0, 3, 1024);
    if (psm >= 0x13) std::memcpy(c, clut, 1024);
    const struct { int32_t w, h; uint32_t bp, bw, fmt, ta0, ta1, aem, base; } pc = {
        int32_t(w), int32_t(h), Bits(tex0, 0, 14), psm == 0x13 || psm == 0x14 ? std::max(mirror ? 0u : 1u, tbw / 2) : tbw, PlaneFormat(psm),
        Bits(texa, 0, 8), Bits(texa, 32, 8), Bits(texa, 15, 1), base};
    cmd.push_constants(&pc, 0, sizeof pc);
    cmd.dispatch((w + 7) / 8, (h + 7) / 8, 1);
    cmd.barrier(VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,
                VK_ACCESS_2_MEMORY_READ_BIT);
}

namespace {
/* PMODE and BGCOLOR where the circuits' blend is one the native picture can take, else 0. */
struct Circuits { uint32_t pmode = 0, bg = 0; };
Circuits CircuitsOf(const ParallelGS::GSInterface& gs) {
    const auto& pr = gs.get_priv_register_state();
    const uint64_t pmode = pr.qwords_lo[0], bg = pr.qwords_lo[0xe0 >> 3];
    const bool en1 = pmode & 1, en2 = pmode & 2, slbg = pmode & 0x80;
    // Two circuits reading different buffers, or one circuit blended with the background.
    if (!((en1 && en2) || (en1 && slbg))) return {};
    if (en1 && en2) {
        const uint64_t d1 = pr.qwords_lo[0x70 >> 3], d2 = pr.qwords_lo[0x90 >> 3];
        if ((d1 & 0x1ff) != (d2 & 0x1ff) && !slbg) return {};   // circuit 2 is another buffer: not at high res
    }
    // Same buffer on both circuits: c1 = c2, the blend is then only with BGCOLOR (SLBG).
    return {uint32_t(pmode) & ~(en2 && !slbg ? 2u : 0u), uint32_t(bg)};
}
bool Blend(Vulkan::CommandBuffer& cmd, const Circuits& c, int s, uint32_t w, uint32_t h, const Vulkan::Image& color, const Vulkan::Image& z) {
    if (!c.pmode) return false;
    static Vulkan::ImageHandle white;
    if (!white) { const uint32_t px = 0xffffffffu; white = Storage(1, 1, VK_FORMAT_R8G8B8A8_UNORM, &px); }
    static GpuPrim dummy;
    Vulkan::BufferCreateInfo bi = {};
    bi.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
    bi.domain = xsgnative::StreamDomain(*g_dev);
    bi.size = sizeof dummy;
    auto buf = g_dev->create_buffer(bi, &dummy);
    cmd.set_program(g_prog);
    cmd.set_storage_buffer(0, 0, *buf);
    cmd.set_storage_buffer(0, 4, *buf);   // the batch table (unused here)
    cmd.set_storage_texture(0, 1, color.get_view());
    cmd.set_storage_texture(0, 2, z.get_view());
    cmd.set_texture(0, 3, white->get_view(), Vulkan::StockSampler::NearestClamp);
    struct { int32_t prim, s, w, h, ox, oy, pad0, pad1; uint32_t pmode, bg, zmax, pad2; } pc = {
        -1, s, int32_t(w), int32_t(h), 0, 0, 0, 0, c.pmode, c.bg, 0, 0};
    cmd.push_constants(&pc, 0, sizeof pc);
    cmd.dispatch((w * s + 7) / 8, (h * s + 7) / 8, 1);
    cmd.barrier(VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT,
                VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_READ_BIT);
    return true;
}
}  // namespace

bool Pmode(Vulkan::CommandBuffer& cmd, const ParallelGS::GSInterface& gs, int s, uint32_t w, uint32_t h,
           const Vulkan::Image& color, const Vulkan::Image& z) {
    return Blend(cmd, CircuitsOf(gs), s, w, h, color, z);
}

void Made(uint32_t fbp, const ParallelGS::GSInterface& gs, const Vulkan::ImageHandle& img, int s, uint32_t w, uint32_t h, uint32_t mx) {
    const auto it = g_post.find(fbp);
    if (it == g_post.end() || !it->second.pic || CircuitsOf(gs).pmode) return;   // (the circuits' blend is in it: that is not what the buffer has)
    Held& p = *it->second.pic;
    p.img = img;
    p.w = w, p.h = h, p.mx = mx, p.s = s;
}

Vulkan::ImageHandle Still(const ParallelGS::GSInterface& gs, uint32_t fbp, int s, uint32_t mx, uint32_t* w, uint32_t* h, uint32_t* margin) {
    const auto it = g_content.find(fbp);
    if (it == g_content.end() || !it->second.native || !Known(*it->second.pic) || CircuitsOf(gs).pmode) return {};
    Content& k = it->second;
    const Held* p = k.pic.get();
    Vulkan::ImageHandle img = p->s == s && p->mx == mx ? p->img : Vulkan::ImageHandle{};
    if (!img) {
        auto cmd = g_dev->request_command_buffer();
        img = PictureOf(*cmd, *k.pic, s, mx);
        cmd->barrier(VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_WRITE_BIT, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_READ_BIT);
        g_dev->submit(cmd);
    }
    if (!img) {
        k.pic.reset();
        k.native = false;
        return {};
    }
    while (!p->img) p = p->from.get();
    *w = p->w, *h = p->h;
    *margin = (img->get_width() / uint32_t(s) - p->w) / 2;
    return img;
}

/* It shows what the one it was drawn over shows.  A game that waits under a menu goes on drawing its soft focus over its last picture, and
   flashes of black: in the GS's memory that comes to a dark blur in time. */
static bool Unchanged(const Held& h) {
    return h.from && h.todo && h.todo->copies.empty() && std::all_of(h.todo->prims.begin(), h.todo->prims.end(), [&](const GpuPrim& p) {
        if ((p.fb[0] & 0xffffff) == 0xffffff || SoftFocus(p, float(h.w), float(h.h))) return true;
        const uint32_t al = p.st[1] & 0xcf;   // Cs * a + Cd, Cd - Cs * a
        return Bits(p.kind[1], 6, 1) && !Bits(p.kind[1], 4, 1) && (al == 0x48 || al == 0x42) &&
               std::all_of(p.col, p.col + (p.kind[0] == 6 ? 2 : 3), [](const float* c) { return c[0] + c[1] + c[2] == 0; });
    });
}
bool Covered(bool on, uint32_t fbp) {
    g_covered = on;
    if (!on) return false;
    for (auto& [f, k] : g_content)
        while (k.how == Content::Still && k.native && !k.pic->img && Unchanged(*k.pic) && Known(*k.pic->from)) k.pic = std::shared_ptr<Held>(k.pic->from);
    const auto it = g_content.find(fbp);
    // the picture before the scene's last one, in the other buffer, if it was under the menu already: nobody has put it together
    if (it != g_content.end() && it->second.native && Known(*it->second.pic))
        for (auto& [f, k] : g_content)
            if (k.how == Content::Batches && k.native && !Known(*k.pic) && int32_t(k.frame - it->second.frame) < 0) k.pic = it->second.pic;
    return it != g_content.end() && it->second.how == Content::Still && it->second.native && !it->second.pic->img && it->second.pic->todo;
}

/* ---------------------------------------------------------------- in-between pictures */
struct Kept {
    PostFrame ov, post;   // their primitives and textures only
    Circuits pmode;
    std::vector<uint32_t> ov_at;   // of an in-between picture: where the newer one's primitive n of `ov` is; empty: at n
};

std::shared_ptr<const Kept> Keep(uint32_t fbp, const ParallelGS::GSInterface& gs) {
    auto k = std::make_shared<Kept>();
    auto take = [](PostFrame& to, const PostFrame& from) { to.prims = from.prims, to.texs = from.texs; };   // (the copies are made)
    if (const PostFrame* ov = OverlayOf(fbp)) take(k->ov, *ov);
    if (auto it = g_post.find(fbp); it != g_post.end() && it->second.done && !it->second.bad) take(k->post, it->second);
    k->pmode = CircuitsOf(gs);
    return k;
}
bool Overlay(const Kept& k) { return !k.ov.prims.empty(); }

void Replay(Vulkan::CommandBuffer& cmd, const Kept& k, int s, uint32_t w, uint32_t h, const Vulkan::Image& color,
            const Vulkan::Image& z, uint32_t mx, const Late* late) {
    Kept& m = const_cast<Kept&>(k);   // (a texture's image is made by the first replay that needs it)
    static Vulkan::ImageHandle scratch;
    if (late && !k.ov_at.empty()) {
        Late l = *late;
        for (uint32_t& n : l.at) n = k.ov_at[std::min<size_t>(n, k.ov_at.size() - 1)];
        ReplayList(cmd, 0, m.ov, s, w, h, color, z, mx, &l, &scratch);
    } else {
        ReplayList(cmd, 0, m.ov, s, w, h, color, z, mx, late, &scratch);
    }
    if (!m.ov.prims.empty() && !m.post.prims.empty())
        cmd.barrier(VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT,
                    VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_2_COPY_BIT,
                    VK_ACCESS_2_SHADER_STORAGE_READ_BIT | VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT | VK_ACCESS_2_TRANSFER_READ_BIT);
    ReplayList(cmd, 0, m.post, s, w, h, color, z, mx, nullptr, &scratch);
}
bool Pmode(Vulkan::CommandBuffer& cmd, const Kept& k, int s, uint32_t w, uint32_t h, const Vulkan::Image& color, const Vulkan::Image& z) {
    return Blend(cmd, k.pmode, s, w, h, color, z);
}

namespace {
struct Point { double x, y, z, w; };   // w: how much farther away it is than it was
/* A point of the picture for another camera; false: it is not in front of it. */
bool Through(const Seen& s, const Point& p, Point* out) {
    const double v[3] = {(p.x - s.offset[0]) / s.scale[0], (p.y - s.offset[1]) / s.scale[1], (p.z - s.offset[2]) / s.scale[2]};
    double c[4];
    for (int k = 0; k < 4; ++k) c[k] = v[0] * s.m[0][k] + v[1] * s.m[1][k] + v[2] * s.m[2][k] + s.m[3][k];
    if (!(c[3] > 1e-3)) return false;
    *out = {s.offset[0] + c[0] / c[3] * s.scale[0], s.offset[1] + c[1] / c[3] * s.scale[1], s.offset[2] + c[2] / c[3] * s.scale[2], c[3]};
    return true;
}
bool Through(const Seen& s, const GpuPrim& p, int n, Point* out) {
    for (int i = 0; i < n; ++i) if (!Through(s, {p.xy[i][0], p.xy[i][1], double(p.z[i]), 1}, &out[i])) return false;
    return true;
}
void Flat(const GpuPrim& p, int n, Point* out) {
    for (int i = 0; i < n; ++i) out[i] = {p.xy[i][0], p.xy[i][1], double(p.z[i]), 1};
}
int Corners(const GpuPrim& p) { return p.kind[0] == 6 ? 2 : 3; }
double Apart(const Point* a, const Point* b, int n) {
    double d = 0;
    for (int i = 0; i < n; ++i) d = std::max(d, std::hypot(a[i].x - b[i].x, a[i].y - b[i].y));
    return d;
}
/* How far it can have come in one game picture, in pixels, and still be the same one: a large one farther than a spark. */
double Reach(const Point* p, int n) {
    double d = 0;
    for (int i = 0; i < n; ++i) d = std::max(d, std::hypot(p[i].x - p[(i + 1) % n].x, p[i].y - p[(i + 1) % n].y));
    return 48 + 1.5 * d;
}
/* The same piece of the same texture: of two meshes in one place, or one that was clipped at the edge of the screen, the
   triangle that belongs. */
bool SamePiece(const GpuPrim& a, const GpuPrim& b, int n) {
    if (!Bits(b.kind[1], 4, 1)) return true;
    const bool st = !Bits(b.kind[1], 8, 1);
    for (int i = 0; i < n; ++i) {
        const float qa = st ? n == 2 ? a.q[1] : a.q[i] : float(a.tsz[0]), qb = st ? n == 2 ? b.q[1] : b.q[i] : float(b.tsz[0]);
        for (int c = 2; c < 4; ++c) if (!(std::fabs(a.xy[i][c] / qa - b.xy[i][c] / qb) < 0.01f)) return false;
    }
    return true;
}
/* Tested against the scene's depth: it is at a place in the scene, and not flat on the screen. */
bool InScene(const GpuPrim& p) { return Bits(p.st[3], 16, 1) && Bits(p.st[3], 17, 2) >= 2; }
/* Reads the very pixels it draws (Record): where it goes, what it reads goes too. */
bool ReadsItself(const GpuPrim& p) {
    if (p.kind[2] != 2 || p.kind[0] != 3) return false;
    const bool fst = Bits(p.kind[1], 8, 1);
    for (int i = 0; i < 3; ++i)
        for (int c = 0; c < 2; ++c)
            if (std::fabs((fst ? p.xy[i][2 + c] : p.xy[i][2 + c] / p.q[i] * float(p.tsz[c])) - p.xy[i][c] - 1.0f / 16) > 0.02f) return false;
    return true;
}
/* A limb's drop shadow (act_3.c DrawDropShadowSub, DrawDropCircle; EdgeFx): what lies under the limb, an eight-sided prism.  Its 14 quads
   go to the GS sorted by the way they face, strips of four corners each: the far ones as a mark, the near ones, the mark again.  Only as
   long as both cover the same pixels is there nothing but the shadow to be seen of it, and from one picture to the next some turn from
   the far to the near side.  So it is the 16 corners that move, and what is far is seen from where they are. */
struct Prism {
    uint32_t first = 0, near_ = 0, again = 0, end = 0;   // its primitives
    Point at[16];
};
constexpr uint8_t kPrism[14][4] = {{4, 0, 1, 6}, {1, 6, 7, 2}, {7, 2, 3, 5}, {12, 9, 8, 15}, {8, 15, 14, 11}, {14, 11, 10, 13}, {0, 4, 8, 12},
                                   {4, 1, 12, 9}, {1, 7, 9, 15}, {7, 3, 15, 11}, {3, 5, 11, 13}, {5, 2, 13, 10}, {2, 6, 10, 14}, {6, 0, 14, 8}};
bool Marks(const GpuPrim& p) { return p.kind[0] == 3 && !Bits(p.kind[1], 4, 1) && (p.fb[0] & 0xffffff) == 0xffffff; }

/* Quad q of a prism and those after it, out of the far and the near ones, each in their order: those whose corners meet. */
bool Corners(const GpuPrim* far_, const GpuPrim* far_end, const GpuPrim* near_, const GpuPrim* near_end, int q, uint32_t have, Point* at) {
    if (q == 14) return true;
    for (const bool f : {true, false}) {
        const GpuPrim* const p = f ? far_ : near_;
        if (p == (f ? far_end : near_end)) continue;
        Point c[4];
        for (int k = 0; k < 4; ++k) c[k] = {p[k / 3].xy[k - k / 3][0], p[k / 3].xy[k - k / 3][1], double(p[k / 3].z[k - k / 3]), 1};
        uint32_t now = have;
        bool fits = true;
        for (int k = 0; k < 4 && fits; ++k) {
            const uint32_t n = kPrism[q][k];
            if (!(now >> n & 1)) now |= 1u << n, at[n] = c[k];
            else fits = at[n].x == c[k].x && at[n].y == c[k].y && at[n].z == c[k].z;
        }
        if (fits && Corners(f ? far_ + 2 : far_, far_end, f ? near_ : near_ + 2, near_end, q + 1, now, at)) return true;
    }
    return false;
}
/* The one that begins at primitive i. */
bool PrismAt(const std::vector<GpuPrim>& p, uint32_t i, Prism* out) {
    auto run = [&](uint32_t from, uint32_t most, auto&& is) {
        uint32_t n = from;
        while (n < p.size() && n < from + most && is(p[n])) n++;
        return n;
    };
    Prism r;
    r.first = i;
    r.near_ = run(i, 28, [](const GpuPrim& q) { return Marks(q) && q.col[0][3] == 0; });
    if (r.near_ == i) return false;
    r.again = run(r.near_, 28 - (r.near_ - i), [](const GpuPrim& q) { return ReadsItself(q); });
    r.end = run(r.again, r.near_ - i, [](const GpuPrim& q) { return Marks(q) && q.col[0][3] != 0; });
    if (r.again - i != 28 || r.end - r.again != r.near_ - i || r.near_ - i & 1) return false;
    if (!Corners(&p[i], &p[r.near_], &p[r.near_], &p[0] + r.again, 0, 0, r.at)) return false;
    *out = r;
    return true;
}
std::vector<Prism> Prisms(const std::vector<GpuPrim>& p) {
    std::vector<Prism> v;
    Prism r;
    for (uint32_t i = 0; i < p.size(); ++i) if (PrismAt(p, i, &r)) v.push_back(r), i = r.end - 1;
    return v;
}
/* How far apart the corners of two are, on the whole; across: a's for b's camera. */
double Apart(const Prism& a, const Prism& b, const Seen& across) {
    double d = 0;
    for (int k = 0; k < 16; ++k) {
        Point p = a.at[k];
        if (across.on && !Through(across, a.at[k], &p)) return 1e9;
        d += std::hypot(p.x - b.at[k].x, p.y - b.at[k].y) / 16;
    }
    return d;
}
uint64_t Mix64(uint64_t h, uint64_t v) {
    h = (h ^ v) * 0x9E3779B97F4A7C15ull;
    return h ^ h >> 29;
}
/* What two primitives that are the same thing in two pictures have in common (an effect fades by its colour or by ALPHA.FIX). */
uint64_t Kin(const GpuPrim& p, bool tex) {
    uint64_t h = Mix64(p.kind[0] | uint64_t(p.kind[1]) << 8 | uint64_t(p.kind[2]) << 32, p.st[1] | uint64_t(p.st[3]) << 32);
    h = Mix64(h, p.fb[0] | uint64_t(p.fb[1] | p.fb[2] << 1) << 32);
    return tex && p.kind[2] == 1 ? Mix64(h, p.tex[0] | uint64_t(p.tex[1] & 0x3fff) << 32) : Mix64(h, uint32_t(p.tsz[0]) | uint64_t(uint32_t(p.tsz[1])) << 32);
}
}  // namespace

/* A sprite over most of the picture that is nothing when its alpha is: a fade, a flash, the last picture blended in.  One that only one
   of two pictures has comes, or goes, by that. */
bool Fades(const GpuPrim& p) {
    return p.kind[0] == 6 && Bits(p.kind[1], 6, 1) && Bits(p.st[1], 6, 2) == 1 &&
           std::fabs(p.xy[1][0] - p.xy[0][0]) * std::fabs(p.xy[1][1] - p.xy[0][1]) > 0.5f * 512 * 448;
}
/* A sprite over most of the picture that hides it, or a good part of it: not the first or the last step of a fade. */
bool Hides(const GpuPrim& p) {
    if (p.kind[0] != 6 || p.kind[2] == 2 || (p.fb[0] & 0xffffff) || std::fabs(p.xy[1][0] - p.xy[0][0]) * std::fabs(p.xy[1][1] - p.xy[0][1]) <= 0.5f * 512 * 448)
        return false;
    if (!Bits(p.kind[1], 6, 1)) return true;
    return Fades(p) && (Bits(p.st[1], 4, 2) == 2 ? float(p.st[2] & 0xff) : std::max(p.col[0][3], p.col[1][3])) > 0.25f * 128;
}
/* p at the part k of its strength. */
void Weaken(GpuPrim& p, float k) {
    if (Bits(p.st[1], 4, 2) == 2) p.st[2] = uint32_t(float(p.st[2] & 0xff) * k + 0.5f);
    else for (auto& c : p.col) c[3] *= k;
}

struct Pair {
    std::shared_ptr<const Kept> a, b;
    Kept now;
    struct Way {
        int32_t old = -1;       // the same primitive in the older picture
        bool scene = false;     // it moves with the scene, not with the screen
        bool self = false;      // ReadsItself
        bool fades = false;     // Fades
        int32_t prism = -1;     // one of a Prism's, which one
    };
    struct Two { Prism a, b; bool both; };
    std::vector<Two> ov_prisms, post_prisms;    // in the order drawn
    std::vector<Way> ov, post;
    std::vector<uint32_t> ov_gone, post_gone;   // those of the older that fade, and the newer has not: behind its own
    uint32_t n[6] = {};         // for Describe: primitives, matched, of those in the scene, alone in the scene; prisms, matched
    bool apart = false;
};

std::shared_ptr<Pair> Match(std::shared_ptr<const Kept> ka, std::shared_ptr<const Kept> kb, const Seen& across) {
    auto r = std::make_shared<Pair>();
    r->a = std::move(ka);
    r->b = std::move(kb);
    r->now = *r->b;
    uint32_t alone = 0;   // in one of the two lists, and not in the other
    auto list = [&](const PostFrame& a, const PostFrame& b, std::vector<Pair::Way>& way, std::vector<uint32_t>& gone, std::vector<Pair::Two>& prisms) {
        alone = 0;
        way.assign(b.prims.size(), {});
        std::vector<bool> taken(a.prims.size());
        constexpr double kFar = 64;
        // the shadows: the limbs come in the same order, but not all of them every time
        const std::vector<Prism> pa = Prisms(a.prims), pb = Prisms(b.prims);
        std::vector<bool> had(pa.size());
        size_t next = 0;
        for (const Prism& y : pb) {
            double best = 32, wide = 0;
            for (const Point& p : y.at) wide = std::max(wide, std::hypot(p.x - y.at[0].x, p.y - y.at[0].y));
            best = std::max(best, wide / 2);
            size_t at = pa.size();
            if (next < pa.size() && !had[next])
                if (const double d = Apart(pa[next], y, across); d < best) best = d, at = next;
            if (at == pa.size() || (pa.size() != pb.size() && best > 4))
                for (size_t u = 0; u < pa.size(); ++u)
                    if (!had[u])
                        if (const double d = Apart(pa[u], y, across); d < best) best = d, at = u;
            const bool both = at < pa.size();
            for (uint32_t i = y.first; i < y.end; ++i) way[i].prism = int32_t(prisms.size());
            prisms.push_back({both ? pa[at] : y, y, both});
            if (both) had[at] = true, next = at + 1;
            else alone++;
            r->n[4]++, r->n[5] += both;
        }
        for (size_t u = 0; u < pa.size(); ++u) {
            for (uint32_t i = pa[u].first; i < pa[u].end; ++i) taken[i] = true;
            alone += !had[u];
        }
        for (const bool tex : {true, false}) {
            // runs of the same kind, in the order drawn; the k-th of the one belongs to the k-th of the other
            struct Run { uint32_t first, n; };
            auto runs = [&](const std::vector<GpuPrim>& p, auto&& skip) {
                std::unordered_map<uint64_t, std::vector<Run>> m;
                uint64_t last = 0;
                std::vector<Run>* to = nullptr;
                for (uint32_t i = 0; i < p.size(); ++i) {
                    if (skip(i)) { to = nullptr; continue; }
                    const uint64_t k = Kin(p[i], tex);
                    if (!to || k != last) to = &m[k], to->push_back({i, 0}), last = k;
                    to->back().n++;
                }
                return m;
            };
            const auto ra = runs(a.prims, [&](uint32_t i) { return bool(taken[i]); });
            const auto rb = runs(b.prims, [&](uint32_t i) { return way[i].old >= 0 || way[i].prism >= 0; });
            for (const auto& [kin, vb] : rb) {
                const auto it = ra.find(kin);
                if (it == ra.end()) continue;
                const auto& va = it->second;
                for (size_t k = 0; k < vb.size() && k < va.size(); ++k) {
                    const Run &x = va[k], &y = vb[k];
                    // is it at rest on the screen, or in the scene the camera moves through?
                    double flat = 0, scene = 0;
                    Point pa[3], pb[3], ps[3];
                    const uint32_t both = std::min(x.n, y.n);
                    for (uint32_t i = 0; i < both; ++i) {
                        const GpuPrim &p = a.prims[x.first + i], &q = b.prims[y.first + i];
                        const int n = Corners(q);
                        Flat(p, n, pa);
                        Flat(q, n, pb);
                        flat += std::min(kFar, Apart(pa, pb, n));
                        scene += across.on && Through(across, p, n, ps) ? std::min(kFar, Apart(ps, pb, n)) : kFar;
                    }
                    const bool in = across.on && (scene < flat || (scene == flat && InScene(b.prims[y.first])));
                    for (uint32_t i = 0, j = 0; i < y.n; ++i) {
                        const GpuPrim& q = b.prims[y.first + i];
                        const int n = Corners(q);
                        Flat(q, n, pb);
                        // one for one; where some have come or gone, the nearest a little further on
                        const uint32_t reach = x.n == y.n ? 1 : 24;
                        const double far = Reach(pb, n);
                        double best = far;
                        uint32_t at = ~0u;
                        for (uint32_t u = j; u < std::min(x.n, j + reach); ++u) {
                            const GpuPrim& p = a.prims[x.first + u];
                            if (!in || !Through(across, p, n, ps)) Flat(p, n, ps);
                            const double d = Apart(ps, pb, n) + (reach > 1 && !SamePiece(p, q, n) ? far / 2 : 0);
                            if (d < best) best = d, at = u;
                            if (best < 0.01) break;
                        }
                        if (at != ~0u) {
                            way[y.first + i] = {int32_t(x.first + at), in, false};
                            taken[x.first + at] = true;
                            j = at + 1;
                        } else if (x.n == y.n) {
                            j++;
                        }
                    }
                }
            }
        }
        for (uint32_t i = 0; i < a.prims.size(); ++i) {
            if (taken[i]) continue;
            r->apart |= Hides(a.prims[i]);
            if (Fades(a.prims[i])) gone.push_back(i);
            else alone++;
        }
        for (size_t i = 0; i < way.size(); ++i) {
            const GpuPrim& q = b.prims[i];
            if (way[i].prism >= 0) continue;
            if (way[i].old < 0) way[i].scene = across.on && InScene(q), way[i].fades = Fades(q), alone += !way[i].fades, r->apart |= Hides(q);
            way[i].self = ReadsItself(q);
            r->n[0]++;
            r->n[1] += way[i].old >= 0;
            r->n[2] += way[i].old >= 0 && way[i].scene;
            r->n[3] += way[i].old < 0 && way[i].scene;
        }
    };
    list(r->a->ov, r->b->ov, r->ov, r->ov_gone, r->ov_prisms);
    list(r->a->post, r->b->post, r->post, r->post_gone, r->post_prisms);
    // the whole picture redone in one of them (a battle's opening): it does not come bit by bit
    r->apart |= alone && r->a->post.prims.empty() != r->b->post.prims.empty();
    return r;
}
bool Apart(const Pair& p) { return p.apart; }

const Kept& At(Pair& r, float t, const Seen& sa, const Seen& sb) {
    auto mix = [t](auto a, auto b) { return a + (b - a) * t; };
    auto itself = [](GpuPrim& o, int k) {   // ReadsItself
        const bool fst = Bits(o.kind[1], 8, 1);
        for (int c = 0; c < 2; ++c) o.xy[k][2 + c] = (o.xy[k][c] + 1.0f / 16) * (fst ? 1.0f : o.q[k] / float(o.tsz[c]));
    };
    auto prism = [&](const PostFrame& a, const PostFrame& b, const Pair::Two& two, PostFrame& out) {
        Point c[16];
        bool in = sa.on && sb.on;
        for (int k = 0; k < 16 && in; ++k) {
            Point x, y;
            if ((in = Through(sb, two.b.at[k], &y) && (!two.both || Through(sa, two.a.at[k], &x))))
                c[k] = two.both ? Point{mix(x.x, y.x), mix(x.y, y.y), mix(x.z, y.z), 1} : y;
        }
        if (!in) for (int k = 0; k < 16; ++k) c[k] = {mix(two.a.at[k].x, two.b.at[k].x), mix(two.a.at[k].y, two.b.at[k].y), mix(two.a.at[k].z, two.b.at[k].z), 1};
        bool far_[28];                      // DrawDropShadowSubChk's, but for either triangle of a quad
        const uint8_t* corner[28];
        for (int i = 0; i < 28; ++i) {
            corner[i] = &kPrism[i / 2][i & 1];
            const Point &x = c[corner[i][0]], &y = c[corner[i][1]], &z = c[corner[i][2]];
            const double way = x.x * (y.y - z.y) + y.x * (z.y - x.y) + z.x * (x.y - y.y);
            far_[i] = (i & 1 ? -way : way) >= 0;
        }
        for (const uint32_t part : {two.b.first, two.b.near_, two.b.again}) {
            const bool near_ = part == two.b.near_;
            GpuPrim o = b.prims[part];
            if (near_ && two.both) {
                const GpuPrim& p = a.prims[two.a.near_];
                for (int k = 0; k < 3; ++k) for (int n = 0; n < 4; ++n) o.col[k][n] = mix(p.col[k][n], o.col[k][n]);
                o.st[2] = uint32_t(mix(float(p.st[2] & 0xff), float(o.st[2] & 0xff)) + 0.5f);
            }
            for (int i = 0; i < 28; ++i) {
                if (far_[i] == near_) continue;
                for (int k = 0; k < 3; ++k) {
                    const Point& at = c[corner[i][k]];
                    o.xy[k][0] = float(at.x), o.xy[k][1] = float(at.y);
                    o.z[k] = uint32_t(std::clamp(at.z, 0.0, 4294967040.0));
                    if (near_) itself(o, k);
                }
                out.prims.push_back(o);
                out.texs.push_back(nullptr);
            }
        }
    };
    auto list = [&](const PostFrame& a, const PostFrame& b, const std::vector<Pair::Way>& way, const std::vector<uint32_t>& gone,
                    const std::vector<Pair::Two>& prisms, PostFrame& out, std::vector<uint32_t>* place) {
        out.prims.clear();
        out.texs.clear();
        if (place) place->clear();
        for (size_t i = 0; i < way.size(); ++i) {
            const Pair::Way& w = way[i];
            if (place) place->push_back(uint32_t(out.prims.size()));
            if (w.prism >= 0) {
                if (const Pair::Two& two = prisms[size_t(w.prism)]; i == two.b.first) prism(a, b, two, out);
                continue;
            }
            const GpuPrim& q = b.prims[i];
            const GpuPrim* const p = w.old >= 0 ? &a.prims[size_t(w.old)] : nullptr;
            out.prims.push_back(q);
            out.texs.push_back(b.texs[i]);
            GpuPrim& o = out.prims.back();
            if (w.fades) { Weaken(o, t); continue; }
            const int n = Corners(q);
            Point at[3], from[3];
            const bool in = w.scene && sb.on && Through(sb, q, n, at) && (!p || Through(sa, *p, n, from));
            if (!in) {
                Flat(q, n, at);
                if (p) Flat(*p, n, from);
            }
            const bool st = Bits(q.kind[1], 4, 1) && !Bits(q.kind[1], 8, 1) && n == 3;
            for (int k = 0; k < n; ++k) {
                float u = q.xy[k][2], v = q.xy[k][3], far = float(at[k].w);
                if (st && q.q[k] > 0) u /= q.q[k], v /= q.q[k], far /= q.q[k];
                if (p) {
                    at[k].x = mix(from[k].x, at[k].x);
                    at[k].y = mix(from[k].y, at[k].y);
                    at[k].z = mix(from[k].z, at[k].z);
                    for (int c = 0; c < 4; ++c) o.col[k][c] = mix(p->col[k][c], q.col[k][c]);
                    o.fog[k] = mix(p->fog[k], q.fog[k]);
                    float pu = p->xy[k][2], pv = p->xy[k][3], pf = float(from[k].w);
                    if (st && p->q[k] > 0) pu /= p->q[k], pv /= p->q[k], pf /= p->q[k];
                    far = mix(pf, far);
                    // a texture that runs over it, but not one that jumps to its next image
                    const float most = Bits(q.kind[1], 8, 1) ? 0.25f * float(q.tsz[0]) : 0.25f;
                    if (std::fabs(pu - u) < most && std::fabs(pv - v) < most) u = mix(pu, u), v = mix(pv, v);
                }
                o.xy[k][0] = float(at[k].x);
                o.xy[k][1] = float(at[k].y);
                o.z[k] = uint32_t(std::clamp(at[k].z, 0.0, 4294967040.0));
                if (st && q.q[k] > 0) {
                    o.q[k] = 1 / far;
                    u *= o.q[k], v *= o.q[k];
                }
                o.xy[k][2] = u;
                o.xy[k][3] = v;
                if (w.self) o.q[k] = q.q[k], itself(o, k);
            }
            if (p) o.st[2] = uint32_t(mix(float(p->st[2] & 0xff), float(q.st[2] & 0xff)) + 0.5f);
        }
        if (place) place->push_back(uint32_t(out.prims.size()));
        for (const uint32_t i : gone) {
            out.prims.push_back(a.prims[i]);
            out.texs.push_back(a.texs[i]);
            Weaken(out.prims.back(), 1 - t);
        }
    };
    list(r.a->ov, r.b->ov, r.ov, r.ov_gone, r.ov_prisms, r.now.ov, &r.now.ov_at);
    list(r.a->post, r.b->post, r.post, r.post_gone, r.post_prisms, r.now.post, nullptr);
    // a fade of the whole picture: ALP, or the colour it goes to
    const Circuits &a = r.a->pmode, &b = r.b->pmode;
    r.now.pmode = t < 0.5f ? a : b;
    const uint32_t like = a.pmode ? a.pmode : b.pmode;
    if ((like & 0xa0) == 0xa0 && (!a.pmode || !b.pmode || !((a.pmode ^ b.pmode) & 0xff))) {   // ALP, over BGCOLOR; none: all of circuit 1
        const uint32_t x = a.pmode ? a.pmode >> 8 & 0xff : 255, y = b.pmode ? b.pmode >> 8 & 0xff : 255;
        const uint32_t ga = a.pmode ? a.bg : b.bg, gb = b.pmode ? b.bg : a.bg;
        r.now.pmode = {(like & ~0xff00u) | uint32_t(mix(float(x), float(y)) + 0.5f) << 8, 0};
        for (int c = 0; c < 24; c += 8) r.now.pmode.bg |= uint32_t(mix(float(ga >> c & 0xff), float(gb >> c & 0xff)) + 0.5f) << c;
    }
    return r.now;
}

std::string Describe(const Pair& p) {
    char b[160];
    std::snprintf(b, sizeof b, "%u effects, %u matched (%u in the scene), %u alone in it, %u of %u shadows", p.n[0], p.n[1], p.n[2], p.n[3], p.n[5], p.n[4]);
    return b;
}

bool Validate1x(const Surface& sf, ParallelGS::GSInterface& gs, const std::vector<uint32_t>& final, uint64_t hist[4], std::vector<uint32_t>* img) {
    auto it = g_post.find(sf.fbp);
    if (it == g_post.end() || !it->second.done || !it->second.snapped) return false;
    const size_t n = size_t(sf.w) * sf.h;
    bool own;
    const std::vector<uint32_t> cz = ReadPlanes(sf, gs, &own);
    auto ci = Storage(sf.w, sf.h, VK_FORMAT_R8G8B8A8_UNORM, cz.data());
    auto zi = Storage(sf.w, sf.h, VK_FORMAT_R32_UINT, cz.data() + n);
    auto cmd = g_dev->request_command_buffer();
    Replay(*cmd, sf.fbp, 1, sf.w, sf.h, *ci, *zi);
    Vulkan::BufferCreateInfo bi = {};
    bi.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT;
    bi.domain = Vulkan::BufferDomain::CachedHost;
    bi.size = n * 4;
    auto rb = g_dev->create_buffer(bi);
    cmd->barrier(VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT, VK_PIPELINE_STAGE_2_COPY_BIT,
                 VK_ACCESS_2_TRANSFER_READ_BIT);
    cmd->copy_image_to_buffer(*rb, *ci, 0, {}, {sf.w, sf.h, 1}, 0, 0, {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1});
    cmd->barrier(VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_HOST_BIT,
                 VK_ACCESS_HOST_READ_BIT);
    Vulkan::Fence fence;
    g_dev->submit(cmd, &fence);
    fence->wait();
    const uint32_t* out = static_cast<const uint32_t*>(g_dev->map_host_buffer(*rb, Vulkan::MEMORY_ACCESS_READ_BIT));
    if (img) img->assign(out, out + n);
    for (int k = 0; k < 4; ++k) hist[k] = 0;
    for (size_t i = 0; i < n; ++i) {
        int m = 0;
        for (int k = 0; k < 24; k += 8) m = std::max(m, std::abs(int((out[i] >> k) & 255) - int((final[i] >> k) & 255)));
        hist[m == 0 ? 0 : m <= 2 ? 1 : m <= 8 ? 2 : 3]++;
    }
    return true;
}

}  // namespace xsgfx
