#include "eg_prim.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <set>
#include <string>

#include "../between.h"
#include "../menu/cfg.h"
#include "../stream_domain.h"
#include "eg_drops.h"
#include "eg_fixed.h"
#include "eg_flash.h"
#include "eg_names.h"
#include "eg_picture.h"
#include "eg_room.h"
#include "eg_warm.h"

namespace eg {

void WantSides(uint32_t who, bool on);         /* eg_side.h (whose Built and GpuDraw are not these) */
namespace {

const uint32_t kVert[] = {
#include "eg_prim.vert.inc"
};
const uint32_t kFrag[] = {
#include "eg_prim.frag.inc"
};
const uint32_t kDualFrag[] = {
#include "eg_prim_dual.frag.inc"
};

void LogOnce(const std::string& s) {
    static std::set<std::string> told;
    if (told.size() < 200 && told.insert(s).second) std::fprintf(stderr, "[engine] %s\n", s.c_str());
}
template <class... A> std::string Format(const char* f, A... a) {
    char s[256];
    std::snprintf(s, sizeof s, f, a...);
    return s;
}

/* ---- The buffers ------------------------------------------------------------------------------------- */

struct Buffer {
    uint32_t bp, bw;
    float off;                  /* GS pixels of ours left of its x = 0 */
    Vulkan::ImageHandle img, again;     /* again: what a Frame is drawn into that was drawn before */
    bool fresh, again_fresh;    /* nothing is in it yet */
    Vulkan::ImageHandle own;    /* what it was at the window's size, while the scene only reads it at its own (Ready): it comes back as it was */
};
std::vector<Buffer> g_buffers;
struct Depth { Vulkan::ImageHandle img; int32_t alpha = -1; bool fresh = true; };       /* alpha: the buffer whose alpha's top bit is in the stencil, -1: nobody's */
Depth g_depths[2][2];                   /* of each phase: the screens' (they share one, as the game's do), the work buffers' */
Vulkan::Device* g_dev;
Vulkan::Program *g_prog, *g_prog_dual;  /* dual: with the blend factor as a second output, where the card has it (Blends) */
bool g_on_dual;                         /* that one is bound */
FixedState g_fixed;
Vulkan::ImageHandle g_scratch[2], g_none;
bool g_again;                           /* the Frame that is drawn was drawn before */
Vulkan::BufferHandle g_vertices, g_draws;
bool g_soft;                            /* renderer.soft_particles */
const Vulkan::Image *g_under, *g_base; /* what the effects fade against (SoftUnder), whose it is; null: nothing */
float g_lens[6];                        /* its depth in metres: lens[0] / (depth * lens[1] + lens[2]); its margin; metres of a GS pixel across, down, a metre away */

int32_t BufferAt(uint32_t bp, uint32_t bw) {
    for (size_t i = 0; i < g_buffers.size(); ++i)
        if (g_buffers[i].bp == bp && g_buffers[i].bw == bw) return int32_t(i);
    g_buffers.push_back({bp, bw, 0, {}, {}, true, true});
    return int32_t(g_buffers.size() - 1);
}
int32_t BufferOf(uint64_t frame) { return BufferAt(Bits(frame, 0, 9) * 32, Bits(frame, 16, 6)); }

/* ---- Collecting -------------------------------------------------------------------------------------- */

struct Collector final : Sink {
    Frame* f = nullptr;
    Regs* g = nullptr;
    bool changed = true, open = false;
    State s = {};
    PrimVertex queue[3];
    uint32_t queued = 0;
    /* the batch that is open */
    uint32_t first = 0;
    float u0, v0, u1, v1;               /* the texels it reads */
    bool own, over, wide, full, fill;
    int8_t bit;
    uint8_t low;
    float bx0, by0, bx1, by1;           /* the pixels it covers */
    int32_t named = -1;                 /* the buffer that was named last, while nothing else was, and which of its pixels */
    names::Rect at = {};
    /* the upload that runs */
    EgUpload up = {};
    std::vector<uint8_t> texels;

    void Prim() override { queued = 0, changed = true; }
    void Changed() override { changed = true; }

    void Close() {
        if (!open) return;
        open = false;
        eg::Prim p = {};
        p.s = s, p.first = first, p.n = uint32_t(f->prim_vertices.size()) - first;
        p.target = BufferOf(s.frame), p.source = -1;
        if (Bits(s.prim, 7, 1)) p.s.prim |= 1u << 6;            // (smoothed edges are blended, ABE or not)
        p.bit = s.fba ? 1 : bit, p.over = over, p.wide = wide, p.full = full, p.low = low;
        const bool found = !Bits(s.prim, 4, 1) || Texture(p);
        p.fill = fill && p.image;
        const int32_t sx = int32_t(Bits(s.scissor, 0, 11)), sy = int32_t(Bits(s.scissor, 32, 11));
        const names::Rect drawn = {std::max(sx, int32_t(std::floor(bx0))), std::max(sy, int32_t(std::floor(by0))), std::min(int32_t(Bits(s.scissor, 16, 11)) + 1, int32_t(std::ceil(bx1))),
                                   std::min(int32_t(Bits(s.scissor, 48, 11)) + 1, int32_t(std::ceil(by1)))};
        if (Bits(s.frame, 32, 32) != 0xffffffffu) NameBuffer(p.target, s, drawn);
        if (!found) return Missing(std::max(0, drawn.x1 - drawn.x0) * std::max(0, drawn.y1 - drawn.y0));
        f->items.push_back({Item::kPrim, uint32_t(f->prims.size())});
        f->prims.push_back(std::move(p));
    }
    /* A draw is left out; one over a quarter of the picture is too much to go without */
    void Missing(int32_t area) {
        ++f->unnamed;
        if (area > 512 * 448 / 4) ++f->large;
    }
    void NameBuffer(int32_t i, const State& of, const names::Rect& r) {
        if (r.x0 >= r.x1 || r.y0 >= r.y1 || (named == i && r.x0 >= at.x0 && r.y0 >= at.y0 && r.x1 <= at.x1 && r.y1 <= at.y1)) return;
        named = i, at = r;
        names::Buffer(i, g_buffers[size_t(i)].bp, g_buffers[size_t(i)].bw, Bits(of.frame, 24, 6), r);
    }
    eg::Prim Painted(uint32_t bp, uint32_t bw, uint32_t psm, const names::Rect& r) {
        eg::Prim p = {};
        p.s.tex0 = bp | bw << 14 | psm << 20 | 9u << 26 | uint64_t(9 | 1 << 4 | 1 << 5) << 30;      // 512 x 512, TCC, as it is
        p.s.clamp = 10 | uint32_t(r.x0) << 4 | uint32_t(r.x1 - 1) << 14 | uint64_t(r.y0) << 24 | uint64_t(r.y1 - 1) << 34;
        p.s.frame = bp / 32 | bw << 16 | uint64_t(psm ? 0xff000000u : 0) << 32;
        p.s.scissor = 511u << 16 | 511ull << 48, p.s.test = 3u << 16, p.s.zbuf = 1ull << 32, p.s.prim = 6 | 1 << 4;
        p.target = BufferAt(bp, bw), p.source = -1, p.bit = -1;
        return p;
    }
    void Paint(eg::Prim& p, const std::vector<names::Rect>& where) {
        p.first = uint32_t(f->prim_vertices.size()), p.n = uint32_t(6 * where.size());
        auto corner = [&](int32_t u, int32_t v) { return PrimVertex{float(u), float(v), 0, 0, float(u) / 512, float(v) / 512, 1, 0x80808080u}; };
        for (const names::Rect& r : where) {
            const PrimVertex a = corner(r.x0, r.y0), b = corner(r.x1, r.y0), c = corner(r.x0, r.y1), d = corner(r.x1, r.y1);
            f->prim_vertices.insert(f->prim_vertices.end(), {a, b, c, c, b, d});
            NameBuffer(p.target, p.s, r);
        }
        f->items.push_back({Item::kPrim, uint32_t(f->prims.size())});
        f->prims.push_back(std::move(p));
    }
    /* Which image or buffer it reads: by the texels, as CLAMP lets them through */
    bool Texture(eg::Prim& p) {
        const uint32_t tbw = Bits(s.tex0, 14, 6), psm = Bits(s.tex0, 20, 6);
        int32_t r[4];
        for (uint32_t k = 0; k < 2; ++k) {
            const int32_t size = 1 << std::min(10u, Bits(s.tex0, 26 + 4 * k, 4)), mode = int32_t(Bits(s.clamp, 2 * k, 2));
            const int32_t lo = int32_t(Bits(s.clamp, 4 + 20 * k, 10)), hi = int32_t(Bits(s.clamp, 14 + 20 * k, 10));
            float a = k ? v0 : u0, b = k ? v1 : u1;
            if (!(std::fabs(a) < 1e6f && std::fabs(b) < 1e6f)) a = 0, b = float(size);
            int32_t x0 = int32_t(std::floor(a + 0.01f)), x1 = std::max(x0 + 1, int32_t(std::ceil(b - 0.01f)));
            if (mode == 3) x0 = hi, x1 = (hi | lo) + 1;
            else if (mode == 2) x0 = std::clamp(x0, lo, std::max(lo, hi)), x1 = std::clamp(x1, x0 + 1, std::max(x0, hi) + 1);
            else if (mode == 1) x0 = std::clamp(x0, 0, size - 1), x1 = std::clamp(x1, x0 + 1, size);
            else {
                const int32_t from = x0 & ~(size - 1);
                x0 -= from, x1 -= from;
                if (x1 > size) x0 = 0, x1 = size;
            }
            r[k] = x0, r[2 + k] = x1;
        }
        const bool like = tbw == 8 && psm <= 1;         // (a picture has 448 lines, whatever is asked for)
        const names::Found n = names::Look(*g_dev, s, {r[0], like ? std::min(r[1], 447) : r[1], r[2], like ? std::min(r[3], 448) : r[3]});
        if (n.kind == names::Found::kImage && !n.image) {
            drops::Count(drops::kPrimTexture, Format("at %u w%u format %u, no room", Bits(s.tex0, 0, 14), tbw, psm).c_str());
            return false;
        } else if (n.kind == names::Found::kImage) {
            p.image = n.image;
            p.over = p.over || n.image->over;
        } else if (n.kind == names::Found::kBuffer && psm <= 1 && g_buffers[size_t(n.target)].bp == Bits(s.tex0, 0, 14) && g_buffers[size_t(n.target)].bw == tbw) {
            p.source = n.target;
            p.own = own && !Bits(s.tex1, 5, 1);
        } else {
            LogOnce(Format("no name for the texture at %u w%u format %u, %d..%d x %d..%d: %s", Bits(s.tex0, 0, 14), tbw, psm, r[0], r[2], r[1], r[3],
                           n.kind == names::Found::kNothing ? "nothing was ever sent there" : n.kind == names::Found::kMixed ? "buffers and uploads" : "a buffer, seen in another way"));
            drops::Count(drops::kPrimTexture, Format("at %u w%u format %u", Bits(s.tex0, 0, 14), tbw, psm).c_str());
            return false;
        }
        return true;
    }

