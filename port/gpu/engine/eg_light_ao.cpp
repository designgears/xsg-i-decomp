/*
 * Occlusion: corners, furniture and feet, out of the depth and the normals of the picture (port/docs/spec/RENDER2_LIGHT.md L4).  It takes only
 * from the part of the light that comes from all around (Sides::share), and remembers nothing from one picture to the next.
 * Bounce light comes out of the same trace: what hides the open from a figure gives it back some of its own light (L6).  So does the rim light:
 * a figure's outline catches the light of what lies around it (renderer.rim_light).  Floors mirror what stands on them out of the same depth
 * and normals (renderer.reflections, eg_reflect.frag).
 */
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <deque>

#include "../menu/cfg.h"
#include "../stream_domain.h"
#include "../between.h"
#include "../gpu_prof.h"
#include "eg_light.h"
#include "eg_room.h"
#include "eg_side.h"
#include "eg_warm.h"

namespace eg {
namespace {

const uint32_t kPrep[] = {
#include "eg_ao_prep.comp.inc"
};
const uint32_t kTrace[] = {
#include "eg_ao_trace.comp.inc"
};
const uint32_t kTraceSmall[] = {
#include "eg_ao_trace_small.comp.inc"
};
const uint32_t kBlur[] = {
#include "eg_ao_blur.comp.inc"
};
const uint32_t kLayVert[] = {
#include "eg_light.vert.inc"
};
const uint32_t kLay[] = {
#include "eg_ao_lay.frag.inc"
};
const uint32_t kBounce[] = {
#include "eg_ao_bounce.frag.inc"
};
const uint32_t kRim[] = {
#include "eg_ao_rim.frag.inc"
};
const uint32_t kReflect[] = {
#include "eg_reflect.frag.inc"
};
const uint32_t kHazeMean[] = {
#include "eg_haze_mean.comp.inc"
};
const uint32_t kHaze[] = {
#include "eg_haze.frag.inc"
};
const uint32_t kDetail[] = {
#include "eg_detail.frag.inc"
};

constexpr uint32_t kHigh = 800;         /* lines it is worked out in at most, however large the picture */

Vulkan::Device* g_dev;
Vulkan::Program *g_prep, *g_trace, *g_trace_small, *g_blur, *g_lay, *g_bounce, *g_rim, *g_reflect, *g_haze_mean, *g_haze, *g_detail;
int g_strength;                         /* renderer.ao */
int g_bounce_strength;                  /* renderer.bounce_light */
int g_rim_strength;                     /* renderer.rim_light */
int g_reflect_strength;                 /* renderer.reflections */
int g_haze_strength;                    /* renderer.haze */
int g_detail_strength;                  /* renderer.surface_detail */
int g_relief_strength;                  /* renderer.relief */
bool g_small;                           /* renderer.light_quality */
Vulkan::ImageHandle g_z, g_normal, g_color, g_light[2];

struct Uniform { float ray[4], lens[4]; int32_t size[4]; float turn[4][4], how[4]; int32_t edge[4]; float bounce[4], up[4]; };

Vulkan::Program* Compute(const uint32_t* code, size_t bytes, uint32_t sampled, uint32_t storage, uint32_t push, uint32_t buffers = 0) {
    Vulkan::ResourceLayout l;
    l.sets[0].uniform_buffer_mask = 1;
    l.sets[0].sampled_image_mask = sampled;
    l.sets[0].storage_image_mask = storage;
    l.push_constant_size = push;
    l.sets[0].storage_buffer_mask = buffers;
    for (int i = 0; i < 10; ++i) l.sets[0].meta[i].array_size = 1;
    return g_dev->request_program(g_dev->request_shader(code, bytes, &l));
}

bool Sized(Vulkan::ImageHandle& img, uint32_t w, uint32_t h, VkFormat format) {
    if (img && img->get_width() == w && img->get_height() == h) return true;
    auto ci = Vulkan::ImageCreateInfo::immutable_2d_image(w, h, format);
    ci.usage = VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
    ci.initial_layout = VK_IMAGE_LAYOUT_GENERAL;
    ci.layout = Vulkan::ImageLayout::General;
    img = g_dev->create_image(ci);
    return bool(img);
}

/* Where a pixel looks, how deep its depth is, and how the camera stands */
bool Lens(const SceneState& s, Uniform* u) {
    const Draw* any = nullptr;
    for (const Draw& d : s.built->draws)
        if (d.screen && d.strip == 0 && d.cls <= Class::kCover && &s.frame->cams[s.frame->parts[d.part].p.camera & 63] == s.cam) { any = &d; break; }
    xsgmid::View v;
    if (!any || !xsgmid::Split(s.cam->vp, &v)) return false;
    float target[4];
    Stage st = {};
    st.sx = s.sx, st.sy = s.sy, st.wide = s.wide;
    Place(st, any->s, s.w, s.h, target);
    const EgCamera& c = *s.cam;
    u->ray[0] = float(1.0 / s.sx / c.scale[0] * v.s / v.fx), u->ray[2] = float(((double(target[0]) - c.offset[0]) / c.scale[0] * v.s - v.cx) / v.fx);
    u->ray[1] = float(1.0 / s.sy / c.scale[1] * v.s / v.fy), u->ray[3] = float(((double(target[1]) - c.offset[1]) / c.scale[1] * v.s - v.cy) / v.fy);
    // depth * 2^24 = offset.z + (za + zb / z) / s * scale.z
    u->lens[0] = float(v.zb), u->lens[1] = float(v.s / c.scale[2] * 16777216.0), u->lens[2] = float(-c.offset[2] / c.scale[2] * v.s - v.za);
    u->lens[3] = 1.0f / std::fabs(u->ray[1]);
    for (int k = 0; k < 3; ++k)
        for (int i = 0; i < 3; ++i) u->turn[k][i] = float(v.at.m[i][k]);      // by columns: the camera's axes are the rows
    u->turn[3][3] = 1;
    // the world's up, as photo mode finds it (eg_photo.cpp Place): whichever way of its vertical axis the picture's top is
    const double wy = v.at.m[1][1] * (v.fy < 0 ? 1 : -1) > 0 ? -1 : 1;
    for (int i = 0; i < 3; ++i) u->up[i] = float(v.at.m[i][1] * wy);
    return true;
}

/* [debug] gpu_prof: the mean of 100 pictures */
void Took(Vulkan::QueryPoolHandle from, Vulkan::QueryPoolHandle to) {
    static std::deque<std::pair<Vulkan::QueryPoolHandle, Vulkan::QueryPoolHandle>> waiting;
    static double sum;
    static uint32_t n;
    if (!from || !to) return;       // (a card without timestamps)
    waiting.emplace_back(std::move(from), std::move(to));
    while (!waiting.empty() && waiting.front().second->is_signalled()) {
        sum += double(waiting.front().second->get_timestamp_ticks() - waiting.front().first->get_timestamp_ticks()) * double(g_dev->get_gpu_properties().limits.timestampPeriod) * 1e-6;
        waiting.pop_front();
        if (++n % 100) continue;
        std::fprintf(stderr, "[engine] light: occlusion %.3f ms\n", sum / 100);
        sum = 0;
    }
}

}  // namespace

void InitOcclusion(Vulkan::Device& dev) {
    g_dev = &dev;
    g_prep = Compute(kPrep, sizeof kPrep, 2 | 4 | 8 | 16 | 256, 32 | 64 | 128, 0, 512);
    g_trace = Compute(kTrace, sizeof kTrace, 2 | 4 | 8, 16, 0);
    g_trace_small = Compute(kTraceSmall, sizeof kTraceSmall, 2 | 4 | 8, 16, 0);
    g_blur = Compute(kBlur, sizeof kBlur, 2 | 4 | 8, 16, 4);
    warm::Name(g_prep, "eg.ao_prep"), warm::Name(g_trace, "eg.ao_trace"), warm::Name(g_trace_small, "eg.ao_trace_small"), warm::Name(g_blur, "eg.ao_blur");
    Vulkan::ResourceLayout vl, fl;
    fl.output_mask = 1;
    fl.sets[0].uniform_buffer_mask = 1;
    fl.sets[0].sampled_image_mask = 0xfe;
    for (int i = 0; i < 8; ++i) fl.sets[0].meta[i].array_size = 1;
    Vulkan::Shader* const vert = dev.request_shader(kLayVert, sizeof kLayVert, &vl);
    g_lay = dev.request_program(vert, dev.request_shader(kLay, sizeof kLay, &fl));
    g_bounce = dev.request_program(vert, dev.request_shader(kBounce, sizeof kBounce, &fl));
    Vulkan::ResourceLayout rl = fl;
    rl.sets[0].sampled_image_mask = 0x1fe;
    rl.sets[0].meta[8].array_size = 1;
    g_rim = dev.request_program(vert, dev.request_shader(kRim, sizeof kRim, &rl));
    Vulkan::ResourceLayout ml = fl;
    ml.sets[0].sampled_image_mask = 0x1e;
    g_reflect = dev.request_program(vert, dev.request_shader(kReflect, sizeof kReflect, &ml));
    Vulkan::ResourceLayout hl = fl;
    hl.sets[0].sampled_image_mask = 0x1e;
    g_haze = dev.request_program(vert, dev.request_shader(kHaze, sizeof kHaze, &hl));
    g_haze_mean = Compute(kHazeMean, sizeof kHazeMean, 2 | 4, 8, 4);
    warm::Name(g_haze, "eg.haze"), warm::Name(g_haze_mean, "eg.haze_mean");
    Vulkan::ResourceLayout dl = fl;
    dl.sets[0].sampled_image_mask = 0x3e;
    g_detail = dev.request_program(vert, dev.request_shader(kDetail, sizeof kDetail, &dl));
    warm::Name(g_detail, "eg.detail");
    warm::Name(g_lay, "eg.ao_lay"), warm::Name(g_bounce, "eg.ao_bounce"), warm::Name(g_rim, "eg.ao_rim"), warm::Name(g_reflect, "eg.reflect");
}

bool OcclusionSettings() {
    g_strength = std::clamp(xsgcfg::GetInt("renderer.ao"), 0, 100);
    g_bounce_strength = std::clamp(xsgcfg::GetInt("renderer.bounce_light"), 0, 100);
    g_rim_strength = std::clamp(xsgcfg::GetInt("renderer.rim_light"), 0, 100);
    g_reflect_strength = std::clamp(xsgcfg::GetInt("renderer.reflections"), 0, 100);
    g_haze_strength = std::clamp(xsgcfg::GetInt("renderer.haze"), 0, 100);
    g_detail_strength = std::clamp(xsgcfg::GetInt("renderer.surface_detail"), 0, 100);
    g_relief_strength = std::clamp(xsgcfg::GetInt("renderer.relief"), 0, 100);
    g_small = xsgcfg::Get("renderer.light_quality") == "small";
    WantMargin(g_strength > 0 || g_bounce_strength > 0 || g_rim_strength > 0);
    return g_strength > 0 || g_bounce_strength > 0 || g_rim_strength > 0 || g_reflect_strength > 0 || g_haze_strength > 0 || g_detail_strength > 0 || g_relief_strength > 0;
}

void Occlusion(Vulkan::CommandBuffer& cmd, const SceneState& s) {
    Uniform u = {};
    if ((!g_strength && !g_bounce_strength && !g_rim_strength) || !s.sides || !s.color || !s.cam || !Lens(s, &u)) return;
    /* in the side targets' pixels, their margin included, at as many of ours a pixel as without it */
    const uint32_t m = s.sides->margin, sw = s.w + 2 * m, sh = s.h + 2 * m;
    const uint32_t h = std::max(1u, uint32_t(uint64_t(std::min(s.h / 2, kHigh)) * sh / s.h)), w = std::max(1u, uint32_t(uint64_t(sw) * h / sh));
    const int32_t size[4] = {int32_t(sw), int32_t(sh), int32_t(w), int32_t(h)};
    u.ray[2] -= u.ray[0] * float(m), u.ray[3] -= u.ray[1] * float(m), u.edge[0] = int32_t(m);
    const float k = float(g_strength) * 0.01f;
    const float how[4] = {k * (2.0f - k), 1.5f, 0.4f, 0.12f};          // (the middle, Ultra's 50, takes three quarters: half was hardly seen)
    std::memcpy(u.size, size, sizeof size), std::memcpy(u.how, how, sizeof how);
    u.bounce[0] = float(g_bounce_strength) * 0.05f;        // (screen space sees only what is within the reach above: at 100 five times that)
    u.bounce[1] = float(g_rim_strength) * 0.025f;
    /* whose each part is: an actor's by its slot; models without one are one figure together */
    Vulkan::BufferCreateInfo bi = {};
    bi.domain = xsgmem::StreamDomain(*g_dev);
    bi.size = std::max<size_t>(s.frame->parts.size() * 4, 16);
    bi.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
    const auto whose = g_dev->create_buffer(bi);
    auto* const p = whose ? static_cast<uint32_t*>(g_dev->map_host_buffer(*whose, Vulkan::MEMORY_ACCESS_WRITE_BIT)) : nullptr;
    if (!p) return;
    for (size_t i = 0; i < s.frame->parts.size(); ++i) p[i] = std::min(s.frame->parts[i].p.slot, 127u);
    g_dev->unmap_host_buffer(*whose, Vulkan::MEMORY_ACCESS_WRITE_BIT);
    bool made = Sized(g_z, w, h, VK_FORMAT_R32_SFLOAT) & Sized(g_normal, w, h, VK_FORMAT_R8G8B8A8_SNORM) & Sized(g_color, w, h, VK_FORMAT_R8G8B8A8_UNORM);
    for (auto& i : g_light) made = Sized(i, w, h, VK_FORMAT_R16G16B16A16_SFLOAT) && made;
    if (!made) {                            // (no room on the card: no occlusion in this picture)
        g_z.reset(), g_normal.reset(), g_color.reset();
        for (auto& i : g_light) i.reset();
        room::Failed();
        return;
    }
    const auto Near = Vulkan::StockSampler::NearestClamp;
    auto wait = [&] {
        cmd.barrier(VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_WRITE_BIT, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT);
    };
    auto begin = [&](Vulkan::Program* p) {
        wait();
        cmd.set_program(p);
        std::memcpy(cmd.allocate_constant_data(0, 0, sizeof u), &u, sizeof u);
    };
    auto read = [&](unsigned at, const Vulkan::ImageHandle& i) { cmd.set_texture(0, at, i->get_view(), Near); };
    auto go = [&] { cmd.dispatch((w + 7) / 8, (h + 7) / 8, 1); };
    Vulkan::QueryPoolHandle from;
    if (xsgprof::g_on) from = cmd.write_timestamp(VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT);

    begin(g_prep);
    read(1, s.sides->depth), read(2, s.sides->normal), read(3, s.sides->base);
    cmd.set_texture(0, 4, s.color->get_view(), Near);
    read(8, s.sides->object);
    cmd.set_storage_buffer(0, 9, *whose);
    cmd.set_storage_texture(0, 5, g_z->get_view()), cmd.set_storage_texture(0, 6, g_normal->get_view()), cmd.set_storage_texture(0, 7, g_color->get_view());
    go();
    begin(g_small ? g_trace_small : g_trace);
    read(1, g_z), read(2, g_normal), read(3, g_color);
    cmd.set_storage_texture(0, 4, g_light[0]->get_view());
    go();
    const int32_t passes = g_small ? 1 : 2;
    for (int32_t k = 0; k < passes; ++k) {
        begin(g_blur);
        const int32_t apart = k ? 3 : 1;
        cmd.push_constants(&apart, 0, sizeof apart);
        read(1, g_z), read(2, g_normal), read(3, g_light[k]);
        cmd.set_storage_texture(0, 4, g_light[k ^ 1]->get_view());
        go();
    }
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
    cmd.set_blend_factors(VK_BLEND_FACTOR_ZERO, VK_BLEND_FACTOR_SRC_COLOR);
    cmd.set_blend_op(VK_BLEND_OP_ADD);
    cmd.set_color_write_mask(7);
    for (Vulkan::Program* const p : {g_strength ? g_lay : nullptr, g_bounce_strength ? g_bounce : nullptr, g_rim_strength ? g_rim : nullptr}) {
        if (!p) continue;
        if (p != g_lay) cmd.set_blend_factors(VK_BLEND_FACTOR_ONE, VK_BLEND_FACTOR_ONE);    // (after the occlusion: what it gives comes on top)
        cmd.set_program(p);
        std::memcpy(cmd.allocate_constant_data(0, 0, sizeof u), &u, sizeof u);
        read(1, g_z), read(2, g_normal), read(3, g_light[passes & 1]), read(4, g_color), read(5, s.sides->depth), read(6, s.sides->base), read(7, s.sides->share);
        if (p == g_rim) read(8, s.sides->normal);
        cmd.draw(3);
    }
    cmd.end_render_pass();
    if (xsgprof::g_on) Took(std::move(from), cmd.write_timestamp(VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT));
    wait();
}

void Reflect(Vulkan::CommandBuffer& cmd, const SceneState& s) {
    Uniform u = {};
    if (!g_reflect_strength || !s.sides || !s.color || !s.cam || !Lens(s, &u)) return;
    if (!(s.color->get_create_info().usage & VK_IMAGE_USAGE_TRANSFER_SRC_BIT)) return;
    const uint32_t m = s.sides->margin;
    u.ray[2] -= u.ray[0] * float(m), u.ray[3] -= u.ray[1] * float(m), u.edge[0] = int32_t(m);
    u.size[0] = int32_t(s.w + 2 * m), u.size[1] = int32_t(s.h + 2 * m), u.size[2] = int32_t(s.w), u.size[3] = int32_t(s.h);
    u.up[3] = float(g_reflect_strength) * 0.01f;
    /* what it mirrors is the picture as it is now: a copy, since the pass writes into it */
    auto ci = Vulkan::ImageCreateInfo::immutable_2d_image(s.w, s.h, s.color->get_format());
    ci.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    ci.initial_layout = VK_IMAGE_LAYOUT_GENERAL;
    ci.layout = Vulkan::ImageLayout::General;
    static Vulkan::ImageHandle copy;
    if (!copy || copy->get_width() != s.w || copy->get_height() != s.h || copy->get_format() != s.color->get_format()) copy = g_dev->create_image(ci);
    if (!copy) {                            // (no room on the card: no reflections in this picture)
        room::Failed();
        return;
    }
    auto wait = [&] {
        cmd.barrier(VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_WRITE_BIT, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT);
    };
    wait();
    cmd.copy_image(*copy, *s.color);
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
    cmd.set_blend_factors(VK_BLEND_FACTOR_SRC_ALPHA, VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA);
    cmd.set_blend_op(VK_BLEND_OP_ADD);
    cmd.set_color_write_mask(7);
    cmd.set_program(g_reflect);
    std::memcpy(cmd.allocate_constant_data(0, 0, sizeof u), &u, sizeof u);
    const auto Near = Vulkan::StockSampler::NearestClamp;
    cmd.set_texture(0, 1, s.sides->depth->get_view(), Near), cmd.set_texture(0, 2, s.sides->normal->get_view(), Near);
    cmd.set_texture(0, 3, s.sides->base->get_view(), Near), cmd.set_texture(0, 4, copy->get_view(), Vulkan::StockSampler::LinearClamp);
    cmd.draw(3);
    cmd.end_render_pass();
    wait();
}

/* Surface detail (renderer.surface_detail; eg_detail.frag): grooves, relief and a shine on metal out of each pixel's texture; a copy of the
   picture is read, since the pass writes into it */
void Detail(Vulkan::CommandBuffer& cmd, const SceneState& s) {
    Uniform u = {};
    if ((!g_detail_strength && !g_relief_strength) || !s.sides || !s.color || !s.cam || !Lens(s, &u)) return;
    if (!(s.color->get_create_info().usage & VK_IMAGE_USAGE_TRANSFER_SRC_BIT)) return;
    const uint32_t m = s.sides->margin;
    u.ray[2] -= u.ray[0] * float(m), u.ray[3] -= u.ray[1] * float(m), u.edge[0] = int32_t(m);
    u.size[0] = int32_t(s.w + 2 * m), u.size[1] = int32_t(s.h + 2 * m), u.size[2] = int32_t(s.w), u.size[3] = int32_t(s.h);
    const float k = float(g_detail_strength) * 0.01f;
    const float how[4] = {0.8f * k, 2.5f * k, 0.5f * k, 0.04f * float(g_relief_strength) * 0.01f};  // grooves, tilt, shine; how deep the relief goes, metres
    std::memcpy(u.how, how, sizeof how);
    auto ci = Vulkan::ImageCreateInfo::immutable_2d_image(s.w, s.h, s.color->get_format());
    ci.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    ci.initial_layout = VK_IMAGE_LAYOUT_GENERAL;
    ci.layout = Vulkan::ImageLayout::General;
    static Vulkan::ImageHandle copy;
    if (!copy || copy->get_width() != s.w || copy->get_height() != s.h || copy->get_format() != s.color->get_format()) copy = g_dev->create_image(ci);
    if (!copy) {                            // (no room on the card: no detail in this picture)
        room::Failed();
        return;
    }
    auto wait = [&] {
        cmd.barrier(VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_WRITE_BIT, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT);
    };
    wait();
    cmd.copy_image(*copy, *s.color);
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
    cmd.set_blend_enable(false);
    cmd.set_color_write_mask(7);
    cmd.set_program(g_detail);
    std::memcpy(cmd.allocate_constant_data(0, 0, sizeof u), &u, sizeof u);
    const auto Near = Vulkan::StockSampler::NearestClamp;
    cmd.set_texture(0, 1, s.sides->depth->get_view(), Near), cmd.set_texture(0, 2, s.sides->normal->get_view(), Near);
    const auto Linear = Vulkan::StockSampler::LinearClamp;     // (the relief looks between pixels)
    cmd.set_texture(0, 3, s.sides->base->get_view(), Linear), cmd.set_texture(0, 4, copy->get_view(), Linear);
    cmd.set_texture(0, 5, s.sides->share->get_view(), Near);
    cmd.draw(3);
    cmd.end_render_pass();
    wait();
}

/* Distance haze (renderer.haze; eg_haze_mean.comp, eg_haze.frag): the picture made small, its far part's mean eased into a colour of
   the distance, and what lies far laid over with it.  Nothing is remembered but that colour. */
void Haze(Vulkan::CommandBuffer& cmd, const SceneState& s) {
    Uniform u = {};
    if (!g_haze_strength || !s.sides || !s.color || !s.cam || !Lens(s, &u)) return;
    if (!(s.color->get_create_info().usage & VK_IMAGE_USAGE_TRANSFER_SRC_BIT)) return;
    const uint32_t m = s.sides->margin;
    u.edge[0] = int32_t(m);
    u.size[0] = int32_t(s.w + 2 * m), u.size[1] = int32_t(s.h + 2 * m), u.size[2] = int32_t(s.w), u.size[3] = int32_t(s.h);
    const float k = float(g_haze_strength) * 0.01f;
    const float how[4] = {k, 0.5f, 60.0f, 0.0f};
    std::memcpy(u.how, how, sizeof how);
    static Vulkan::ImageHandle small, mean;
    static uint32_t last_seen;
    bool fresh = false;
    auto make = [&](Vulkan::ImageHandle& img, uint32_t w, uint32_t h, VkFormat f, VkImageUsageFlags usage) {
        auto ci = Vulkan::ImageCreateInfo::immutable_2d_image(w, h, f);
        ci.usage = usage;
        ci.initial_layout = VK_IMAGE_LAYOUT_GENERAL;
        ci.layout = Vulkan::ImageLayout::General;
        img = g_dev->create_image(ci);
        return bool(img);
    };
    if (!small && !make(small, 64, 36, VK_FORMAT_R16G16B16A16_SFLOAT, VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT)) return room::Failed();
    if (!mean) {
        if (!make(mean, 2, 1, VK_FORMAT_R32G32B32A32_SFLOAT, VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_STORAGE_BIT)) return room::Failed();
        fresh = true;
    }
    /* a picture that does not follow the last one (a load, a cut after a while): the colour starts anew */
    const uint32_t seen = xsgcfg::Version();
    if (seen != last_seen) fresh = true;
    last_seen = seen;
    auto wait = [&] {
        cmd.barrier(VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_WRITE_BIT, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT);
    };
    wait();
    cmd.blit_image(*small, *s.color, {0, 0, 0}, {64, 36, 1}, {0, 0, 0}, {int(s.w), int(s.h), 1}, 0, 0, 0, 0, 1, VK_FILTER_LINEAR);
    wait();
    cmd.set_program(g_haze_mean);
    std::memcpy(cmd.allocate_constant_data(0, 0, sizeof u), &u, sizeof u);
    const int32_t first = fresh ? 1 : 0;
    cmd.push_constants(&first, 0, sizeof first);
    cmd.set_texture(0, 1, small->get_view(), Vulkan::StockSampler::NearestClamp);
    cmd.set_texture(0, 2, s.sides->depth->get_view(), Vulkan::StockSampler::NearestClamp);
    cmd.set_storage_texture(0, 3, mean->get_view());
    cmd.dispatch(1, 1, 1);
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
    cmd.set_blend_factors(VK_BLEND_FACTOR_SRC_ALPHA, VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA);
    cmd.set_blend_op(VK_BLEND_OP_ADD);
    cmd.set_color_write_mask(7);
    cmd.set_program(g_haze);
    std::memcpy(cmd.allocate_constant_data(0, 0, sizeof u), &u, sizeof u);
    const auto Near = Vulkan::StockSampler::NearestClamp;
    cmd.set_texture(0, 1, s.sides->depth->get_view(), Near), cmd.set_texture(0, 2, s.sides->base->get_view(), Near);
    cmd.set_texture(0, 3, s.sides->share->get_view(), Near), cmd.set_texture(0, 4, mean->get_view(), Near);
    cmd.draw(3);
    cmd.end_render_pass();
    wait();
}

}  // namespace eg
