#include "eg_mouse.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <deque>

#include "../stream_domain.h"
#include "../ui/pointer.h"
#include "eg_warm.h"

namespace eg::mouse {
namespace {

const uint32_t kOutline[] = {
#include "eg_outline.comp.inc"
};
const uint32_t kOutlineHdr[] = {
#include "eg_outline_hdr.comp.inc"
};

Vulkan::Device* g_dev;
Vulkan::Program *g_prog, *g_prog_hdr;
struct Pointed { int sel, hov, x, y; uint32_t allowed[8]; bool on, any; } g_at;

/* What lies under the pointer comes back some pictures later: the number of a part, of the frame it was drawn with */
struct Read { Vulkan::BufferHandle buf; Vulkan::Fence fence; std::vector<uint32_t> slots; };
std::deque<Read> g_reads;
std::vector<Vulkan::BufferHandle> g_pool;
bool g_reading;

}  // namespace

void Init(Vulkan::Device& dev) {
    g_dev = &dev;
    Vulkan::ResourceLayout l;
    l.sets[0].sampled_image_mask = 1;
    l.sets[0].storage_image_mask = 2;
    l.sets[0].storage_buffer_mask = 4;
    for (int i = 0; i < 3; ++i) l.sets[0].meta[i].array_size = 1;
    l.push_constant_size = 96;
    g_prog = dev.request_program(dev.request_shader(kOutline, sizeof kOutline, &l));
    g_prog_hdr = dev.request_program(dev.request_shader(kOutlineHdr, sizeof kOutlineHdr, &l));
    warm::Name(g_prog, "eg.outline"), warm::Name(g_prog_hdr, "eg.outline_hdr");
}

void Ask() {
    g_at = {};
    xsgui::PointerOutlineIds(&g_at.sel, &g_at.hov);
    xsgui::PointerHoverable(g_at.allowed);
    for (const uint32_t w : g_at.allowed) g_at.any |= w != 0;
    g_at.on = xsgui::PointerGame(&g_at.x, &g_at.y);
    WantSides(4, g_at.sel || g_at.hov || (g_at.on && g_at.any));
}

void Draw(Vulkan::CommandBuffer& cmd, const Frame& f, const Sides* sides, const Vulkan::Image& out, float wide) {
    /* what was asked for earlier and has come */
    while (!g_reads.empty() && g_reads.front().fence && g_reads.front().fence->wait_timeout(0)) {
        Read& r = g_reads.front();
        if (const auto* const v = static_cast<const uint16_t*>(g_dev->map_host_buffer(*r.buf, Vulkan::MEMORY_ACCESS_READ_BIT)))
            xsgui::PointerSetPick(*v && *v <= r.slots.size() ? int(r.slots[*v - 1u]) : 0);
        g_dev->unmap_host_buffer(*r.buf, Vulkan::MEMORY_ACCESS_READ_BIT);
        g_pool.push_back(std::move(r.buf));
        g_reads.pop_front();
    }
    g_reading = false;
    if (!sides || !(g_at.sel || g_at.hov || (g_at.on && g_at.any))) return;
    const float k = float(out.get_width()) / wide, kh = float(out.get_height()) / 448.0f;
    const int32_t x = int32_t((float(g_at.x) + (wide - 512.0f) / 2.0f + 0.5f) * k), y = int32_t((float(g_at.y) + 0.5f) * kh);
    const bool on = g_at.on && x >= 0 && y >= 0 && x < int32_t(out.get_width()) && y < int32_t(out.get_height());
    std::vector<uint32_t> slots;
    for (const Part& p : f.parts) slots.push_back(p.p.slot);
    if (slots.empty()) return;

    Vulkan::BufferCreateInfo bi = {};
    bi.domain = xsgmem::StreamDomain(*g_dev, true);
    bi.size = std::max<VkDeviceSize>(slots.size() * 4, 16);
    bi.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
    auto table = g_dev->create_buffer(bi);
    void* const to = table ? g_dev->map_host_buffer(*table, Vulkan::MEMORY_ACCESS_WRITE_BIT) : nullptr;
    if (!to) return;
    std::memcpy(to, slots.data(), slots.size() * 4);
    g_dev->unmap_host_buffer(*table, Vulkan::MEMORY_ACCESS_WRITE_BIT);

    /* The menu's colours: gold for what is selected, cyan for what is hovered */
    struct { int32_t a[4]; float cs[4], ch[4]; int32_t ptr[4]; uint32_t allowed[8]; } push = {
        {g_at.sel, g_at.hov, std::max(2, int32_t(std::ceil(kh))), int32_t(slots.size())}, {0.957f, 0.769f, 0.384f, 0.90f}, {0.463f, 0.839f, 1.0f, 0.85f}, {on ? x : -1, on ? y : -1, int32_t(sides->margin), 0}, {}};
    std::memcpy(push.allowed, g_at.allowed, sizeof push.allowed);
    cmd.barrier(VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_WRITE_BIT, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT);
    cmd.set_program(out.get_format() == VK_FORMAT_R8G8B8A8_UNORM ? g_prog : g_prog_hdr);
    cmd.set_texture(0, 0, sides->object->get_view(), Vulkan::StockSampler::NearestClamp);
    cmd.set_storage_texture(0, 1, out.get_view());
    cmd.set_storage_buffer(0, 2, *table);
    cmd.push_constants(&push, 0, sizeof push);
    cmd.dispatch((out.get_width() + 7) / 8, (out.get_height() + 7) / 8, 1);
    cmd.barrier(VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_MEMORY_WRITE_BIT, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT);
    if (!on || g_reads.size() >= 8) return;

    Read r;
    if (!g_pool.empty()) {
        r.buf = std::move(g_pool.back());
        g_pool.pop_back();
    } else {
        Vulkan::BufferCreateInfo ri = {};
        ri.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT;
        ri.domain = Vulkan::BufferDomain::CachedHost;
        ri.size = 4;
        r.buf = g_dev->create_buffer(ri);
    }
    const Vulkan::Image& from = *sides->object;
    const int32_t m = int32_t(sides->margin);
    const VkOffset3D at = {std::min(int32_t(float(x) * float(int32_t(from.get_width()) - 2 * m) / float(out.get_width())), int32_t(from.get_width()) - 2 * m - 1) + m,
                           std::min(int32_t(float(y) * float(int32_t(from.get_height()) - 2 * m) / float(out.get_height())), int32_t(from.get_height()) - 2 * m - 1) + m, 0};
    cmd.copy_image_to_buffer(*r.buf, from, 0, at, {1, 1, 1}, 0, 0, {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1});
    cmd.barrier(VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_HOST_BIT, VK_ACCESS_2_HOST_READ_BIT);
    r.slots = std::move(slots);
    g_reads.push_back(std::move(r));
    g_reading = true;
}

void Submit(Vulkan::CommandBufferHandle& cmd) {
    if (g_reading) g_dev->submit(cmd, &g_reads.back().fence);
    else g_dev->submit(cmd);
    g_reading = false;
}

}  // namespace eg::mouse