    void Kick(uint32_t address, uint64_t xyz, bool draw) override {
        const uint32_t kind = Bits(g->r[0], 0, 3);
        PrimVertex v;
        const uint64_t c = g->r[1], st = g->r[2], uv = g->r[3];
        v.x = float(Bits(xyz, 0, 16)) / 16.0f, v.y = float(Bits(xyz, 16, 16)) / 16.0f;
        v.z = float(address == 4 ? Bits(xyz, 32, 24) : uint32_t(xyz >> 32)) / 16777216.0f;
        v.fog = float(address == 4 ? uint32_t(xyz >> 56) : uint32_t(g->r[10] >> 56));
        v.rgba = uint32_t(c);
        if (Bits(g->r[0x1a] & 1 ? g->r[0] : g->r[0x1b], 8, 1)) {
            v.s = float(Bits(uv, 0, 14)) / 16.0f, v.t = float(Bits(uv, 16, 14)) / 16.0f, v.q = 0;       // texels, until the size is known
        } else {
            const uint32_t q = uint32_t(c >> 32);
            std::memcpy(&v.s, &st, 4), std::memcpy(&v.t, reinterpret_cast<const char*>(&st) + 4, 4), std::memcpy(&v.q, &q, 4);
            if (v.q == 0) v.q = 1e-30f;
        }
        static const uint8_t want[] = {1, 2, 2, 3, 3, 3, 2, 0};
        if (!want[kind]) return;
        queue[queued++] = v;
        if (queued < want[kind]) return;
        if (draw) Emit(kind);
        switch (kind) {
        case 2: queue[0] = queue[1], queued = 1; break;
        case 4: queue[0] = queue[1], queue[1] = queue[2], queued = 2; break;
        case 5: queue[1] = queue[2], queued = 2; break;
        default: queued = 0; break;
        }
    }

    /* AA1: a pixel just outside an edge is blended by how much of it is covered, whatever its alpha.  A seam one pixel wide along each
       edge, whose alpha runs out from 1.0. */
    template <class F> static void Smooth(const PrimVertex (&v)[3], F&& quad) {
        for (int i = 0; i < 3; ++i) {
            const PrimVertex &a = v[i], &b = v[(i + 1) % 3], &c = v[(i + 2) % 3];
            const float dx = b.x - a.x, dy = b.y - a.y, side = dx * (c.y - a.y) - dy * (c.x - a.x);
            if (side == 0) return;
            PrimVertex e = a, g = b;
            if (std::fabs(dx) >= std::fabs(dy)) e.y = a.y + ((side > 0) == (dx > 0) ? -1.0f : 1.0f), g.y = b.y + (e.y - a.y);
            else e.x = a.x + ((side > 0) == (dy > 0) ? 1.0f : -1.0f), g.x = b.x + (e.x - a.x);
            e.rgba &= 0xffffff, g.rgba &= 0xffffff;
            quad(a, b, e, g);
        }
    }

    void Emit(uint32_t kind) {
        if (changed) {
            changed = false;
            const State now = g->Of(uint32_t(g->r[0]));
            if (open && (std::memcmp(&now, &s, offsetof(State, prim)) || now.prim >> 3 != s.prim >> 3)) Close();
            s = now;
        }
        const uint32_t n = kind == 0 ? 1 : kind < 3 || kind == 6 ? 2 : 3;
        const float ox = float(Bits(s.xyoffset, 0, 16)) / 16.0f, oy = float(Bits(s.xyoffset, 32, 16)) / 16.0f;
        const float tw = float(1u << std::min(10u, Bits(s.tex0, 26, 4))), th = float(1u << std::min(10u, Bits(s.tex0, 30, 4)));
        PrimVertex v[3];
        float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
        for (uint32_t i = 0; i < n; ++i) {
            v[i] = queue[i];
            v[i].x -= ox, v[i].y -= oy;
            if (v[i].q == 0) v[i].s /= tw, v[i].t /= th, v[i].q = 1;
            x0 = std::min(x0, v[i].x), x1 = std::max(x1, v[i].x), y0 = std::min(y0, v[i].y), y1 = std::max(y1, v[i].y);
        }
        if ((x1 < float(Bits(s.scissor, 0, 11)) - 1 && x1 < -400) || y1 < float(Bits(s.scissor, 32, 11)) - 1 || y0 > float(Bits(s.scissor, 48, 11)) + 2 ||
            (x0 > float(Bits(s.scissor, 16, 11)) + 2 && x0 > 912)) return;      // (a wide picture shows up to 400 pixels more at the sides)
        const bool tme = Bits(s.prim, 4, 1), flat = !Bits(s.prim, 3, 1) || kind == 6;
        const bool self = tme && Bits(s.tex0, 0, 14) == Bits(s.frame, 0, 9) * 32;       // it reads what it draws into: sprites one by one
        int8_t top = int8_t(v[n - 1].rgba >> 31);
        for (uint32_t i = 0; i < n; ++i)
            if (!flat && int8_t(v[i].rgba >> 31) != top) top = -1;
        const bool smooth = n == 3 && Bits(s.prim, 7, 1);
        if (smooth || (tme && Bits(s.tex0, 34, 1))) top = -1;
        const bool all = kind == 6 && x0 <= 1 && x1 >= 511;
        const bool cover = n == 3 && tme && !self && x0 < 0 && x1 > 512 && y0 < 0 && y1 > 448;
        uint8_t less = 0;
        if (kind == 6 && tme) {
            auto falls = [](float a, float b, float s, float t, float size) { return b != a && std::fabs((t - s) * size - (b - a)) < 0.01f && std::min(a, b) != std::floor(std::min(a, b)); };
            less = uint8_t(falls(v[0].x, v[1].x, v[0].s / v[0].q, v[1].s / v[1].q, tw)) | uint8_t(falls(v[0].y, v[1].y, v[0].t / v[0].q, v[1].t / v[1].q, th)) << 1;
        }
        if (open && ((self && kind == 6) || top != bit || all != wide || cover != fill || less != low)) Close();
        if (!open) {
            open = true;
            first = uint32_t(f->prim_vertices.size());
            u0 = v0 = bx0 = by0 = 1e9f, u1 = v1 = bx1 = by1 = -1e9f;
            own = self, over = false, bit = top, wide = all, fill = cover, full = false, low = less;
        }
        for (uint32_t i = 0; i < n; ++i) {
            if (flat) v[i].rgba = v[n - 1].rgba;
            over = over || v[i].rgba >> 24 > 0x80;
            if (!tme) continue;
            const float u = v[i].s / v[i].q * tw, t = v[i].t / v[i].q * th;
            u0 = std::min(u0, u), u1 = std::max(u1, u), v0 = std::min(v0, t), v1 = std::max(v1, t);
            own = own && std::fabs(u - v[i].x - 0.5f) < 0.6f && std::fabs(t - v[i].y - 0.5f) < 0.6f;
        }
        full = full || (all && y0 <= 1 && y1 >= 447);
        bx0 = std::min(bx0, x0), bx1 = std::max(bx1, x1 + 1), by0 = std::min(by0, y0), by1 = std::max(by1, y1 + 1);
        auto& out = f->prim_vertices;
        auto quad = [&](const PrimVertex& a, const PrimVertex& b, const PrimVertex& c, const PrimVertex& d) { out.insert(out.end(), {a, b, c, c, b, d}); };
        if (kind == 6) {                // two corners; depth, fog and colour are the second's
            for (int i = 0; i < 2; ++i) v[i].s /= v[i].q, v[i].t /= v[i].q, v[i].q = 1, v[i].z = v[1].z, v[i].fog = v[1].fog;
            PrimVertex b = v[0], c = v[0];
            b.x = v[1].x, b.s = v[1].s, c.y = v[1].y, c.t = v[1].t;
            quad(v[0], b, c, v[1]);
        } else if (n == 3) {
            if (smooth) for (PrimVertex& c : v) c.rgba = (c.rgba & 0xffffff) | 0x80000000u;
            out.insert(out.end(), v, v + 3);
            if (smooth) Smooth(v, quad);
        } else {                        // a point, or a line: one pixel wide, on the nearest one, halves go up
            PrimVertex a = v[0], b = v[n - 1];
            for (PrimVertex* const c : {&a, &b}) c->x -= 7.0f / 16.0f, c->y -= 7.0f / 16.0f;
            const bool flatter = std::fabs(b.x - a.x) >= std::fabs(b.y - a.y);
            if (flatter ? b.x < a.x : b.y < a.y) (flatter ? a.x : a.y) += 1, (flatter ? b.x : b.y) += 1;      // (its first pixel is drawn, its last one is not)
            const float along = n == 1 ? 1.0f : 0.0f;
            PrimVertex c[4] = {a, b, a, b};
            if (flatter) c[1].x += along, c[3].x += along, c[2].y += 1, c[3].y += 1;
            else c[2].x += 1, c[3].x += 1;
            quad(c[0], c[1], c[2], c[3]);
        }
    }

