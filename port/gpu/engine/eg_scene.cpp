/*
 * The scene of the new renderer: collects what the game sends for a picture (eg_ipc.h, the GIF data) and draws it in its order.
 */
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <map>
#include <mutex>
#include <set>
#include <string>

#include "../../runtime/gpu_ipc.h"
#include "../menu/cfg.h"
#include "../drawn_by.h"
#include "../stream_domain.h"
#include "../sky.h"
#include "command_buffer.hpp"
#include "device.hpp"
#include "eg.h"
#include "eg_display.h"
#include "eg_book.h"
#include "eg_draw.h"
#include "eg_drops.h"
#include "eg_edges.h"
#include "eg_fixed.h"
#include "eg_frame.h"
#include "eg_kind.h"
#include "eg_light.h"
#include "eg_time.h"
#include "eg_warm.h"
#include "eg_picture.h"
#include "eg_mouse.h"
#include "eg_photo.h"
#include "eg_names.h"
#include "eg_prim.h"
#include "eg_program.h"
#include "eg_room.h"
#include "eg_side.h"
#include "eg_taa.h"

namespace eg {
namespace {

const uint32_t kPartVert[] = {
#include "eg_part.vert.inc"
};
const uint32_t kPartFrag[] = {
#include "eg_part.frag.inc"
};
const uint32_t kSolidFrag[] = {
#include "eg_solid.frag.inc"
};
const uint32_t kMappedVert[] = {
#include "eg_mapped.vert.inc"
};
const uint32_t kMappedFrag[] = {
#include "eg_mapped.frag.inc"
};
const uint32_t kKindVert[] = {
#include "eg_kind.vert.inc"
};
const uint32_t kKindFrag[] = {
#include "eg_kind.frag.inc"
};
const uint32_t kSkyVert[] = {
#include "eg_sky.vert.inc"
};
const uint32_t kSkyFrag[] = {
#include "eg_sky.frag.inc"
};

void Log(const char* f, ...) {
    va_list a;
    va_start(a, f);
    std::fputs("[engine] ", stderr);
    std::vfprintf(stderr, f, a);
    std::fputc('\n', stderr);
    va_end(a);
}

Vulkan::Device* g_dev;
Vulkan::Program *g_prog, *g_prog_solid, *g_prog_sky, *g_prog_mapped, *g_prog_kind;
bool g_solid;                           /* [debug] engine_solid */
FixedState g_fixed;
bool g_on;
Regs g_regs;
GifParser g_path[4];
Frame g_frame;
std::map<uint32_t, Mesh> g_meshes;
std::map<uint32_t, Set> g_sets;
EgCamera g_cams[64];
Vulkan::ImageHandle g_picture, g_white;
std::set<uint32_t> g_shots;
uint32_t g_seq[2];                      /* [debug] engine_seq */
enum { kOthers, kBatch, kProgram } g_kicks;     // whose the next PATH1 packets are: nobody's part, one batch of a part, a program's of a part
bool g_drawn;                                   // that part is drawn from its model
std::string g_dir = ".";

/* Time (eg_time.h).  g_busy: the ring's thread and that of the pictures in between (Show) take turns with all of this. */
std::mutex g_busy;
Time g_time;
const GpuShm* g_shm;
picture::Plan g_plan;                   /* how the picture that is drawn is drawn */
bool g_alone;                           /* EG_ALONE */
uint32_t g_lacking;                     /* steps in a row with something large missing */
bool g_steps, g_fresh;                  /* the stream says when a step is complete; one has been drawn since the last vblank */
uint64_t g_done;                        /* steps drawn */
bool g_covered;                         /* a native menu covers the picture (Vsync) */
struct Unseen { std::shared_ptr<Step> step; std::vector<int32_t> wrote; };
std::vector<Unseen> g_unseen;           /* steps it covered, not drawn, oldest first: those still the last to draw into a buffer (Complete) */
std::vector<int32_t> g_covered_wrote;   /* the buffers the last step drawn under it draws into */
std::shared_ptr<Step> g_two[2];         /* the last two steps, the older first (Same) */
uint32_t g_still;                       /* steps in a row that draw what the one two before drew */
uint32_t g_settled;                     /* EgStep.frame of the first step of a world that has settled (Complete), 0: it moves */
unsigned g_drawn_version;               /* picture::Version() as the last step was drawn */
Vulkan::ImageHandle g_show;
double g_show_sign;
uint32_t g_show_newer;
double g_show_mouse[2];
int64_t g_shown;                        /* when Show last drew a picture of its own, or kept one of a world that has settled */

/* A part's program, or false and a line in the log */
bool Known(const EgPart& p, Program* o) {
    if (Find(p.family, p.entry, o)) return true;
    static std::set<uint32_t> told;
    if (told.insert(p.family << 16 | p.entry).second) Log("no program for set %u entry %#x", p.family, p.entry);
    return false;
}

/* Whether the part is drawn from its model; if not, what its program kicks to the GS is drawn, as prims */
bool Draws(const EgPart& p) { Program pr; return Known(p, &pr); }

/* ---- Drawing ----------------------------------------------------------------------------------------- */

/* (A - B) * C + D as blend factors; the source's alpha is C (As or FIX) */
bool Blend(uint64_t alpha, VkBlendFactor* sf, VkBlendFactor* df, VkBlendOp* op) {
    constexpr VkBlendFactor Z = VK_BLEND_FACTOR_ZERO, O = VK_BLEND_FACTOR_ONE, SA = VK_BLEND_FACTOR_SRC_ALPHA, ISA = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    constexpr VkBlendOp ADD = VK_BLEND_OP_ADD, SUB = VK_BLEND_OP_SUBTRACT, RSUB = VK_BLEND_OP_REVERSE_SUBTRACT;
    auto set = [&](VkBlendFactor s, VkBlendFactor d, VkBlendOp o) { *sf = s, *df = d, *op = o; return true; };
    const uint32_t A = Bits(alpha, 0, 2), B = Bits(alpha, 2, 2), D = Bits(alpha, 6, 2);
    if (A == B) return D == 0 ? set(O, Z, ADD) : D == 1 ? set(Z, O, ADD) : set(Z, Z, ADD);
    switch (A << 4 | B << 2 | D) {
    case 0 << 4 | 1 << 2 | 1: return set(SA, ISA, ADD);
    case 0 << 4 | 1 << 2 | 2: return set(SA, SA, SUB);
    case 0 << 4 | 2 << 2 | 1: return set(SA, O, ADD);
    case 0 << 4 | 2 << 2 | 2: return set(SA, Z, ADD);
    case 1 << 4 | 0 << 2 | 0: return set(ISA, SA, ADD);
    case 1 << 4 | 0 << 2 | 1: return set(SA, O, RSUB);
    case 1 << 4 | 0 << 2 | 2: return set(SA, SA, RSUB);
    case 1 << 4 | 2 << 2 | 0: return set(O, SA, ADD);
    case 1 << 4 | 2 << 2 | 2: return set(Z, SA, ADD);
    case 2 << 4 | 0 << 2 | 1: return set(SA, O, RSUB);
    case 2 << 4 | 1 << 2 | 1: return set(Z, ISA, ADD);
    }
    return false;
}

template <class T> Vulkan::BufferHandle Buffer(const std::vector<T>& v, VkBufferUsageFlags usage) {
    Vulkan::BufferCreateInfo bi = {};
    bi.domain = xsgmem::StreamDomain(*g_dev);
    bi.size = std::max<VkDeviceSize>(v.size() * sizeof(T), 256);
    bi.usage = usage;
    auto b = g_dev->create_buffer(bi);
    if (void* p = b ? g_dev->map_host_buffer(*b, Vulkan::MEMORY_ACCESS_WRITE_BIT) : nullptr) {
        if (!v.empty()) std::memcpy(p, v.data(), v.size() * sizeof(T));
        g_dev->unmap_host_buffer(*b, Vulkan::MEMORY_ACCESS_WRITE_BIT);
        return b;
    }
    return {};
}

/* All meshes' vertices and indices, in two buffers in which each mesh keeps its place.  A new one goes into what one that was forgotten left,
   or after the last; when that has no room the buffers grow, and only when most of them stand empty are they made anew. */
struct Space {
    uint32_t size = 0, used = 0;
    std::map<uint32_t, uint32_t> holes;     /* where, how many */
    bool Take(uint32_t n, uint32_t* at) {
        for (auto it = holes.begin(); it != holes.end(); ++it) {
            if (it->second < n) continue;
            *at = it->first, used += n;
            if (it->second > n) holes[it->first + n] = it->second - n;
            holes.erase(it);
            return true;
        }
        return false;
    }
    void Give(uint32_t at, uint32_t n) {
        used -= n;
        auto next = holes.lower_bound(at);
        if (next != holes.end() && next->first == at + n) n += next->second, next = holes.erase(next);
        if (next != holes.begin() && std::prev(next)->first + std::prev(next)->second == at) std::prev(next)->second += n;
        else holes[at] = n;
    }
};
struct Arena {
    Vulkan::BufferHandle vb, ib;
    Space v, i;
    uint32_t waiting = 0;                   /* meshes made for their program (Ready) that have no place yet */
    bool anew = false;                      /* most of them stand empty (Drop) */
    Vulkan::Fence copying;                  /* the card copies into grown buffers: until then a place given up stays taken (later), */
    std::vector<std::pair<Space*, std::pair<uint32_t, uint32_t>>> later;    /* or the copy would come over what the CPU writes there */
} g_arena;
std::vector<float> g_normals(128 * 4);     /* EG_NORMALS */

/* A batch between two of its keys (the headers of VU1_PROGRAMS.md): places and normals, or the colours */
void Morph(const Mesh& m, float weight, bool colours, std::vector<Vertex>& out) {
    const size_t base = out.size();
    out.insert(out.end(), m.v.begin(), m.v.end());
    for (const MeshMorph& k : m.morphs) {
        const float w = std::clamp(weight, 0.0f, float(k.keys));
        const uint32_t i0 = std::min(uint32_t(w), k.keys - 1);
        const float f = w - float(i0);
        for (uint32_t i = 0; i < (colours ? k.n : 2 * k.n); ++i) {
            const float *const a = &m.keys[k.at + 4 * (size_t(i) * (k.keys + 1) + i0)], *const b = a + 4;
            Vertex& v = out[base + k.vertex + i % k.n];
            float* const o = colours ? v.c : i < k.n ? v.p : v.n;
            if (m.layout == kStrip && i >= k.n) continue;
            for (int l = 0; l < (m.layout == kStrip ? 3 : 4); ++l) o[l] = a[l] * (1 - f) + b[l] * f;
        }
    }
}

uint32_t g_left_out;                    // draws of parts whose texture has no name, in the picture drawn last
std::function<void(Stage&)> g_read;     // at the end of the picture that is drawn, before its buffers are put back (StoreImage)

/* What all draws of a part have in common */
struct Common { const EgPart& p; const Program& pr; int32_t base; bool own; uint32_t consts, joints, cut, part; int32_t was, was_joints, world; };

/* Whether none of some places is beyond the VU's clip box (|x|, |y|, |z| <= |w|, w of one sign: the game's cameras look along
   its positive side): then nothing inside what they span is, since the clip runs straight with the place.  The margin is far more
   than a card's rounding of the same sums. */
bool Inside(const float (*k)[4], const double (*at)[3], int n) {
    int sign = 0;
    for (int i = 0; i < n; ++i) {
        const double* v = at[i];
        double clip[4], size[4];
        for (int l = 0; l < 4; ++l) {
            clip[l] = double(k[0][l]) * v[0] + double(k[1][l]) * v[1] + double(k[2][l]) * v[2] + double(k[3][l]);
            size[l] = std::fabs(double(k[0][l]) * v[0]) + std::fabs(double(k[1][l]) * v[1]) + std::fabs(double(k[2][l]) * v[2]) + std::fabs(double(k[3][l]));
        }
        const double w = std::fabs(clip[3]);
        if (!(w > 1e-4 * size[3]) || (sign && (clip[3] > 0) != (sign > 0))) return false;      // (also: across the camera's plane, not a number)
        sign = clip[3] > 0 ? 1 : -1;
        for (int l = 0; l < 3; ++l)
            if (!(std::fabs(clip[l]) + 1e-4 * (size[l] + size[3]) <= w)) return false;
    }
    return true;
}

/* Where a batch's places can be, as points that span them: its box's corners; with bones (eg_part.vert Skin) the place is a sum of
   bones times their weights, none below 0 and all together at most `most`, so it lies within what the model's middle and each bone's
   box, times the most, span (a matrix beyond the part's is zero).  0: not known. */
int Span(const Common& c, const Built& b, const MeshBox& box, double (*at)[3]) {
    double corner[8][3];
    for (int i = 0; i < 8; ++i)
        for (int l = 0; l < 3; ++l) corner[i][l] = (i >> l & 1) ? box.hi[l] : box.lo[l];
    if (c.pr.group >= 4) return std::memcpy(at, corner, sizeof corner), 8;
    const int nb = c.pr.group == 0 ? box.bones : box.bones01;
    const double most = std::max(1.0, double(box.most[c.pr.group == 0 ? 0 : 1]));
    if (nb == 0xff || !std::isfinite(most) || !std::isfinite(box.lo[0] + box.lo[1] + box.lo[2] + box.hi[0] + box.hi[1] + box.hi[2])) return 0;
    int n = 0;
    at[n][0] = at[n][1] = at[n][2] = 0.0, ++n;
    const float* const J = b.quads.data() + size_t(c.joints) * 4;
    for (int k = 0; k < nb; ++k) {
        const float* const m = J + box.bone[k] * 4;     // its four quadwords: x, y, z, place
        for (int i = 0; i < 8; ++i, ++n)
            for (int l = 0; l < 3; ++l) at[n][l] = most * (double(m[l]) * corner[i][0] + double(m[4 + l]) * corner[i][1] + double(m[8 + l]) * corner[i][2] + double(m[12 + l]));
    }
    float mirror;
    std::memcpy(&mirror, &c.p.q[1017 - EG_CONST_QW0][2], 4);
    uint32_t bits;
    std::memcpy(&bits, &mirror, 4);
    if (!(c.pr.style & (kProjected | kScreen | kFlat)) && (bits & 0xffff))
        for (int i = 0; i < n; ++i) at[i][1] = double(mirror) - at[i][1];
    return n;
}

/* Which of a draw's triangles eg_part.frag can leave none of the pixels of, so that they are drawn without discard (g_prog_solid): the card
   then tests depth before the shader, 6.9 against 8.4 ms a picture on an M1 in the field.  In doubt, not.  By batches in the run, in
   their order, as up to four pieces (Draw::pieces): a room's run lies partly behind the camera, where the VU drops its triangles. */
void Pieces(const Common& c, const Built& b, const Mesh& m, const MeshRun& run, const State& s, Draw& d) {
    const Program& pr = c.pr;
    if (pr.face || Bits(s.test, 14, 1) || (c.p.kind & EG_KIND_BESIDE)) return;          // the facing tests, DATE, a piece for beside 4:3 alone
    if (Bits(s.test, 0, 1) && Bits(s.test, 1, 3) != 1 && Bits(s.test, 12, 2) != 1) return;     // an alpha test that can fail (Passes)
    if ((pr.style & kScreen) || c.cut) {                    // nothing the VU drops, or the cut leaves that to the card
        d.pieces[0] = {run.n, true}, d.npieces = 1;
        return;
    }
    if (c.own) return;                                      // places made for this picture
    const float(*k)[4] = &c.p.q[962 - EG_CONST_QW0];
    double at[1 + 8 * 8][3];
    for (uint32_t i = run.box; i < run.box + run.boxes; ++i) {
        const MeshBox& box = m.boxes[i];
        const int n = Span(c, b, box, at);
        const bool in = n && Inside(k, at, n);
        if (d.npieces && (d.pieces[d.npieces - 1].solid == in || d.npieces == 4)) d.pieces[d.npieces - 1].n += box.n, d.pieces[d.npieces - 1].solid &= in;
        else d.pieces[d.npieces++] = {box.n, in};
    }
    if (d.npieces == 1 && !d.pieces[0].solid) d.npieces = 0;
}

/* hair: 1 a hair card's core, 2 its edges (eg_kind.h); true: the surface is of a kind of its own, which nothing is laid over again */
bool Add(Built& b, const Common& c, const Mesh& m, const MeshRun& run, int strip, const State& s, int32_t source, const std::shared_ptr<Image>& made, int32_t changed, int hair = 0) {
    if (Bits(s.frame, 32, 32) == 0xffffffffu && Bits(s.zbuf, 32, 1)) return false;
    const Program& pr = c.pr;
    Draw d = {run.first + m.base_index, run.n, c.base, c.own, nullptr, {}, nullptr, source, s, c.part, ClassOf(s, c.p.family == 1 || c.p.family == 3 || c.p.family == 6, c.p.kind >> 8 & 0xff), 0, int8_t(strip),
              Bits(s.frame, 16, 6) == 8 && (Bits(s.frame, 0, 9) == 112 || Bits(s.frame, 0, 9) == 224)};
    if (pr.layout == kSkin || c.p.slot) d.flags |= kFigure;
    if (m.glows) d.flags |= kGlows;
    if (m.metal) d.flags |= kMetal;
    if ((d.flags & kFigure) && (m.stuff == kSkinStuff || m.stuff == kFaceStuff || m.stuff == kEyeStuff)) d.flags |= kFace;      // (the shades painted on skin are no grooves)
    if (c.p.kind & EG_KIND_BESIDE) d.flags |= kBeside;
    const bool tme = Bits(s.prim, 4, 1);
    if (!tme) d.source = -1;
    if (tme && source < 0) {
        const auto it = g_sets.find(c.p.set);
        if (made) d.image = made;
        else if (it != g_sets.end()) d.image = GetImage(*g_dev, c.p.set, it->second, s);
        if (!d.image) { ++b.unnamed, drops::Count(drops::kNoImage, m.Name(), m.Texture()); return false; }
    }
    if (!hair && strip == 0 && d.screen && d.image && surface::Of(d.image->pic, reinterpret_cast<const char*>(m.head.block + 0x150)).kind == surface::kHair) {
        Add(b, c, m, run, strip, kind::Hair(s, false), source, made, changed, 1);
        return Add(b, c, m, run, strip, kind::Hair(s, true), source, made, changed, 2);
    }
    d.fringe = hair == 2;
    GpuDraw g = {};
    g.at[0] = int32_t(c.consts), g.at[1] = int32_t(c.joints), g.at[3] = changed;
    g.at[2] = pr.group | pr.variant << 4 | strip << 8 | pr.face << 12 | pr.style << 16;
    g.mode[0] = int32_t(Bits(s.tex0, 35, 2) | Bits(s.tex0, 34, 1) << 2 | uint32_t(tme && (d.image || source >= 0)) << 3 | Bits(s.prim, 5, 1) << 4 | Bits(s.tex1, 5, 1) << 5 | uint32_t(!g_plan.exact && !Bits(s.prim, 6, 1)) << 12 |
                        uint32_t(d.source >= 0) << 6 | uint32_t(d.source >= 0 && Bits(s.tex0, 20, 6) == 1) << 7 | uint32_t(pr.group < 4 ? pr.face : 0) << 8 | c.cut << 10 | uint32_t(d.screen && !Bits(c.p.kind, 8, 8)) << 13 |
                        uint32_t(d.screen && (d.flags & kBeside)) << 14);
    g.mode[1] = int32_t(Bits(s.test, 0, 4) | Bits(s.test, 12, 2) << 4);
    g.mode[2] = int32_t(Bits(s.test, 4, 8));
    VkBlendFactor sf, df;
    VkBlendOp op;
    if (Bits(s.prim, 6, 1) && Bits(s.alpha, 4, 2) != 1) {
        g.mode[3] = int32_t(Bits(s.alpha, 4, 2));
        if (Blend(s.alpha, &sf, &df, &op) && sf == VK_BLEND_FACTOR_SRC_ALPHA && (df == VK_BLEND_FACTOR_ONE || df == VK_BLEND_FACTOR_ZERO)) g.mode[3] |= op == VK_BLEND_OP_REVERSE_SUBTRACT ? 12 : 4;
    }
    // FBA: the alpha written has its top bit, the drop shadows' test leaves such pixels out.  Not where the card's blend reads that alpha.
    auto reads = [](VkBlendFactor f) { return f == VK_BLEND_FACTOR_SRC_ALPHA || f == VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA; };
    if (Bits(s.fba, 0, 1) && !(Bits(s.prim, 6, 1) && Bits(s.alpha, 4, 2) != 1 && !(g.mode[3] & 4) && Blend(s.alpha, &sf, &df, &op) && (reads(sf) || reads(df)))) g.mode[3] |= 16;
    g.wrap[0] = int32_t(Bits(s.clamp, 0, 2)), g.wrap[1] = int32_t(Bits(s.clamp, 2, 2));
    g.wrap[2] = 1 << std::min(10u, Bits(s.tex0, 26, 4)), g.wrap[3] = 1 << std::min(10u, Bits(s.tex0, 30, 4));
    for (uint32_t k = 0; k < 4; ++k) g.region[k] = int32_t(Bits(s.clamp, 4 + 10 * k, 10));
    if (d.image) g.window[0] = d.image->x, g.window[1] = d.image->y;
    if (const uint32_t mark = c.p.kind >> 8 & 0xff; mark && d.image && strip == 0 && xsgsky::Drawn(mark))
        d.sky = xsgsky::Take(mark, s.tex0, s.clamp, c.p.set, [&](uint32_t* w, uint32_t* h) { return Whole(c.p.set, g_sets[c.p.set], s.tex0, w, h); });
    if (d.image && !d.sky) d.look = surface::Get(d.image->pic, s, &g.mode[0], g.pic, reinterpret_cast<const char*>(m.head.block + 0x150));
    if (strip || !d.screen) d.look.surface = {}, g.mode[0] &= ~(7 << 17);
    if (d.look.surface.kind) {
        kind::Add(b, d, g);
        d.flags |= kFace | (d.fringe ? kNoAlpha : 0);               /* (surface detail would take its weave and strands for grooves) */
        if (!g_plan.exact) g.mode[0] |= 1 << 12;
    }
    for (uint32_t k = 0; k < 3; ++k) g.fogcol[k] = float(Bits(s.fogcol, 8 * k, 8));
    g.fogcol[3] = float(Bits(s.alpha, 32, 8));
    g.side[0] = c.was, g.side[1] = c.world, g.side[2] = c.was_joints;
    if (g_solid && !d.sky) Pieces(c, b, m, run, s, d);
    /* FBA where the card's blend reads the source's alpha: it cannot write another, so the alpha with its top bit goes first by itself,
       on the same pixels (no depth written), then the colour without it.  ev2020's see-through Ziggy is laid into such a mark. */
    if (Bits(s.fba, 0, 1) && !(g.mode[3] & 16) && !(Bits(s.frame, 32, 32) >> 31) && !d.sky) {
        Draw a = d;
        GpuDraw ga = g;
        a.cls = Class::kBlended, a.flags |= kMarkOnly;
        ga.mode[3] |= 16, ga.side[3] = int32_t(uint32_t(a.cls) | uint32_t(a.flags) << 4 | (c.part + 1) << 16);
        b.gpu.push_back(ga), b.draws.push_back(std::move(a));
        d.flags |= kNoAlpha;
    }
    g.side[3] = int32_t(uint32_t(d.cls) | uint32_t(d.flags) << 4 | (c.part + 1) << 16);
    b.gpu.push_back(g);
    b.draws.push_back(std::move(d));
    return b.draws.back().look.surface.kind != surface::kNoKind;
}

/* What the program of variant 3 kicks before its second strip */
void Environment(Regs& r, const EgPart& p) {
    r.Packet(reinterpret_cast<const uint64_t*>(p.q[0x3fa - EG_CONST_QW0]), 3);
    r.Packet(reinterpret_cast<const uint64_t*>(p.q[0x3da - EG_CONST_QW0]), 11);
}

/* A texture thrown from a light that the game makes anew in each picture and uploads over the set's (the shadows on ev2640's bridge
   floor; the set's own one darkens all of it): the image as it lies when the part comes, as the GS reads it */
std::shared_ptr<Image> Uploaded(const State& s) {
    auto span = [&](uint32_t k) {
        const uint32_t lo = Bits(s.clamp, 4 + 20 * k, 10), hi = Bits(s.clamp, 14 + 20 * k, 10), size = 1u << std::min(10u, Bits(s.tex0, 26 + 4 * k, 4));
        return Bits(s.clamp, 2 * k, 2) == 2 ? std::pair{int32_t(lo), int32_t(hi) + 1} : std::pair{0, int32_t(size)};
    };
    const auto [x0, x1] = span(0);
    const auto [y0, y1] = span(1);
    const names::Rect r = {x0, y0, x1, y1};
    return names::Uploaded(s, r) ? names::Look(*g_dev, s, r).image : nullptr;
}

/* The mesh made for its program, the first time it is used.  (All programs that can draw a block read it in the same way.) */
void Ready(Mesh& m, const Program& pr) {
    if (m.layout >= 0) return;
    ParseMesh(m, pr.layout);
    std::vector<uint8_t>().swap(m.codes);
    ++g_arena.waiting;
}
/* A mesh's place given up */
void Free(Mesh& m) {
    const bool wait = g_arena.copying && !g_arena.copying->wait_timeout(0);
    auto give = [wait](Space& s, uint32_t at, size_t n) {
        if (n) wait ? g_arena.later.push_back({&s, {at, uint32_t(n)}}) : s.Give(at, uint32_t(n));
    };
    give(g_arena.v, m.base_vertex, m.v.size()), give(g_arena.i, m.base_index, m.index.size());
    m.placed = false;
}
/* A mesh that goes.  What a step still shown could draw is never given up (Bury). */
void Drop(Mesh& m) {
    if (m.layout < 0) return;
    if (!m.placed) { --g_arena.waiting; return; }
    Free(m);
    g_arena.anew |= g_arena.v.size > (1u << 16) && g_arena.v.used < g_arena.v.size / 4;     // (5 MB and less are kept)
}
bool Place(Mesh& m) {
    const uint32_t nv = uint32_t(m.v.size()), ni = uint32_t(m.index.size());
    uint32_t at_v = 0, at_i = 0;
    if (nv && !g_arena.v.Take(nv, &at_v)) return false;
    if (ni && !g_arena.i.Take(ni, &at_i)) {
        if (nv) g_arena.v.Give(at_v, nv);
        return false;
    }
    m.base_vertex = at_v, m.base_index = at_i, m.placed = true;
    return true;
}
void Write(const Mesh& m, Vertex* to_v, uint32_t* to_i) {
    if (!m.v.empty()) std::memcpy(to_v + m.base_vertex, m.v.data(), m.v.size() * sizeof(Vertex));
    if (!m.index.empty()) std::memcpy(to_i + m.base_index, m.index.data(), m.index.size() * 4);
}
Vulkan::BufferHandle Make(uint32_t n, size_t each, VkBufferUsageFlags usage) {
    Vulkan::BufferCreateInfo bi = {};
    bi.domain = xsgmem::StreamDomain(*g_dev);
    bi.size = VkDeviceSize(n) * each;
    bi.usage = usage | VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT;
    return g_dev->create_buffer(bi);
}
/* Both buffers anew, half as large again as what is in them; the steps still shown keep the old ones until the card is done with them */
bool Remake() {
    uint64_t v = 0, i = 0;
    for (const auto& [id, m] : g_meshes)
        if (m.layout >= 0) v += m.v.size(), i += m.index.size();
    for (Space* s : {&g_arena.v, &g_arena.i}) *s = Space();
    g_arena.later.clear(), g_arena.copying.reset();
    g_arena.v.size = uint32_t(std::min<uint64_t>(v + v / 2 + 1024, UINT32_MAX / sizeof(Vertex))), g_arena.i.size = uint32_t(std::min<uint64_t>(i + i / 2 + 1024, UINT32_MAX / 4));
    g_arena.v.holes[0] = g_arena.v.size, g_arena.i.holes[0] = g_arena.i.size;
    g_arena.vb = Make(g_arena.v.size, sizeof(Vertex), VK_BUFFER_USAGE_VERTEX_BUFFER_BIT), g_arena.ib = Make(g_arena.i.size, 4, VK_BUFFER_USAGE_INDEX_BUFFER_BIT);
    auto* const to_v = g_arena.vb ? static_cast<Vertex*>(g_dev->map_host_buffer(*g_arena.vb, Vulkan::MEMORY_ACCESS_WRITE_BIT)) : nullptr;
    auto* const to_i = g_arena.ib ? static_cast<uint32_t*>(g_dev->map_host_buffer(*g_arena.ib, Vulkan::MEMORY_ACCESS_WRITE_BIT)) : nullptr;
    if (!to_v || !to_i) return g_arena.vb = g_arena.ib = {}, false;
    for (auto& [id, m] : g_meshes)
        if (m.layout >= 0) Place(m), Write(m, to_v, to_i);
    g_dev->unmap_host_buffer(*g_arena.vb, Vulkan::MEMORY_ACCESS_WRITE_BIT), g_dev->unmap_host_buffer(*g_arena.ib, Vulkan::MEMORY_ACCESS_WRITE_BIT);
    g_arena.waiting = 0, g_arena.anew = false;
    return true;
}
/* Room for so many more, each mesh where it was: larger buffers, into which the card copies the meshes (not the holes, which the CPU may
   write into before the card has copied) */
bool Grow(uint64_t more_v, uint64_t more_i) {
    auto widen = [](Space& s, uint64_t more, size_t each) {
        const uint64_t n = s.used + more, to = std::min<uint64_t>(std::max(n + n / 2, s.size + more) + 1024, UINT32_MAX / each);
        if (to <= s.size) return false;
        s.used += uint32_t(to - s.size);
        s.Give(s.size, uint32_t(to - s.size));
        s.size = uint32_t(to);
        return true;
    };
    if (!widen(g_arena.v, more_v, sizeof(Vertex)) || !widen(g_arena.i, more_i, 4)) return false;
    auto vb = Make(g_arena.v.size, sizeof(Vertex), VK_BUFFER_USAGE_VERTEX_BUFFER_BIT), ib = Make(g_arena.i.size, 4, VK_BUFFER_USAGE_INDEX_BUFFER_BIT);
    if (!vb || !ib) return false;
    std::vector<VkBufferCopy> cv, ci;
    for (const auto& [id, m] : g_meshes) {
        if (!m.placed) continue;
        if (!m.v.empty()) cv.push_back({m.base_vertex * sizeof(Vertex), m.base_vertex * sizeof(Vertex), m.v.size() * sizeof(Vertex)});
        if (!m.index.empty()) ci.push_back({m.base_index * VkDeviceSize(4), m.base_index * VkDeviceSize(4), m.index.size() * 4});
    }
    auto cmd = g_dev->request_command_buffer();
    if (!cv.empty()) cmd->copy_buffer(*vb, *g_arena.vb, cv.data(), cv.size());
    if (!ci.empty()) cmd->copy_buffer(*ib, *g_arena.ib, ci.data(), ci.size());
    cmd->barrier(VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_VERTEX_INPUT_BIT | VK_PIPELINE_STAGE_2_COPY_BIT,
                 VK_ACCESS_2_VERTEX_ATTRIBUTE_READ_BIT | VK_ACCESS_2_INDEX_READ_BIT | VK_ACCESS_2_TRANSFER_READ_BIT);     // (and a next growth's copy)
    g_arena.copying.reset();
    g_dev->submit(cmd, &g_arena.copying);
    g_arena.vb = std::move(vb), g_arena.ib = std::move(ib);
    return true;
}
bool Gather() {
    if (!g_arena.later.empty() && (!g_arena.copying || g_arena.copying->wait_timeout(0))) {
        for (auto& [space, at] : g_arena.later) space->Give(at.first, at.second);
        g_arena.later.clear(), g_arena.copying.reset();
    }
    if (g_arena.anew || !g_arena.vb || !g_arena.ib) return Remake();
    if (!g_arena.waiting) return true;
    std::vector<Mesh*> fresh;
    uint64_t nv = 0, ni = 0;
    for (auto& [id, m] : g_meshes)
        if (m.layout >= 0 && !m.placed) fresh.push_back(&m), nv += m.v.size(), ni += m.index.size();
    size_t k = 0;
    while (k < fresh.size() && Place(*fresh[k])) ++k;
    if (k < fresh.size()) {
        while (k) Free(*fresh[--k]);
        if (!Grow(nv, ni)) return Remake();
        for (Mesh* m : fresh)
            if (!Place(*m)) return Remake();
    }
    auto* const to_v = static_cast<Vertex*>(g_dev->map_host_buffer(*g_arena.vb, Vulkan::MEMORY_ACCESS_WRITE_BIT));
    auto* const to_i = static_cast<uint32_t*>(g_dev->map_host_buffer(*g_arena.ib, Vulkan::MEMORY_ACCESS_WRITE_BIT));
    if (!to_v || !to_i) return g_arena.vb = g_arena.ib = {}, false;      // (grown where the CPU cannot write: Granite's fallback when that memory is full)
    for (const Mesh* m : fresh) Write(*m, to_v, to_i);
    g_dev->unmap_host_buffer(*g_arena.vb, Vulkan::MEMORY_ACCESS_WRITE_BIT), g_dev->unmap_host_buffer(*g_arena.ib, Vulkan::MEMORY_ACCESS_WRITE_BIT);
    g_arena.waiting = 0;
    return true;
}
/* What the game has no more use for (EG_FORGET), once no step that is still shown can have it */
struct Dead { uint32_t id; int steps; };
std::vector<Dead> g_dead;
void Bury() {
    for (Dead& d : g_dead) {
        if (--d.steps) continue;
        if (const auto it = g_meshes.find(d.id); it != g_meshes.end()) Drop(it->second), g_meshes.erase(it);
        if (g_sets.count(d.id)) names::Forget(d.id), ForgetImages(d.id), g_sets.erase(d.id);
    }
    g_dead.erase(std::remove_if(g_dead.begin(), g_dead.end(), [](const Dead& d) { return d.steps <= 0; }), g_dead.end());
}
/* The registers a run of strips sets before it */
void Change(Regs& regs, const MeshChange& to, bool other) {     // other: the texture area is elsewhere, the second form of them
    uint64_t q[4] = {2, 0, to.ad[0][0], to.ad[0][1]};
    regs.Packet(q, 2);
    q[2] = to.ad[other ? 2 : 1][0], q[3] = to.ad[other ? 2 : 1][1];
    regs.Packet(q, 2);
}
/* What a part's programs leave in the registers, when they are not run any more (EG_ALONE) */
void Follow(Regs& regs, const EgPart& p, const Program& pr) {
    const auto it = g_meshes.find(p.mesh);
    if (it == g_meshes.end()) return;
    Ready(it->second, pr);
    if ((pr.style & (kProjected | kPalette)) == (kProjected | kPalette)) return;       // (these pass over the runs' registers)
    uint32_t w967;
    std::memcpy(&w967, &p.q[967 - EG_CONST_QW0][3], 4);
    for (const MeshChange& c : it->second.changes) Change(regs, c, w967 != 0);
    if (pr.variant != 3 || it->second.runs.empty()) return;
    Environment(regs, p);
    regs.Packet(reinterpret_cast<const uint64_t*>(p.q[0x3d5 - EG_CONST_QW0]), 5);
    regs.Packet(reinterpret_cast<const uint64_t*>(p.q[0x3fd - EG_CONST_QW0]), 3);
}

void BuildPart(Built& b, const Frame& f, uint32_t number, const std::vector<Was>* was, const std::vector<float>* was_joints) {
    const Part& part = f.parts[number];
    const EgPart& p = part.p;
    Program pr;
    if (!Known(p, &pr)) return;
    const auto it = g_meshes.find(p.mesh);
    if (it == g_meshes.end()) return drops::Count(drops::kNoMesh, nullptr);
    Mesh& m = it->second;
    if (m.layout != pr.layout) return drops::Count(drops::kLayout, m.Name(), m.Texture());      // (nothing can read it: Ready)
    const uint32_t consts = uint32_t(b.quads.size() / 4), joints = consts + EG_CONST_NQW;
    b.quads.insert(b.quads.end(), &p.q[0][0], &p.q[0][0] + EG_CONST_NQW * 4);
    const float* const j = f.joints.data() + size_t(part.joint_at) * 16;
    if (pr.group < 4) {                         // only programs with bones read them (eg_part.vert Skin)
        b.quads.insert(b.quads.end(), j, j + size_t(p.joints) * 16);
        b.quads.resize(b.quads.size() + (57 - std::min(57u, p.joints)) * 16 + 16);      // (a bone beyond them is zero)
    } else if (pr.style & kProjected) {         // a room a light's texture is thrown on: its model -> world (eg_part.vert)
        static const float kOne[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
        const float* const m = p.joints ? j : kOne;
        b.quads.insert(b.quads.end(), m, m + 16);
    }

    auto word = [&](uint32_t qw, int l) { uint32_t v; std::memcpy(&v, &p.q[qw - EG_CONST_QW0][l], 4); return v; };
    int32_t base = int32_t(m.base_vertex);
    const bool own = !m.morphs.empty();
    if (own) {
        base = int32_t(b.own.size());
        Morph(m, p.joints ? j[11] : 0.0f, (word(1008, 3) & 0xffff) == 2 && !(pr.style & kSet4), b.own);
    }
    /* The player's camera cuts the polygons of rooms at its plane; figures lose them as with the game's cameras, or one that stands in the
       way would fill the picture (gs_bridge.cpp WholeAdc and BatchAdc) */
    Common c = {p, pr, base, own, consts, joints, uint32_t(f.cams[p.camera & 63].free && p.family == 0 && pr.group == 5), number, -1, 0, -1};
    if (SidesWanted() || surface::PackSurfaces()) {
        float world[16];
        if (ToWorld(p, f.cams[p.camera & 63], world)) c.world = int32_t(b.quads.size() / 4), b.quads.insert(b.quads.end(), world, world + 16);
        if (was && (*was)[number].seen) {
            const Was& w = (*was)[number];
            c.was = int32_t(b.quads.size() / 4), c.was_joints = int32_t(p.joints);
            b.quads.insert(b.quads.end(), &w.clip[0][0], &w.clip[0][0] + 16);
            const float* const from = was_joints->data() + size_t(w.joint_at) * 16;
            b.quads.insert(b.quads.end(), from, from + size_t(p.joints) * 16);
        }
    }
    const uint32_t named = Bits(part.regs.Of(0).tex0, 0, 14);
    Regs regs = part.regs;
    int32_t changed = -1;
    auto prim = [&](uint32_t qw) { return word(qw, 1) >> 15 & 0x7ff; };
    for (const MeshRun& run : m.runs) {
        /* A shadow on a figure keeps the shadow's picture.  The GS takes each run's own texture, which is not there any more: the picture of
           the shadow lies over it, and is read as numbers of colours. */
        if (run.change >= 0 && !(pr.style & kProjected)) {
            const MeshChange& to = m.changes[size_t(run.change)];
            Change(regs, to, word(967, 3) != 0);
            if (to.consts) {
                changed = int32_t(b.quads.size() / 4);
                b.quads.insert(b.quads.end(), &to.q[0][0], &to.q[0][0] + 16);
            }
        }
        bool kinded = false;
        for (int strip = 0; strip < (pr.variant == 2 && !kinded ? 2 : 1); ++strip) {
            const State s = regs.Of(prim(1011 + uint32_t(strip)));
            kinded = Add(b, c, m, run, strip, s, Bits(s.tex0, 0, 14) == named ? part.source[0] : -1, Bits(s.tex0, 0, 14) == named ? part.made : nullptr, changed);
        }
        if (pr.variant == 3 && !kinded) {
            Regs env = regs;
            Environment(env, p);
            Add(b, c, m, run, 2, env.Of(prim(1010)), part.source[1], nullptr, changed);
        }
    }
}

/* The images and skies a part will draw with, asked for as it comes (eg_ahead.h): the walk of BuildPart and Add */
void Want(const Part& part, const Program& pr) {
    const EgPart& p = part.p;
    const auto set = g_sets.find(p.set);
    const auto it = g_meshes.find(p.mesh);
    if (set == g_sets.end() || it == g_meshes.end()) return;
    Mesh& m = it->second;
    Ready(m, pr);
    if (m.layout != pr.layout) return;
    auto word = [&](uint32_t qw, int l) { uint32_t v; std::memcpy(&v, &p.q[qw - EG_CONST_QW0][l], 4); return v; };
    auto prim = [&](uint32_t qw) { return word(qw, 1) >> 15 & 0x7ff; };
    const uint32_t named = Bits(part.regs.Of(0).tex0, 0, 14), mark = p.kind >> 8 & 0xff;
    auto want = [&](const State& s, int32_t source, int strip) {
        if ((Bits(s.frame, 32, 32) == 0xffffffffu && Bits(s.zbuf, 32, 1)) || !Bits(s.prim, 4, 1) || source >= 0) return;
        Ahead(*g_dev, p.set, set->second, s);
        if (mark && strip == 0 && xsgsky::Enhanced())
            xsgsky::Ahead(mark, s.tex0, s.clamp, p.set, [id = p.set, &bytes = set->second, tex0 = s.tex0](uint32_t* w, uint32_t* h) { return Whole(id, bytes, tex0, w, h); });
    };
    Regs regs = part.regs;
    for (const MeshRun& run : m.runs) {
        if (run.change >= 0 && !(pr.style & kProjected)) Change(regs, m.changes[size_t(run.change)], word(967, 3) != 0);
        for (int strip = 0; strip < (pr.variant == 2 ? 2 : 1); ++strip) {
            const State s = regs.Of(prim(1011 + uint32_t(strip)));
            want(s, Bits(s.tex0, 0, 14) == named ? part.source[0] : -1, strip);
        }
        if (pr.variant == 3) {
            Regs env = regs;
            Environment(env, p);
            want(env.Of(prim(1010)), part.source[1], 2);
        }
    }
}

void DrawPart(Stage& st, const Frame& f, const PartBuffers& pb, const Draw& d, uint32_t index) {
    const State& s = d.s;
    auto* const cmd = st.cmd;
    if (d.source >= 0) st.Read(d.source);
    const bool date = Bits(s.test, 14, 1);
    if (date) DateReady(st, s.frame);
    if (st.Use(s.frame, Stage::kParts)) cmd->set_opaque_state(), g_fixed.Begin(*cmd), cmd->set_program(g_prog), Bind(*cmd, pb);
    const Vulkan::Image& to = *BufferImage(st.target);
    float target[4];
    Place(st, s, to.get_width(), to.get_height(), target);
    if (d.screen) taa::Shift(st.sx, st.sy, target);
    cmd->push_constants(target, 0, sizeof target);
    VkRect2D cut;
    if (!Scissor(st, st.target, s, &cut)) return;
    cmd->set_scissor(cut);
    Fixed fx;
    VkBlendFactor &sf = fx.sf, &df = fx.df;
    VkBlendOp& op = fx.op;
    const bool blend = fx.blend = Bits(s.prim, 6, 1) && Blend(s.alpha, &sf, &df, &op);
    if (blend) {
        if (Bits(s.alpha, 4, 2) == 1) {         // by the alpha that lies there
            for (VkBlendFactor* f : {&sf, &df}) *f = *f == VK_BLEND_FACTOR_SRC_ALPHA ? VK_BLEND_FACTOR_DST_ALPHA : *f == VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA ? VK_BLEND_FACTOR_ONE_MINUS_DST_ALPHA : *f;
        } else if (sf == VK_BLEND_FACTOR_SRC_ALPHA && (df == VK_BLEND_FACTOR_ONE || df == VK_BLEND_FACTOR_ZERO)) {
            sf = VK_BLEND_FACTOR_ONE;           // (eg_part.frag has multiplied)
        }
    }
    const uint32_t ztst = Bits(s.test, 17, 2);
    fx.zwrite = !Bits(s.zbuf, 32, 1);
    fx.zcmp = !Bits(s.test, 16, 1) || ztst == 1 ? VK_COMPARE_OP_ALWAYS : ztst == 0 ? VK_COMPARE_OP_NEVER : ztst == 2 ? VK_COMPARE_OP_GREATER_OR_EQUAL : VK_COMPARE_OP_GREATER;
    // DATE: only where the top bit of the alpha there is DATM.  The game lays a projected shadow over the room so, inside marks it drew; a
    // room widened beside 4:3 would be darkened all over.  What such a part writes in the alpha is taken to keep the bit: a stencil made
    // anew for each part would copy the whole picture each time.  But FBA writes the top bit as 1: where DATM is 0 the first triangle
    // to darken a pixel shuts it to the rest, so the pieces of a shadow over each other (the A.G.W.S.' machines) darken it once.
    const uint32_t no = Bits(s.frame, 32, 32);
    const bool shut = date && Bits(s.fba, 0, 1) && !Bits(s.test, 15, 1) && !(no >> 31);
    cmd->set_stencil_test(date);
    if (date) cmd->set_stencil_ops(VK_COMPARE_OP_EQUAL, shut ? VK_STENCIL_OP_INVERT : VK_STENCIL_OP_KEEP, VK_STENCIL_OP_KEEP, VK_STENCIL_OP_KEEP),
              cmd->set_stencil_reference(0x80, shut ? 0x80 : 0, uint8_t(Bits(s.test, 15, 1) << 7));
    uint32_t mask = 0;
    for (uint32_t k = 0; k < 3; ++k) mask |= (no >> 8 * k & 0xff) != 0xff ? 1u << k : 0;
    if (!(no >> 31)) mask |= 8, date ? void() : AlphaWritten(st);
    fx.mask = mask;
    if (d.flags & kMarkOnly) fx.mask = 8, fx.zwrite = false, fx.blend = false;
    else if (d.flags & kNoAlpha) fx.mask &= 7;
    g_fixed.Set(*cmd, fx);
    if (d.sky) {
        const EgCamera& cam = f.cams[f.parts[d.part].p.camera & 63];
        EgPart still = {};
        for (int k = 0; k < 4; ++k) still.q[k][k] = 1;
        float inv[4][4];
        const bool known = ToWorld(still, cam, inv[0]);
        cmd->set_program(g_prog_sky);
        xsgsky::Give(*cmd, *d.sky, known ? cam.vp : nullptr, known ? inv : nullptr, f.vsync, st.sy);
        Issue(*cmd, pb, d, index);
        return;
    }
    if (!d.npieces || d.Mapped()) {
        cmd->set_program(d.look.surface.kind ? g_prog_kind : d.Mapped() ? g_prog_mapped : g_prog);
        Issue(*cmd, pb, d, index);
        return;
    }
    for (uint32_t k = 0, first = d.first; k < d.npieces; first += d.pieces[k++].n) {
        cmd->set_program(d.pieces[k].solid ? g_prog_solid : g_prog);
        Issue(*cmd, pb, d, index, first, d.pieces[k].n);
    }
}

/* A shot whose room ends beside a narrower picture (wide_frame.c): black beside that */
void Framed(Vulkan::CommandBuffer& cmd, const Vulkan::Image& out, float wide, float show) {
    const uint32_t w = out.get_width(), side = uint32_t(std::max(0.0f, float(w) * (1.0f - show / wide) * 0.5f));
    if (!side) return;
    cmd.barrier(VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_WRITE_BIT, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT);
    Vulkan::RenderPassInfo rp;
    rp.num_color_attachments = 1;
    rp.color_attachments[0] = &out.get_view();
    rp.clear_attachments = rp.store_attachments = 1;
    rp.render_area = {{0, 0}, {side, out.get_height()}};
    for (int k = 0; k < 2; ++k, rp.render_area.offset.x = int32_t(w - side)) cmd.begin_render_pass(rp), cmd.end_render_pass();
    cmd.barrier(VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_WRITE_BIT, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT);
}

/* The width of the last pictures of the 4:3 frame alone, 0: none.  Nothing is drawn beside the frame (a film, a screen of plain sprites):
   what is there is an older picture's, and the filters would lay it over the frame's edges as a line.  So such a picture is the frame,
   shown between the window's black bars as the GS's is; but one of clears and fades alone (OnlyOver) shows the picture before as wide as that was
   (a load during play: the room, which had been cut to 4:3 for a picture or two).  A cutscene's shape (Frame.shape) is drawn so too, at its width, which slides.  The newest few
   such widths, each with the GS's width it is and the cutscene's shape around it: an older picture may still be shown.  (Read by the
   threads that show pictures) */
constexpr size_t kNarrows = 8;
std::atomic<uint64_t> g_narrow[kNarrows];
std::atomic<uint32_t> g_narrow_next;
void Narrow(picture::Plan& p, float to, uint32_t shape) {
    const float k = to / p.wide;
    p.w = uint32_t(std::lround(float(p.w) * k)), p.sw = uint32_t(std::lround(float(p.sw) * k)), p.wide = to;
    const uint64_t v = p.w | uint64_t(uint32_t(to)) << 32 | uint64_t(shape) << 48;
    if (g_narrow[(g_narrow_next + kNarrows - 1) % kNarrows] != v) g_narrow[g_narrow_next++ % kNarrows] = v;
}
void Shaped(picture::Plan& p, const Frame& f) {
    static uint32_t full;
    if (p.w != full) {          // another window: the widths it had mean nothing now
        full = p.w;
        for (auto& n : g_narrow) n = 0;
    }
    static bool alone;          // the picture before was the 4:3 frame alone
    const uint32_t shape = f.shape && float(f.shape) < p.wide ? f.shape : 0;
    alone = p.wide > 512.0f && !Beside(f) && (alone || !OnlyOver(f));
    if (alone) Narrow(p, 512.0f, shape);
    else if (shape) Narrow(p, float(shape), shape);
}

Vulkan::ImageHandle Render(const Frame& f, int64_t period, const std::vector<Was>* was, const std::vector<float>* was_joints) {
    room::Check(*g_dev);
    g_plan = picture::Next(period);
    Shaped(g_plan, f);
    taa::Begin(g_plan.smooth == 3 && !g_plan.exact);
    WantSides(64, false);
    const bool lay_edges = edges::Wanted(f, g_plan.wide, SidesWanted());
    WantSides(64, lay_edges);                     // (before the parts are built: what the sides draw is worked out with them)
    surface::Tick(*g_dev);
    LightSettings();
    mouse::Ask();
    static Built b;
    static std::vector<uint32_t> ends;          // of each item's draws
    b.quads = g_normals, b.gpu.clear(), b.draws.clear(), b.own.clear(), ends.clear(), b.unnamed = 0;
    for (const Part& p : f.parts)
        if (Program pr; Known(p.p, &pr))
            if (const auto it = g_meshes.find(p.p.mesh); it != g_meshes.end()) Ready(it->second, pr);
    const bool meshes = Gather();
    for (const Item& i : f.items) {
        if (meshes && i.kind == Item::kPart) BuildPart(b, f, i.index, was, was_joints);
        ends.push_back(uint32_t(b.draws.size()));
    }
    g_left_out = b.unnamed;
    drops::Step(f.vsync);
    Stage st = {nullptr, &g_plan};
    const size_t end = g_plan.exact ? f.items.size() + 1 : picture::SceneEnds(f);         // (exact has one phase)
    for (size_t k = 0; k < std::min(end, f.items.size()); ++k) st.late_prim += f.items[k].kind == Item::kPrim;
    st.Phase(!end);
    if (!BeginPrims(st, f)) return {};
    for (size_t i = 0; i < b.draws.size(); ++i)
        if (const int32_t from = b.draws[i].source; from >= 0) ReadBuffer(st, from, b.draws[i].s, b.gpu[i].window, b.gpu[i].pic);
    SceneState scene = {st.w, st.h, st.sx, st.sy, st.wide, &f, nullptr, &b, nullptr, nullptr, {}};
    kind::Plan(b, scene);
    const PartBuffers pb = {Buffer(b.quads, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT), Buffer(b.gpu, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT), Buffer(b.own, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT)};
    if (!pb.quads || !pb.gpu || !pb.own) return {};

    auto cmd = g_dev->request_command_buffer();
    st.cmd = cmd.get();
    picture::Began(*cmd, g_plan, uint32_t(b.draws.size()));
    scene.parts = pb;
    try {
        BeginBuffers(st, f);
        kind::Shadows(*cmd, scene);
        /* The soft edges of hair come after the last draw that hides what is behind it, or the sky, of the scene or of what is drawn after it */
        std::vector<uint32_t> fringes;
        const uint32_t late = end && end <= ends.size() ? ends[end - 1] : 0;
        uint32_t covers[2] = {~0u, ~0u};
        for (uint32_t i = 0; i < b.draws.size(); ++i)
            if (b.draws[i].fringe) fringes.push_back(i);
        if (!fringes.empty())
            for (uint32_t i = 0; i < b.draws.size(); ++i)
                if (const Draw& d = b.draws[i]; d.screen && ((d.cls <= Class::kCover && d.strip == 0) || d.cls == Class::kSky)) covers[i >= late] = i;
        uint32_t opaque = ~0u;                      // the last draw of a surface that hides what is behind it
        uint32_t edged = ~0u;                       // ... or of the sky, which may come after them: where the set ends is laid black after that
        if (SidesWanted()) {
            uint32_t seen[64] = {}, most = 0;
            for (uint32_t i = 0; i < b.draws.size(); ++i) {
                const Draw& d = b.draws[i];
                if (!d.screen) continue;
                if (d.cls <= Class::kCover && d.strip == 0) opaque = edged = i;
                else if (d.cls == Class::kSky) edged = i;
                const uint32_t cam = f.parts[d.part].p.camera & 63;
                if (++seen[cam] > most) most = seen[cam], scene.cam = &f.cams[cam];
            }
            if (g_before) g_before(*cmd, scene);
            DrawSides(st, scene);
            picture::Lap(*cmd, picture::kSidesPass);
        }
        if (scene.sides) SoftUnder(scene.sides->depth.get(), scene.sides->base.get(), scene.sides->margin, scene.cam);
        else SoftUnder(nullptr, nullptr, 0, nullptr);
        uint32_t next = 0;
        int run = -1;                               // (gpu_prof: the pass the items since the last lap were)
        for (size_t k = 0; k < f.items.size(); ++k) {
            const Item& it = f.items[k];
            const int pass = it.kind == Item::kPart ? picture::kPartsPass : f.prims[it.index].full ? picture::kFullPass : picture::kPrimsPass;
            if (run >= 0 && (pass != run || k == end)) picture::Lap(*cmd, run);
            run = pass;
            if (k == end && k) EndScene(st, f, end), picture::Lap(*cmd, picture::kEndPass);
            for (; next < ends[k]; ++next) {
                if (!b.draws[next].fringe) DrawPart(st, f, pb, b.draws[next], next);
                const bool after = next == opaque && g_after_opaque, edge = next == edged && lay_edges, soft = next == covers[next >= late];
                if (!after && !edge && !soft) continue;
                if (after || edge) {
                const int32_t into = st.target;
                st.Leave();
                scene.color = BufferImage(into);
                if (after) g_after_opaque(*cmd, scene);
                if (edge) edges::Lay(*cmd, scene);
                }
                if (soft)
                    for (const uint32_t i : fringes)
                        if ((i >= late) == (next >= late)) DrawPart(st, f, pb, b.draws[i], i);
            }
            if (f.items[k].kind == Item::kPrim) DrawPrim(st, f.prims[f.items[k].index], f.items[k].index);
        }
        if (run >= 0) picture::Lap(*cmd, run);
        if (end && end == f.items.size()) EndScene(st, f, end);
        if (g_plan.exact) st.Leave();
        else Settle(st);
    } catch (const room::NoPicture&) {          // (a buffer found no room on the card: what was drawn so far is done, and no picture made)
        st.Leave();
        picture::Ended(*cmd);
        mouse::Submit(cmd);
        EndBuffers(f);
        return {};
    }
    picture::Lap(*cmd, picture::kEndPass);
    if (g_after) g_after(*cmd, scene);
    picture::Lap(*cmd, picture::kAfterPass);
    /* The buffer goes on being drawn into; what is shown is a copy */
    Vulkan::ImageHandle out;
    if (const Vulkan::Image* const from = Shown(f)) out = picture::Finish(*cmd, *from, g_plan);
    if (out && f.show) Framed(*cmd, *out, st.wide, float(f.show));
    if (out) mouse::Draw(*cmd, f, scene.sides, *out, st.wide);
    if (g_read) g_read(st);
    picture::Lap(*cmd, picture::kFinishPass);
    picture::Ended(*cmd);
    mouse::Submit(cmd);
    EndBuffers(f);
    return out;
}

/* [debug] engine_shot = v,..: the picture made at these vblanks, raw RGBA, into native_dir (engine_sides = 1: and what stands beside it) */
void Shots() {
    g_shots.clear();
    if (const std::string v = xsgcfg::Get("debug.engine_shot"); !v.empty())
        for (const char *s = v.c_str(), *e = s; *s; s = *e ? e + 1 : e) {
            char* end;
            const unsigned long at = std::strtoul(s, &end, 0);
            if ((e = end) == s) break;
            g_shots.insert(uint32_t(at));
        }
}
void Shot(uint32_t frame, const Vulkan::Image& img, const char* what, uint32_t bytes) {
    const uint32_t w = img.get_width(), h = img.get_height();
    Vulkan::BufferCreateInfo bi = {};
    bi.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT;
    bi.domain = Vulkan::BufferDomain::CachedHost;
    bi.size = VkDeviceSize(w) * h * bytes;
    auto buf = g_dev->create_buffer(bi);
    auto cmd = g_dev->request_command_buffer();
    cmd->copy_image_to_buffer(*buf, img, 0, {}, {w, h, 1}, 0, 0, {VkImageAspectFlags(img.get_format() == VK_FORMAT_D32_SFLOAT ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT), 0, 0, 1});
    cmd->barrier(VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_HOST_BIT, VK_ACCESS_HOST_READ_BIT);
    Vulkan::Fence fence;
    g_dev->submit(cmd, &fence);
    fence->wait();
    char name[64];
    std::snprintf(name, sizeof name, "/%s_%06u_%ux%u.%s", what, frame, w, h, bytes == 4 && *what == 'e' ? "rgba" : "raw");
    if (std::FILE* f = std::fopen((g_dir + name).c_str(), "wb")) {
        std::fwrite(g_dev->map_host_buffer(*buf, Vulkan::MEMORY_ACCESS_READ_BIT), bytes, size_t(w) * h, f);
        std::fclose(f);
    }
}
/* [debug] engine_seq = FROM,TO: each picture Show gives while its newer step is in FROM..TO, at half size (seq_N), and in the log its two
   steps and the moment between them: the pictures between the steps in a row, as the screen gets them */
void Sequence(const Vulkan::Image& img, const Moment& m, bool again) {
    static uint32_t n;
    Log("seq %u: steps %u and %u at %.3f%s", n, m.older, m.newer, m.t, again ? ", the same picture again" : "");
    if (again) return;
    const uint32_t w = img.get_width(), h = img.get_height();
    Vulkan::ImageHandle half = picture::Take(w / 2, h / 2, VK_FORMAT_R8G8B8A8_UNORM);
    if (!half) return;
    auto cmd = g_dev->request_command_buffer();
    const auto all = [&] { cmd->barrier(VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_WRITE_BIT, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT); };
    all();
    cmd->blit_image(*half, img, {0, 0, 0}, {int32_t(w / 2), int32_t(h / 2), 1}, {0, 0, 0}, {int32_t(w), int32_t(h), 1}, 0, 0, 0, 0, 1, VK_FILTER_LINEAR);
    all();
    g_dev->submit(cmd);
    Shot(n++, *half, "seq", 4);
    picture::Give(std::move(half));
}

}  // namespace

void Bind(Vulkan::CommandBuffer& cmd, const PartBuffers& pb) {
    cmd.set_cull_mode(VK_CULL_MODE_NONE);
    cmd.set_primitive_topology(VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST);
    cmd.set_storage_buffer(0, 0, *pb.quads);
    cmd.set_storage_buffer(0, 1, *pb.gpu);
    cmd.set_index_buffer(*g_arena.ib, 0, VK_INDEX_TYPE_UINT32);
    cmd.set_vertex_attrib(0, 0, VK_FORMAT_R32G32B32A32_SFLOAT, offsetof(Vertex, p));
    cmd.set_vertex_attrib(1, 0, VK_FORMAT_R32G32B32A32_SFLOAT, offsetof(Vertex, n));
    cmd.set_vertex_attrib(2, 0, VK_FORMAT_R32G32B32A32_SFLOAT, offsetof(Vertex, c));
    cmd.set_vertex_attrib(3, 0, VK_FORMAT_R32G32B32A32_UINT, offsetof(Vertex, b));
    cmd.set_vertex_attrib(4, 0, VK_FORMAT_R32G32B32A32_SFLOAT, offsetof(Vertex, w));
}
void Issue(Vulkan::CommandBuffer& cmd, const PartBuffers& pb, const Draw& d, uint32_t index) { Issue(cmd, pb, d, index, d.first, d.n); }
void Issue(Vulkan::CommandBuffer& cmd, const PartBuffers& pb, const Draw& d, uint32_t index, uint32_t first, uint32_t n) {
    /* What it reads may not be there yet: a buffer the game reads before anything made it, or one a new size dropped (Settle).  The
       drawing makes it (Stage::Read), but the passes before it (sides, shadows) come first (ev2021, ev3300: the renderer fell over) */
    const Vulkan::Image* const from = d.look.img ? d.look.img.get() : d.source >= 0 ? BufferImage(d.source) : d.image ? d.image->img.get() : g_white.get();
    if (!from) return;
    if (d.look.img) cmd.set_texture(0, 2, from->get_view(), *d.look.sampler);
    else cmd.set_texture(0, 2, from->get_view(), Vulkan::StockSampler::NearestClamp);
    if (d.Mapped())             /* (one missing: mode says so, and any image stands in) */
        for (const auto& [at, map] : {std::pair{4u, &d.look.normals}, std::pair{5u, &d.look.metal_rough}})
            cmd.set_texture(0, at, (*map ? *map : g_white)->get_view(), *d.look.map_sampler);
    if (d.look.surface.kind) cmd.set_texture(0, 6, kind::Map(), Vulkan::StockSampler::NearestClamp);
    cmd.set_vertex_binding(0, d.own ? *pb.own : *g_arena.vb, 0, sizeof(Vertex));
    cmd.draw_indexed(n, 1, first, d.base, index);
}
void Place(const Stage& st, const State& s, uint32_t w, uint32_t h, float target[4]) {
    const float off = Bits(s.frame, 16, 6) == 8 ? (st.wide - 512.0f) / 2.0f : 0.0f;        // only a screen is wider than the GS's
    target[0] = float(Bits(s.xyoffset, 0, 16)) / 16.0f - off - 0.5f / st.sx, target[1] = float(Bits(s.xyoffset, 32, 16)) / 16.0f - 0.5f / st.sy;      // (the GS samples a pixel at its corner)
    target[2] = st.sx / float(w), target[3] = st.sy / float(h);
}

/* (as large as eg_picture.h says) */
Vulkan::ImageHandle DrawFrame(const Frame& f, uint32_t, uint32_t, const std::vector<Was>* was, const std::vector<float>* was_joints) { return Render(f, 0, was, was_joints); }
const Mesh* MeshOf(uint32_t id) {
    const auto it = g_meshes.find(id);
    return it == g_meshes.end() ? nullptr : &it->second;
}

/* Two steps draw the same: the world stands still (the game's pause) */
static bool Same(const Step& a, const Step& b) {
    const Frame &x = a.f, &y = b.f;
    const auto pod = [](const auto& u, const auto& v) { return u.size() == v.size() && (u.empty() || !std::memcmp(u.data(), v.data(), u.size() * sizeof u[0])); };
    if (x.show != y.show || x.shape != y.shape || x.field != y.field || a.s.looks != b.s.looks || (a.s.looks && std::memcmp(&a.look, &b.look, sizeof a.look)) || x.parts.size() != y.parts.size() ||
        x.prims.size() != y.prims.size() || !pod(x.items, y.items) || !pod(x.joints, y.joints) || !pod(x.cams, y.cams) || !pod(x.prim_vertices, y.prim_vertices))
        return false;
    for (size_t i = 0; i < x.parts.size(); ++i) {
        const Part &p = x.parts[i], &q = y.parts[i];
        if (std::memcmp(&p.p, &q.p, sizeof p.p) || p.joint_at != q.joint_at || p.source[0] != q.source[0] || p.source[1] != q.source[1] || p.made != q.made ||
            std::memcmp(p.regs.r, q.regs.r, sizeof p.regs.r))
            return false;
    }
    for (size_t i = 0; i < x.prims.size(); ++i) {
        const Prim &p = x.prims[i], &q = y.prims[i];
        if (std::memcmp(&p.s, &q.s, offsetof(State, prim)) || p.s.prim != q.s.prim || p.first != q.first || p.n != q.n || p.target != q.target || p.source != q.source ||
            p.image != q.image || p.low != q.low || p.bit != q.bit || p.copy != q.copy || p.own != q.own || p.over != q.over || p.wide != q.wide || p.full != q.full ||
            p.fill != q.fill || std::memcmp(p.rect, q.rect, sizeof p.rect))
            return false;
    }
    return true;
}

/* The first n steps a native menu covered are drawn after all, in their order, which carries their buffers on */
static void Uncover(size_t n) {
    for (size_t i = 0; i < n; ++i) {
        const Step& u = *g_unseen[i].step;
        *u.f.before = {};                       // (kept for the moments beside it: taken again, as they are now)
        if (const Vulkan::ImageHandle p = Render(u.f, 0, nullptr, nullptr)) g_picture = p, g_fresh = true;
        g_drawn_version = picture::Version();
    }
    g_unseen.erase(g_unseen.begin(), g_unseen.begin() + ptrdiff_t(n));
}

/* A step is complete.  It is drawn once as it is, which carries on the buffers that last, and kept for the moments beside it. */
static void Complete(const EgStep& s, const HudLook* look) {
    WriteBack(g_frame, g_regs);
    EndPrims(g_frame, nullptr);
    if (g_frame.items.empty()) return;
    auto n = std::make_shared<Step>();
    n->f = std::move(g_frame);
    g_frame = TakeFrame();
    std::copy_n(g_cams, 64, n->cams);
    n->f.cams.assign(g_cams, g_cams + 64);
    n->s = s;
    if (look) n->look = *look;
    n->came = xsgrate::Ns();
    n->f.vsync = s.frame;
    n->f.show = s.show;
    n->f.shape = s.shape;
    n->f.field = uint8_t(s.field);
    n->f.cutscene = uint8_t(s.scene);
    ++g_done;
    Bury();
    /* With nothing drawn between the steps (frame_rate = original) a step's picture stays for the whole step: the time resolution =
       auto has for it is half of that, not half of a 60th.  The step's length is the game's vblanks, not the time between two steps
       coming, which come two at once after a wait. */
    static uint32_t stepped;
    const uint32_t vblanks = s.frame - stepped, period = xsgrate::ReadGameClock(*g_shm).period;
    const int64_t alone = stepped && vblanks <= 6 && n->came - g_shown > 100000000 ? int64_t(vblanks) * period : 0;
    stepped = s.frame;
    /* The world stands still (the game's pause): this step draws what the one two before drew (the two screens take turns), and the one
       before it what its own two before drew, so both screens and the window have it already.  It is kept for the moments beside it, with
       the buffers that one went on from (Frame::before), and not drawn 30 times a second again.  Not at once: the same draws over what
       the last picture left (a fade, a trail) still change it for a while, until it has settled */
    constexpr uint32_t kSettled = 60;
    const std::shared_ptr<Step> two = g_two[0];
    g_still = two && Same(*two, *n) ? g_still + 1 : 0;
    g_two[0] = g_two[1], g_two[1] = n;
    g_settled = g_still < kSettled ? 0 : g_settled ? g_settled : s.frame;
    if (g_still >= kSettled && g_picture && !g_lacking && g_drawn_version == picture::Version()) {
        n->f.before = two->f.before;
        photo::Came(n);
        g_time.Came(std::move(n), xsgrate::ReadGameClock(*g_shm));
        return;
    }
    /* Under a native menu the window has the still taken as it opened (xsg_gpu.cpp TakeBackdrop): the step is kept for the moments
       beside it and drawn when the menu goes, not 30 times a second for nobody.  Those left undrawn are kept while one is the last to draw
       into a buffer (the two screens: the newest two), and drawn in their order when a step reads what one of them drew (a screen copied
       for a wipe, a picture made for a texture as a room loads), which is drawn itself then, as are those after it that read it.  A screen
       a step only draws over is not counted: what shows of it there is the picture the screen held, which a still room has the same. */
    if (g_covered && g_picture) {
        std::vector<int32_t> need, leans, wrote;
        NeedsBefore(n->f, need, &leans, &wrote);
        const auto has = [](const std::vector<int32_t>& v, int32_t b) { return std::find(v.begin(), v.end(), b) != v.end(); };
        const auto read = [&](const std::vector<int32_t>& from) { return std::any_of(leans.begin(), leans.end(), [&](int32_t b) { return has(from, b); }); };
        bool reads = read(g_covered_wrote);
        for (const Unseen& u : g_unseen) reads |= read(u.wrote);
        if (reads) {
            Uncover(g_unseen.size());
            g_covered_wrote = std::move(wrote);
        } else {
            auto cmd = g_dev->request_command_buffer();
            KeepBefore(*cmd, n->f, need);
            g_dev->submit(cmd);
            g_covered_wrote.clear();
            g_unseen.push_back({n, std::move(wrote)});
            // (one whose buffers the later ones all draw into again has nothing left to give; more than two: the oldest is drawn)
            for (size_t i = 0; i + 1 < g_unseen.size();) {
                bool over = true;
                for (const int32_t x : g_unseen[i].wrote)
                    over &= std::any_of(g_unseen.begin() + ptrdiff_t(i) + 1, g_unseen.end(), [&](const Unseen& later) { return has(later.wrote, x); });
                if (over) g_unseen.erase(g_unseen.begin() + ptrdiff_t(i));
                else ++i;
            }
            if (g_unseen.size() > 2) Uncover(g_unseen.size() - 2);
            photo::Came(n);
            g_time.Came(std::move(n), xsgrate::ReadGameClock(*g_shm));
            return;
        }
    }
    const Vulkan::ImageHandle p = Render(n->f, alone, nullptr, nullptr);
    g_drawn_version = picture::Version();
    n->f.unnamed += g_left_out;
    /* Something large is missing: the last picture stays a moment (a fade, a screen copied in a way we do not know), then what is there is
       drawn, with its hole, rather than nothing */
    static const char* const force = xsgcfg::CStr("debug.engine_large");         /* from,to: as if these steps had something large missing */
    static const uint32_t from = force ? uint32_t(std::strtoul(force, nullptr, 0)) : 0, to = force && std::strchr(force, ',') ? uint32_t(std::strtoul(std::strchr(force, ',') + 1, nullptr, 0)) : 0;
    constexpr uint32_t kKeep = 30;
    if (to && s.frame >= from && s.frame <= to) n->f.large = 1;
    if (!n->f.large) g_lacking = 0;
    else if (!g_lacking++) Log("vsync %u: something large is drawn from a texture nobody can name (%u draws left out): the last picture stays for %u steps at most", s.frame, n->f.unnamed, kKeep);
    n->f.large = g_lacking && g_lacking <= kKeep && g_picture;
    static uint32_t kept, held;         // the step of the picture that stays, and how many came after it
    if (n->f.large) ++held;
    else if (p) {
        if (held) Log("vsync %u: the picture of step %u stood for the %u steps after it", s.frame, kept, held);
        g_picture = p, kept = s.frame, held = 0;
    }
    g_fresh = true;
    static const bool test = xsgcfg::CStr("debug.engine_mid") != nullptr;
    if (test) MidTest(*g_dev, n, g_picture);
    photo::Came(n);
    g_time.Came(std::move(n), xsgrate::ReadGameClock(*g_shm));
}

void Init(Vulkan::Device* dev, const GpuShm* shm) {
    g_dev = dev;
    g_shm = shm;
    InitPrims(*dev);
    picture::Init(*dev);
    InitSides(*dev);
    mouse::Init(*dev);
    edges::Init(*dev);
    InitLight(*dev);
    photo::Init(*dev, shm);
    InitBook(*dev);
    if (xsgcfg::CStr("debug.engine_sides")) WantSides(8, true);
    Vulkan::ResourceLayout vl, fl;
    vl.input_mask = 31;
    vl.output_mask = 31;
    vl.sets[0].storage_buffer_mask = 3;
    vl.push_constant_size = 16;
    fl.input_mask = 31;
    fl.output_mask = 1;
    fl.sets[0].storage_buffer_mask = 2;
    fl.sets[0].sampled_image_mask = 4;
    for (int i = 0; i < 3; ++i) vl.sets[0].meta[i].array_size = fl.sets[0].meta[i].array_size = 1;
    g_prog = dev->request_program(dev->request_shader(kPartVert, sizeof kPartVert, &vl), dev->request_shader(kPartFrag, sizeof kPartFrag, &fl));
    g_prog_solid = dev->request_program(dev->request_shader(kPartVert, sizeof kPartVert, &vl), dev->request_shader(kSolidFrag, sizeof kSolidFrag, &fl));
    {
        Vulkan::ResourceLayout mv = vl, mf = fl;    // (the light's constants, the maps, where the surface lies)
        mv.output_mask |= 7u << 7, mf.input_mask |= 7u << 7;
        mf.sets[0].storage_buffer_mask = 3, mf.sets[0].sampled_image_mask = 4 | 16 | 32;
        for (int i = 3; i < 6; ++i) mf.sets[0].meta[i].array_size = 1;
        g_prog_mapped = dev->request_program(dev->request_shader(kMappedVert, sizeof kMappedVert, &mv), dev->request_shader(kMappedFrag, sizeof kMappedFrag, &mf));
        mv.output_mask |= 3u << 10, mf.input_mask |= 3u << 10;
        mf.sets[0].sampled_image_mask |= 64, mf.sets[0].meta[6].array_size = 1;
        g_prog_kind = dev->request_program(dev->request_shader(kKindVert, sizeof kKindVert, &mv), dev->request_shader(kKindFrag, sizeof kKindFrag, &mf));
    }
    vl.output_mask |= 1u << 8, fl.input_mask |= 1u << 8;
    vl.sets[1].uniform_buffer_mask = fl.sets[1].uniform_buffer_mask = 8;
    fl.sets[1].sampled_image_mask = 1 | 2 | 4 | 16;
    for (int i = 0; i < 5; ++i) vl.sets[1].meta[i].array_size = fl.sets[1].meta[i].array_size = 1;
    g_prog_sky = dev->request_program(dev->request_shader(kSkyVert, sizeof kSkyVert, &vl), dev->request_shader(kSkyFrag, sizeof kSkyFrag, &fl));
    g_fixed.Enable(FixedState::Can(*dev));
    g_solid = xsgcfg::GetBool("debug.engine_solid");
    warm::Name(g_prog, "eg.parts"), warm::Name(g_prog_solid, "eg.parts_solid"), warm::Name(g_prog_sky, "eg.sky"), warm::Name(g_prog_mapped, "eg.parts_mapped"), warm::Name(g_prog_kind, "eg.parts_kind");
    kind::Init(*dev);
    xsgsky::InitPictures(dev);
    const uint32_t white = 0x80808080u;
    const Vulkan::ImageInitialData init = {&white, 0, 0};
    g_white = dev->create_image(Vulkan::ImageCreateInfo::immutable_2d_image(1, 1, VK_FORMAT_R8G8B8A8_UNORM), &init);
    const char* const alone = xsgcfg::CStr("debug.engine_alone");
    g_on = xsgdraw::Engine();
    g_alone = g_on && !(alone && !std::strcmp(alone, "0"));       // (the game says so with its first vblank)
    if (const char* s = xsgcfg::CStr("debug.native_dir"); s && *s) g_dir = s;
    Shots();
    if (const char* s = xsgcfg::CStr("debug.engine_seq"); s && std::strchr(s, ','))
        g_seq[0] = uint32_t(std::strtoul(s, nullptr, 0)), g_seq[1] = uint32_t(std::strtoul(std::strchr(s, ',') + 1, nullptr, 0));
}

bool On() { return g_on; }
bool Alone() { return g_on && g_alone; }
const std::vector<uint64_t>& Registers() {
    static std::vector<uint64_t> q;
    q.assign(2, 0);
    for (uint32_t a = 0; a < 0x54; ++a) {
        const bool draws = a == 4 || a == 5 || (a >= 0xa && a <= 0x13) || a == 0x3f || (a >= 0x50 && a <= 0x53);      // (vertices, nothing, transfers)
        if (!draws && g_regs.r[a]) q.push_back(g_regs.r[a]), q.push_back(a);
    }
    q[0] = (q.size() / 2 - 1) | 1ull << 15 | 1ull << 60, q[1] = 0xe;       // A+D, the last
    return q;
}

void Message(uint32_t kind, uint32_t id, const uint8_t* payload, uint32_t len) {
    if (kind == EG_ALONE) {
        std::lock_guard<std::mutex> l(g_busy);
        g_alone = id != 0, g_kicks = kOthers;
        return;
    }
    /* What the game sends once is kept while this engine is off: it may still send it (it hears of the switch later) and counts on it
       being here when it is switched on again */
    if (!g_on && kind != EG_MESH && kind != EG_SET && kind != EG_FORGET) return;
    std::lock_guard<std::mutex> l(g_busy);
    switch (kind) {
    case EG_MESH: {
        Mesh& m = g_meshes[id];
        Drop(m);
        m = Mesh();
        std::memcpy(&m.head, payload, sizeof m.head);
        m.codes.assign(payload + sizeof m.head, payload + sizeof m.head + m.head.bytes);
        break;
    }
    case EG_SET: g_sets[id].bytes.assign(payload, payload + len); break;
    case EG_NEXT: case EG_LOOK: case EG_VIEW: g_time.Message(kind, payload, len); break;
    case EG_STEP: {
        const EgStep& s = *reinterpret_cast<const EgStep*>(payload);
        g_steps = true;
        Complete(s, s.looks ? reinterpret_cast<const HudLook*>(payload + sizeof s) : nullptr);
        break;
    }
    case EG_LAY:
        if (const auto it = g_sets.find(id); it != g_sets.end()) EndPrims(g_frame, nullptr), names::Laid(id, it->second);
        break;
    case EG_FORGET: g_dead.push_back({id, 30}); break;
    case EG_NORMALS: std::memcpy(g_normals.data(), payload, std::min<size_t>(len, g_normals.size() * 4)); break;
    case EG_CAMERA: g_cams[id & 63] = {}, std::memcpy(&g_cams[id & 63], payload, std::min<size_t>(len, sizeof(EgCamera))); break;
    case EG_PART: {
        const State s = g_regs.Of(0);
        EndPrims(g_frame, &s);
        g_frame.parts.emplace_back();
        Part& p = g_frame.parts.back();
        std::memcpy(&p.p, payload, sizeof p.p);
        p.joint_at = uint32_t(g_frame.joints.size() / 16);
        const size_t at = g_frame.joints.size();
        g_frame.joints.resize(at + size_t(p.p.joints) * 16);
        std::memcpy(g_frame.joints.data() + at, payload + sizeof p.p, size_t(p.p.joints) * 64);
        if (const float down = p.p.joints ? SetDownBy(p.p.slot) : 0.0f; down != 0) {
            float world[16];
            if (Program pr; Known(p.p, &pr) && pr.group < 4 && ToWorld(p.p, g_cams[p.p.camera & 63], world)) {
                p.down = down;
                for (int k = 0; k < 3; ++k) {       // (down in the world, as the model has it)
                    const float* const c = world + 4 * k;
                    const float by = -down * c[1] / std::max(c[0] * c[0] + c[1] * c[1] + c[2] * c[2], 1e-12f);
                    for (uint32_t i = 0; i < p.p.joints; ++i) g_frame.joints[at + i * 16 + 12 + size_t(k)] += by;
                }
            }
        }
        p.regs = g_regs, p.source[0] = BufferNamed(s.tex0), p.source[1] = -1;
        if (Program pr; p.source[0] < 0 && Known(p.p, &pr) && (pr.style & kProjected)) p.made = Uploaded(s);
        if (Program pr; Known(p.p, &pr) && pr.variant == 3) {
            Regs env = g_regs;
            Environment(env, p.p);
            p.source[1] = BufferNamed(env.Of(0).tex0);
        }
        g_drawn = Draws(p.p);
        if (Program pr; g_alone && Known(p.p, &pr)) Follow(g_regs, p.p, pr);
        if (Program pr; Known(p.p, &pr)) Want(p, pr);
        g_frame.items.push_back({Item::kPart, uint32_t(g_frame.parts.size() - 1)});
        break;
    }
    }
}

void Gif(uint32_t path, const uint8_t* data, uint32_t len) {
    if (!g_on) return;
    std::lock_guard<std::mutex> l(g_busy);
    const bool parts = path == 1 && g_kicks != kOthers;
    g_path[path & 3].Feed(g_regs, data, len, parts && g_drawn ? nullptr : Prims(g_frame, g_regs));
    if (path == 1 && g_kicks == kBatch) g_kicks = kOthers;
}

void Kicks(uint32_t kind) {
    if (!g_on) return;
    std::lock_guard<std::mutex> l(g_busy);
    switch (kind) {
    case GPU_KICKS_BATCH: g_kicks = kBatch; break;
    case GPU_KICKS_PROGRAM: g_kicks = kProgram; break;
    case GPU_KICKS_OTHERS: g_kicks = kOthers; break;
    }
}

void Vsync(uint32_t frame, uint32_t wide, int scale, uint32_t w, uint32_t h, bool covered) {
    std::lock_guard<std::mutex> l(g_busy);
    static uint32_t version = ~0u;
    static bool wanted;
    if (version != xsgcfg::Version()) version = xsgcfg::Version(), wanted = xsgdraw::Engine(), Shots();   // (a test asks for shots as it goes)
    /* Off when the game is too: it hears of the switch only once settings.ini is saved (600 ms later), and until then it draws for
       this engine alone, which leaves the GS nothing to show (a black picture for that long) */
    if (const bool on = wanted || g_alone; on != g_on) {
        g_on = on;
        if (!g_on) g_picture.reset(), g_show.reset(), g_unseen.clear(), g_covered_wrote.clear(), g_two[0].reset(), g_two[1].reset(), g_still = 0, g_settled = 0, g_frame.Clear(), g_time = {};
    }
    if (!g_on) return;
    picture::Window(wide, scale, w, h);
    if (g_alone) xsgsky::Vsync();
    if (covered != g_covered && !(g_covered = covered)) {        // the menu went: the newest step, for this vsync's present
        Uncover(g_unseen.size());
        g_covered_wrote.clear();
    }
    static const bool kept = xsgcfg::CStr("debug.engine_kept") != nullptr;
    if (kept && frame % 300 == 0) {
        size_t meshes = 0, sets = 0;
        for (const auto& [id, m] : g_meshes) meshes += m.codes.size() + m.v.size() * sizeof(Vertex) + m.index.size() * 4 + m.keys.size() * 4;
        for (const auto& [id, t] : g_sets) sets += t.bytes.size();
        const names::Count c = names::Kept();
        const picture::Card card = picture::Memory();
        const BuffersMB bm = BuffersKept();
        double spare_mb;
        const size_t spares = picture::Spares(&spare_mb);
        Log("kept: %zu meshes %.1f MB, %zu sets %.1f MB, %zu images of sets, %zu uploads %.1f MB, %zu images of uploads; on the card %.0f MB of %.0f (Granite's %.0f)", g_meshes.size(), double(meshes) / 1e6, g_sets.size(), double(sets) / 1e6, ImagesKept(),
            c.uploads, double(c.bytes) / 1e6, c.images, double(card.used) / 1048576, double(card.budget) / 1048576, double(card.granite) / 1048576);
        Log("kept on the card: %u buffers %.0f MB, %u copies of them %.0f MB, depths %.0f MB, copies to read alpha %.0f MB, %zu spare targets %.0f MB", bm.n, bm.bufs, bm.n_again, bm.again, bm.depth, bm.scratch, spares, spare_mb);
    }
    if (!g_steps) Complete({frame, frame, 0, 0}, nullptr);
    if (!g_fresh) return;
    g_fresh = false;
    if (g_picture && g_shots.count(frame)) {
        Shot(frame, *g_picture, "engine", 4);
        if (const Sides* const q = LastSides(); q && xsgcfg::CStr("debug.engine_sides")) {
            const struct { const Vulkan::ImageHandle& img; const char* name; uint32_t bytes; } all[] = {{q->depth, "depth", 4}, {q->base, "base", 4}, {q->normal, "normal", 4}, {q->motion, "motion", 4},
                {q->object, "object", 2}, {q->share, "share", 2}};
            for (const auto& o : all) Shot(frame, *o.img, o.name, o.bytes);
        }
    }
    if (g_shots.count(frame))
        Log("vsync %u: %zu parts, %zu prims, %u unnamed, %zu meshes, %zu sets", frame, g_frame.parts.size(), g_frame.prims.size(), g_frame.unnamed, g_meshes.size(), g_sets.size());
}

/* A local->host transfer as the GS would give it, out of our buffers as they are at this place of the stream: the picture so far is drawn once
   more without a trace, and its buffer is kept on the host until something is drawn after it (a snapshot reads 8 x 8 pixels at a time). */
bool ReadFifo(uint8_t* out, uint32_t qwords) {
    if (!g_on) return false;
    std::lock_guard<std::mutex> l(g_busy);
    static struct { std::vector<uint8_t> px; uint64_t key = ~0ull; Readback r; } got;
    static uint64_t at;                 // bytes of this transfer already given
    const uint64_t b = g_regs.r[0x50], pos = g_regs.r[0x51], reg = g_regs.r[0x52];
    const uint32_t bp = Bits(b, 0, 14), bw = Bits(b, 16, 6), psm = Bits(b, 24, 6);
    const int32_t x = int32_t(Bits(pos, 0, 11)), y = int32_t(Bits(pos, 16, 11)), w = int32_t(Bits(reg, 0, 12)), h = int32_t(Bits(reg, 32, 12));
    const uint32_t bits = psm == 0 || psm == 0x30 ? 32 : psm == 1 ? 24 : psm == 2 || psm == 0xa ? 16 : 0;
    std::memset(out, 0, size_t(qwords) * 16);
    const uint64_t total = (uint64_t(w) * uint64_t(h) * bits / 8 + 15) & ~15ull;
    if (!bits || !total) return true;
    const uint64_t key = g_done << 40 ^ uint64_t(g_frame.items.size()) << 20 ^ g_frame.prim_vertices.size() ^ uint64_t(bp) << 48 ^ uint64_t(bw) << 42;
    if (got.key != key && psm != 0x30) {
        got = {};
        const uint32_t whole = 2048;            // all of the buffer, at once
        auto take = [&](Stage& st) { ReadBack(st, bp, bw, -1024, 0, int32_t(whole), int32_t(whole), &got.r); };
        EndPrims(g_frame, nullptr);
        if (!g_frame.items.empty()) {
            Frame c = g_frame;
            c.before = std::make_shared<Before>();
            c.cams.assign(g_cams, g_cams + 64);
            auto cmd = g_dev->request_command_buffer();
            KeepAll(*cmd, *c.before);
            g_dev->submit(cmd);
            g_read = take;
            Render(c, 0, nullptr, nullptr);
            g_read = nullptr;
        } else {
            auto cmd = g_dev->request_command_buffer();
            Stage st = {cmd.get(), &g_plan};
            st.Phase(true);
            take(st);
            g_dev->submit(cmd);
        }
        if (got.r.buf) {
            Vulkan::Fence fence;
            g_dev->submit_empty(Vulkan::CommandBuffer::Type::Generic, &fence);
            fence->wait();
            const size_t n = size_t(got.r.w) * size_t(got.r.h) * (got.r.fine ? 8 : 4);
            got.px.resize(n);
            std::memcpy(got.px.data(), g_dev->map_host_buffer(*got.r.buf, Vulkan::MEMORY_ACCESS_READ_BIT), n);
            g_dev->unmap_host_buffer(*got.r.buf, Vulkan::MEMORY_ACCESS_READ_BIT);
            got.r.buf.reset();
        }
        got.key = key;
    }
    /* One GS pixel: the mean of ours over it, as the GS's 8 bits, alpha 0x80 = 1.0 */
    auto pixel = [&](int32_t gx, int32_t gy) -> uint32_t {
        const Readback& r = got.r;
        if (got.px.empty()) return 0;
        const int32_t x0 = int32_t((float(gx) + r.ox) * r.sx) - r.x0, x1 = std::max(x0 + 1, int32_t((float(gx + 1) + r.ox) * r.sx) - r.x0);
        const int32_t y0 = int32_t(float(gy) * r.sy) - r.y0, y1 = std::max(y0 + 1, int32_t(float(gy + 1) * r.sy) - r.y0);
        double sum[4] = {};
        int n = 0;
        for (int32_t v = std::max(0, y0); v < std::min(y1, r.h); ++v)
            for (int32_t u = std::max(0, x0); u < std::min(x1, r.w); ++u, ++n)
                for (int k = 0; k < 4; ++k)
                    sum[k] += r.fine ? double(reinterpret_cast<const uint16_t*>(got.px.data())[(size_t(v) * r.w + u) * 4 + k]) / 65535.0
                                     : double(got.px[(size_t(v) * r.w + u) * 4 + k]) / 255.0;
        if (!n) return 0;
        uint32_t c = 0;
        for (int k = 0; k < 4; ++k) c |= uint32_t(std::lround(sum[k] / n * (k == 3 ? 128.0 : 255.0))) << 8 * k;
        return c;
    };
    const uint64_t from = at, to = std::min(total, at + uint64_t(qwords) * 16);
    for (uint64_t i = from * 8 / bits; psm != 0x30 && i < uint64_t(w) * uint64_t(h) && i * bits / 8 < to; ++i) {
        const uint32_t c = pixel(x + int32_t(i % uint32_t(w)), y + int32_t(i / uint32_t(w)));
        const uint32_t v = bits == 16 ? (c >> 3 & 31) | (c >> 11 & 31) << 5 | (c >> 19 & 31) << 10 | (c >> 31) << 15 : c;
        for (uint32_t k = 0; k < bits / 8; ++k)
            if (const uint64_t o = i * bits / 8 + k; o >= from && o < to) out[o - from] = uint8_t(v >> 8 * k);
    }
    at = to >= total ? 0 : to;
    return true;
}

const Vulkan::ImageHandle& Picture() {
    static const Vulkan::ImageHandle none;
    if (g_on && photo::Up()) {
        std::lock_guard<std::mutex> l(g_busy);
        if (const Vulkan::ImageHandle& p = photo::Image()) return p;
    }
    return g_on ? g_picture : none;
}
uint32_t NarrowWide(const Vulkan::Image& picture, uint32_t* shape) {
    for (size_t i = 0, at = g_narrow_next; i < kNarrows; ++i)       // the newest first
        if (const uint64_t v = g_narrow[(at + kNarrows - 1 - i) % kNarrows]; v && uint32_t(v) == picture.get_width()) {
            if (shape) *shape = uint32_t(v >> 48);
            return uint32_t(v >> 32) & 0xffff;
        }
    if (shape) *shape = 0;
    return 0;
}
bool Narrow(const Vulkan::Image& picture) { return NarrowWide(picture) != 0; }

Vulkan::ImageHandle Show(int64_t ns, const double mouse[2], Seen* seen) {
    if (!g_on) return {};
    std::lock_guard<std::mutex> l(g_busy);
    if (photo::Up()) return photo::Shown();
    const xsgrate::GameClock clock = xsgrate::ReadGameClock(*g_shm);
    const Moment m = g_time.At(ns, clock, mouse);
    if (!m.frame) return {};
    *seen = {m.older, m.newer, m.t, m.faster, m.sign, clock.period ? int64_t(ns - g_time.Delay() * clock.period) : ns, m.between};
    if (m.frame->large && g_show) return g_show;       /* (Complete: what was shown last stays) */
    static int64_t last;
    static unsigned version;
    const int64_t period = last && ns > last && ns - last < 100000000 ? ns - last : 0;
    last = ns;
    /* In a world that has settled every moment between its steps is the same picture: the one drawn there last stays, unless the mouse
       turned the third-person camera */
    const bool settled = g_settled && g_show_newer >= g_settled && g_show_mouse[0] == mouse[0] && g_show_mouse[1] == mouse[1];
    const bool again = g_show && version == picture::Version() && (settled || (g_show_newer == m.newer && g_show_sign == m.sign));
    /* The window has it then: only a menu that moves is drawn over it again.  It is still a picture of Show's own for the step after (alone) */
    if (again && settled) seen->sign = g_show_sign, g_shown = xsgrate::Ns();
    if (!again) {
        version = picture::Version();
        g_show = Render(*m.frame, std::min<int64_t>(period, 16000000), m.was, m.was_joints);     // (the step's own is drawn beside these)
        g_shown = xsgrate::Ns();
        g_show_newer = m.newer, g_show_sign = m.sign, g_show_mouse[0] = mouse[0], g_show_mouse[1] = mouse[1];
        // [debug] engine_sides: the first picture shown after a step of engine_shot, and its motion (a step's own picture has none)
        static uint32_t shot;
        if (g_show && m.newer != shot && g_shots.count(m.newer) && xsgcfg::CStr("debug.engine_sides"))
            if (const Sides* const q = LastSides()) shot = m.newer, Shot(m.newer, *g_show, "shown", 4), Shot(m.newer, *q->motion, "shown-motion", 4);
    }
    if (g_seq[1] && g_show && m.newer >= g_seq[0] && m.newer <= g_seq[1]) Sequence(*g_show, m, again);
    return g_show;
}
void Steered(int64_t ns) {
    std::lock_guard<std::mutex> l(g_busy);
    g_time.Steered(ns);
}
Vulkan::ImageHandle ShowAt(double t, Seen* seen) {
    if (!g_on) return {};
    std::lock_guard<std::mutex> l(g_busy);
    const Moment m = g_time.Pinned(t);
    if (!m.frame) return {};
    *seen = {m.older, m.newer, m.t, 0, 0, 0, m.between};
    if (m.frame->large && (g_show || g_picture)) return g_show ? g_show : g_picture;       // (what the window has then)
    g_show.reset();             // (Show draws its own again)
    return Render(*m.frame, 0, nullptr, nullptr);
}
void Presented() {
    if (!g_on) return;
    std::lock_guard<std::mutex> l(g_busy);
    g_time.Presented();
}

}  // namespace eg
