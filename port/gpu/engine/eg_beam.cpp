/*
 * Light beams and dust ([renderer] light_beams; port/docs/spec/RENDER2_LIGHT.md L15, eg_beam.glsl).  Where a room is painted with a lamp's
 * light, the air before that wall and over that floor is a little lit too, and motes of dust drift through it.
 *
 * Most rooms have no lamps to hang a beam on: the game's cameras look down, and the ceilings are not there.  What there is is the paint, so
 * the air takes its light from it (eg_paint.cpp AirRound), as a box of bits of half a metre round the camera.
 */
#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>

#include "../between.h"
#include "../menu/cfg.h"
#include "eg_draw.h"
#include "eg_light.h"
#include "eg_paint.h"
#include "eg_room.h"
#include "eg_side.h"
#include "eg_warm.h"

namespace eg {
namespace {

const uint32_t kVert[] = {
#include "eg_light.vert.inc"
};
const uint32_t kBeam[] = {
#include "eg_beam.frag.inc"
};
const uint32_t kLay[] = {
#include "eg_beam_lay.frag.inc"
};
const uint32_t kDustVert[] = {
#include "eg_dust.vert.inc"
};
const uint32_t kDustFrag[] = {
#include "eg_dust.frag.inc"
};

constexpr uint32_t kMotes = 2600;
constexpr double kBox = 14;                     /* metres, eg_dust.vert */

Vulkan::Device* g_dev;
Vulkan::Program *g_beam, *g_lay, *g_dust;
int g_strength;
Vulkan::ImageHandle g_air;                      /* the lit air round the camera (eg_paint.h Air) */
float g_much;                                   /* how much of it is shown, following g_kept.share */
paint::Air g_kept;                              /* its corner; the bits themselves are in the image */
uint32_t g_serial, g_since;                     /* since: the vsync there was some first */
bool g_lit;

struct Uniform { float world[16], back[16]; int32_t n[4]; float size[4], dust[4], air[4]; };

void Barrier(Vulkan::CommandBuffer& cmd) {
    cmd.barrier(VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_WRITE_BIT, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT);
}

/* The lit air for this picture; p: a place in the middle of the picture, seen from the camera.  false: none is lit */
bool Breath(const SceneState& s, const double eye[3], const double p[4], Uniform& u) {
    double q[3], l = 0;
    for (int k = 0; k < 3; ++k) q[k] = p[k] / p[3], l += q[k] * q[k];
    l = std::sqrt(l);
    if (!(l > 1e-6) || !std::isfinite(l)) return false;
    float mid[3];
    for (int k = 0; k < 3; ++k) mid[k] = float(eye[k] + q[k] / l * (k == 1 ? 6 : 18));      /* (most of it lies before the camera) */
    static paint::Air fresh;
    if (paint::AirRound(mid, &g_serial, &fresh)) {
        if (fresh.rgba.empty() || !fresh.any) {
            g_lit = false;
        } else {
            auto ci = Vulkan::ImageCreateInfo::immutable_3d_image(paint::Air::kWide, paint::Air::kTall, paint::Air::kWide, VK_FORMAT_R8G8B8A8_UNORM);
            const Vulkan::ImageInitialData data = {fresh.rgba.data(), 0, 0};
            auto made = g_dev->create_image(ci, &data);
            if (!made) return room::Failed(), false;
            if (!g_lit) g_since = s.frame->vsync;
            g_air = std::move(made), g_lit = true;
            std::memcpy(g_kept.at, fresh.at, sizeof g_kept.at), g_kept.share = fresh.share;
        }
    }
    if (!g_lit || !g_air) return false;
    for (int k = 0; k < 3; ++k) u.air[k] = float(eye[k] - double(g_kept.at[k]) * paint::Air::kBit);
    /* Beams are seen by the dark round them.  Where much of the air is lit (docks, holds) they would be one veil: the less of each */
    const float much = std::clamp(0.02f / std::max(g_kept.share, 1e-4f), 0.15f, 1.5f);
    g_much = g_since == s.frame->vsync || g_much == 0 ? much : g_much + (much - g_much) * 0.03f;
    u.air[3] = float(g_strength) / 60 * g_much * std::min(float(s.frame->vsync - g_since) / 45.0f, 1.0f);
    return true;
}

}  // namespace

void InitBeams(Vulkan::Device& dev) {
    g_dev = &dev;
    Vulkan::ResourceLayout vl, dl, fl;
    fl.output_mask = 1, fl.sets[0].uniform_buffer_mask = 1, fl.sets[0].sampled_image_mask = 2 | 8;
    for (int i = 0; i < 4; ++i) fl.sets[0].meta[i].array_size = dl.sets[0].meta[i].array_size = 1;
    dl.output_mask = 3, dl.sets[0].uniform_buffer_mask = 1, dl.sets[0].sampled_image_mask = 8;
    auto* const all = dev.request_shader(kVert, sizeof kVert, &vl);
    g_beam = dev.request_program(all, dev.request_shader(kBeam, sizeof kBeam, &fl));
    auto ll = fl;
    ll.sets[0].sampled_image_mask = 6;
    g_lay = dev.request_program(all, dev.request_shader(kLay, sizeof kLay, &ll));
    fl.input_mask = 3;
    g_dust = dev.request_program(dev.request_shader(kDustVert, sizeof kDustVert, &dl), dev.request_shader(kDustFrag, sizeof kDustFrag, &fl));
    warm::Name(g_beam, "eg.beam"), warm::Name(g_lay, "eg.beam_lay"), warm::Name(g_dust, "eg.dust");
}

bool BeamSettings() {
    g_strength = std::clamp(xsgcfg::GetInt("renderer.light_beams"), 0, 100);
    return g_strength > 0;
}

void LightBeams(Vulkan::CommandBuffer& cmd, const SceneState& s) {
    if (!g_strength || !s.sides || !s.color || !s.cam || !s.frame) return;
    double m[16], eye[3];
    if (!PixelsToWorld(s, m, eye)) return;
    for (int c = 0; c < 4; ++c) for (int k = 0; k < 3; ++k) m[c * 4 + k] -= m[c * 4 + 3] * eye[k];         /* seen from the camera */
    Uniform u = {};
    xsgmid::Mat now, back;
    for (int k = 0; k < 16; ++k) now.m[k / 4][k % 4] = m[k];
    if (!xsgmid::Invert(now, &back)) return;
    /* a place before the camera gets a positive w: the picture's middle, somewhere on the way out */
    double p[4], w = 0;
    for (int j = 0; j < 4; ++j) p[j] = m[j] * s.w / 2 + m[4 + j] * s.h / 2 + m[8 + j] * 0.01 + m[12 + j];
    for (int c = 0; c < 4; ++c) w += back.m[c][3] * (c < 3 ? p[c] / p[3] : 1.0);
    for (int k = 0; k < 16; ++k) u.world[k] = float(m[k]), u.back[k] = float(back.m[k / 4][k % 4] / w);
    const uint32_t by = std::max(1u, (s.h + 270) / 540), sw = (s.w + by - 1) / by, sh = (s.h + by - 1) / by;
    u.n[1] = int32_t(s.sides->margin), u.n[2] = int32_t(by), u.n[3] = int32_t(s.frame->vsync);
    const float size[4] = {float(s.w), float(s.h), float(sw), float(sh)};
    std::memcpy(u.size, size, sizeof size);
    for (int k = 0; k < 3; ++k) { const double q = eye[k] / kBox; u.dust[k] = float(q - std::floor(q)); }
    u.dust[3] = float(s.frame->vsync % (4096 * 60)) / 60.0f;
    if (!Breath(s, eye, p, u)) return;

    static Vulkan::ImageHandle small;
    if (!small || small->get_width() != sw || small->get_height() != sh) {
        auto ci = Vulkan::ImageCreateInfo::immutable_2d_image(sw, sh, VK_FORMAT_R16G16B16A16_SFLOAT);
        ci.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
        ci.initial_layout = VK_IMAGE_LAYOUT_GENERAL;
        ci.layout = Vulkan::ImageLayout::General;
        small = g_dev->create_image(ci);
        if (!small) return room::Failed();
    }
    auto begin = [&](const Vulkan::ImageView& to, bool add) {
        Barrier(cmd);
        Vulkan::RenderPassInfo rp;
        rp.num_color_attachments = 1;
        rp.color_attachments[0] = &to;
        rp.store_attachments = 1;
        if (add) rp.load_attachments = 1;
        cmd.begin_render_pass(rp);
        cmd.set_opaque_state();
        cmd.set_depth_test(false, false);
        cmd.set_cull_mode(VK_CULL_MODE_NONE);
        cmd.set_primitive_topology(VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST);
        if (add) {
            cmd.set_blend_enable(true);
            cmd.set_blend_factors(VK_BLEND_FACTOR_ONE_MINUS_DST_COLOR, VK_BLEND_FACTOR_ONE);
            cmd.set_blend_op(VK_BLEND_OP_ADD);
            cmd.set_color_write_mask(7);
        }
    };
    auto give = [&](Vulkan::Program* p) {
        cmd.set_program(p);
        std::memcpy(cmd.allocate_constant_data(0, 0, sizeof u), &u, sizeof u);
        cmd.set_texture(0, 1, s.sides->depth->get_view(), Vulkan::StockSampler::NearestClamp);
        cmd.set_texture(0, 3, g_air->get_view(), Vulkan::StockSampler::LinearClamp);
    };
    begin(small->get_view(), false);
    give(g_beam);
    cmd.draw(3);
    cmd.end_render_pass();
    begin(s.color->get_view(), true);
    give(g_lay);
    cmd.set_texture(0, 2, small->get_view(), Vulkan::StockSampler::NearestClamp);
    cmd.draw(3);
    give(g_dust);
    cmd.draw(6, kMotes);
    cmd.end_render_pass();
    Barrier(cmd);
}

}  // namespace eg
