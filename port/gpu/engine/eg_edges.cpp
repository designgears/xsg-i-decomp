#include "eg_edges.h"

#include <cmath>
#include <cstdio>
#include <deque>

#include "../menu/cfg.h"
#include "eg_warm.h"

namespace eg::edges {
namespace {

const uint32_t kRuns[] = {
#include "eg_edges.comp.inc"
};
const uint32_t kVert[] = {
#include "eg_light.vert.inc"
};
const uint32_t kFrag[] = {
#include "eg_edges.frag.inc"
};

Vulkan::Device* g_dev;
Vulkan::Program *g_runs, *g_lay;

/* [debug] gpu_prof: what it costs on the card, a line every 120 pictures */
bool g_prof;
std::deque<std::pair<Vulkan::QueryPoolHandle, Vulkan::QueryPoolHandle>> g_took;
struct { double ms = 0; uint32_t n = 0; } g_log;
void Poll() {
    const double ms = double(g_dev->get_gpu_properties().limits.timestampPeriod) * 1e-6;
    const uint32_t bits = g_dev->get_queue_info().timestamp_valid_bits;
    const uint64_t mask = bits >= 64 ? ~uint64_t(0) : (uint64_t(1) << bits) - 1;
    for (; !g_took.empty() && g_took.front().second->is_signalled(); g_took.pop_front())
        g_log.ms += double((g_took.front().second->get_timestamp_ticks() - g_took.front().first->get_timestamp_ticks()) & mask) * ms, g_log.n++;
    if (g_log.n < 120) return;
    std::fprintf(stderr, "[prof] edges: %.3f ms on the card a picture (%u pictures)\n", g_log.ms / g_log.n, g_log.n);
    g_log = {};
}

}  // namespace

void Init(Vulkan::Device& dev) {
    g_dev = &dev;
    Vulkan::ResourceLayout cl, vl, fl;
    cl.sets[0].sampled_image_mask = 3;
    cl.sets[0].storage_buffer_mask = fl.sets[0].storage_buffer_mask = 4 | 8;
    for (int i = 0; i < 4; ++i) cl.sets[0].meta[i].array_size = fl.sets[0].meta[i].array_size = 1;
    cl.push_constant_size = fl.push_constant_size = 32;
    fl.output_mask = 1;
    g_runs = dev.request_program(dev.request_shader(kRuns, sizeof kRuns, &cl));
    g_lay = dev.request_program(dev.request_shader(kVert, sizeof kVert, &vl), dev.request_shader(kFrag, sizeof kFrag, &fl));
    warm::Name(g_runs, "eg.edges_runs"), warm::Name(g_lay, "eg.edges");
    g_prof = xsgcfg::CStr("debug.gpu_prof") != nullptr;
}

bool Wanted(const Frame& f, float wide, bool sides) {
    static uint32_t version = ~0u;
    static bool off;                        // [debug] engine_edges = 0: as before it, to compare
    if (version != xsgcfg::Version()) version = xsgcfg::Version(), off = xsgcfg::Get("debug.engine_edges") == "0";
    return (f.field == 2 || (f.field && sides)) && wide > 513.0f && !off;
}

uint32_t Beside(uint32_t w, float wide) { return uint32_t(std::lround(float(w) * (1.0f - 512.0f / wide) * 0.5f)); }

void Lay(Vulkan::CommandBuffer& cmd, const SceneState& s) {
    if (!s.sides || !s.color) return;
    const uint32_t m = s.sides->margin, w = s.w, h = s.h;
    if (s.color->get_width() != w || s.color->get_height() != h || s.sides->depth->get_width() != w + 2 * m) return;
    const uint32_t beside = Beside(w, s.wide);
    if (beside < 2) return;
    Vulkan::BufferCreateInfo bi = {};
    bi.domain = Vulkan::BufferDomain::Device;
    bi.size = VkDeviceSize(h) * 8;
    bi.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
    const auto runs = g_dev->create_buffer(bi);
    bi.size = VkDeviceSize((h + 31) / 32) * 8;
    bi.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT;
    const auto most = g_dev->create_buffer(bi);
    if (!runs || !most) return;
    /* The fade is as wide as a 30th of the height: the same in the picture at any size */
    const struct { int32_t a[4]; float b[4]; } push = {{int32_t(m), int32_t(beside), int32_t(w), int32_t(h)}, {float(h) / 30.0f, 0, 0, 0}};
    if (g_prof) Poll();
    const Vulkan::QueryPoolHandle began = g_prof ? cmd.write_timestamp(VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT) : Vulkan::QueryPoolHandle{};
    cmd.fill_buffer(*most, 0);
    cmd.barrier(VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_WRITE_BIT, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT);
    cmd.set_program(g_runs);
    cmd.set_texture(0, 0, s.sides->depth->get_view(), Vulkan::StockSampler::NearestClamp);
    cmd.set_texture(0, 1, s.sides->base->get_view(), Vulkan::StockSampler::NearestClamp);
    cmd.set_storage_buffer(0, 2, *runs);
    cmd.set_storage_buffer(0, 3, *most);
    cmd.push_constants(&push, 0, sizeof push);
    cmd.dispatch(h, 1, 1);
    cmd.barrier(VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_WRITE_BIT, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT);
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
    cmd.set_blend_factors(VK_BLEND_FACTOR_ZERO, VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA);
    cmd.set_blend_op(VK_BLEND_OP_ADD);
    cmd.set_color_write_mask(7);            // (the alpha is the game's)
    cmd.set_program(g_lay);
    cmd.set_storage_buffer(0, 2, *runs);
    cmd.set_storage_buffer(0, 3, *most);
    cmd.push_constants(&push, 0, sizeof push);
    for (const int32_t x : {0, int32_t(w - beside)}) cmd.set_scissor({{x, 0}, {beside, h}}), cmd.draw(3);
    cmd.end_render_pass();
    if (began) g_took.emplace_back(began, cmd.write_timestamp(VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT));
    cmd.barrier(VK_PIPELINE_STAGE_2_ALL_GRAPHICS_BIT, VK_ACCESS_2_MEMORY_WRITE_BIT, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT);
}

}  // namespace eg::edges
