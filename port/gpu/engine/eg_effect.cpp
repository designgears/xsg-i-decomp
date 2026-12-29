/*
 * The light of the effects ([renderer] effect_light; port/docs/spec/RENDER2_LIGHT.md L14, eg_effect.frag).  The game draws spells, shots and
 * explosions as pictures that are added to the screen; nothing round them is lit.  Here what a picture's added prims and parts give off is
 * gathered into up to eight lights at the places they stand, and laid onto the opaque surfaces.
 *
 * The glow of a room's own lamps is drawn the same way, and its light is painted on the walls already.  What tells them apart is time: a
 * light counts when it begins in sight, where there was none in the picture before, and for some seconds only.  What was there when the
 * place came into view (a cut, a turn of the camera, a door) is taken for the room's own and never lights anything.
 */
#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>

#include "../between.h"
#include "../menu/cfg.h"
#include "eg_draw.h"
#include "eg_light.h"
#include "eg_side.h"
#include "eg_warm.h"

namespace eg {
namespace {

const uint32_t kVert[] = {
#include "eg_light.vert.inc"
};
const uint32_t kFrag[] = {
#include "eg_effect.frag.inc"
};

constexpr int kMost = 8;
constexpr float kLives = 300, kFades = 90;      /* vsyncs a light counts, and takes to go after them */
constexpr float kStep = 1.2f;                   /* metres one may go from picture to picture and be the same */

Vulkan::Device* g_dev;
Vulkan::Program* g_program;
int g_strength;

struct Heap { float at[3], color[3], area, spread; };       /* what is gathered: at, color by area; spread: metres round its middle */
struct Lamp { double at[3]; float color[3], size; float age; uint32_t seen; bool now; };
std::vector<Lamp> g_lamps;
double g_back[16], g_eye[3];                    /* the last picture's: place - eye -> pixel, depth; by columns */
float g_w, g_h;
uint32_t g_vsync;
bool g_known;

struct Uniform { float world[16]; int32_t n[4]; float at[kMost][4], color[kMost][4]; };

void Add(std::vector<Heap>& heaps, const float at[3], const float color[3], float area, float spread) {
    Heap* best = nullptr;
    float least = 1e30f;
    for (Heap& h : heaps) {
        float d = 0;
        for (int k = 0; k < 3; ++k) d += (h.at[k] - at[k]) * (h.at[k] - at[k]);
        const float reach = 0.8f + 0.5f * (h.spread + spread);
        if (d < reach * reach && d < least) best = &h, least = d;
    }
    if (!best) {
        if (heaps.size() < 64) heaps.push_back({{at[0], at[1], at[2]}, {color[0], color[1], color[2]}, area, spread});
        return;
    }
    const float all = best->area + area, a = best->area / all, b = area / all, d = std::sqrt(least);
    for (int k = 0; k < 3; ++k) best->at[k] = a * best->at[k] + b * at[k], best->color[k] = a * best->color[k] + b * color[k];
    best->spread = std::max(a * best->spread + b * std::max(spread, d), 0.05f), best->area = all;
}

bool Adds(uint64_t alpha, uint32_t prim) {      /* (Cs - 0) * something + Cd */
    return Bits(prim, 6, 1) && Bits(alpha, 0, 2) == 0 && Bits(alpha, 2, 2) == 2 && Bits(alpha, 6, 2) == 1;
}
float Factor(uint64_t alpha, uint32_t vertex_alpha) {
    const uint32_t c = Bits(alpha, 4, 2);
    return c == 0 ? float(vertex_alpha) / 128.0f : c == 2 ? float(Bits(alpha, 32, 8)) / 128.0f : 1.0f;
}

void Gather(const SceneState& s, const double m[16], std::vector<Heap>& heaps) {
    const Frame& f = *s.frame;
    const float off = (s.wide - 512.0f) / 2.0f;
    auto place = [&](const PrimVertex& v, float o[3]) {
        const double p[4] = {(double(v.x) + off) * s.sx + 0.5, double(v.y) * s.sy + 0.5, v.z, 1};
        double r[4];
        for (int j = 0; j < 4; ++j) r[j] = m[j] * p[0] + m[4 + j] * p[1] + m[8 + j] * p[2] + m[12 + j];
        if (std::fabs(r[3]) < 1e-12) return false;
        for (int j = 0; j < 3; ++j) o[j] = float(r[j] / r[3]);
        return std::isfinite(o[0] + o[1] + o[2]);
    };
    uint32_t left = 6000;                       /* triangles looked at in a picture */
    for (const Prim& p : f.prims) {
        const State& t = p.s;
        if (p.copy || p.own || p.wide || p.full || p.fill || p.source >= 0 || !Adds(t.alpha, t.prim)) continue;
        if (!Bits(t.test, 16, 1) || Bits(t.test, 17, 2) < 2 || Bits(t.frame, 16, 6) != 8) continue;        /* (over everything: no place in the room) */
        const float white[3] = {1, 1, 1};
        const float* const tex = p.image ? p.image->mean : white;
        for (uint32_t i = 0; i + 2 < p.n && left; i += 3, --left) {
            const PrimVertex* const v = &f.prim_vertices[p.first + i];
            float a[3], b[3], c[3];
            if (v[0].z <= 0 || v[0].z >= 0.9999f || !place(v[0], a) || !place(v[1], b) || !place(v[2], c)) continue;
            float mid[3], e1[3], e2[3], far = 0;
            for (int k = 0; k < 3; ++k) mid[k] = (a[k] + b[k] + c[k]) / 3, e1[k] = b[k] - a[k], e2[k] = c[k] - a[k], far += mid[k] * mid[k];
            const float x = e1[1] * e2[2] - e1[2] * e2[1], y = e1[2] * e2[0] - e1[0] * e2[2], z = e1[0] * e2[1] - e1[1] * e2[0];
            const float area = 0.5f * std::sqrt(x * x + y * y + z * z);
            if (!(area > 1e-5f && area < 100.0f) || far < 0.09f || far > 60.0f * 60.0f) continue;
            float color[3] = {};
            for (int j = 0; j < 3; ++j) {
                const float by = Factor(t.alpha, v[j].rgba >> 24) * (p.image ? 2.0f : 1.0f) / 3.0f;       /* (0x80 is 1.0 under a texture) */
                for (int k = 0; k < 3; ++k) color[k] += float(v[j].rgba >> (8 * k) & 255) / 255.0f * by * tex[k];
            }
            if (color[0] + color[1] + color[2] < 0.02f) continue;
            for (float& k : color) k = std::min(k, 1.0f);
            Add(heaps, mid, color, area, std::sqrt(area));
        }
    }
    /* models that are added: beams, rings, balls of light */
    for (uint32_t i = 0; i < s.built->draws.size(); ++i) {
        const Draw& d = s.built->draws[i];
        if (d.cls != Class::kAdditive || !d.screen || d.strip || d.source >= 0 || (d.flags & kFigure)) continue;
        double lo[3] = {1e30, 1e30, 1e30}, hi[3] = {-1e30, -1e30, -1e30};
        PartPoints(s, i, [&](float x, float y, float z) {
            const float v[3] = {x, y, z};
            for (int k = 0; k < 3; ++k) lo[k] = std::min(lo[k], double(v[k])), hi[k] = std::max(hi[k], double(v[k]));
        });
        float at[3], size[3], far = 0;
        for (int k = 0; k < 3; ++k) at[k] = float((lo[k] + hi[k]) / 2 - s.cam->pos[k]), size[k] = float(hi[k] - lo[k]), far += at[k] * at[k];
        std::sort(size, size + 3);
        if (!std::isfinite(far) || far > 60.0f * 60.0f || size[2] > 12.0f || size[2] < 0.02f) continue;     /* (a wall of light is the room's) */
        const Mesh* const mesh = MeshOf(s.frame->parts[d.part].p.mesh);
        if (!mesh || mesh->v.empty()) continue;
        const float (*const q)[4] = s.frame->parts[d.part].p.q - EG_CONST_QW0;
        float color[3] = {};
        const size_t step = std::max<size_t>(1, mesh->v.size() / 32);
        uint32_t n = 0;
        for (size_t v = 0; v < mesh->v.size(); v += step, ++n)
            for (int k = 0; k < 3; ++k) color[k] += mesh->v[v].c[k] * mesh->v[v].c[3] / 128.0f;
        float sum = 0;
        for (int k = 0; k < 3; ++k) {
            color[k] = std::clamp(color[k] / float(n) * q[971][k] * q[971][3] / 128.0f * (d.image ? d.image->mean[k] : 1.0f), 0.0f, 1.0f);
            sum += color[k];
        }
        if (!(sum > 0.02f)) continue;
        Add(heaps, at, color, std::max(size[2] * size[1], 0.05f * size[2]), 0.35f * size[2]);
    }
}

/* Was the place in sight of the last picture's camera? */
bool InSight(const double at[3]) {
    if (!g_known) return false;
    const double p[4] = {at[0] - g_eye[0], at[1] - g_eye[1], at[2] - g_eye[2], 1};
    double r[4];
    for (int j = 0; j < 4; ++j) r[j] = g_back[j] * p[0] + g_back[4 + j] * p[1] + g_back[8 + j] * p[2] + g_back[12 + j];
    if (std::fabs(r[3]) < 1e-12) return false;
    const double x = r[0] / r[3], y = r[1] / r[3], z = r[2] / r[3];
    return x > 0 && x < g_w && y > 0 && y < g_h && z > 0 && z < 1;
}

}  // namespace

void InitEffects(Vulkan::Device& dev) {
    g_dev = &dev;
    Vulkan::ResourceLayout vl, fl;
    fl.output_mask = 1;
    fl.sets[0].uniform_buffer_mask = 1;
    fl.sets[0].sampled_image_mask = 0x1e;
    for (int i = 0; i < 5; ++i) fl.sets[0].meta[i].array_size = 1;
    g_program = dev.request_program(dev.request_shader(kVert, sizeof kVert, &vl), dev.request_shader(kFrag, sizeof kFrag, &fl));
    warm::Name(g_program, "eg.effect");
}

bool EffectSettings() {
    g_strength = std::clamp(xsgcfg::GetInt("renderer.effect_light"), 0, 100);
    return g_strength > 0;
}

void LightOfEffects(Vulkan::CommandBuffer& cmd, const SceneState& s) {
    if (!g_strength || !s.sides || !s.color || !s.cam || !s.frame) return;
    double m[16], eye[3];
    if (!PixelsToWorld(s, m, eye)) return;
    for (int c = 0; c < 4; ++c) for (int k = 0; k < 3; ++k) m[c * 4 + k] -= m[c * 4 + 3] * eye[k];         /* seen from the camera */
    static std::vector<Heap> heaps;
    heaps.clear();
    Gather(s, m, heaps);

    const uint32_t passed = std::min(s.frame->vsync - g_vsync, 1000u);
    if (passed > 30) g_known = false;           /* (a load, a film: all that is there now is the room's) */
    for (Lamp& l : g_lamps) l.now = false;
    for (const Heap& h : heaps) {
        const double at[3] = {h.at[0] + eye[0], h.at[1] + eye[1], h.at[2] + eye[2]};
        Lamp* same = nullptr;
        double least = 1e30;
        for (Lamp& l : g_lamps) {
            const double d = (l.at[0] - at[0]) * (l.at[0] - at[0]) + (l.at[1] - at[1]) * (l.at[1] - at[1]) + (l.at[2] - at[2]) * (l.at[2] - at[2]), r = kStep + h.spread;
            if (!l.now && d < r * r && d < least) same = &l, least = d;
        }
        /* what it gives off: its colour by its area, and no more than it covers (many pictures lie over each other) */
        const float cover = 3.14f * (h.spread + 0.15f) * (h.spread + 0.15f), power = std::min(h.area, 1.5f * cover);
        if (!same) {
            if (g_lamps.size() >= 256) continue;
            g_lamps.push_back({{at[0], at[1], at[2]}, {}, h.spread, InSight(at) ? 0.0f : kLives + kFades, s.frame->vsync, true});
            same = &g_lamps.back();
        } else {
            same->age += float(passed);
        }
        for (int k = 0; k < 3; ++k) same->at[k] = at[k], same->color[k] += (h.color[k] * power - same->color[k]) * (passed ? 0.6f : 0.0f);
        same->size = h.spread, same->seen = s.frame->vsync, same->now = true;
    }
    /* one that is out fades within a few pictures, and is remembered for some seconds: a lamp that blinks is no new one */
    for (Lamp& l : g_lamps) if (!l.now) for (float& c : l.color) c *= passed ? 0.6f : 1.0f;
    g_lamps.erase(std::remove_if(g_lamps.begin(), g_lamps.end(), [&](const Lamp& l) { return s.frame->vsync - l.seen > 240; }), g_lamps.end());

    if (passed) {
        xsgmid::Mat now, back;
        for (int k = 0; k < 16; ++k) now.m[k / 4][k % 4] = m[k];
        g_known = xsgmid::Invert(now, &back);
        for (int k = 0; k < 16 && g_known; ++k) g_back[k] = back.m[k / 4][k % 4];
        std::memcpy(g_eye, eye, sizeof g_eye), g_w = float(s.w), g_h = float(s.h), g_vsync = s.frame->vsync;
    }

    struct Pick { const Lamp* l; float power; };
    static std::vector<Pick> picks;
    picks.clear();
    for (const Lamp& l : g_lamps) {
        const float left = std::clamp((kLives + kFades - l.age) / kFades, 0.0f, 1.0f), most = std::max({l.color[0], l.color[1], l.color[2]}) * left;
        if (most > 0.004f) picks.push_back({&l, left});
    }
    if (picks.empty()) return;
    std::sort(picks.begin(), picks.end(), [](const Pick& a, const Pick& b) { return a.power * std::max({a.l->color[0], a.l->color[1], a.l->color[2]}) > b.power * std::max({b.l->color[0], b.l->color[1], b.l->color[2]}); });
    if (picks.size() > size_t(kMost)) picks.resize(size_t(kMost));
    Uniform u = {};
    for (int k = 0; k < 16; ++k) u.world[k] = float(m[k]);
    u.n[0] = int32_t(picks.size()), u.n[1] = int32_t(s.sides->margin);
    for (size_t i = 0; i < picks.size(); ++i) {
        const Lamp& l = *picks[i].l;
        float most = 0;
        const float pale = std::min({l.color[0], l.color[1], l.color[2]}) * 0.5f;      /* (an effect's middle is white from much over each other: its light has the hue) */
        for (int k = 0; k < 3; ++k) {
            u.at[i][k] = float(l.at[k] - eye[k]), u.color[i][k] = (l.color[k] - pale) * picks[i].power * float(g_strength) * 0.035f;
            most = std::max(most, u.color[i][k]);
        }
        u.at[i][3] = std::clamp(l.size, 0.1f, 4.0f), u.color[i][3] = std::clamp(std::sqrt(most / 0.015f) + l.size, 1.0f, 14.0f);
    }
    auto wait = [&] {
        cmd.barrier(VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_WRITE_BIT, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT);
    };
    wait();
    Vulkan::RenderPassInfo rp;
    rp.num_color_attachments = 1;
    rp.color_attachments[0] = &s.color->get_view();
    rp.load_attachments = rp.store_attachments = 1;
    cmd.begin_render_pass(rp);
    cmd.set_opaque_state();
    cmd.set_depth_test(false, false);
    cmd.set_cull_mode(VK_CULL_MODE_NONE);
    cmd.set_primitive_topology(VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST);
    cmd.set_blend_enable(true);
    cmd.set_blend_factors(VK_BLEND_FACTOR_ONE_MINUS_DST_COLOR, VK_BLEND_FACTOR_ONE);      /* (what is bright already takes little more) */
    cmd.set_blend_op(VK_BLEND_OP_ADD);
    cmd.set_color_write_mask(7);
    cmd.set_program(g_program);
    std::memcpy(cmd.allocate_constant_data(0, 0, sizeof u), &u, sizeof u);
    const Vulkan::ImageHandle* const read[] = {&s.sides->depth, &s.sides->normal, &s.sides->base, &s.sides->share};
    for (unsigned i = 0; i < 4; ++i) cmd.set_texture(0, 1 + i, (*read[i])->get_view(), Vulkan::StockSampler::NearestClamp);
    cmd.draw(3);
    cmd.end_render_pass();
    wait();
}

}  // namespace eg
