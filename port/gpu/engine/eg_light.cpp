/*
 * Shadows of what moves (port/docs/spec/RENDER2_LIGHT.md L5).
 *
 * Each figure the script gave a shadow has a map of its own, seen along light 0 of its light set, as the game's own drop shadow falls
 * (act_3.c DrawDropShadow).  Three depths: the figure's upper surface, its lower one, and what of the room lies first under the upper one.
 * What is below that stays lit, so nothing falls through floors, benches or walls, and no ceiling can shadow a room.  Out of them come the
 * silhouette's layers by height (eg_layers.frag), whose mipmaps are the soft edges.
 */
#include "eg_light.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <deque>
#include <map>
#include <vector>

#include "../menu/cfg.h"
#include "../stream_domain.h"
#include "../between.h"
#include "../gpu_prof.h"
#include "../ui/pointer.h"
#include "eg_paint.h"
#include "eg_post.h"
#include "eg_program.h"
#include "eg_room.h"
#include "eg_side.h"
#include "eg_taa.h"
#include "eg_warm.h"

namespace eg {
namespace {

const uint32_t kVert[] = {
#include "eg_light.vert.inc"
};
const uint32_t kLayersFrag[] = {
#include "eg_layers.frag.inc"
};
const uint32_t kShadowFrag[] = {
#include "eg_shadow.frag.inc"
};

constexpr uint32_t kImage = 2048, kMost = 32;
constexpr float kReach = 6.0f;          /* metres under a figure its shadow is still seen on */
constexpr uint32_t kLevels = 6;
/* Round it, by its height: the widest soft edge (eg_shadow.frag Taken) */
float Rim(float tall) { return 0.06f + 0.1f * tall; }

Vulkan::Device* g_dev;
Vulkan::Program *g_layers, *g_shadow;
int g_strength;                         /* renderer.shadows */
Vulkan::ImageHandle g_upper, g_lower, g_ground, g_layer, g_under;

struct V3 { float x, y, z; };
V3 operator+(V3 a, V3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
V3 operator*(V3 a, float s) { return {a.x * s, a.y * s, a.z * s}; }
float Dot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
V3 Cross(V3 a, V3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
V3 Normal(V3 a) { return a * (1.0f / std::sqrt(std::max(Dot(a, a), 1e-30f))); }
/* m by columns (Built::quads), or a joint by its rows as the VU has them: the same */
V3 Turn(const float* m, V3 p) { return V3{m[0], m[1], m[2]} * p.x + V3{m[4], m[5], m[6]} * p.y + V3{m[8], m[9], m[10]} * p.z; }
V3 Apply(const float* m, V3 p) { return Turn(m, p) + V3{m[12], m[13], m[14]}; }
float Grows(const float* m) { return std::sqrt(std::max({Dot({m[0], m[1], m[2]}, {m[0], m[1], m[2]}), Dot({m[4], m[5], m[6]}, {m[4], m[5], m[6]}), Dot({m[8], m[9], m[10]}, {m[8], m[9], m[10]})})); }

/* Where a mesh is, in its own space: a box and the ball round it for each bone, or one */
struct Ball { V3 at, half; float r; int bone; };
const std::vector<Ball>& BallsOf(uint32_t id, const Mesh& m, int group) {
    static std::map<uint64_t, std::vector<Ball>> known;
    if (known.size() > 8192) known.clear();
    const auto [it, fresh] = known.try_emplace(uint64_t(id) << 3 | uint32_t(group));
    if (!fresh) return it->second;
    struct Box { V3 lo = {1e30f, 1e30f, 1e30f}, hi = {-1e30f, -1e30f, -1e30f}; };
    std::map<int, Box> boxes;
    auto add = [&](int bone, const Vertex& v) {
        Box& b = boxes[bone];
        b.lo = {std::min(b.lo.x, v.p[0]), std::min(b.lo.y, v.p[1]), std::min(b.lo.z, v.p[2])};
        b.hi = {std::max(b.hi.x, v.p[0]), std::max(b.hi.y, v.p[1]), std::max(b.hi.z, v.p[2])};
    };
    for (const Vertex& v : m.v) {
        if (group >= 4) { add(-1, v); continue; }
        for (int k = 0; k < (group == 0 ? 4 : group == 1 ? 1 : 2); ++k) {
            const uint32_t at = v.b[k] & 0x3ff;
            if (k && !(v.b[k] & 0xffff)) break;
            if (at >= 732 && at < 732 + 4 * 57) add(int(at - 732) / 4, v);
        }
    }
    for (const auto& [bone, b] : boxes) {
        const V3 half = (b.hi + b.lo * -1.0f) * 0.5f;
        it->second.push_back({(b.hi + b.lo) * 0.5f, half, std::sqrt(Dot(half, half)), bone});
    }
    return it->second;
}

struct Caster {
    uint32_t key;
    float dark;
    float told;                         /* how bright the light is that its author slanted, 0: none */
    V3 to, right, up;                   /* toward the light, and the map's axes */
    float lo[3] = {1e30f, 1e30f, 1e30f}, hi[3] = {-1e30f, -1e30f, -1e30f};      /* along right, up, to */
    float span, mid[2];                 /* the map's size in metres and its middle */
    float low, range;                   /* its depth */
    V3 feet;                            /* the middle of what is near its soles, at their height (in the world, y up) */
    uint32_t x, y;                      /* its corner in the images */
    float view[16];
    void Add(V3 p) {
        const float at[3] = {Dot(right, p), Dot(up, p), Dot(to, p)};
        for (int k = 0; k < 3; ++k) lo[k] = std::min(lo[k], at[k]), hi[k] = std::max(hi[k], at[k]);
    }
};
std::vector<Caster> g_casters;
std::vector<uint32_t> g_casts;          /* by Frame::parts: 1 + its caster, 0: none, ~0: a figure without a shadow */
uint32_t g_size;                        /* texels of a map */

bool Covers(const Draw& d) { return d.screen && d.strip == 0 && uint8_t(d.cls) <= uint8_t(Class::kCover); }
/* model -> world; null: not known */
const float* World(const Built& b, uint32_t i) { return b.gpu[i].side[1] >= 0 ? &b.quads[size_t(b.gpu[i].side[1]) * 4] : nullptr; }

/* Where a figure's light comes from, as its shadow falls.  First what the room round it is painted with, where that is clear
   (eg_paint.cpp): its shadow then falls as the room's own do.  Else its light set, when the author slanted it (cutscenes, some rooms): the
   light that is clearly the strongest, or light 0, which the game's own drop shadow goes by.  In most rooms the sets hold the same overhead
   light 0 with two fills from front and back, which say nothing; there the paint tells again, as far as it can. */
constexpr float kClear = 0.45f;                 /* so far across, the paint's word goes before the author's */
constexpr float kFlat = 1.6f;                   /* metres across for each of height at most: a lamp near the ground would throw a shadow of nine metres */
V3 Lean(V3 l) {
    const float across = std::sqrt(l.x * l.x + l.z * l.z), most = std::max(l.y, 0.0f) * kFlat;
    if (across > most) { const float up = across / kFlat; return Normal({l.x, up, l.z}); }
    return Normal(l);
}
V3 LightOf(const EgPart& p, const float* world, bool cutscene, float* told) {
    const float (*const q)[4] = p.q - EG_CONST_QW0;
    V3 to[3];
    float bright[3];
    for (int k = 0; k < 3; ++k) {
        const V3 l = {q[973][k], q[974][k], q[975][k]};
        bright[k] = std::sqrt(Dot(l, l)) * (0.299f * q[977 + k][0] + 0.587f * q[977 + k][1] + 0.114f * q[977 + k][2]);
        to[k] = Normal(Turn(world, l));
        if (!std::isfinite(to[k].x + to[k].y + to[k].z + bright[k])) to[k] = {0, 1, 0}, bright[k] = 0;
    }
    int key = 0;
    const bool fills = Dot(to[1], to[2]) < -0.9f && std::fabs(bright[1] - bright[2]) < 0.1f * (bright[1] + bright[2]);
    if (cutscene && !fills)
        for (int k = 1; k < 3; ++k) if (bright[k] > 1.4f * bright[key] && to[k].y > 0.05f) key = k;
    *told = std::hypot(to[key].x, to[key].z) > 0.2f && to[key].y > -0.2f && bright[key] > 0.01f ? bright[key] : 0.0f;
    return *told > 0 ? Lean(to[key]) : V3{0, 1, 0};
}
/* The author's for one among others: each actor of a scene has a set of its own, but the shadows of people who stand together fall one way.
   Of the directions told round it, the one that most of them come near to; false: most round it were told none, so the paint has the word */
bool Together(const std::vector<Caster>& all, const Caster& c, V3* to) {
    float most = 0;
    int near = 0, told = 0;
    for (const Caster& a : all) {
        const V3 off = a.feet + c.feet * -1.0f;
        if (Dot(off, off) > 100.0f) continue;
        ++near;
        if (!(a.told > 0)) continue;
        ++told;
        float sum = 0;
        for (const Caster& b : all) {
            const V3 far = b.feet + c.feet * -1.0f;
            if (b.told > 0 && Dot(far, far) <= 100.0f) sum += b.told * std::max(Dot(a.to, b.to) - 0.5f, 0.0f);
        }
        if (sum > most * 1.001f) most = sum, *to = a.to;
    }
    return told > 0 && told * 2 >= near;
}
/* The direction for one with its feet there.  It turns slowly, as the figure walks from one lamp's light into another's */
V3 Falls(uint32_t key, V3 feet, bool told, V3 author) {
    struct Had { V3 to; double when; bool known; };
    static std::map<uint32_t, Had> had;
    static const auto start = std::chrono::steady_clock::now();
    const double now = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    if (had.size() > 512) had.clear();
    const paint::Told t = paint::Toward(feet.x, feet.y + 1.0f, feet.z);
    const float sure = std::hypot(t.x, t.z);
    /* the mean of lights that agree goes far across; of lights that do not, it is short.  A shadow that is to be seen as one has to leave the
       feet: from a third across on it is as long as the figure is tall, below that shorter; where every side gives the same it still leans a
       little, one way everywhere, or nothing of it would be seen but a dark spot under the soles */
    const float lean = std::min(sure / 0.3f, 1.0f), little = std::max(0.4f - lean, 0.0f), u = sure > 1e-4f ? lean / sure : 0.0f;
    const V3 want = told && sure < kClear ? author : Normal({1.05f * (t.x * u + little * 0.8f), 1.0f, 1.05f * (t.z * u - little * 0.6f)});
    const bool known = told || t.y > 0;
    const auto [it, fresh] = had.try_emplace(key, Had{want, now, known});
    Had& h = it->second;
    const double gone = now - h.when;
    h.to = fresh || gone > 0.5 || (known && !h.known) ? want : Normal(h.to + (want + h.to * -1.0f) * float(1 - std::exp(-gone * 4)));
    h.when = now, h.known = known;
    return h.to;
}

/* How dark: the scripts give 16 of 128 to nearly everybody and 80 to a few, for a flat mark on the floor; fading ones go below that */
float DarkOf(uint32_t alpha) {
    const float a = float(alpha);
    return (0.68f + 0.1f * std::clamp((a - 16.0f) / 64.0f, 0.0f, 1.0f)) * std::min(a / 16.0f, 1.0f) * float(std::min(g_strength, 100)) * 0.01f;
}

/* Where it stands: the middle of what is near its soles */
void Feet(Caster& c, const std::vector<V3>& at) {
    c.feet = {0.0f, 1e30f, 0.0f};     // (none: far over everything)
    if (at.empty()) return;
    float low = 1e30f, high = -1e30f;
    for (const V3& p : at) low = std::min(low, p.y), high = std::max(high, p.y);
    const float near = low + std::min(0.35f, 0.25f * (high - low));
    float lo[2] = {1e30f, 1e30f}, hi[2] = {-1e30f, -1e30f};
    for (const V3& p : at)
        if (p.y <= near) lo[0] = std::min(lo[0], p.x), hi[0] = std::max(hi[0], p.x), lo[1] = std::min(lo[1], p.z), hi[1] = std::max(hi[1], p.z);
    c.feet = {(lo[0] + hi[0]) * 0.5f, low, (lo[1] + hi[1]) * 0.5f};
}

void FindCasters(const SceneState& s) {
    const Built& b = *s.built;
    const Frame& f = *s.frame;
    static std::vector<std::vector<V3>> points;         // of each caster, in the world
    g_casters.clear();
    g_casts.assign(f.parts.size(), 0);
    std::map<uint64_t, uint32_t> by;
    uint32_t last = ~0u;
    for (uint32_t i = 0; i < b.draws.size(); ++i) {
        const Draw& d = b.draws[i];
        if (!Covers(d) || d.part == last) continue;
        last = d.part;
        const EgPart& p = f.parts[d.part].p;
        const uint32_t kind = p.kind >> 16 & 0xff, alpha = p.kind >> 24;
        const float* const world = World(b, i);
        const Mesh* const m = MeshOf(p.mesh);
        Program pr;
        if (!world || !m || !eg::Find(p.family, p.entry, &pr)) continue;
        if (!kind || !alpha) {
            if (pr.layout == kSkin) g_casts[d.part] = ~0u;
            continue;
        }
        uint32_t mirror;
        std::memcpy(&mirror, &p.q[1017 - EG_CONST_QW0][2], 4);
        if (pr.group < 4 && (mirror & 0xffff)) { g_casts[d.part] = ~0u; continue; }         // its picture in a polished floor
        uint64_t key = p.slot;
        if (!key) for (int k = 0; k < 16; ++k) { uint32_t v; std::memcpy(&v, &p.place[k / 4][k % 4], 4); key = (key ^ v) * 0x9e3779b97f4a7c15ull | 1ull << 63; }
        const auto [it, fresh] = by.try_emplace(key, uint32_t(g_casters.size()));
        if (fresh) {
            Caster c = {};
            for (int k = 0; k < 3; ++k) c.lo[k] = 1e30f, c.hi[k] = -1e30f;
            c.key = uint32_t(key ^ key >> 32), c.dark = DarkOf(alpha), c.to = LightOf(p, world, f.cutscene != 0, &c.told);
            g_casters.push_back(c);
            if (points.size() < g_casters.size()) points.resize(g_casters.size());
            points[g_casters.size() - 1].clear();
        }
        g_casts[d.part] = 1 + it->second;
        const float* const joints = f.joints.data() + size_t(f.parts[d.part].joint_at) * 16;
        for (const Ball& ball : BallsOf(p.mesh, *m, pr.group)) {
            const float* const j = ball.bone >= 0 ? joints + ball.bone * 16 : nullptr;
            if (j && uint32_t(ball.bone) >= p.joints) continue;
            for (int k = 0; k < 8; ++k) {
                V3 at = ball.at + V3{k & 1 ? ball.half.x : -ball.half.x, k & 2 ? ball.half.y : -ball.half.y, k & 4 ? ball.half.z : -ball.half.z};
                at = Apply(world, j ? Apply(j, at) : at);
                if (std::isfinite(at.x + at.y + at.z) && Dot(at, at) < 1e10f) points[it->second].push_back(at);     // (bones the game hides lie far out)
            }
        }
    }
    /* the largest on the screen would go first; there have never been more than this many */
    for (uint32_t& v : g_casts) if (v != ~0u && v > kMost) v = ~0u;
    if (g_casters.size() > kMost) g_casters.resize(kMost);
    for (size_t i = 0; i < g_casters.size(); ++i) {
        Feet(g_casters[i], points[i]);
        if (points[i].empty()) g_casters[i].told = 0;
    }
    std::vector<V3> falls(g_casters.size());
    for (size_t i = 0; i < g_casters.size(); ++i) {
        V3 author = g_casters[i].to;
        const bool told = Together(g_casters, g_casters[i], &author);
        falls[i] = points[i].empty() ? V3{0, 1, 0} : Falls(g_casters[i].key, g_casters[i].feet, told, author);
    }
    for (size_t i = 0; i < g_casters.size(); ++i) {
        Caster& c = g_casters[i];
        c.to = falls[i];
        c.right = Normal(Cross(c.to, {0, 0, 1})), c.up = Cross(c.right, c.to);
        for (const V3& at : points[i]) c.Add(at);
    }
    // whom it saw and casts nothing for keeps the game's mark (eg_marks.cpp): the see-through, those past the most
    uint32_t marks[8] = {};
    for (const Draw& d : b.draws)
        if (const uint32_t slot = d.screen && d.part < f.parts.size() ? f.parts[d.part].p.slot : 0; slot && slot < 256) marks[slot >> 5] |= 1u << (slot & 31);
    for (const auto& [key, at] : by)
        if (key < 256 && at < kMost) marks[key >> 5] &= ~(1u << (key & 31));
    xsgui::PointerSetMarks(marks);
}

/* Their maps: a size that changes by steps, on whole texels, or the edges would swim */
void Fit() {
    static std::map<uint32_t, float> spans;
    if (spans.size() > 1024) spans.clear();
    const uint32_t a_row = g_casters.size() <= 16 ? 4 : 8;
    g_size = kImage / a_row;
    for (size_t i = 0; i < g_casters.size(); ++i) {
        Caster& c = g_casters[i];
        const float need = std::max({c.hi[0] - c.lo[0], c.hi[1] - c.lo[1], 0.1f}) + 2 * Rim(c.hi[2] - c.lo[2]);
        float& span = spans[c.key];
        if (!(span >= need && span <= need * 1.7f)) span = std::exp2(std::ceil(std::log2(need * 1.1f) * 3) / 3);
        c.span = span;
        const float texel = span / float(g_size);
        for (int k = 0; k < 2; ++k) c.mid[k] = std::round((c.lo[k] + c.hi[k]) * 0.5f / texel) * texel;
        c.low = c.lo[2] - kReach, c.range = c.hi[2] + 0.05f - c.low;
        c.x = uint32_t(i) % a_row * g_size, c.y = uint32_t(i) / a_row * g_size;
        const V3 axis[3] = {c.right * (2 / span), c.up * (2 / span), c.to * (1 / c.range)};
        const float off[3] = {-c.mid[0] * 2 / span, -c.mid[1] * 2 / span, -c.low / c.range};
        const float view[16] = {axis[0].x, axis[1].x, axis[2].x, 0, axis[0].y, axis[1].y, axis[2].y, 0, axis[0].z, axis[1].z, axis[2].z, 0, off[0], off[1], off[2], 1};
        std::memcpy(c.view, view, sizeof view);
    }
}

/* What of the room can lie under a figure */
bool Under(const Caster& c, const SceneState& s, uint32_t i) {
    const EgPart& p = s.frame->parts[s.built->draws[i].part].p;
    const Mesh* const m = MeshOf(p.mesh);
    const float* const world = World(*s.built, i);
    Program pr;
    if (!m || !world || !eg::Find(p.family, p.entry, &pr) || pr.group < 4) return false;
    for (const Ball& ball : BallsOf(p.mesh, *m, pr.group)) {
        const V3 at = Apply(world, ball.at);
        const float r = ball.r * Grows(world), h = Dot(c.to, at);
        if (std::fabs(Dot(c.right, at) - c.mid[0]) < c.span / 2 + r && std::fabs(Dot(c.up, at) - c.mid[1]) < c.span / 2 + r && h + r > c.low && h - r < c.low + c.range) return true;
    }
    return false;
}

void Maps(Vulkan::CommandBuffer& cmd, const SceneState& s, const Vulkan::ImageHandle& into, float empty, VkCompareOp nearer, bool room) {
    Vulkan::RenderPassInfo rp;
    rp.depth_stencil = &into->get_view();
    rp.op_flags = Vulkan::RENDER_PASS_OP_CLEAR_DEPTH_STENCIL_BIT | Vulkan::RENDER_PASS_OP_STORE_DEPTH_STENCIL_BIT;
    rp.clear_depth_stencil = {empty, 0};
    cmd.barrier(VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_WRITE_BIT, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT);
    cmd.begin_render_pass(rp);
    cmd.set_opaque_state();
    cmd.set_depth_test(true, true);
    cmd.set_depth_compare(nearer);
    for (uint32_t k = 0; k < g_casters.size(); ++k) {
        const Caster& c = g_casters[k];
        cmd.set_viewport({float(c.x), float(c.y), float(g_size), float(g_size), 0.0f, 1.0f});
        cmd.set_scissor({{int32_t(c.x), int32_t(c.y)}, {g_size, g_size}});
        DrawParts(cmd, s, c.view, [&](uint32_t i) {
            const uint32_t whose = g_casts[s.built->draws[i].part];
            return room ? whose == 0 && Under(c, s, i) : whose == k + 1;
        }, room ? &g_upper->get_view() : nullptr, room ? Against::kLess : Against::kNothing);
    }
    cmd.end_render_pass();
}

/* [debug] gpu_prof: what the passes take on the card, the mean of 100 pictures */
struct Timed { Vulkan::QueryPoolHandle at[4]; };
Timed g_timed;
std::deque<Timed> g_waiting;
void Stamp(Vulkan::CommandBuffer& cmd, int k) {
    if (!xsgprof::g_on || !g_dev->get_gpu_properties().limits.timestampComputeAndGraphics) return;     // (a card without timestamps gives none)
    g_timed.at[k] = cmd.write_timestamp(VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT);
    if (k < 3) return;
    static double maps, over;
    static uint32_t n;
    g_waiting.push_back(std::move(g_timed));
    const double tick = double(g_dev->get_gpu_properties().limits.timestampPeriod) * 1e-6;
    while (!g_waiting.empty() && g_waiting.front().at[3]->is_signalled()) {
        const Timed& t = g_waiting.front();
        auto ms = [&](int from) { return double(t.at[from + 1]->get_timestamp_ticks() - t.at[from]->get_timestamp_ticks()) * tick; };
        maps += ms(0), over += ms(2);
        g_waiting.pop_front();
        if (++n % 100) continue;
        std::fprintf(stderr, "[engine] light: %zu figures, maps %.3f ms, laid over %.3f ms\n", g_casters.size(), maps / 100, over / 100);
        maps = over = 0;
    }
}

Vulkan::ImageHandle Target(VkFormat format, uint32_t levels) {
    auto ci = Vulkan::ImageCreateInfo::render_target(kImage, kImage, format);
    ci.usage |= VK_IMAGE_USAGE_SAMPLED_BIT;
    ci.levels = levels;
    if (levels > 1) {
        ci.usage |= VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
        ci.initial_layout = VK_IMAGE_LAYOUT_UNDEFINED;
    } else {
        ci.initial_layout = VK_IMAGE_LAYOUT_GENERAL;
        ci.layout = Vulkan::ImageLayout::General;
    }
    return g_dev->create_image(ci);
}

void Layers(Vulkan::CommandBuffer& cmd) {
    constexpr auto Output = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;
    cmd.barrier(VK_PIPELINE_STAGE_2_ALL_GRAPHICS_BIT, VK_ACCESS_2_MEMORY_WRITE_BIT, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
    for (const auto& i : {g_layer, g_under})
        cmd.image_barrier(*i, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, Output | VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, 0, Output, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT);
    Vulkan::RenderPassInfo rp;
    rp.num_color_attachments = 2;
    rp.color_attachments[0] = &g_layer->get_view(), rp.color_attachments[1] = &g_under->get_view();
    rp.clear_attachments = rp.store_attachments = 3;
    cmd.begin_render_pass(rp);
    cmd.set_opaque_state();
    cmd.set_depth_test(false, false);
    cmd.set_cull_mode(VK_CULL_MODE_NONE);
    cmd.set_primitive_topology(VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST);
    cmd.set_program(g_layers);
    cmd.set_texture(0, 0, g_upper->get_view(), Vulkan::StockSampler::NearestClamp);
    cmd.set_texture(0, 1, g_lower->get_view(), Vulkan::StockSampler::NearestClamp);
    cmd.set_texture(0, 2, g_ground->get_view(), Vulkan::StockSampler::NearestClamp);
    for (const Caster& c : g_casters) {
        const float height[4] = {c.range, kReach, std::max(c.hi[2] - c.lo[2], 0.05f), 0};
        cmd.push_constants(height, 0, sizeof height);
        cmd.set_viewport({float(c.x), float(c.y), float(g_size), float(g_size), 0.0f, 1.0f});
        cmd.set_scissor({{int32_t(c.x), int32_t(c.y)}, {g_size, g_size}});
        cmd.draw(3);
    }
    cmd.end_render_pass();
    for (const auto& i : {g_layer, g_under}) {
        cmd.barrier_prepare_generate_mipmap(*i, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, Output, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT);
        cmd.generate_mipmap(*i);
        cmd.image_barrier(*i, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_PIPELINE_STAGE_2_BLIT_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                          VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
    }
}

void DrawMaps(Vulkan::CommandBuffer& cmd, const SceneState& s) {
    g_casters.clear();
    if (!g_strength || !s.cam) {
        const uint32_t none[8] = {};
        xsgui::PointerSetMarks(none);
        return;
    }
    paint::See(s);
    FindCasters(s);
    if (g_casters.empty()) return;
    Fit();
    if (!g_upper) {
        for (Vulkan::ImageHandle* i : {&g_upper, &g_lower, &g_ground}) *i = Target(VK_FORMAT_D16_UNORM, 1);
        g_layer = Target(VK_FORMAT_R8G8B8A8_UNORM, kLevels), g_under = Target(VK_FORMAT_R16G16_SFLOAT, kLevels);
    }
    if (!g_upper || !g_lower || !g_ground || !g_layer || !g_under) {         // (no room on the card: no shadows in this picture)
        for (Vulkan::ImageHandle* i : {&g_upper, &g_lower, &g_ground, &g_layer, &g_under}) i->reset();
        g_casters.clear();
        room::Failed();
        return;
    }
    Stamp(cmd, 0);
    Maps(cmd, s, g_upper, 0.0f, VK_COMPARE_OP_GREATER, false);
    Maps(cmd, s, g_lower, 1.0f, VK_COMPARE_OP_LESS, false);
    Maps(cmd, s, g_ground, 0.0f, VK_COMPARE_OP_GREATER, true);
    Layers(cmd);
    Stamp(cmd, 1);
}

/* A pixel and its depth -> the place in the world, seen from the camera (world coordinates are too large for what a float has left) */
bool FromPixels(const SceneState& s, float out[16]);

}  // namespace

bool PixelsToWorld(const SceneState& s, double out[16], double eye[3]) {
    const Draw* any = nullptr;
    for (const Draw& d : s.built->draws)
        if (Covers(d) && &s.frame->cams[s.frame->parts[d.part].p.camera & 63] == s.cam) { any = &d; break; }
    if (!any || !s.cam) return false;
    float target[4];
    Stage st = {};
    st.sx = s.sx, st.sy = s.sy, st.wide = s.wide;
    Place(st, any->s, s.w, s.h, target);
    const EgCamera& c = *s.cam;
    xsgmid::Mat clip = {}, back;
    if (!xsgmid::Invert(xsgmid::From(c.vp), &back)) return false;
    clip.m[0][0] = 1.0 / s.sx / c.scale[0], clip.m[1][1] = 1.0 / s.sy / c.scale[1], clip.m[2][2] = 16777216.0 / c.scale[2];
    clip.m[3][0] = (double(target[0]) - c.offset[0]) / c.scale[0], clip.m[3][1] = (double(target[1]) - c.offset[1]) / c.scale[1], clip.m[3][2] = -double(c.offset[2]) / c.scale[2], clip.m[3][3] = 1;
    const xsgmid::Mat m = xsgmid::Mul(clip, back);
    for (int k = 0; k < 16; ++k) out[k] = m.m[k / 4][k % 4];
    for (int k = 0; k < 3; ++k) eye[k] = c.pos[k];
    return true;
}

namespace {

bool FromPixels(const SceneState& s, float out[16]) {
    const Draw* any = nullptr;
    for (const Draw& d : s.built->draws)
        if (Covers(d) && &s.frame->cams[s.frame->parts[d.part].p.camera & 63] == s.cam) { any = &d; break; }
    if (!any) return false;
    float target[4];
    Stage st = {};
    st.sx = s.sx, st.sy = s.sy, st.wide = s.wide;
    Place(st, any->s, s.w, s.h, target);
    const EgCamera& c = *s.cam;
    xsgmid::Mat clip = {}, back;
    if (!xsgmid::Invert(xsgmid::From(c.vp), &back)) return false;
    clip.m[0][0] = 1.0 / s.sx / c.scale[0], clip.m[1][1] = 1.0 / s.sy / c.scale[1], clip.m[2][2] = 16777216.0 / c.scale[2];
    clip.m[3][0] = (double(target[0]) - c.offset[0]) / c.scale[0], clip.m[3][1] = (double(target[1]) - c.offset[1]) / c.scale[1], clip.m[3][2] = -double(c.offset[2]) / c.scale[2], clip.m[3][3] = 1;
    xsgmid::Mat m = xsgmid::Mul(clip, back);
    for (auto& row : m.m) for (int k = 0; k < 3; ++k) row[k] -= row[3] * c.pos[k];
    for (int k = 0; k < 16; ++k) out[k] = float(m.m[k / 4][k % 4]);
    return true;
}

void LayOver(Vulkan::CommandBuffer& cmd, const SceneState& s) {
    if (g_casters.empty() || !s.sides || !s.color || !s.cam) return;
    struct Gpu { float right[4], up[4], to[4], map[4], height[4]; };
    struct { float world[16]; int32_t n[4]; Gpu caster[kMost]; } u = {};
    if (!FromPixels(s, u.world)) return;
    const V3 eye = {s.cam->pos[0], s.cam->pos[1], s.cam->pos[2]};
    u.n[0] = int32_t(g_casters.size()), u.n[1] = int32_t(s.sides->margin);
    for (size_t i = 0; i < g_casters.size(); ++i) {
        const Caster& c = g_casters[i];
        const V3 r = c.right * (1 / c.span), v = c.up * (1 / c.span);
        u.caster[i] = {{r.x, r.y, r.z, Dot(r, eye) - c.mid[0] / c.span + 0.5f}, {v.x, v.y, v.z, Dot(v, eye) - c.mid[1] / c.span + 0.5f}, {c.to.x, c.to.y, c.to.z, Dot(c.to, eye) - c.low},
                       {float(c.x), float(c.y), float(g_size), c.span}, {c.range, c.dark, std::max(c.hi[2] - c.lo[2], 0.05f), kReach}};
    }
    Vulkan::BufferCreateInfo bi = {};
    bi.domain = xsgmem::StreamDomain(*g_dev);
    bi.size = std::max<size_t>(g_casts.size() * 4, 16);
    bi.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
    const auto casts = g_dev->create_buffer(bi);
    void* const p = casts ? g_dev->map_host_buffer(*casts, Vulkan::MEMORY_ACCESS_WRITE_BIT) : nullptr;
    if (!p) return;
    std::memcpy(p, g_casts.data(), g_casts.size() * 4);
    g_dev->unmap_host_buffer(*casts, Vulkan::MEMORY_ACCESS_WRITE_BIT);

    cmd.barrier(VK_PIPELINE_STAGE_2_ALL_GRAPHICS_BIT, VK_ACCESS_2_MEMORY_WRITE_BIT, VK_PIPELINE_STAGE_2_ALL_GRAPHICS_BIT, VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT);
    Vulkan::RenderPassInfo rp;
    rp.num_color_attachments = 1;
    rp.color_attachments[0] = &s.color->get_view();
    rp.load_attachments = rp.store_attachments = 1;
    Stamp(cmd, 2);
    cmd.begin_render_pass(rp);
    cmd.set_opaque_state();
    cmd.set_depth_test(false, false);
    cmd.set_cull_mode(VK_CULL_MODE_NONE);
    cmd.set_primitive_topology(VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST);
    cmd.set_blend_enable(true);
    cmd.set_blend_factors(VK_BLEND_FACTOR_ZERO, VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA);
    cmd.set_blend_op(VK_BLEND_OP_ADD);
    cmd.set_color_write_mask(7);
    cmd.set_program(g_shadow);
    std::memcpy(cmd.allocate_constant_data(0, 0, sizeof u), &u, sizeof u);
    cmd.set_storage_buffer(0, 1, *casts);
    const Vulkan::ImageHandle* const read[] = {&s.sides->depth, &s.sides->normal, &s.sides->object, &s.sides->share, &g_layer, &g_under};
    for (unsigned i = 0; i < 6; ++i) cmd.set_texture(0, 2 + i, (*read[i])->get_view(), i < 4 ? Vulkan::StockSampler::NearestClamp : Vulkan::StockSampler::TrilinearClamp);
    cmd.draw(3);
    cmd.end_render_pass();
    Stamp(cmd, 3);
    cmd.barrier(VK_PIPELINE_STAGE_2_ALL_GRAPHICS_BIT, VK_ACCESS_2_MEMORY_WRITE_BIT, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT);
}

}  // namespace

void InitLight(Vulkan::Device& dev) {
    g_dev = &dev;
    Vulkan::ResourceLayout vl, ll, fl;
    ll.output_mask = 3;
    ll.push_constant_size = vl.push_constant_size = 16;
    ll.sets[0].sampled_image_mask = 7;
    fl.output_mask = 1;
    fl.sets[0].uniform_buffer_mask = 1;
    fl.sets[0].storage_buffer_mask = 2;
    fl.sets[0].sampled_image_mask = 0xfc;
    for (int i = 0; i < 8; ++i) fl.sets[0].meta[i].array_size = ll.sets[0].meta[i].array_size = 1;
    auto* const all = dev.request_shader(kVert, sizeof kVert, &vl);
    g_layers = dev.request_program(all, dev.request_shader(kLayersFrag, sizeof kLayersFrag, &ll));
    g_shadow = dev.request_program(all, dev.request_shader(kShadowFrag, sizeof kShadowFrag, &fl));
    warm::Name(g_layers, "eg.layers"), warm::Name(g_shadow, "eg.shadow");
    g_before = DrawMaps;
    g_after_opaque = [](Vulkan::CommandBuffer& cmd, const SceneState& s) { post::Saw(s), taa::Saw(s), Detail(cmd, s), Reflect(cmd, s), Occlusion(cmd, s), LayOver(cmd, s), Haze(cmd, s); };
    InitOcclusion(dev);
}

bool FigurePart(const SceneState& s, uint32_t i, uint32_t slot, bool see_through) {
    const Draw& d = s.built->draws[i];
    if (!(see_through ? d.screen && d.strip == 0 && d.cls == Class::kBlended : Covers(d)) || d.source >= 0 || !World(*s.built, i)) return false;
    const EgPart& p = s.frame->parts[d.part].p;
    Program pr;
    uint32_t mirror;
    std::memcpy(&mirror, &p.q[1017 - EG_CONST_QW0][2], 4);
    return p.slot == slot && MeshOf(p.mesh) && eg::Find(p.family, p.entry, &pr) && !(pr.group < 4 && (mirror & 0xffff));
}
void PartPoints(const SceneState& s, uint32_t i, const std::function<void(float, float, float)>& point) {
    const uint32_t part = s.built->draws[i].part;
    const EgPart& p = s.frame->parts[part].p;
    Program pr;
    const Mesh* const m = MeshOf(p.mesh);
    const float* const world = World(*s.built, i);
    if (!m || !world || !eg::Find(p.family, p.entry, &pr)) return;
    const float* const joints = s.frame->joints.data() + size_t(s.frame->parts[part].joint_at) * 16;
    for (const Ball& ball : BallsOf(p.mesh, *m, pr.group)) {     // (as FindCasters)
        const float* const j = ball.bone >= 0 ? joints + ball.bone * 16 : nullptr;
        if (j && uint32_t(ball.bone) >= p.joints) continue;
        for (int k = 0; k < 8; ++k) {
            V3 at = ball.at + V3{k & 1 ? ball.half.x : -ball.half.x, k & 2 ? ball.half.y : -ball.half.y, k & 4 ? ball.half.z : -ball.half.z};
            at = Apply(world, j ? Apply(j, at) : at);
            if (std::isfinite(at.x + at.y + at.z) && Dot(at, at) < 1e10f) point(at.x, at.y, at.z);
        }
    }
}
bool FigureBox(const SceneState& s, uint32_t slot, float lo[3], float hi[3]) {
    bool any = false;
    for (int k = 0; k < 3; ++k) lo[k] = 1e30f, hi[k] = -1e30f;
    for (uint32_t i = 0; i < s.built->draws.size(); ++i) {
        if (!FigurePart(s, i, slot) && !FigurePart(s, i, slot, true)) continue;
        PartPoints(s, i, [&](float x, float y, float z) {
            const float v[3] = {x, y, z};
            for (int a = 0; a < 3; ++a) lo[a] = std::min(lo[a], v[a]), hi[a] = std::max(hi[a], v[a]);
            any = true;
        });
    }
    return any;
}

void LightSettings() {
    static uint32_t version = ~0u;
    if (version == xsgcfg::Version()) return;
    version = xsgcfg::Version();
    g_strength = xsgcfg::GetInt("renderer.shadows");
    WantSides(1, OcclusionSettings() || g_strength > 0);
}

}  // namespace eg
