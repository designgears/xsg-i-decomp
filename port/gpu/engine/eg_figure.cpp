/*
 * The game's figures under the room's light ([renderer] character_light, character_shine; port/docs/spec/RENDER2_LIGHT.md L13, eg_figure.frag):
 * onto the opaque picture, for the pixels of those whose shadow is known, so its direction and its maps are there already.
 */
#include <algorithm>
#include <cmath>
#include <cstring>

#include "../menu/cfg.h"
#include "../stream_domain.h"
#include "eg_draw.h"
#include "eg_light.h"
#include "eg_picture.h"
#include "eg_side.h"
#include "eg_warm.h"

namespace eg {
namespace {

const uint32_t kVert[] = {
#include "eg_light.vert.inc"
};
const uint32_t kFrag[] = {
#include "eg_figure.frag.inc"
};

Vulkan::Device* g_dev;
Vulkan::Program* g_program;
int g_light, g_shine;

struct Lit { float to[3][4], color[3][4], ambient[4]; };

/* A part's lights in the world, each its colour by the length of its direction and by what the part gives back; w's: eg_figure.frag */
bool LightsOf(const EgPart& p, const float* world, const float* changed, Lit* o) {
    const float(*const q)[4] = p.q - EG_CONST_QW0;
    const float* const diffuse = changed ? changed : q[968];
    float most = 0;
    for (int k = 0; k < 3; ++k) {
        const float v[3] = {q[973][k], q[974][k], q[975][k]};
        float to[3] = {}, len = 0;
        for (int r = 0; r < 3; ++r) to[r] = world[r] * v[0] + world[4 + r] * v[1] + world[8 + r] * v[2];
        for (float c : to) len += c * c;
        len = std::sqrt(len);
        const float strength = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
        if (!std::isfinite(len + strength)) return false;
        float bright = 0;
        for (int r = 0; r < 3; ++r) {
            o->to[k][r] = len > 1e-9f ? to[r] / len : 0.0f, o->color[k][r] = q[977 + k][r] * diffuse[r] * q[971][r] * strength;
            if (!std::isfinite(o->color[k][r])) return false;
            bright += o->color[k][r];
        }
        most = std::max(most, bright);
        o->ambient[k] = q[980][k];
    }
    return most > 0.02f && std::isfinite(o->ambient[0] + o->ambient[1] + o->ambient[2]);
}

}  // namespace

void InitFigure(Vulkan::Device& dev) {
    g_dev = &dev;
    Vulkan::ResourceLayout vl, fl;
    fl.output_mask = 1;
    fl.sets[0].uniform_buffer_mask = 1;
    fl.sets[0].storage_buffer_mask = 2;
    fl.sets[0].sampled_image_mask = 0x3fc;
    for (int i = 0; i < 10; ++i) fl.sets[0].meta[i].array_size = 1;
    g_program = dev.request_program(dev.request_shader(kVert, sizeof kVert, &vl), dev.request_shader(kFrag, sizeof kFrag, &fl));
    warm::Name(g_program, "eg.figure");
}

void FigureSettings() {
    g_light = std::clamp(xsgcfg::GetInt("renderer.character_light"), 0, 100);
    g_shine = std::clamp(xsgcfg::GetInt("renderer.character_shine"), 0, 100);
}

void LightFigures(Vulkan::CommandBuffer& cmd, const SceneState& s) {
    if ((!g_light && !g_shine) || !s.sides || !s.color || !(s.color->get_create_info().usage & VK_IMAGE_USAGE_TRANSFER_SRC_BIT)) return;
    ShadowSet set;
    if (!ShadowsOf(s, &set)) return;
    const auto& parts = s.frame->parts;
    Vulkan::BufferCreateInfo bi = {};
    bi.domain = xsgmem::StreamDomain(*g_dev);
    bi.size = std::max<size_t>(parts.size(), 1) * sizeof(Lit);
    bi.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
    const auto buffer = g_dev->create_buffer(bi);
    auto* const lit = buffer ? static_cast<Lit*>(g_dev->map_host_buffer(*buffer, Vulkan::MEMORY_ACCESS_WRITE_BIT)) : nullptr;
    if (!lit) return;
    for (size_t i = 0; i < parts.size(); ++i) lit[i] = {}, lit[i].to[0][3] = -1;
    bool any = false;
    uint32_t last = ~0u;
    for (uint32_t i = 0; i < s.built->draws.size(); ++i) {
        const Draw& d = s.built->draws[i];
        const GpuDraw& g = s.built->gpu[i];
        if (d.part == last || !d.screen || d.strip || uint8_t(d.cls) > uint8_t(Class::kCover) || g.side[1] < 0) continue;
        last = d.part;
        const uint32_t whose = (*set.whose)[d.part];
        const Mesh* const m = MeshOf(parts[d.part].p.mesh);
        if (!whose || whose >> 16 || !m || d.look.surface.kind || (g.at[2] & 15) >= 4) continue;       /* (a vehicle, a crate; a mod's kinds have a light of their own, eg_kind.h) */
        Lit& o = lit[d.part];
        Lit made = {};
        if (!LightsOf(parts[d.part].p, &s.built->quads[size_t(g.side[1]) * 4], g.at[3] >= 0 ? &s.built->quads[size_t(g.at[3]) * 4] : nullptr, &made)) continue;
        o = made;
        o.to[0][3] = float(whose - 1), o.to[1][3] = float(m->stuff);
        any = true;
    }
    g_dev->unmap_host_buffer(*buffer, Vulkan::MEMORY_ACCESS_WRITE_BIT);
    if (!any) return;
    auto copy = picture::Take(s.w, s.h, s.color->get_format());
    if (!copy) return;                      // (no room on the card: as the game lit them)
    set.gpu.how[0] = float(g_light) * 0.01f, set.gpu.how[1] = float(g_shine) * 0.01f;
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
    cmd.set_program(g_program);
    std::memcpy(cmd.allocate_constant_data(0, 0, sizeof set.gpu), &set.gpu, sizeof set.gpu);
    cmd.set_storage_buffer(0, 1, *buffer);
    const auto Near = Vulkan::StockSampler::NearestClamp;
    const Vulkan::ImageHandle* const read[] = {&s.sides->depth, &s.sides->normal, &s.sides->object, &s.sides->share, &s.sides->base, set.upper, set.ground, &copy};
    for (unsigned i = 0; i < 8; ++i) cmd.set_texture(0, 2 + i, (*read[i])->get_view(), Near);
    cmd.draw(3);
    cmd.end_render_pass();
    wait();
    picture::Give(std::move(copy));
}

}  // namespace eg
