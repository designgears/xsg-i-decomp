/* Depth of field and the film look: see eg_post.h. */
#include "eg_post.h"

#include <algorithm>

#include "../menu/cfg.h"
#include "../between.h"
#include "eg_photo.h"
#include "eg_picture.h"
#include "eg_warm.h"

namespace eg::post {
namespace {

const uint32_t kFocus[] = {
#include "eg_post_focus.comp.inc"
};
const uint32_t kBlur[] = {
#include "eg_post_blur.comp.inc"
};
const uint32_t kGrade[] = {
#include "eg_post_grade.comp.inc"
};

Vulkan::Device* g_dev;
Vulkan::Program *g_focus, *g_blur, *g_grade;
Vulkan::ImageHandle g_focused;          /* 1 x 1 R32F, metres: kept from picture to picture */
float g_blur_amount, g_far_amount, g_grade_amount;      /* renderer.depth_of_field, renderer.distance_blur, renderer.color_grade: 0 to 1 */
struct { float lens[3]; bool cutscene, valid; } g_saw;
int g_was;                              /* the last picture had a depth of field: 1 a cutscene's, 2 play's */

struct Push { float lens[4]; int32_t at[4]; };

void Barrier(Vulkan::CommandBuffer& cmd) {
    cmd.barrier(VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_WRITE_BIT, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,
                VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT);
}

void Blur(Vulkan::CommandBuffer& cmd, const Vulkan::Image& img, const Sides& sides, uint32_t sw, uint32_t sh, bool play) {
    if (!g_focused) {
        auto ci = Vulkan::ImageCreateInfo::immutable_2d_image(1, 1, VK_FORMAT_R32_SFLOAT);
        ci.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_STORAGE_BIT;
        ci.initial_layout = VK_IMAGE_LAYOUT_UNDEFINED;
        ci.layout = Vulkan::ImageLayout::General;
        g_focused = g_dev->create_image(ci);
        if (!g_focused) return;
        cmd.image_barrier(*g_focused, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_2_NONE, 0,
                          VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT);
        cmd.clear_image(*g_focused, {});
        g_was = 0;
    }
    auto copy = picture::Take(img.get_width(), img.get_height(), img.get_format());
    if (!copy) return;                  // (no room on the card: no depth of field in this picture)
    Push pc = {{g_saw.lens[0], g_saw.lens[1], g_saw.lens[2], 0}, {int32_t(sw), int32_t(sh), int32_t(sides.margin), (g_was == (play ? 2 : 1) ? 0 : 1) | (play ? 2 : 0)}};
    Barrier(cmd);
    cmd.set_program(g_focus);
    cmd.set_texture(0, 0, sides.base->get_view(), Vulkan::StockSampler::NearestClamp);
    cmd.set_texture(0, 1, sides.depth->get_view(), Vulkan::StockSampler::NearestClamp);
    cmd.set_storage_texture(0, 2, g_focused->get_view());
    cmd.push_constants(&pc, 0, sizeof pc);
    cmd.dispatch(1, 1, 1);
    cmd.copy_image(*copy, img);
    Barrier(cmd);
    pc.lens[3] = (play ? g_far_amount * 0.005f : g_blur_amount * 0.012f) * float(img.get_height());
    cmd.set_program(g_blur);
    cmd.set_texture(0, 0, copy->get_view(), Vulkan::StockSampler::LinearClamp);
    cmd.set_texture(0, 1, sides.depth->get_view(), Vulkan::StockSampler::NearestClamp);
    cmd.set_storage_texture(0, 2, img.get_view());
    cmd.set_texture(0, 3, g_focused->get_view(), Vulkan::StockSampler::NearestClamp);
    cmd.set_texture(0, 4, sides.base->get_view(), Vulkan::StockSampler::NearestClamp);
    cmd.push_constants(&pc, 0, sizeof pc);
    cmd.dispatch((img.get_width() + 7) / 8, (img.get_height() + 7) / 8, 1);
    Barrier(cmd);
    picture::Give(std::move(copy));
    g_was = play ? 2 : 1;
}

}  // namespace

void Init(Vulkan::Device& dev) {
    g_dev = &dev;
    Vulkan::ResourceLayout l;
    l.sets[0].sampled_image_mask = 1 | 2;
    l.sets[0].storage_image_mask = 4;
    for (int i = 0; i < 5; ++i) l.sets[0].meta[i].array_size = 1;
    l.push_constant_size = sizeof(Push);
    g_focus = dev.request_program(dev.request_shader(kFocus, sizeof kFocus, &l));
    l.sets[0].sampled_image_mask = 1 | 2 | 8 | 16;
    g_blur = dev.request_program(dev.request_shader(kBlur, sizeof kBlur, &l));
    l.sets[0].sampled_image_mask = 0;
    g_grade = dev.request_program(dev.request_shader(kGrade, sizeof kGrade, &l));
    warm::Name(g_focus, "eg.post_focus"), warm::Name(g_blur, "eg.post_blur"), warm::Name(g_grade, "eg.post_grade");
}

bool Wanted() {
    static uint32_t version = ~0u;
    if (version != xsgcfg::Version()) {
        version = xsgcfg::Version();
        g_blur_amount = float(std::clamp(xsgcfg::GetInt("renderer.depth_of_field"), 0, 100)) * 0.01f;
        g_grade_amount = float(std::clamp(xsgcfg::GetInt("renderer.color_grade"), 0, 100)) * 0.01f;
        g_far_amount = float(std::clamp(xsgcfg::GetInt("renderer.distance_blur"), 0, 100)) * 0.01f;
        WantSides(256, g_blur_amount > 0 || g_far_amount > 0);
    }
    return g_blur_amount > 0 || g_far_amount > 0 || g_grade_amount > 0;
}

void Saw(const SceneState& s) {
    g_saw.valid = false;
    if ((g_blur_amount <= 0 && g_far_amount <= 0) || !s.cam || !s.frame) return;
    xsgmid::View v;
    if (!xsgmid::Split(s.cam->vp, &v)) return;
    const EgCamera& c = *s.cam;
    // as eg_light_ao.cpp Lens: depth * 2^24 = offset.z + (za + zb / z) / s * scale.z
    g_saw.lens[0] = float(v.zb), g_saw.lens[1] = float(v.s / c.scale[2] * 16777216.0), g_saw.lens[2] = float(-c.offset[2] / c.scale[2] * v.s - v.za);
    g_saw.cutscene = s.frame->cutscene != 0;
    g_saw.valid = true;
}

void Lay(Vulkan::CommandBuffer& cmd, const Vulkan::Image& img, const Sides* sides, uint32_t sw, uint32_t sh) {
    if (img.get_format() != VK_FORMAT_R16G16B16A16_UNORM) return;
    /* depth of field: a cutscene's, in close-ups; play's, of what lies far behind; none in photo mode, which has its own */
    const float amount = !sides || !g_saw.valid || photo::Up() ? 0.0f : g_saw.cutscene ? g_blur_amount : g_far_amount;
    if (amount > 0) Blur(cmd, img, *sides, sw, sh, !g_saw.cutscene);
    else g_was = 0;
    g_saw.valid = false;
    if (g_grade_amount > 0) {
        Barrier(cmd);
        const Push pc = {{0, 0, 0, g_grade_amount}, {}};
        cmd.set_program(g_grade);
        cmd.set_storage_texture(0, 2, img.get_view());
        cmd.push_constants(&pc, 0, sizeof pc);
        cmd.dispatch((img.get_width() + 7) / 8, (img.get_height() + 7) / 8, 1);
        Barrier(cmd);
    }
}

}  // namespace eg::post
