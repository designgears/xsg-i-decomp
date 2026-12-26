/* Glow: see eg_glow.h. */
#include "eg_glow.h"

#include <algorithm>
#include <cstdio>
#include <deque>

#include "../menu/cfg.h"
#include "eg_picture.h"
#include "eg_room.h"
#include "eg_warm.h"

namespace eg::glow {
namespace {

const uint32_t kBright[] = {
#include "eg_glow_bright.comp.inc"
};
const uint32_t kDown[] = {
#include "eg_glow_down.comp.inc"
};
const uint32_t kUp[] = {
#include "eg_glow_up.comp.inc"
};
const uint32_t kLay[] = {
#include "eg_glow_lay.comp.inc"
};

constexpr int kLevels = 5;              /* half the picture down to a 32nd: as wide as a lamp's halo, not a haze over the room */
constexpr float kAll = 1 + 0.8f + 0.64f + 0.512f + 0.4096f;      /* what the levels add up to (eg_glow.comp UP) */

Vulkan::Device* g_dev;
Vulkan::Program *g_bright, *g_down, *g_up, *g_lay;
float g_strength;                       /* renderer.glow, 0 to 1 */

struct Push { int32_t size[2], from[2], margin; float strength; };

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
    std::fprintf(stderr, "[prof] glow: %.3f ms on the card a picture (%u pictures)\n", g_log.ms / g_log.n, g_log.n);
    g_log = {};
}

void Barrier(Vulkan::CommandBuffer& cmd) {
    cmd.barrier(VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_WRITE_BIT, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,
                VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT);
}

}  // namespace

void Init(Vulkan::Device& dev) {
    g_dev = &dev;
    g_prof = xsgcfg::CStr("debug.gpu_prof") != nullptr;
    Vulkan::ResourceLayout l;
    l.sets[0].sampled_image_mask = 1 | 2 | 8;
    l.sets[0].storage_image_mask = 4;
    for (int i = 0; i < 4; ++i) l.sets[0].meta[i].array_size = 1;
    l.push_constant_size = sizeof(Push);
    g_bright = dev.request_program(dev.request_shader(kBright, sizeof kBright, &l));
    l.sets[0].sampled_image_mask = 1 | 2;
    g_up = dev.request_program(dev.request_shader(kUp, sizeof kUp, &l));
    l.sets[0].sampled_image_mask = 1;
    g_down = dev.request_program(dev.request_shader(kDown, sizeof kDown, &l));
    g_lay = dev.request_program(dev.request_shader(kLay, sizeof kLay, &l));
    warm::Name(g_bright, "eg.glow_bright"), warm::Name(g_down, "eg.glow_down"), warm::Name(g_up, "eg.glow_up"), warm::Name(g_lay, "eg.glow_lay");
}

bool Wanted() {
    static uint32_t version = ~0u;
    if (version != xsgcfg::Version()) {
        version = xsgcfg::Version();
        g_strength = float(std::clamp(xsgcfg::GetInt("renderer.glow"), 0, 100)) * 0.01f;
        WantSides(128, g_strength > 0);
    }
    return g_strength > 0;
}

void Lay(Vulkan::CommandBuffer& cmd, const Vulkan::Image& img, const Sides& sides, uint32_t sw, uint32_t sh) {
    if (g_strength <= 0) return;
    if (g_prof) Poll();
    Vulkan::QueryPoolHandle from;
    if (g_prof) from = cmd.write_timestamp(VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT);
    Vulkan::ImageHandle down[kLevels], up[kLevels];
    uint32_t w = img.get_width(), h = img.get_height();
    int n = 0;
    for (; n < kLevels && w > 1 && h > 1; ++n) {
        w = (w + 1) / 2, h = (h + 1) / 2;
        down[n] = picture::Take(w, h, VK_FORMAT_R16G16B16A16_SFLOAT);
        if (n + 1 < kLevels) up[n] = picture::Take(w, h, VK_FORMAT_R16G16B16A16_SFLOAT);
        if (!down[n] || (n + 1 < kLevels && !up[n])) {          // (no room on the card: no glow in this picture)
            for (int k = 0; k <= n; ++k) picture::Give(std::move(down[k])), picture::Give(std::move(up[k]));
            return;
        }
    }
    auto run = [&](Vulkan::Program* prog, const Vulkan::Image& to, const Vulkan::Image& src, const Vulkan::Image* second, Push pc) {
        Barrier(cmd);
        cmd.set_program(prog);
        cmd.set_texture(0, 0, src.get_view(), prog == g_bright ? Vulkan::StockSampler::NearestClamp : Vulkan::StockSampler::LinearClamp);
        if (second) cmd.set_texture(0, 1, second->get_view(), prog == g_bright ? Vulkan::StockSampler::NearestClamp : Vulkan::StockSampler::LinearClamp);
        if (prog == g_bright) cmd.set_texture(0, 3, sides.depth->get_view(), Vulkan::StockSampler::NearestClamp);
        cmd.set_storage_texture(0, 2, to.get_view());
        pc.size[0] = int32_t(to.get_width()), pc.size[1] = int32_t(to.get_height());
        cmd.push_constants(&pc, 0, sizeof pc);
        cmd.dispatch((to.get_width() + 7) / 8, (to.get_height() + 7) / 8, 1);
    };
    run(g_bright, *down[0], img, sides.base.get(), {{}, {int32_t(sw), int32_t(sh)}, int32_t(sides.margin), 0});
    for (int i = 1; i < n; ++i) run(g_down, *down[i], *down[i - 1], nullptr, {{}, {int32_t(down[i - 1]->get_width()), int32_t(down[i - 1]->get_height())}, 0, 0});
    /* back up: the smallest is its own; each above it is its level and the one below */
    const Vulkan::Image* below = n ? down[n - 1].get() : nullptr;
    for (int i = n - 2; i >= 0; --i) run(g_up, *up[i], *down[i], below, {}), below = up[i].get();
    if (below) run(g_lay, img, *below, nullptr, {{}, {}, 0, g_strength * 0.6f / kAll});
    Barrier(cmd);
    for (int i = 0; i < n; ++i) picture::Give(std::move(down[i])), picture::Give(std::move(up[i]));
    if (g_prof) g_took.emplace_back(std::move(from), cmd.write_timestamp(VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT));
}

}  // namespace eg::glow