    void Transfer() override {
        Close();
        const uint64_t b = g->r[0x50], pos = g->r[0x51], reg = g->r[0x52];
        const uint32_t w = Bits(reg, 0, 12), h = Bits(reg, 32, 12), way = Bits(g->r[0x53], 0, 2);
        texels.clear();
        up = {};
        if (!w || !h) return;
        if (way == 0) {
            up.dbp = Bits(b, 32, 14), up.dbw = Bits(b, 48, 6), up.psm = Bits(b, 56, 6), up.w = w, up.h = h;
            up.xy = Bits(pos, 32, 11) | Bits(pos, 48, 11) << 16;
            const uint32_t bits = up.psm == 0x14 || up.psm == 0x24 || up.psm == 0x2c ? 4 : up.psm == 0x13 || up.psm == 0x1b ? 8 : (up.psm & 15) == 2 || (up.psm & 15) == 10 ? 16 : (up.psm & 15) == 1 ? 24 : 32;
            up.size = (w * h * bits + 7) / 8;
            texels.reserve(up.size);
        } else if (way == 2) {
            const uint32_t bw = Bits(b, 16, 6), to = Bits(b, 48, 6), psm = Bits(b, 24, 6);
            eg::Prim p = {};
            p.copy = true;
            p.source = BufferAt(Bits(b, 0, 14), bw), p.target = BufferAt(Bits(b, 32, 14), to);
            const int32_t r[6] = {int32_t(Bits(pos, 0, 11)), int32_t(Bits(pos, 16, 11)), int32_t(Bits(pos, 32, 11)), int32_t(Bits(pos, 48, 11)), int32_t(w), int32_t(h)};
            std::copy(r, r + 6, p.rect);
            if (psm > 1) return LogOnce(Format("a copy in format %u", psm)), drops::Count(drops::kCopyFormat, Format("format %u", psm).c_str()), Missing(int32_t(w * h));
            names::Buffer(p.target, Bits(b, 32, 14), to, Bits(b, 56, 6), {r[2], r[3], r[2] + r[4], r[3] + r[5]});
            named = -1;
            f->items.push_back({Item::kPrim, uint32_t(f->prims.size())});
            f->prims.push_back(std::move(p));
        }
    }
    void Texels(const uint8_t* data, uint32_t len) override {
        if (!up.size) return;
        texels.insert(texels.end(), data, data + std::min<size_t>(len, up.size - texels.size()));
        if (texels.size() < up.size) return;
        names::Upload(up, std::move(texels));
        texels = {};
        named = -1;
        if ((up.dbp == 112 * 32 || up.dbp == 224 * 32) && up.dbw == 8 && up.psm <= 1) Paint();
        up.size = 0;
    }
    /* An upload straight into one of the screens (the title, the snapshots): the buffer is to have it as well */
    void Paint() {
        const int32_t x = int32_t(up.xy & 0xffff), y = int32_t(up.xy >> 16);
        const names::Rect r = {x, y, std::min(x + int32_t(up.w), 512), std::min(y + int32_t(up.h), 448)};
        if (r.x0 >= r.x1 || r.y0 >= r.y1) return;
        eg::Prim p = Painted(up.dbp, up.dbw, up.psm, r);
        p.image = names::Look(*g_dev, p.s, r).image;
        p.full = r.x0 == 0 && r.y0 == 0 && r.x1 == 512 && r.y1 == 448;
        if (p.image) Paint(p, {r});
    }
} g_collector;

/* ---- Drawing ----------------------------------------------------------------------------------------- */

struct GpuDraw { int32_t mode[4], wrap[4], region[4], window[4]; float fogcol[4], pic[4]; };
enum How { kPlain, kProduct, kLerp, kUnder, kOver, kOverDest, kFactor, kMarked, kSync, kMark, kWhole, kFade, kRest };

constexpr VkBlendFactor Z = VK_BLEND_FACTOR_ZERO, O = VK_BLEND_FACTOR_ONE, SA = VK_BLEND_FACTOR_SRC_ALPHA, ISA = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
constexpr VkBlendFactor DA = VK_BLEND_FACTOR_DST_ALPHA, IDA = VK_BLEND_FACTOR_ONE_MINUS_DST_ALPHA, DC = VK_BLEND_FACTOR_DST_COLOR, SC = VK_BLEND_FACTOR_SRC_COLOR;
constexpr VkBlendOp ADD = VK_BLEND_OP_ADD, SUB = VK_BLEND_OP_SUBTRACT, RSUB = VK_BLEND_OP_REVERSE_SUBTRACT;

/* One draw of the card.  A GS prim is one, or some that share its pixels between them. */
struct Pass {
    uint32_t mask;                      /* RGBA that is written */
    bool zwrite;
    How how;
    VkBlendFactor sf, df;
    VkBlendOp op;
    int side;                           /* of the alpha test: 0 no test, 1 where it passes, 2 where it fails */
    bool dual = false;                  /* drawn with g_prog_dual */
};
struct Passes { Pass p[8]; int n = 0; void Add(const Pass& q) { if (n < 8 && (q.mask || q.zwrite)) p[n++] = q; } };

/* (A - B) * C + D; an alpha above 1.0 needs a draw of its own where the card's factors end at 1 */
void Blends(Passes& o, const Prim& p, Pass q) {
    const State& s = p.s;
    const uint32_t A = Bits(s.alpha, 0, 2), B = Bits(s.alpha, 2, 2), C = Bits(s.alpha, 4, 2), D = Bits(s.alpha, 6, 2), fix = Bits(s.alpha, 32, 8);
    q.how = kPlain, q.sf = O, q.df = Z, q.op = ADD;
    if (!Bits(s.prim, 6, 1) || !(q.mask & 7)) return o.Add(q);
    auto set = [&](How how, VkBlendFactor sf, VkBlendFactor df, VkBlendOp op) { q.how = how, q.sf = sf, q.df = df, q.op = op; o.Add(q); };
    if (A == B) return D == 0 ? o.Add(q) : D == 1 ? set(kPlain, Z, O, ADD) : set(kPlain, Z, Z, ADD);
    const bool dest = C == 1, over = C == 2 ? fix > 0x80 : C == 0 && p.over;
    const VkBlendFactor f = dest ? DA : SA, f1 = dest ? IDA : ISA;
    /* The blend's factor goes out as alpha: if that is not the pixel's own, its own goes out beside it (dual-source blending), or is
       written before, by itself.  (Not under kUnder, which leaves out the colour where the alpha is still written.) */
    auto factor = [&](VkBlendFactor sf, VkBlendFactor df, VkBlendOp op, How how = kPlain) {
        if ((C == 2 || s.fba) && (q.mask & 8) && g_prog_dual && !dest && !over) {
            auto second = [](VkBlendFactor x) { return x == SA ? VK_BLEND_FACTOR_SRC1_ALPHA : x == ISA ? VK_BLEND_FACTOR_ONE_MINUS_SRC1_ALPHA : x; };
            q.dual = true;
            return set(how != kPlain ? how : kLerp, second(sf), second(df), op);
        }
        if ((C == 2 || s.fba) && (q.mask & 8)) {
            Pass a = q;
            a.mask = 8, a.zwrite = false;
            o.Add(a);
            q.mask &= 7;
        }
        set(how != kPlain ? how : dest ? kPlain : over ? kUnder : kLerp, sf, df, op);
    };
    const uint32_t what = A << 4 | B << 2 | D;
    if (p.full && !Bits(s.prim, 4, 1) && !dest && (what == (1 << 4 | 2 << 2 | 2) || what == (2 << 4 | 1 << 2 | 1))) return set(kFade, O, Z, ADD);
    switch (what) {
    case 0 << 4 | 1 << 2 | 1:
        if (over) {
            Pass a = q;
            a.how = kOver, a.sf = O, a.df = SA, a.op = SUB, a.mask &= 7;
            o.Add(a);
            if (C == 2) return;
        }
        return factor(f, f1, ADD);
    case 0 << 4 | 1 << 2 | 2: return factor(f, f, SUB);
    case 0 << 4 | 2 << 2 | 1: return dest ? set(kPlain, DA, O, ADD) : set(kProduct, O, O, ADD);
    case 0 << 4 | 2 << 2 | 2: return dest ? set(kPlain, DA, Z, ADD) : set(kProduct, O, Z, ADD);
    case 1 << 4 | 0 << 2 | 0: return factor(f1, f, ADD, dest ? kPlain : kRest);
    case 1 << 4 | 0 << 2 | 2: return factor(f, f, RSUB);
    case 1 << 4 | 2 << 2 | 0: return factor(O, f, ADD, kWhole);
    case 1 << 4 | 2 << 2 | 1: return dest ? set(kPlain, Z, O, ADD) : set(kFactor, DC, O, ADD);
    case 1 << 4 | 2 << 2 | 2:
        if (over) {
            Pass a = q;
            a.how = kOverDest, a.sf = DC, a.df = O, a.op = ADD, a.mask &= 7;
            o.Add(a);
            if (C == 2) return;
        }
        return factor(Z, f, ADD);
    case 2 << 4 | 0 << 2 | 1: return dest ? set(kPlain, DA, O, RSUB) : set(kProduct, O, O, RSUB);
    case 2 << 4 | 1 << 2 | 1: return factor(Z, f1, ADD);
    }
    LogOnce(Format("no blend for A%u B%u C%u D%u", A, B, C, D));
    o.Add(q);
}

/* The alpha test, with what is still written where it fails */
Passes Split(const Prim& p) {
    const State& s = p.s;
    const uint32_t no = Bits(s.frame, 32, 32), atst = Bits(s.test, 1, 3), fail = Bits(s.test, 12, 2);
    const uint32_t mask = ((no & 0xff) != 0xff ? 1 : 0) | ((no >> 8 & 0xff) != 0xff ? 2 : 0) | ((no >> 16 & 0xff) != 0xff ? 4 : 0) | (no >> 31 ? 0 : 8);
    const bool z = Bits(s.test, 16, 1) && !Bits(s.zbuf, 32, 1);
    const Pass all = {mask, z, kPlain, O, Z, ADD, 0};
    const Pass failed = {fail == 1 ? mask : fail == 3 ? mask & 7 : 0, z && fail == 2, kPlain, O, Z, ADD, 2};
    Passes o;
    if (!Bits(s.test, 0, 1) || atst == 1 || (failed.mask == all.mask && failed.zwrite == all.zwrite)) {
        Blends(o, p, all);
    } else {
        Pass q = all;
        q.side = 1;
        if (atst != 0) Blends(o, p, q);
        q = failed;
        q.side = atst == 0 ? 0 : 2;
        Blends(o, p, q);
    }
    if ((no & 0x7fffffff) == 0x7fffffff)
        for (int i = 0; i < o.n; ++i) if (o.p[i].how == kPlain) o.p[i].how = kMark;
    return o;
}

/* The game darkens where a shadow's volume has left its mark in the alpha: it reads the picture's own pixels, takes those whose alpha
   is just that of a mark, and leaves an alpha without it, so that no pixel is darkened twice.  Here the mark is a bit of the stencil. */
bool Marked(const Prim& p, uint32_t first_rgba) {
    const State& s = p.s;
    const uint32_t aref = Bits(s.test, 4, 8);
    return p.own && p.source == p.target && Bits(s.test, 0, 1) && Bits(s.test, 1, 3) == 4 && aref && aref < 0x80 && Bits(s.test, 12, 2) == 0 && Bits(s.tex0, 34, 3) == 1 &&
           first_rgba >> 24 == aref && Bits(s.prim, 6, 1) && Bits(s.alpha, 0, 8) == 0x64;
}

struct Built { uint32_t first; Passes passes; bool marked, inside; };      // inside: kept to 4:3 (over a film)
std::vector<Built> g_built;
std::vector<GpuDraw> g_gpu;
std::vector<PrimVertex> g_v;
uint32_t g_quad, g_sync;                /* a quad over everything, and its draw */

/* (no room on the card: the targets kept for reuse are let go and it is asked once more; then it is false, and Sized's picture is not
   made, room::NoPicture) */
bool Made(Vulkan::ImageHandle& img, uint32_t w, uint32_t h, VkFormat format, VkImageUsageFlags usage) {
    if (img && img->get_width() == w && img->get_height() == h && img->get_format() == format) return true;
    auto ci = Vulkan::ImageCreateInfo::render_target(w, h, format);
    ci.usage |= usage;
    ci.initial_layout = VK_IMAGE_LAYOUT_GENERAL;
    ci.layout = Vulkan::ImageLayout::General;
    ci.misc |= Vulkan::IMAGE_MISC_FORCE_NO_DEDICATED_BIT;     // (made during play: memory of its own took up to 55 ms now and then, eg_picture.cpp Finish)
    auto made = g_dev->create_image(ci);
    if (!made) img.reset(), picture::LetGo(), made = g_dev->create_image(ci);
    if (!made) return room::Failed(), false;
    img = std::move(made);
    return true;
}
void Sized(Vulkan::ImageHandle& img, uint32_t w, uint32_t h, VkFormat format, VkImageUsageFlags usage) {
    if (!Made(img, w, h, format, usage)) throw room::NoPicture{};
}
bool Screen(const Buffer& b) { return b.bw == 8; }
uint32_t Width(const Stage& st, const Buffer& b) { return Screen(b) ? st.w : uint32_t(std::ceil(float(std::max(1u, b.bw) * 64) * st.sx)); }
uint32_t Height(const Stage& st, const Buffer& b) { return Screen(b) ? st.h : uint32_t(std::ceil(512.0f * st.sy)); }

float Off(const Stage& st, const Buffer& b) { return Screen(b) ? (st.wide - 512.0f) / 2.0f : 0.0f; }
bool Fits(const Stage& st, const Buffer& b) {
    return b.img && b.img->get_width() == Width(st, b) && b.img->get_height() == Height(st, b) && b.img->get_format() == st.plan->format;
}

/* A screen of a picture another width in the GS's (eg_scene.cpp Narrow: one of the 4:3 frame alone) gets what both have, in its place,
   and black beside it; stretched, the frame would be seen out of shape for as long as nothing is drawn over it */
void Reframe(const Stage& st, const Vulkan::Image& to, const Vulkan::Image& from, float was) {
    const auto wait = [&] { st.cmd->barrier(VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_WRITE_BIT, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,
                                            VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT); };
    const float both = std::min(was, st.wide), fx = float(from.get_width()) / was, tx = float(to.get_width()) / st.wide;
    wait();
    if (st.wide > was) st.cmd->clear_image(to, {}), wait();
    st.cmd->blit_image(to, from, {int32_t(std::lround((st.wide - both) / 2.0f * tx)), 0, 0}, {int32_t(std::lround(both * tx)), int32_t(to.get_height()), 1},
                       {int32_t(std::lround((was - both) / 2.0f * fx)), 0, 0}, {int32_t(std::lround(both * fx)), int32_t(from.get_height()), 1}, 0, 0);
    wait();
}

/* It gets this phase's size, with what is in it (no pass is open) */
void Ready(const Stage& st, Buffer& b) {
    b.off = Off(st, b);
    if (Fits(st, b)) return;
    if (st.late && b.own) {
        std::swap(b.img, b.own);
        picture::Give(std::move(b.own));
        if (Fits(st, b)) return;
    }
    auto img = picture::Take(Width(st, b), Height(st, b), st.plan->format);
    if (!img) picture::LetGo(), img = picture::Take(Width(st, b), Height(st, b), st.plan->format);
    if (!img && b.img) return;                  // (no room: it stays as large as it was for this picture, drawn into in part)
    if (!img) throw room::NoPicture{};
    // (a screen is of the window's shape, whatever its size: how wide it was in the GS's is told by that)
    const float was = !b.img || !Screen(b) ? st.wide : st.wide * float(b.img->get_width()) * float(img->get_height()) / (float(b.img->get_height()) * float(img->get_width()));
    if (b.img && !b.fresh && std::fabs(was - st.wide) > 8.0f) Reframe(st, *img, *b.img, was);
    else if (b.img && !b.fresh) picture::Convert(*st.cmd, *img, *b.img, st.late && Screen(b), false);
    else b.fresh = true;
    /* A picture that is held through a fade is read by every step's scene.  Brought to the scene's size and back each time, it would be
       sharpened and graded once more by each step, and blurred by the two scalings: ev2561 came out in yellow and blue */
    if (!st.late && !b.fresh && !b.own) b.own = std::move(b.img);
    else picture::Give(std::move(b.img));
    b.img = std::move(img);
}
/* It is drawn into: what it was is gone */
void Drawn(Buffer& b) {
    if (b.own) picture::Give(std::move(b.own)), b.own.reset();
}
void Blank(const Stage& st, Buffer& b) {
    st.cmd->clear_image(*b.img, {});
    st.cmd->barrier(VK_PIPELINE_STAGE_2_CLEAR_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT);
    b.fresh = false;
}

template <class T> Vulkan::BufferHandle Memory(const std::vector<T>& v, VkBufferUsageFlags usage) {
    Vulkan::BufferCreateInfo bi = {};
    bi.domain = xsgmem::StreamDomain(*g_dev);
    bi.size = std::max<VkDeviceSize>(v.size() * sizeof(T), 256);
    bi.usage = usage;
    auto b = g_dev->create_buffer(bi);
    void* const p = b ? g_dev->map_host_buffer(*b, Vulkan::MEMORY_ACCESS_WRITE_BIT) : nullptr;
    if (!p) return {};
    if (!v.empty()) std::memcpy(p, v.data(), v.size() * sizeof(T));
    g_dev->unmap_host_buffer(*b, Vulkan::MEMORY_ACCESS_WRITE_BIT);
    return b;
}

GpuDraw Describe(const Stage& st, const Prim& p) {
    const State& s = p.s;
    const bool tme = Bits(s.prim, 4, 1) && (p.image || p.source >= 0);
    GpuDraw g = {};
    g.mode[0] = int32_t(Bits(s.tex0, 35, 2) | Bits(s.tex0, 34, 1) << 2 | uint32_t(tme) << 3 | Bits(s.prim, 5, 1) << 4 | Bits(s.tex1, 5, 1) << 5 | uint32_t(s.fba) << 8 | uint32_t(p.low) << 9);
    g.mode[1] = int32_t(Bits(s.test, 1, 3)), g.mode[2] = int32_t(Bits(s.test, 4, 8));
    g.wrap[0] = int32_t(Bits(s.clamp, 0, 2)), g.wrap[1] = int32_t(Bits(s.clamp, 2, 2));
    g.wrap[2] = 1 << std::min(10u, Bits(s.tex0, 26, 4)), g.wrap[3] = 1 << std::min(10u, Bits(s.tex0, 30, 4));
    for (uint32_t k = 0; k < 4; ++k) g.region[k] = int32_t(Bits(s.clamp, 4 + 10 * k, 10));
    for (uint32_t k = 0; k < 3; ++k) g.fogcol[k] = float(Bits(s.fogcol, 8 * k, 8));
    g.fogcol[3] = Bits(s.alpha, 4, 2) == 2 ? float(Bits(s.alpha, 32, 8)) : -1.0f;
    if (p.image) g.window[0] = p.image->x, g.window[1] = p.image->y;
    if (p.source < 0) return g;
    g.mode[0] |= 64 | (Bits(s.tex0, 20, 6) == 1 ? 128 : 0);
    ReadBuffer(st, p.source, s, g.window, g.pic);
    g.pic[3] = g_buffers[size_t(p.target)].off;
    return g;
}

/* The state every draw of ours begins with, after a pass was begun or parts were drawn */
void Common(Stage& st) {
    st.cmd->set_opaque_state();
    st.cmd->set_program(g_prog);
    g_on_dual = false;
    st.cmd->set_cull_mode(VK_CULL_MODE_NONE);
    st.cmd->set_primitive_topology(VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST);
    st.cmd->set_storage_buffer(0, 0, *g_draws);
    st.cmd->set_vertex_binding(0, *g_vertices, 0, sizeof(PrimVertex));
    st.cmd->set_vertex_attrib(0, 0, VK_FORMAT_R32G32B32A32_SFLOAT, 0);
    st.cmd->set_vertex_attrib(1, 0, VK_FORMAT_R32G32B32_SFLOAT, offsetof(PrimVertex, s));
    st.cmd->set_vertex_attrib(2, 0, VK_FORMAT_R8G8B8A8_UINT, offsetof(PrimVertex, rgba));
    const Buffer& b = g_buffers[size_t(st.target)];
    // (the GS samples a pixel at its corner)
    const float target[4] = {-b.off - 0.5f / st.sx, -0.5f / st.sy, st.sx / float(b.img->get_width()), st.sy / float(b.img->get_height())};
    st.cmd->push_constants(target, 0, sizeof target);
}
Depth& DepthOf(const Stage& st) { return g_depths[st.late][!Screen(g_buffers[size_t(st.target)])]; }

void CopyWhole(Stage& st, const Vulkan::Image& from) {
    st.Leave();
    /* (from the targets kept for reuse, and back to them at the picture's end, EndBuffers: kept for good it was 66 MB at 200 % and 1080p) */
    auto& to = g_scratch[st.late];
    if (to && (to->get_width() != from.get_width() || to->get_height() != from.get_height() || to->get_format() != from.get_format())) picture::Give(std::move(to));
    if (!to) to = picture::Take(from.get_width(), from.get_height(), from.get_format());
    if (!to) picture::LetGo(), to = picture::Take(from.get_width(), from.get_height(), from.get_format());
    if (!to) throw room::NoPicture{};
    st.cmd->copy_image(*to, from);
    st.cmd->barrier(VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT);
}

/* The top bit of the buffer's alpha into the stencil */
void Sync(Stage& st) {
    Depth& z = DepthOf(st);
    if (z.alpha == st.target) return;
    const int32_t target = st.target;
    CopyWhole(st, *g_buffers[size_t(target)].img);
    st.Use(target, Stage::kPrims);
    Common(st);
    st.cmd->set_depth_test(false, false);
    st.cmd->set_color_write_mask(0);
    st.cmd->set_stencil_test(true);
    st.cmd->set_stencil_ops(VK_COMPARE_OP_ALWAYS, VK_STENCIL_OP_REPLACE, VK_STENCIL_OP_KEEP, VK_STENCIL_OP_KEEP);
    st.cmd->set_texture(0, 1, g_scratch[st.late]->get_view(), Vulkan::StockSampler::NearestClamp);
    for (uint32_t k = 0; k < 2; ++k) {
        st.cmd->set_stencil_reference(0x80, 0x80, k ? 0x80 : 0);
        st.cmd->draw(6, 1, g_quad, g_sync + k);
    }
    z.alpha = target;
}

/* A sprite 1:1 with its image, both ways (Prim::low 3): the GS's bilinear filter samples it where it gives the texels alone, at their
   middles or a sixteenth past them (eg_prim.frag: 9/16 are 8/16 there) */
bool OnTexels(const Prim& p, const PrimVertex& v) {
    auto on = [](float u) { const float a = u + 1.0f / 256.0f - 0.5f; return std::floor((a - std::floor(a)) * 16.0f) <= 1.0f; };
    return on(v.s * float(1u << std::min(10u, Bits(p.s.tex0, 26, 4))) + std::ceil(v.x) - v.x) &&
           on(v.t * float(1u << std::min(10u, Bits(p.s.tex0, 30, 4))) + std::ceil(v.y) - v.y);
}

}  // namespace

Sink* Prims(Frame& f, Regs& g) {
    g_collector.f = &f, g_collector.g = &g;
    return &g_collector;
}
void EndPrims(Frame& f, const State* part) {
    g_collector.f = &f;
    g_collector.Close();
    if (part) g_collector.NameBuffer(BufferOf(part->frame), *part, {int32_t(Bits(part->scissor, 0, 11)), int32_t(Bits(part->scissor, 32, 11)), int32_t(Bits(part->scissor, 16, 11)) + 1,
                                                                    int32_t(Bits(part->scissor, 48, 11)) + 1});
}

bool Stage::Use(uint64_t frame, Who by) { return Use(BufferOf(frame), by); }
bool Stage::Use(int32_t buffer, Who by) {
    if (buffer == target) {
        const bool other = who != by;
        who = by;
        return other;
    }
    Leave();
    Buffer& b = g_buffers[size_t(buffer)];
    Ready(*this, b);                            // (before target is set: what finds no room leaves no pass open, room::NoPicture)
    Drawn(b);
    target = buffer, who = by;
    Depth& z = DepthOf(*this);
    if (!z.img || z.img->get_width() != b.img->get_width() || z.img->get_height() != b.img->get_height()) try {
        Sized(z.img, b.img->get_width(), b.img->get_height(), VK_FORMAT_D32_SFLOAT_S8_UINT, 0), z.fresh = true, z.alpha = -1;
    } catch (const room::NoPicture&) {
        target = -1, who = kNobody;
        throw;
    }
    Vulkan::RenderPassInfo rp;
    rp.num_color_attachments = 1;
    rp.color_attachments[0] = &b.img->get_view();
    rp.depth_stencil = &z.img->get_view();
    rp.store_attachments = 1;
    (b.fresh ? rp.clear_attachments : rp.load_attachments) = 1;
    rp.op_flags = Vulkan::RENDER_PASS_OP_STORE_DEPTH_STENCIL_BIT | (z.fresh ? Vulkan::RENDER_PASS_OP_CLEAR_DEPTH_STENCIL_BIT : Vulkan::RENDER_PASS_OP_LOAD_DEPTH_STENCIL_BIT);
    rp.clear_depth_stencil = {0.0f, 0};
    b.fresh = z.fresh = false;
    cmd->begin_render_pass(rp);
    return true;
}
void Stage::Leave() {
    if (target < 0) return;
    cmd->end_render_pass();
    cmd->barrier(VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_WRITE_BIT, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT);
    target = -1, who = kNobody;
}

void Stage::Read(int32_t buffer) {
    Buffer& b = g_buffers[size_t(buffer)];
    if (Fits(*this, b) && !b.fresh) return;
    Leave();
    Ready(*this, b);
    if (b.fresh) Blank(*this, b);
}
void Stage::Phase(bool after) {
    late = after;
    w = after ? plan->w : plan->sw, h = after ? plan->h : plan->sh;
    wide = plan->wide, sx = float(w) / wide, sy = float(h) / 448.0f;
}
int32_t ShownBuffer(const Frame& f, size_t end) {
    int32_t last = -1;
    for (size_t i = 0; i < end; ++i) {
        const Item& t = f.items[i];
        const int32_t b = t.kind == Item::kPart ? BufferOf(f.parts[t.index].regs.Of(0).frame) : f.prims[t.index].copy ? -1 : f.prims[t.index].target;
        if (b >= 0 && (g_buffers[size_t(b)].bp == 112 * 32 || g_buffers[size_t(b)].bp == 224 * 32)) last = b;
    }
    return last;
}
bool Beside(const Frame& f) {
    for (const Item& t : f.items) {
        if (t.kind == Item::kPart) {
            if (Screen(g_buffers[size_t(BufferOf(f.parts[t.index].regs.Of(0).frame))])) return true;
            continue;
        }
        const Prim& p = f.prims[t.index];
        if (p.target < 0 || !Screen(g_buffers[size_t(p.target)])) continue;
        if (p.copy) {
            if (p.rect[2] < 0 || p.rect[2] + p.rect[4] > 512) return true;
            continue;
        }
        // (over the whole width: a clear in black, or a fade, is what the window's bars do as well)
        if (p.wide && !p.image && (Bits(p.s.prim, 4, 1) || (!Bits(p.s.prim, 6, 1) && f.prim_vertices[p.first].rgba & 0xffffff))) return true;
        if (p.wide) continue;
        for (uint32_t k = p.first; k < p.first + p.n; ++k)
            if (f.prim_vertices[k].x < -0.5f || f.prim_vertices[k].x > 512.5f) return true;
    }
    return false;
}
bool OnlyOver(const Frame& f) {
    for (const Item& t : f.items) {
        if (t.kind == Item::kPart) return false;
        const Prim& p = f.prims[t.index];
        if (p.target < 0 || !Screen(g_buffers[size_t(p.target)])) continue;
        if (p.copy || !p.wide || p.image || p.source >= 0 || Bits(p.s.prim, 4, 1)) return false;
    }
    return true;
}
void EndScene(Stage& st, const Frame& f, size_t end) {
    st.Leave();
    picture::SceneEnded(*st.cmd);
    st.Phase(true);
    for (Depth& z : g_depths[1]) z.fresh = true, z.alpha = -1;
    const int32_t shown = ShownBuffer(f, end);
    if (shown < 0) return;
    Buffer& b = g_buffers[size_t(shown)];
    if (!b.img || b.fresh || (Fits(st, b) && !st.plan->smooth && !st.plan->glow)) return;
    auto img = picture::Take(st.w, st.h, st.plan->format);
    if (!img) return;                           // (no room: what the scene drew is shown at the size it was drawn)
    picture::Convert(*st.cmd, *img, *b.img, true, st.plan->smooth, st.plan->glow);
    picture::Give(std::move(b.img));
    b.img = std::move(img);
}
void Settle(Stage& st) {
    st.Leave();
    for (Buffer& b : g_buffers) {
        if (!b.img || Fits(st, b)) continue;
        if (b.fresh) picture::Give(std::move(b.img)), b.img.reset();
        else Ready(st, b);
    }
}

void InitPrims(Vulkan::Device& dev) {
    g_dev = &dev;
    Vulkan::ResourceLayout vl, fl;
    vl.input_mask = 7;
    vl.output_mask = 15;
    vl.push_constant_size = 16;
    fl.input_mask = 15;
    fl.output_mask = 1;
    fl.push_constant_size = 40;
    fl.sets[0].storage_buffer_mask = 1;
    fl.sets[0].sampled_image_mask = 2 | 4 | 8;
    for (int i = 0; i < 4; ++i) fl.sets[0].meta[i].array_size = 1;
    Vulkan::Shader* const vert = dev.request_shader(kVert, sizeof kVert, &vl);
    g_prog = dev.request_program(vert, dev.request_shader(kFrag, sizeof kFrag, &fl));
    g_prog_dual = dev.get_device_features().enabled_features.dualSrcBlend ? dev.request_program(vert, dev.request_shader(kDualFrag, sizeof kDualFrag, &fl)) : nullptr;
    g_fixed.Enable(FixedState::Can(dev));
    warm::Name(g_prog, "eg.prim");
    if (g_prog_dual) warm::Name(g_prog_dual, "eg.prim_dual");
    const uint32_t none = 0;
    const Vulkan::ImageInitialData init = {&none, 0, 0};
    g_none = dev.create_image(Vulkan::ImageCreateInfo::immutable_2d_image(1, 1, VK_FORMAT_R8G8B8A8_UNORM), &init);
}

/* Soft particles, an addition of ours (eg_prim.frag Soft): a sprite of the world's with a texture of the game's, laid over what is there
   (added, or mixed by its alpha) and leaving the depth alone, fades where it comes near an opaque surface behind it */
bool Softens(const Prim& p, const Pass& q) {
    if (!g_soft || !p.image || p.copy || p.own || !Bits(p.s.test, 16, 1) || Bits(p.s.test, 17, 2) < 2 || q.zwrite || q.side == 2) return false;
    const bool mixed = q.how == kLerp && q.op == ADD && (q.sf == SA || q.sf == VK_BLEND_FACTOR_SRC1_ALPHA) && (q.df == ISA || q.df == VK_BLEND_FACTOR_ONE_MINUS_SRC1_ALPHA);
    return mixed || (q.how == kProduct && q.sf == O && q.df == O && q.op == ADD);
}

/* A soft one's smallest sprite or triangle, its width and height in sixteenths of the GS's pixels (eg_prim.frag Soft: how far it fades) */
void Smallest(const Prim& p, int32_t wh[2]) {
    const uint32_t kind = Bits(p.s.prim, 0, 3), each = kind == 6 ? 6 : kind - 3u < 3u ? 3 : 0;      // (points and lines: not at all)
    float w = 1e9f, h = 1e9f;
    for (uint32_t i = 0; each && i + each <= p.n; i += each) {
        float x0 = 1e9f, x1 = -1e9f, y0 = 1e9f, y1 = -1e9f;
        for (uint32_t k = 0; k < each; ++k) {
            const PrimVertex& v = g_v[p.first + i + k];
            x0 = std::min(x0, v.x), x1 = std::max(x1, v.x), y0 = std::min(y0, v.y), y1 = std::max(y1, v.y);
        }
        w = std::min(w, x1 - x0), h = std::min(h, y1 - y0);
    }
    wh[0] = w < 1e9f ? int32_t(w * 16.0f) : 0, wh[1] = h < 1e9f ? int32_t(h * 16.0f) : 0;
}

bool BeginPrims(Stage& st, const Frame& f) {
    names::Picture();
    g_soft = xsgcfg::GetInt("renderer.soft_particles") != 0;
    WantSides(32, g_soft);
    for (Buffer& b : g_buffers) b.off = Off(st, b);
    g_built.clear(), g_gpu.clear();
    g_v = f.prim_vertices;
    const bool late = st.late;
    const float soft = flash::Strength();
    int32_t filmed = -1;                         // the screen a film's picture lies over, so far in this frame
    for (const Prim& p : f.prims) {
        if (!late && !st.plan->exact) st.Phase(size_t(&p - f.prims.data()) >= st.late_prim);
        if (!st.plan->exact && picture::Unblurred(p, &g_v[p.first])) { g_built.push_back({uint32_t(g_gpu.size()), {}, false, false}); continue; }
        if (soft < 1.0f && p.target >= 0 && Screen(g_buffers[size_t(p.target)])) flash::Soften(p, &g_v[p.first], soft);
        /* A sprite 1:1 with an image, at half pixels and sampled nearest (a film: -0.5 to 511.5): the GS fills the pixels from the edge's
           next whole one on, each with one texel.  Ours would lose the last half pixel, and read the next texel in the right half of each;
           at whole pixels both come out as the GS's.  (A buffer is read at our pixels already)  So too with the bilinear filter where
           its samples fall on the texels (a film after its first pictures): the GS shows the texels as they are, and ours, left at half
           pixels, lost our last column and row of it to what was there before */
        const bool texels = p.low && p.image && p.source < 0 && (!Bits(p.s.tex1, 5, 1) || (p.low == 3 && OnTexels(p, g_v[p.first])));
        if (texels) {
            const float tw = float(1u << std::min(10u, Bits(p.s.tex0, 26, 4))), th = float(1u << std::min(10u, Bits(p.s.tex0, 30, 4)));
            for (uint32_t i = 0; i < p.n; ++i) {
                PrimVertex& v = g_v[p.first + i];
                if (p.low & 1) v.s = std::floor(v.s * tw + std::ceil(v.x) - v.x + 1.0f / 256.0f) / tw, v.x = std::ceil(v.x);
                if (p.low & 2) v.t = std::floor(v.t * th + std::ceil(v.y) - v.y + 1.0f / 256.0f) / th, v.y = std::ceil(v.y);
            }
        }
        if (p.wide && !p.image) {               // over the whole width: over ours as well
            /* (to our edges at least: a clear that ends at 511 or 447 left our last column or row, beside 4:3 where the room has
               nothing, with what an older picture had there, and ev2042's alarm added up to full red on it.  At 4:3 as the GS has it) */
            const float off = (st.wide - 512.0f) / 2.0f;
            const bool edges = st.wide > 512.0f;
            for (uint32_t i = 0; i < p.n; i += 6) {
                PrimVertex* const v = &g_v[p.first + i];
                const float ds = (v[1].s - v[0].s) / (v[1].x - v[0].x);
                for (int k = 0; k < 6; ++k) {
                    const float x = !edges ? v[k].x : v[k].x < 256.0f ? std::min(v[k].x, 0.0f) : std::max(v[k].x, 512.0f);
                    const float by = x - v[k].x + (v[k].x < 256.0f ? -off : off);
                    v[k].x += by, v[k].s += by * ds;
                    if (edges && p.source < 0 && v[k].y >= 447.0f && v[k].y < 448.0f) v[k].y = 448.0f;
                    if (edges && p.source < 0 && v[k].y > 0.0f && v[k].y <= 1.0f) v[k].y = 0.0f;
                }
            }
        }
        /* A picture over all of 4:3 that repeats its texture but shows it once, whole (ev2561's flashbacks, a film on two triangles
           laid over the beach): there is no more of it, so it goes on beside 4:3 with the texels of its edge, darkening into black */
        bool dark = false;
        if (p.fill && !p.image->flat && !Bits(p.s.clamp, 0, 4) && p.target >= 0 && Screen(g_buffers[size_t(p.target)]) && st.wide > 512.0f) {
            dark = true;
            for (uint32_t i = 0; i < p.n && dark; ++i) {
                const PrimVertex& v = g_v[p.first + i];
                dark = v.s / v.q > -0.01f && v.s / v.q < 1.01f && v.t / v.q > -0.01f && v.t / v.q < 1.01f;
            }
        }
        /* A film's picture laid unblended over all of 4:3 hides all that is there at 4:3; beside it the scene drawn before it went on
           (ev2072's films over the cockpit, the game drawing on under them).  So it goes over our width as well, black beside 4:3 */
        const bool film = p.full && p.image && p.image->w * p.image->h > 256 * 256 && Bits(p.s.prim, 4, 1) && !Bits(p.s.prim, 6, 1) && p.target >= 0 &&
                          Screen(g_buffers[size_t(p.target)]) && st.wide > 512.0f;
        dark = dark || film;
        /* What the game lays over it afterwards stays at 4:3, where the PS2 showed it: the cockpit's glows reached past 4:3 (ev2072 at
           21:9).  A pass of one colour over the whole width (a fade) goes on over ours */
        const bool inside = filmed >= 0 && filmed == p.target && !film && !(p.wide && !p.image && p.source < 0);
        if (film) filmed = p.target;
        if (((p.fill && !p.image->flat && (Bits(p.s.clamp, 0, 2) - 1u < 2u || dark)) || film) && p.target >= 0 && Screen(g_buffers[size_t(p.target)]) &&
            st.wide > 512.0f) {
            /* An effect over all of 4:3 and a little past it (a flash in the fights, 632 pixels wide): its corners beside 4:3 go out
               to our edge, its texture on along the same line, so that the clamp gives the texels of its edge there.  The middle stays. */
            const float off = (st.wide - 512.0f) / 2.0f + (dark ? 16.0f : 0.0f);      // a tilted picture's corners a little past ours
            for (uint32_t i = 0; i + 3 <= p.n; i += 3) {
                PrimVertex* const v = &g_v[p.first + i];
                const float d = (v[1].x - v[0].x) * (v[2].y - v[0].y) - (v[2].x - v[0].x) * (v[1].y - v[0].y);
                if (d == 0) continue;
                auto along = [&](float a0, float a1, float a2) { return ((a1 - a0) * (v[2].y - v[0].y) - (a2 - a0) * (v[1].y - v[0].y)) / d; };
                const float ds = along(v[0].s / v[0].q, v[1].s / v[1].q, v[2].s / v[2].q), dt = along(v[0].t / v[0].q, v[1].t / v[1].q, v[2].t / v[2].q);
                for (int k = 0; k < 3; ++k) {
                    // the corners of a picture shown whole may lie inside 4:3 (ev2420's memory, tilted): all go out to their side
                    const float by = v[k].x < (dark ? 256.0f : 0.0f) ? -off : v[k].x > (dark ? 256.0f : 512.0f) ? off : 0.0f;
                    v[k].x += by, v[k].s += by * ds * v[k].q, v[k].t += by * dt * v[k].q;
                }
            }
        } else if (p.fill && p.image->flat && p.target >= 0 && Screen(g_buffers[size_t(p.target)]) && st.wide > 512.0f) {
            // a flat fill past all of 4:3 (ev2042's alarm): as far past ours, stretched, which leaves the middle as it was
            float half = 1e9f;
            for (uint32_t i = 0; i < p.n; ++i) half = std::min(half, std::fabs(g_v[p.first + i].x - 256.0f));
            const float k = (st.wide / 2.0f - 256.0f + half) / half;
            for (uint32_t i = 0; i < p.n; ++i) g_v[p.first + i].x = 256.0f + (g_v[p.first + i].x - 256.0f) * k;
        }
        if (p.source >= 0 && !p.image && p.n > 6 && Bits(p.s.prim, 0, 3) - 3u < 3u && p.target >= 0 && Screen(g_buffers[size_t(p.target)]) &&
            Screen(g_buffers[size_t(p.source)]) && st.wide > 512.0f) {
            /* Triangles over all of 4:3 that read a screen (the swirl into a fight): widened about the middle, their texture with them,
               so that they take the sides of the picture along as the middle */
            float x0 = 1e9f, x1 = -1e9f, y0 = 1e9f, y1 = -1e9f;
            for (uint32_t i = 0; i < p.n; ++i) {
                const PrimVertex& v = g_v[p.first + i];
                x0 = std::min(x0, v.x), x1 = std::max(x1, v.x), y0 = std::min(y0, v.y), y1 = std::max(y1, v.y);
            }
            if (x0 <= 1.0f && x1 >= 511.0f && y0 <= 1.0f && y1 >= 447.0f) {
                const float k = st.wide / 512.0f, mid = 256.0f / float(1u << std::min(10u, Bits(p.s.tex0, 26, 4)));
                for (uint32_t i = 0; i < p.n; ++i) {
                    PrimVertex& v = g_v[p.first + i];
                    v.x = 256.0f + (v.x - 256.0f) * k, v.s = (mid + (v.s / v.q - mid) * k) * v.q;
                }
            }
        }
        Built b = {uint32_t(g_gpu.size()), {}, false, inside};
        if (!p.copy) {
            GpuDraw g = Describe(st, p);
            if (texels) g.mode[0] &= ~32;       // nearest
            if (dark) {
                const float left = g_buffers[size_t(p.target)].off * st.sx;
                g.mode[0] |= 4096, g.wrap[0] = g.wrap[1] = 1;
                g.pic[0] = left, g.pic[1] = left + 512.0f * st.sx, g.pic[2] = film ? 0.5f : 48.0f * st.sx;
            }
            if (texels && p.full && p.image->w * p.image->h > 256 * 256 && (st.sx > 1.0f || st.sy > 1.0f)) {
                /* A film's picture over all of it, enlarged sharp (eg_prim.frag Sharp): its taps clamped to the texels the sprite shows,
                   as past them the texture has what is not the film's (a line at its top and bottom) */
                const PrimVertex* const v = &g_v[p.first];
                float u0 = 1e9f, u1 = -1e9f, t0 = 1e9f, t1 = -1e9f;
                for (uint32_t i = 0; i < p.n; ++i)
                    u0 = std::min(u0, v[i].s), u1 = std::max(u1, v[i].s), t0 = std::min(t0, v[i].t), t1 = std::max(t1, v[i].t);
                u0 = std::max(u0, 0.0f), u1 = std::min(u1, 1.0f), t0 = std::max(t0, 0.0f), t1 = std::min(t1, 1.0f);     // (widened above: black there)
                g.mode[0] |= 2048, g.wrap[0] = g.wrap[1] = 2;
                g.region[0] = int32_t(u0 * float(g.wrap[2]) + 0.5f), g.region[1] = std::max(g.region[0], int32_t(u1 * float(g.wrap[2]) + 0.5f) - 1);
                g.region[2] = int32_t(t0 * float(g.wrap[3]) + 0.5f), g.region[3] = std::max(g.region[2], int32_t(t1 * float(g.wrap[3]) + 0.5f) - 1);
            }
            b.marked = Marked(p, g_v[p.first].rgba);
            if (b.marked) b.passes.Add({15, false, kMarked, Z, SC, ADD, 0});
            else b.passes = Split(p);
            for (int i = 0; i < b.passes.n; ++i) {
                g_gpu.push_back(g);
                g_gpu.back().mode[3] = b.passes.p[i].how << 4 | (b.passes.p[i].op == RSUB || (b.passes.p[i].how == kFade && Bits(p.s.alpha, 0, 2) == 2) ? 4 : 0) | b.passes.p[i].side;
                if (Softens(p, b.passes.p[i])) g_gpu.back().mode[0] |= 8192, Smallest(p, &g_gpu.back().window[2]);
            }
        }
        g_built.push_back(b);
    }
    st.Phase(late);
    g_sync = uint32_t(g_gpu.size());
    g_gpu.resize(g_gpu.size() + 2, {});
    g_gpu.back().mode[3] = kSync << 4;
    g_quad = uint32_t(g_v.size());
    for (const auto& c : {std::pair(-1, -1), {1, -1}, {-1, 1}, {-1, 1}, {1, -1}, {1, 1}}) g_v.push_back({4096.0f * float(c.first), 4096.0f * float(c.second), 0, 0, 0, 0, 1, 0});
    g_vertices = Memory(g_v, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT);
    g_draws = Memory(g_gpu, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);
    return g_vertices && g_draws;
}

void SoftUnder(const Vulkan::Image* depth, const Vulkan::Image* base, uint32_t margin, const EgCamera* cam) {
    xsgmid::View v;
    g_under = g_soft && depth && base && cam && xsgmid::Split(cam->vp, &v) ? depth : nullptr, g_base = base;
    if (!g_under) return;
    // depth * 2^24 = offset.z + (za + zb / z) / s * scale.z (eg_light_ao.cpp Lens)
    g_lens[0] = float(v.zb), g_lens[1] = float(v.s / cam->scale[2] * 16777216.0), g_lens[2] = float(-cam->offset[2] / cam->scale[2] * v.s - v.za);
    g_lens[3] = float(margin);
    g_lens[4] = float(v.s / v.fx / std::fabs(cam->scale[0])), g_lens[5] = float(v.s / v.fy / std::fabs(cam->scale[1]));
}

void DrawPrim(Stage& st, const Prim& p, uint32_t index) {
    auto* const cmd = st.cmd;
    Buffer& to = g_buffers[size_t(p.target)];
    if (p.copy) {
        st.Leave();
        Buffer& from = g_buffers[size_t(p.source)];
        const bool all = p.rect[0] == 0 && p.rect[2] == 0 && p.rect[4] >= 512 && Screen(from) && Screen(to);
        st.Read(p.source);
        if (all && !p.rect[3] && p.rect[5] >= 448) to.fresh = true;
        Ready(st, to);
        Drawn(to);
        if (to.fresh) Blank(st, to);
        auto px = [&](int32_t v, float off) { return int32_t((float(v) + off) * st.sx + 0.5f); };
        auto py = [&](int32_t v) { return int32_t(float(v) * st.sy + 0.5f); };
        const VkOffset3D a = {all ? 0 : px(p.rect[0], from.off), py(p.rect[1]), 0}, b = {all ? 0 : px(p.rect[2], to.off), py(p.rect[3]), 0};
        const int32_t w = std::min({all ? int32_t(st.w) : px(p.rect[4], 0), int32_t(from.img->get_width()) - a.x, int32_t(to.img->get_width()) - b.x});
        const int32_t h = std::min({py(p.rect[5]), int32_t(from.img->get_height()) - a.y, int32_t(to.img->get_height()) - b.y});
        if (w <= 0 || h <= 0 || p.source == p.target) return;
        const VkImageSubresourceLayers layer = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        cmd->copy_image(*to.img, *from.img, b, a, {uint32_t(w), uint32_t(h), 1}, layer, layer);
        cmd->barrier(VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT);
        for (Depth& z : g_depths[st.late]) if (z.alpha == p.target) z.alpha = -1;
        return;
    }
    const Built& b = g_built[index];
    if (!b.passes.n || !p.n) return;
    const State& s = p.s;
    if (p.source >= 0) st.Read(p.source);
    const Vulkan::Image* tex = p.image ? p.image->img.get() : p.source >= 0 ? g_buffers[size_t(p.source)].img.get() : g_none.get();
    if ((p.source == p.target && !b.marked) || b.passes.p[0].how == kFade) CopyWhole(st, *to.img), tex = g_scratch[st.late].get();
    // A mark is read through the stencil and never sampled; its own target bound as the texture is still a read inside the pass that writes it.
    if (b.marked) tex = g_none.get();
    bool set = st.Use(p.target, Stage::kPrims);
    const bool date = Bits(s.test, 14, 1);
    if (b.marked || date) {
        const bool stale = DepthOf(st).alpha != p.target;
        if (stale) Sync(st), set = true;
    }
    if (set) Common(st), g_fixed.Begin(*cmd);
    Depth& z = DepthOf(st);

    VkRect2D cut;
    if (!Scissor(st, p.target, s, &cut)) return;
    if (b.inside) {
        const int32_t l = std::max(cut.offset.x, int32_t(to.off * st.sx + 0.5f)), r = std::min(cut.offset.x + int32_t(cut.extent.width), int32_t((512.0f + to.off) * st.sx + 0.5f));
        if (r <= l) return;
        cut.offset.x = l, cut.extent.width = uint32_t(r - l);
    }
    cmd->set_scissor(cut);
    cmd->set_texture(0, 1, tex->get_view(), Vulkan::StockSampler::NearestClamp);
    // (the side targets are the picture's size and their margin around it)
    const bool soft = g_under && Screen(to) && to.img->get_width() == st.w && to.img->get_height() == st.h;
    const float lens[6] = {g_lens[0], g_lens[1], g_lens[2], soft ? g_lens[3] : -1.0f, g_lens[4], g_lens[5]};
    cmd->set_texture(0, 2, soft ? g_under->get_view() : g_none->get_view(), Vulkan::StockSampler::NearestClamp);
    cmd->set_texture(0, 3, soft ? g_base->get_view() : g_none->get_view(), Vulkan::StockSampler::NearestClamp);
    cmd->push_constants(lens, 16, sizeof lens);
    const uint32_t ztst = Bits(s.test, 17, 2);
    Fixed fx;
    fx.zcmp = !Bits(s.test, 16, 1) || ztst == 1 ? VK_COMPARE_OP_ALWAYS : ztst == 0 ? VK_COMPARE_OP_NEVER : ztst == 2 ? VK_COMPARE_OP_GREATER_OR_EQUAL : VK_COMPARE_OP_GREATER;
    bool carried = false;
    for (int i = 0; i < b.passes.n; ++i) {
        const Pass& q = b.passes.p[i];
        fx.zwrite = q.zwrite, fx.mask = q.mask, fx.blend = q.sf != O || q.df != Z, fx.sf = q.sf, fx.df = q.df, fx.op = q.op;
        g_fixed.Set(*cmd, fx);
        if (q.dual != g_on_dual) cmd->set_program(q.dual ? g_prog_dual : g_prog), g_on_dual = q.dual;
        /* The stencil follows the top bit of the alpha that is written, where one bit holds for the whole prim */
        const int bit = b.marked ? 0 : p.bit;
        const bool writes = q.mask & 8, known = writes && bit >= 0 && (z.alpha == p.target || !date);
        const uint32_t datm = Bits(s.test, 15, 1);
        // An alpha written by itself (Blends' factor) is followed by its colour on the same pixels: under DATE that one turns the bit
        // over, or the colour would no longer pass (ev2020's green over Ziggy)
        const bool before = q.mask == 8 && i + 1 < b.passes.n && b.passes.p[i + 1].side == q.side && !(b.passes.p[i + 1].mask & 8);
        const bool turns = (known && !before) || carried;
        carried = known && before;
        cmd->set_stencil_test(b.marked || date || known);
        if (b.marked || date) {
            const uint32_t want = b.marked ? 1 : datm;
            cmd->set_stencil_ops(VK_COMPARE_OP_EQUAL, turns && uint32_t(bit) != want ? VK_STENCIL_OP_INVERT : VK_STENCIL_OP_KEEP, VK_STENCIL_OP_KEEP, VK_STENCIL_OP_KEEP);
            cmd->set_stencil_reference(0x80, 0x80, uint8_t(want << 7));
        } else if (known) {
            cmd->set_stencil_ops(VK_COMPARE_OP_ALWAYS, VK_STENCIL_OP_REPLACE, VK_STENCIL_OP_KEEP, VK_STENCIL_OP_KEEP);
            cmd->set_stencil_reference(0x80, 0x80, uint8_t(bit << 7));
        }
        cmd->draw(p.n, 1, p.first, b.first + uint32_t(i));
        if (writes && !known) z.alpha = -1;
        else if (known && p.wide && ztst == 1 && !q.side) z.alpha = p.target;    // all of it is one bit now
    }
}

/* The buffers a picture goes on from: read, or drawn over, before all of them was drawn anew */
void NeedsBefore(const Frame& f, std::vector<int32_t>& need, std::vector<int32_t>* leans, std::vector<int32_t>* wrote) {
    std::vector<int32_t> done;
    float flat = -1;                            // the screens' depth is this everywhere; -1: nobody knows
    auto has = [](const std::vector<int32_t>& v, int32_t b) { return std::find(v.begin(), v.end(), b) != v.end(); };
    auto read = [&](int32_t b, bool over) {
        if (b < 0 || has(done, b)) return;
        if (!has(need, b)) need.push_back(b);
        if (leans && !(over && Screen(g_buffers[size_t(b)])) && !has(*leans, b)) leans->push_back(b);
    };
    for (const Item& i : f.items) {
        if (i.kind == Item::kPart) {
            flat = -1;
            const int32_t into = BufferOf(f.parts[i.index].regs.Of(0).frame);
            read(f.parts[i.index].source[0], false), read(f.parts[i.index].source[1], false), read(into, true);
            if (wrote && !has(*wrote, into)) wrote->push_back(into);
            continue;
        }
        const Prim& p = f.prims[i.index];
        read(p.source, false);
        if (p.copy) {
            if (p.rect[2] || p.rect[3] || p.rect[4] < 512 || p.rect[5] < 448) read(p.target, true);
            done.push_back(p.target);
            continue;
        }
        const Passes w = Split(p);
        uint32_t mask = 0;
        bool z = false;
        for (int k = 0; k < w.n; ++k) mask |= w.p[k].mask, z |= w.p[k].zwrite;
        const float at = f.prim_vertices[p.first].z;
        const uint32_t ztst = Bits(p.s.test, 17, 2);
        const bool everywhere = p.full && w.n == 1 && !w.p[0].side && (ztst == 1 || (flat >= 0 && (ztst == 3 ? at > flat : ztst == 2 && at >= flat)));
        if (z && Screen(g_buffers[size_t(p.target)])) flat = everywhere ? at : -1;
        if (!mask) continue;                    // (depth only)
        if (!(everywhere && w.p[0].mask == 15 && w.p[0].sf == O && w.p[0].df == Z)) read(p.target, true);
        done.push_back(p.target);
    }
    if (wrote)
        for (const int32_t b : done)
            if (!has(*wrote, b)) wrote->push_back(b);
}
void KeepBefore(Vulkan::CommandBuffer& cmd, const Frame& f, const std::vector<int32_t>& need) {
    Before& was = *f.before;
    for (const int32_t i : need) {
        const Buffer& b = g_buffers[size_t(i)];
        if (b.fresh || !b.img) continue;
        was.kept.emplace_back(i, Vulkan::ImageHandle{});
        if (!Made(was.kept.back().second, b.img->get_width(), b.img->get_height(), b.img->get_format(), VK_IMAGE_USAGE_SAMPLED_BIT)) {
            was.kept.pop_back();                // (no room: drawn again, it begins from nothing there)
            continue;
        }
        cmd.copy_image(*was.kept.back().second, *b.img);
    }
    was.drawn = true;
}

void BeginBuffers(Stage& st, const Frame& f) {
    Before& was = *f.before;
    auto copy = [&](const Vulkan::Image& to, const Vulkan::Image& from) {
        if (to.get_width() == from.get_width() && to.get_height() == from.get_height()) st.cmd->copy_image(to, from);
    };
    if (!was.drawn) {
        std::vector<int32_t> need;
        NeedsBefore(f, need, nullptr, nullptr);
        KeepBefore(*st.cmd, f, need);
    } else {
        for (Buffer& b : g_buffers) std::swap(b.img, b.again), std::swap(b.fresh, b.again_fresh), b.fresh = true;
        for (const auto& [i, img] : was.kept) {         // (as large as it was; brought over when it is touched)
            Buffer& b = g_buffers[size_t(i)];
            picture::Give(std::move(b.img));
            b.img = picture::Take(img->get_width(), img->get_height(), img->get_format());
            if (b.img) copy(*b.img, *img), b.fresh = false;          // (no room: it is made again as it is first drawn, empty)
        }
        g_again = true;
    }
    st.cmd->barrier(VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT | VK_ACCESS_2_TRANSFER_READ_BIT, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,
                    VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT);
    for (auto& phase : g_depths) for (Depth& z : phase) z.alpha = -1;
}
BuffersMB BuffersKept() {
    const auto mb = [](const Vulkan::ImageHandle& i) {
        if (!i) return 0.0;
        const VkFormat f = i->get_format();
        return double(i->get_width()) * i->get_height() * (f == VK_FORMAT_R16G16B16A16_UNORM || f == VK_FORMAT_D32_SFLOAT_S8_UINT ? 8 : 4) / 1e6;
    };
    BuffersMB k = {};
    for (const Buffer& b : g_buffers) k.bufs += mb(b.img), k.again += mb(b.again), k.n += bool(b.img), k.n_again += bool(b.again);
    for (const auto& phase : g_depths) for (const Depth& z : phase) k.depth += mb(z.img);
    for (const auto& i : g_scratch) k.scratch += mb(i);
    return k;
}
void EndBuffers(const Frame&) {
    for (auto& i : g_scratch) picture::Give(std::move(i));
    for (Buffer& b : g_buffers) Drawn(b);           // (a frame that found no room and stopped halfway)
    if (g_again) for (Buffer& b : g_buffers) std::swap(b.img, b.again), std::swap(b.fresh, b.again_fresh);
    g_again = false;
}

bool Scissor(const Stage& st, int32_t buffer, const State& s, VkRect2D* o) {
    const Buffer& to = g_buffers[size_t(buffer)];
    const float x0 = float(Bits(s.scissor, 0, 11)), x1 = float(Bits(s.scissor, 16, 11) + 1), y0 = float(Bits(s.scissor, 32, 11)), y1 = float(Bits(s.scissor, 48, 11) + 1);
    const int32_t W = int32_t(Width(st, to)), H = int32_t(Height(st, to));       // (as the stage is: the side targets are drawn before the image is)
    const int32_t l = x0 == 0 ? 0 : std::clamp(int32_t((x0 + to.off) * st.sx + 0.5f), 0, W), r = x1 >= 512 ? W : std::clamp(int32_t((x1 + to.off) * st.sx + 0.5f), 0, W);
    const int32_t t = std::clamp(int32_t(y0 * st.sy + 0.5f), 0, H), e = std::clamp(int32_t(y1 * st.sy + 0.5f), 0, H);
    if (r <= l || e <= t) return false;
    *o = {{l, t}, {uint32_t(r - l), uint32_t(e - t)}};
    return true;
}
void ReadBuffer(const Stage& st, int32_t buffer, const State& s, int32_t window[4], float pic[4]) {
    const Buffer& b = g_buffers[size_t(buffer)];
    pic[0] = st.sx, pic[1] = Off(st, b), pic[2] = st.sy;
    const int32_t size[2] = {int32_t(Width(st, b)), int32_t(Height(st, b))};
    for (uint32_t k = 0; k < 2; ++k) {          // what reaches both of the picture's edges reaches ours
        const uint32_t mode = Bits(s.clamp, 2 * k, 2);
        const int32_t lo = mode == 2 ? int32_t(Bits(s.clamp, 4 + 20 * k, 10)) : 0;
        const int32_t hi = mode == 2 ? int32_t(Bits(s.clamp, 14 + 20 * k, 10)) : mode == 1 ? (1 << std::min(10u, Bits(s.tex0, 26 + 4 * k, 4))) - 1 : 1023;
        const float off = k ? 0.0f : pic[1], scale = k ? st.sy : st.sx;
        /* Only a read over the whole width goes on beside it.  The game's shadow reads the left 256x224 of a work buffer (ev2021): there
           the wide picture's part left of 0 was never drawn, and reading it put black where the clamp should give the border.  The edge
           is our pixel where the GS's texel has its corner, which the GS goes by: that shadow draws its border half a pixel up and left,
           and the far side of its last texel, never drawn at our size, put black where the room was read past it (ev3391). */
        const bool whole = lo == 0 && hi >= (k ? 447 : 511);
        window[k] = whole ? 0 : std::clamp(int32_t((float(lo) + off) * scale), 0, size[k] - 1);
        window[2 + k] = whole ? size[k] - 1 : std::clamp(int32_t((float(hi) + off) * scale), window[k], size[k] - 1);
    }
}

int32_t FrameBuffer(uint64_t frame) { return BufferOf(frame); }
int32_t BufferNamed(uint64_t tex0) { return names::BufferIn(Bits(tex0, 0, 14)); }
const Vulkan::Image* BufferImage(int32_t buffer) { return buffer < 0 ? nullptr : g_buffers[size_t(buffer)].img.get(); }

void AlphaWritten(Stage& st) { DepthOf(st).alpha = -1; }
void DateReady(Stage& st, uint64_t frame) {
    st.Use(frame, Stage::kPrims);
    if (DepthOf(st).alpha != st.target) Sync(st);
}

const Vulkan::Image* Shown(const Frame& f) {
    static int32_t last = -1;
    if (const int32_t b = ShownBuffer(f, f.items.size()); b >= 0) last = b;
    return last >= 0 ? g_buffers[size_t(last)].img.get() : nullptr;
}

void KeepAll(Vulkan::CommandBuffer& cmd, Before& was) {
    for (size_t i = 0; i < g_buffers.size(); ++i) {
        const Buffer& b = g_buffers[i];
        if (b.fresh || !b.img) continue;
        was.kept.emplace_back(int32_t(i), Vulkan::ImageHandle{});
        if (!Made(was.kept.back().second, b.img->get_width(), b.img->get_height(), b.img->get_format(), VK_IMAGE_USAGE_SAMPLED_BIT)) {
            was.kept.pop_back();
            continue;
        }
        cmd.copy_image(*was.kept.back().second, *b.img);
    }
    was.drawn = true;
    cmd.barrier(VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT);
}

bool ReadBack(Stage& st, uint32_t bp, uint32_t bw, int32_t x, int32_t y, int32_t w, int32_t h, Readback* o) {
    const auto b = std::find_if(g_buffers.begin(), g_buffers.end(), [&](const Buffer& c) { return c.bp == bp && c.bw == bw; });
    if (b == g_buffers.end() || !b->img || b->fresh) return false;
    const Vulkan::Image& img = *b->img;
    o->fine = img.get_format() == VK_FORMAT_R16G16B16A16_UNORM;
    if (!o->fine && img.get_format() != VK_FORMAT_R8G8B8A8_UNORM) return false;
    st.Leave();
    const int32_t W = int32_t(img.get_width()), H = int32_t(img.get_height());
    o->sx = float(W) / (Screen(*b) ? st.wide : float(std::max(1u, bw) * 64)), o->sy = float(H) / (Screen(*b) ? 448.0f : 512.0f), o->ox = Off(st, *b);
    o->x0 = std::clamp(int32_t((float(x) + o->ox) * o->sx), 0, W - 1), o->y0 = std::clamp(int32_t(float(y) * o->sy), 0, H - 1);
    o->w = std::clamp(int32_t(std::ceil((float(x + w) + o->ox) * o->sx)), o->x0 + 1, W) - o->x0;
    o->h = std::clamp(int32_t(std::ceil(float(y + h) * o->sy)), o->y0 + 1, H) - o->y0;
    Vulkan::BufferCreateInfo bi = {};
    bi.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT;
    bi.domain = Vulkan::BufferDomain::CachedHost;
    bi.size = VkDeviceSize(o->w) * VkDeviceSize(o->h) * (o->fine ? 8 : 4);
    o->buf = g_dev->create_buffer(bi);
    if (!o->buf) return false;
    st.cmd->copy_image_to_buffer(*o->buf, img, 0, {o->x0, o->y0, 0}, {uint32_t(o->w), uint32_t(o->h), 1}, 0, 0, {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1});
    st.cmd->barrier(VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_HOST_BIT, VK_ACCESS_HOST_READ_BIT);
    return true;
}

}  // namespace eg
