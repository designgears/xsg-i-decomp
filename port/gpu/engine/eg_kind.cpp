#include "eg_kind.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <map>
#include <vector>

#include "eg_draw.h"
#include "eg_light.h"
#include "eg_room.h"
#include "eg_side.h"

namespace eg::kind {
namespace {

constexpr uint32_t kMap = 2048, kRow = 2, kMost = kRow * kRow;      /* texels of a figure's map; figures (more have none) */
constexpr float kDark = 0.7f;            /* how much of its light a shadow takes: the game's lights were set for figures without any */
constexpr uint32_t kQuads = 7;          /* of a draw: eg_kind.glsl Of() */

Vulkan::Device* g_dev;
Vulkan::ImageHandle g_map, g_none;

struct V3 { float x, y, z; };
V3 operator*(V3 a, float s) { return {a.x * s, a.y * s, a.z * s}; }
float Dot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
V3 Cross(V3 a, V3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
V3 Normal(V3 a) { return a * (1.0f / std::sqrt(std::max(Dot(a, a), 1e-30f))); }
V3 Turn(const float* m, V3 p) { return {m[0] * p.x + m[4] * p.y + m[8] * p.z, m[1] * p.x + m[5] * p.y + m[9] * p.z, m[2] * p.x + m[6] * p.y + m[10] * p.z}; }

struct Figure {
    uint64_t key;
    V3 to;                              /* toward the light its shadow falls from, in the world */
    float bright;                       /* the brightest light's */
    float strength;                     /* how much of that light it takes */
    float view[16];                     /* world -> its map */
    float texel, range;                 /* metres */
    std::vector<uint32_t> draws;
};
std::vector<Figure> g_figures;

/* The light a figure's shadow falls from stays the same while it is there and about as bright as the brightest: the game often has two as
   bright as each other.  When another takes over, the shadow goes and comes back; when the light itself is gone (a cut), it is there at once. */
struct Held { V3 to; float strength; double at; };
std::map<uint64_t, Held> g_held;
void Choose(Figure& f, const V3 to[3], const float bright[3]) {
    const double now = std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
    int best = 0, same = -1;
    for (int k = 1; k < 3; ++k) if (bright[k] > bright[best]) best = k;
    f.to = to[best], f.bright = bright[best], f.strength = 0;
    if (!(bright[best] > 1e-3f) || !std::isfinite(bright[best] + Dot(f.to, f.to))) { g_held.erase(f.key); return; }
    if (g_held.size() > 256) g_held.clear();
    const auto [it, fresh] = g_held.try_emplace(f.key, Held{f.to, 1, now});
    Held& h = it->second;
    if (now - h.at > 0.5) h = {f.to, 1, now};
    float most = 0.9f;
    for (int k = 0; k < 3; ++k)
        if (const float c = Dot(to[k], h.to); bright[k] > 0 && c > most) most = c, same = k;
    const float step = float(now - h.at) * 4;
    h.at = now;
    if (same < 0) h.to = f.to, h.strength = 1;
    else {
        h.to = to[same];
        const bool stays = bright[same] >= 0.75f * bright[best];
        h.strength = std::clamp(h.strength + (stays ? step : -step), 0.0f, 1.0f);
        if (!stays && h.strength <= 0) h.to = f.to;
    }
    f.to = h.to, f.strength = kDark * h.strength;
}

/* Whose a part is, as eg_light.cpp FindCasters has it: its actor, or where it stands */
uint64_t KeyOf(const EgPart& p) {
    uint64_t key = p.slot;
    if (!key)
        for (int k = 0; k < 16; ++k) { uint32_t v; std::memcpy(&v, &p.place[k / 4][k % 4], 4); key = (key ^ v) * 0x9e3779b97f4a7c15ull | 1ull << 63; }
    return key;
}
const float* World(const Built& b, uint32_t i) { return b.gpu[i].side[1] >= 0 ? &b.quads[size_t(b.gpu[i].side[1]) * 4] : nullptr; }

/* A part's light k: toward it in the world, and how bright it is */
V3 Light(const EgPart& p, const float* world, int k, float* bright) {
    const float(*const q)[4] = p.q - EG_CONST_QW0;
    const V3 l = {q[973][k], q[974][k], q[975][k]};
    *bright = std::sqrt(Dot(l, l)) * (0.299f * q[977 + k][0] + 0.587f * q[977 + k][1] + 0.114f * q[977 + k][2]);
    return Normal(Turn(world, l));
}

/* The figure's map: its bones' boxes seen from the light, a size that changes by steps, on whole texels, or the edges would swim */
bool Fit(const SceneState& s, Figure& f) {
    static std::map<uint64_t, float> spans;
    if (spans.size() > 256) spans.clear();
    const V3 right = Normal(Cross(f.to, std::fabs(f.to.z) < 0.9f ? V3{0, 0, 1} : V3{1, 0, 0})), up = Cross(right, f.to);
    float lo[3] = {1e30f, 1e30f, 1e30f}, hi[3] = {-1e30f, -1e30f, -1e30f};
    uint32_t last = ~0u;
    for (const uint32_t i : f.draws) {
        if (s.built->draws[i].part == last) continue;
        last = s.built->draws[i].part;
        PartPoints(s, i, [&](float x, float y, float z) {
            const V3 at = {x, y, z};
            const float v[3] = {Dot(right, at), Dot(up, at), Dot(f.to, at)};
            for (int k = 0; k < 3; ++k) lo[k] = std::min(lo[k], v[k]), hi[k] = std::max(hi[k], v[k]);
        });
    }
    if (!(hi[0] > lo[0]) || hi[0] - lo[0] > 20.0f || hi[1] - lo[1] > 20.0f || hi[2] - lo[2] > 20.0f) return false;
    const float need = std::max({hi[0] - lo[0], hi[1] - lo[1], 0.1f}) + 0.05f;
    float& span = spans[f.key];
    if (!(span >= need && span <= need * 1.7f)) span = std::exp2(std::ceil(std::log2(need * 1.1f) * 3) / 3);
    f.texel = span / float(kMap), f.range = hi[2] - lo[2] + 0.1f;
    const float low = lo[2] - 0.05f, mid[2] = {std::round((lo[0] + hi[0]) * 0.5f / f.texel) * f.texel, std::round((lo[1] + hi[1]) * 0.5f / f.texel) * f.texel};
    const V3 axis[3] = {right * (2 / span), up * (2 / span), f.to * (1 / f.range)};
    const float off[3] = {-mid[0] * 2 / span, -mid[1] * 2 / span, -low / f.range};
    const float view[16] = {axis[0].x, axis[1].x, axis[2].x, 0, axis[0].y, axis[1].y, axis[2].y, 0, axis[0].z, axis[1].z, axis[2].z, 0, off[0], off[1], off[2], 1};
    std::memcpy(f.view, view, sizeof view);
    return true;
}

}  // namespace

void Init(Vulkan::Device& dev) {
    g_dev = &dev;
    const float zero = 0;
    const Vulkan::ImageInitialData init = {&zero, 0, 0};
    g_none = dev.create_image(Vulkan::ImageCreateInfo::immutable_2d_image(1, 1, VK_FORMAT_R32_SFLOAT), &init);
}

State Hair(const State& s, bool edges) {
    State o = s;
    o.fba = 0;
    /* alpha: at or above the core's, or below it; kept out otherwise; in front of or at what is there */
    o.test = 1 | uint64_t(edges ? 2 : 5) << 1 | uint64_t(surface::kHairCore) << 4 | 1ull << 16 | 2ull << 17;
    if (edges) o.prim |= 1ull << 6, o.alpha = 1ull << 2 | 1ull << 6, o.zbuf |= 1ull << 32;      /* (Cs - Cd) * As + Cd, no depth */
    else o.prim &= ~(1ull << 6), o.zbuf &= ~(1ull << 32);
    return o;
}

void Add(Built& b, const Draw& d, GpuDraw& g) {
    g.pic[3] = float(b.quads.size() / 4);
    const surface::Surface& s = d.look.surface;
    const float rough = s.roughness >= 0 ? s.roughness : s.kind == surface::kHair ? 0.4f : s.kind == surface::kSkin ? 0.45f : s.kind == surface::kEye ? 0.2f : 0.8f;
    const float q[kQuads * 4] = {s.sheen[0], s.sheen[1], s.sheen[2], s.sheen[3], rough, 0, -1, 0};      /* (the rest 0) */
    b.quads.insert(b.quads.end(), q, q + kQuads * 4);
}

void Plan(Built& b, const SceneState& s) {
    g_figures.clear();
    std::map<uint64_t, size_t> by;
    struct Lights { V3 to[3]; float bright[3]; } lights[kMost] = {};
    for (uint32_t i = 0; i < b.draws.size(); ++i) {
        const Draw& d = b.draws[i];
        const float* const world = World(b, i);
        if (!d.look.surface.kind || d.fringe || !world || !FigurePart(s, i, s.frame->parts[d.part].p.slot)) continue;
        const EgPart& p = s.frame->parts[d.part].p;
        if (by.size() >= kMost || !by.try_emplace(KeyOf(p), g_figures.size()).second) continue;
        Figure f = {};
        f.key = KeyOf(p);
        g_figures.push_back(std::move(f));
    }
    if (g_figures.empty()) return;
    for (uint32_t i = 0; i < b.draws.size(); ++i) {
        const EgPart& p = s.frame->parts[b.draws[i].part].p;
        const auto it = by.find(KeyOf(p));
        if (it == by.end() || !FigurePart(s, i, p.slot)) continue;
        g_figures[it->second].draws.push_back(i);
        Lights& l = lights[it->second];             /* its first part's that has any: eyes have none */
        if (const float* const world = World(b, i); world && !(l.bright[0] + l.bright[1] + l.bright[2] > 1e-3f))
            for (int k = 0; k < 3; ++k) l.to[k] = Light(p, world, k, &l.bright[k]);
    }
    for (size_t n = 0; n < g_figures.size(); ++n) Choose(g_figures[n], lights[n].to, lights[n].bright);
    for (size_t n = 0; n < g_figures.size(); ++n) {
        Figure& f = g_figures[n];
        for (uint32_t i = 0; i < b.draws.size(); ++i) {         /* the game lights eyes by the ambient alone: the light their glint is of */
            const float* const world = World(b, i);
            if (b.draws[i].look.surface.kind != surface::kEye || !world || !(f.bright > 0) || KeyOf(s.frame->parts[b.draws[i].part].p) != f.key) continue;
            float* const q = &b.quads[size_t(b.gpu[i].pic[3]) * 4 + 24];
            for (int k = 0; k < 3; ++k) q[k] = Dot(f.to, {world[4 * k], world[4 * k + 1], world[4 * k + 2]});
            q[3] = std::min(f.bright, 1.0f);
        }
        if (f.strength <= 0 || !Fit(s, f)) { f.draws.clear(); continue; }
        for (uint32_t i = 0; i < b.draws.size(); ++i) {
            const Draw& d = b.draws[i];
            const float* const world = World(b, i);
            const EgPart& p = s.frame->parts[d.part].p;
            if (!d.look.surface.kind || !world || KeyOf(p) != f.key) continue;
            int which = -1;             /* that light among the part's own: a figure's parts may have theirs in another order */
            float most = 0.95f, bright;
            for (int k = 0; k < 3; ++k)
                if (const float c = Dot(Light(p, world, k, &bright), f.to); bright > 0 && c > most) most = c, which = k;
            if (which < 0) continue;
            float* const q = &b.quads[size_t(b.gpu[i].pic[3]) * 4];
            q[5] = f.strength, q[6] = float(which), q[7] = f.range;
            /* model -> the map's rows, 0 to 1 over the figure's own, and that one's corner */
            for (int r = 0; r < 3; ++r)
                for (int c = 0; c < 4; ++c) {
                    float v = 0;
                    for (int k = 0; k < 4; ++k) v += f.view[4 * k + r] * world[4 * c + k];
                    q[8 + 4 * r + c] = r < 2 ? v * 0.5f + (c == 3 ? 0.5f : 0.0f) : v;
                }
            q[20] = float(n % kRow), q[21] = float(n / kRow), q[22] = f.texel, q[23] = float(kMap);
        }
    }
}

void Shadows(Vulkan::CommandBuffer& cmd, const SceneState& s) {
    if (g_figures.empty()) return;
    if (!g_map) {
        auto ci = Vulkan::ImageCreateInfo::render_target(kMap * kRow, kMap * kRow, VK_FORMAT_D16_UNORM);
        ci.usage |= VK_IMAGE_USAGE_SAMPLED_BIT;
        ci.initial_layout = VK_IMAGE_LAYOUT_GENERAL;
        ci.layout = Vulkan::ImageLayout::General;
        g_map = g_dev->create_image(ci);
        if (!g_map) return room::Failed();      /* (an empty map shadows nothing) */
    }
    Vulkan::RenderPassInfo rp;
    rp.depth_stencil = &g_map->get_view();
    rp.op_flags = Vulkan::RENDER_PASS_OP_CLEAR_DEPTH_STENCIL_BIT | Vulkan::RENDER_PASS_OP_STORE_DEPTH_STENCIL_BIT;
    rp.clear_depth_stencil = {0.0f, 0};
    cmd.barrier(VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_WRITE_BIT, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT);
    cmd.begin_render_pass(rp);
    cmd.set_opaque_state();
    cmd.set_depth_test(true, true);
    cmd.set_depth_compare(VK_COMPARE_OP_GREATER);
    for (size_t n = 0; n < g_figures.size(); ++n) {
        const Figure& f = g_figures[n];
        if (f.draws.empty()) continue;
        const uint32_t x = uint32_t(n) % kRow * kMap, y = uint32_t(n) / kRow * kMap;
        cmd.set_viewport({float(x), float(y), float(kMap), float(kMap), 0.0f, 1.0f});
        cmd.set_scissor({{int32_t(x), int32_t(y)}, {kMap, kMap}});
        DrawParts(cmd, s, f.view, [&](uint32_t i) { return std::binary_search(f.draws.begin(), f.draws.end(), i); });
    }
    cmd.end_render_pass();
    cmd.barrier(VK_PIPELINE_STAGE_2_ALL_GRAPHICS_BIT, VK_ACCESS_2_MEMORY_WRITE_BIT, VK_PIPELINE_STAGE_2_ALL_GRAPHICS_BIT, VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT);
}

const Vulkan::ImageView& Map() { return (g_map ? g_map : g_none)->get_view(); }

}  // namespace eg::kind
