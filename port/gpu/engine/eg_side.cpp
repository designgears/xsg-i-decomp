#include "eg_side.h"
#include "eg_edges.h"
#include "eg_room.h"
#include "eg_taa.h"
#include "eg_warm.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <utility>

#include "../menu/cfg.h"

namespace eg {
namespace {

const uint32_t kSideVert[] = {
#include "eg_side.vert.inc"
};
const uint32_t kSideFrag[] = {
#include "eg_side.frag.inc"
};
const uint32_t kSideMappedFrag[] = {
#include "eg_side_mapped.frag.inc"
};
const uint32_t kViewVert[] = {
#include "eg_view.vert.inc"
};
const uint32_t kDepthFrag[] = {
#include "eg_depth.frag.inc"
};

Vulkan::Device* g_dev;
Vulkan::Program *g_side, *g_side_mapped, *g_depth;
Vulkan::ImageHandle g_none;
Sides g_sides;
uint32_t g_who;
bool g_margin;

constexpr VkFormat kFormats[] = {VK_FORMAT_R8G8B8A8_UNORM, VK_FORMAT_R16G16_SNORM, VK_FORMAT_R16G16_SFLOAT, VK_FORMAT_R16_UINT, VK_FORMAT_R8G8_UNORM};
Vulkan::ImageHandle Sides::* const kTargets[] = {&Sides::base, &Sides::normal, &Sides::motion, &Sides::object, &Sides::share};

bool Sized(Vulkan::ImageHandle& img, uint32_t w, uint32_t h, VkFormat format) {
    if (img && img->get_width() == w && img->get_height() == h) return true;
    auto ci = Vulkan::ImageCreateInfo::render_target(w, h, format);
    ci.usage |= VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
    ci.initial_layout = VK_IMAGE_LAYOUT_GENERAL;
    ci.layout = Vulkan::ImageLayout::General;
    img = g_dev->create_image(ci);
    return bool(img);
}

/* the surface itself, and it hides what is behind it */
bool Covers(const Draw& d) { return d.screen && d.strip == 0 && uint8_t(d.cls) <= uint8_t(Class::kCover); }

Vulkan::Program* Make(const uint32_t* v, size_t vn, const uint32_t* f, size_t fn, uint32_t outputs, uint32_t push, bool other, bool mapped = false) {
    Vulkan::ResourceLayout vl, fl;
    vl.input_mask = 31;
    vl.output_mask = 0xfff;
    vl.sets[0].storage_buffer_mask = 3;
    vl.push_constant_size = push;
    fl.input_mask = 0xfff;
    fl.output_mask = outputs;
    fl.sets[0].storage_buffer_mask = 2;
    fl.sets[0].sampled_image_mask = other ? 12 : mapped ? 4 | 16 : 4;
    fl.push_constant_size = push;
    for (int i = 0; i < 5; ++i) vl.sets[0].meta[i].array_size = fl.sets[0].meta[i].array_size = 1;
    return g_dev->request_program(g_dev->request_shader(v, vn, &vl), g_dev->request_shader(f, fn, &fl));
}

}  // namespace

std::function<void(Vulkan::CommandBuffer&, const SceneState&)> g_after_opaque, g_before, g_after;

void InitSides(Vulkan::Device& dev) {
    g_dev = &dev;
    g_side = Make(kSideVert, sizeof kSideVert, kSideFrag, sizeof kSideFrag, 31, 32, false);
    g_side_mapped = Make(kSideVert, sizeof kSideVert, kSideMappedFrag, sizeof kSideMappedFrag, 31, 32, false, true);
    g_depth = Make(kViewVert, sizeof kViewVert, kDepthFrag, sizeof kDepthFrag, 0, 80, true);
    warm::Name(g_side, "eg.side"), warm::Name(g_side_mapped, "eg.side_mapped"), warm::Name(g_depth, "eg.depth");
    const float zero = 0;
    const Vulkan::ImageInitialData init = {&zero, 0, 0};
    g_none = dev.create_image(Vulkan::ImageCreateInfo::immutable_2d_image(1, 1, VK_FORMAT_R32_SFLOAT), &init);
}
void WantSides(uint32_t who, bool on) { g_who = on ? g_who | who : g_who & ~who; }
bool SidesWanted() { return g_who != 0; }
void WantMargin(bool on) { g_margin = on; }
const Sides* LastSides() { return g_sides.depth ? &g_sides : nullptr; }

Class ClassOf(const State& s, bool shadow, bool sky) {
    if (sky) return Class::kSky;
    if (shadow) return Class::kShadow;
    const uint32_t A = Bits(s.alpha, 0, 2), B = Bits(s.alpha, 2, 2), D = Bits(s.alpha, 6, 2);
    if (Bits(s.prim, 6, 1) && !(A == B && D == 0)) {
        if (A == 0 && B == 1 && D == 1) return Bits(s.zbuf, 32, 1) ? Class::kBlended : Class::kCover;
        return A == 0 ? Class::kAdditive : B == 0 || B == 1 ? Class::kSubtractive : Class::kBlended;
    }
    return Bits(s.test, 0, 1) && Bits(s.test, 1, 3) != 1 && Bits(s.test, 12, 2) != 1 ? Class::kCutout : Class::kOpaque;
}

bool ToWorld(const EgPart& p, const EgCamera& cam, float world[16]) {
    if (p.family == 1) return false;
    /* clip = vp * world * place; the camera's matrix undone, in doubles: it is far from orthogonal */
    double m[4][8];
    for (int r = 0; r < 4; ++r)
        for (int c = 0; c < 4; ++c) m[r][c] = cam.vp[c][r], m[r][4 + c] = p.q[c][r];        // (962..965: columns)
    for (int c = 0; c < 4; ++c) {
        int best = c;
        for (int r = c + 1; r < 4; ++r) if (std::fabs(m[r][c]) > std::fabs(m[best][c])) best = r;
        if (std::fabs(m[best][c]) < 1e-12) return false;
        if (best != c) std::swap(m[best], m[c]);
        for (int r = 0; r < 4; ++r) {
            if (r == c) continue;
            const double k = m[r][c] / m[c][c];
            for (int i = c; i < 8; ++i) m[r][i] -= k * m[c][i];
        }
    }
    for (int c = 0; c < 4; ++c)
        for (int r = 0; r < 4; ++r) world[4 * c + r] = float(m[r][4 + c] / m[r][r]);
    return true;
}

void DrawSides(Stage& st, SceneState& scene) {
    if (!g_who) return;
    auto& cmd = *st.cmd;
    const uint32_t m = g_margin ? (st.h + 8) / 16 : 0, w = st.w + 2 * m, h = st.h + 2 * m;      /* (a sixteenth: most of what occlusion reaches) */
    g_sides.margin = m;
    /* Only the soft effects and the edges ask (SoftUnder, eg_edges.cpp): depth and class are all they read, the edges alone only in the strips
       beside 4:3.  On a chip in the processor the whole pass is a millisecond and more a picture (cf0100, cf2410 at Standard, 1920x1080),
       the strips' depth and class a third of one */
    static uint32_t version = ~0u;
    static bool full;                       // [debug] engine_lean = 0: all of them, to compare
    if (version != xsgcfg::Version()) version = xsgcfg::Version(), full = xsgcfg::Get("debug.engine_lean") == "0";
    const bool lean = !full && !(g_who & ~(32u | 64u)), strips = lean && g_who == 64;
    const uint32_t targets = lean ? 1 : 5, beside = strips ? edges::Beside(st.w, scene.wide) + 1 : 0;
    bool made = Sized(g_sides.depth, w, h, VK_FORMAT_D32_SFLOAT);
    for (uint32_t i = 0; i < targets; ++i) made = Sized(g_sides.*kTargets[i], w, h, kFormats[i]) && made;
    if (!made) {                            // (no room on the card: this picture has no sides, and what needs them does without)
        g_sides.depth.reset();
        for (auto t : kTargets) (g_sides.*t).reset();
        room::Failed();
        return;
    }
    Vulkan::RenderPassInfo rp;
    rp.num_color_attachments = targets;
    for (uint32_t i = 0; i < targets; ++i) {
        rp.color_attachments[i] = &(g_sides.*kTargets[i])->get_view();
        rp.clear_color[i] = {};
    }
    rp.clear_color[2].float32[0] = rp.clear_color[2].float32[1] = NAN;
    rp.depth_stencil = &g_sides.depth->get_view();
    rp.clear_attachments = rp.store_attachments = (1u << targets) - 1;
    rp.op_flags = Vulkan::RENDER_PASS_OP_CLEAR_DEPTH_STENCIL_BIT | Vulkan::RENDER_PASS_OP_STORE_DEPTH_STENCIL_BIT;
    rp.clear_depth_stencil = {0.0f, 0};
    cmd.barrier(VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_WRITE_BIT, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT);
    cmd.begin_render_pass(rp);
    cmd.set_opaque_state();
    cmd.set_program(g_side);
    const auto& draws = scene.built->draws;
    if (!draws.empty()) Bind(cmd, scene.parts);         // (without parts there are no vertices either)
    for (uint32_t i = 0; i < draws.size(); ++i) {
        const Draw& d = draws[i];
        if (!Covers(d) && !(d.screen && d.strip == 0 && d.cls == Class::kSky)) continue;
        float push[8] = {};
        Place(st, d.s, w, h, push);
        push[0] -= float(m) / st.sx, push[1] -= float(m) / st.sy;
        taa::Shift(st.sx, st.sy, push);
        push[4] = st.sx, push[5] = st.sy;
        cmd.push_constants(push, 0, sizeof push);
        const uint32_t ztst = Bits(d.s.test, 17, 2);
        cmd.set_depth_compare(!Bits(d.s.test, 16, 1) || ztst == 1 ? VK_COMPARE_OP_ALWAYS : ztst == 0 ? VK_COMPARE_OP_NEVER : ztst == 2 ? VK_COMPARE_OP_GREATER_OR_EQUAL : VK_COMPARE_OP_GREATER);
        cmd.set_depth_test(true, !Bits(d.s.zbuf, 32, 1));
        VkRect2D cut;
        if (!Scissor(st, FrameBuffer(d.s.frame), d.s, &cut)) continue;
        cut.offset.x += int32_t(m), cut.offset.y += int32_t(m);
        if (cut.offset.x == int32_t(m) && cut.extent.width >= st.w) cut.offset.x = 0, cut.extent.width = w;        // (the whole scene: the margin too)
        if (cut.offset.y == int32_t(m) && cut.extent.height >= st.h) cut.offset.y = 0, cut.extent.height = h;
        if (!strips) {
            cmd.set_scissor(cut);
            if (d.Mapped()) cmd.set_program(g_side_mapped);       // (its normals tilted by the mod's map: occlusion, reflections, rim and detail see them)
            Issue(cmd, scene.parts, d, i);
            if (d.Mapped()) cmd.set_program(g_side);
            continue;
        }
        for (const int32_t x0 : {0, int32_t(w - m - beside)}) {
            const int32_t x1 = x0 + int32_t(beside + m), a = std::max(cut.offset.x, x0), b = std::min(cut.offset.x + int32_t(cut.extent.width), x1);
            if (a >= b) continue;
            cmd.set_scissor({{a, cut.offset.y}, {uint32_t(b - a), cut.extent.height}});
            Issue(cmd, scene.parts, d, i);
        }
    }
    cmd.end_render_pass();
    cmd.barrier(VK_PIPELINE_STAGE_2_ALL_GRAPHICS_BIT, VK_ACCESS_2_MEMORY_WRITE_BIT, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_READ_BIT);
    scene.sides = &g_sides;
}

void DrawParts(Vulkan::CommandBuffer& cmd, const SceneState& scene, const float view[16], const std::function<bool(uint32_t)>& which, const Vulkan::ImageView* other, Against against) {
    const auto& draws = scene.built->draws;
    if (draws.empty()) return;
    cmd.set_program(g_depth);
    Bind(cmd, scene.parts);
    struct { float view[16]; int32_t test[4]; } push = {};
    std::memcpy(push.view, view, sizeof push.view);
    push.test[0] = other ? int32_t(against) : 0;
    cmd.push_constants(&push, 0, sizeof push);
    cmd.set_texture(0, 3, other ? *other : g_none->get_view(), Vulkan::StockSampler::NearestClamp);
    for (uint32_t i = 0; i < draws.size(); ++i)
        if (Covers(draws[i]) && !(draws[i].flags & kBeside) && scene.built->gpu[i].side[1] >= 0 && which(i)) Issue(cmd, scene.parts, draws[i], i);   // (kBeside: no shadow into 4:3)
}

}  // namespace eg
