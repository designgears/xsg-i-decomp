#include "eg_upload.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <mutex>
#include <vector>

#include "eg_ahead.h"
#include "../menu/cfg.h"

namespace eg::upload {
namespace {

using Clock = std::chrono::steady_clock;

struct Item {
    Vulkan::ImageHandle image;
    Vulkan::BufferHandle from;
    Util::SmallVector<VkBufferImageCopy, 32> blits;
    VkImageLayout layout;               // the one it is drawn in
};

/* Held from taking the batch until it is submitted: who flushes after another has begun waits until the images are on their way */
std::mutex& g_lock = *new std::mutex;
std::vector<Item>& g_items = *new std::vector<Item>;
std::atomic<bool> g_any{false};
Vulkan::Device* g_dev;
Clock::time_point g_first;
VkDeviceSize g_bytes;

constexpr size_t kItems = 32;
constexpr VkDeviceSize kBytes = 16u << 20;
constexpr auto kAge = std::chrono::milliseconds(2);

}  // namespace

Vulkan::ImageHandle Image(Vulkan::Device& dev, const Vulkan::ImageCreateInfo& info, const Vulkan::ImageInitialData* data) {
    /* [debug] engine_fail = N: every Nth comes back empty, as when the card's memory is full (tests) */
    static const unsigned fail = [] { const char* v = xsgcfg::CStr("debug.engine_fail"); return v && *v ? unsigned(std::max(0, std::atoi(v))) : 0u; }();
    static std::atomic<unsigned> made{0};
    if (fail && ++made % fail == 0) return {};
    if (!ahead::Here() || (info.misc & Vulkan::IMAGE_MISC_GENERATE_MIPS_BIT) || info.domain != Vulkan::ImageDomain::Physical ||
        info.initial_layout == VK_IMAGE_LAYOUT_UNDEFINED)
        return dev.create_image(info, data);
    auto staging = dev.create_image_staging_buffer(info, data);
    if (staging.blits.empty()) return dev.create_image(info, data);
    Item item{{}, std::move(staging.buffer), std::move(staging.blits), info.initial_layout};
    if (!item.from) {           // (one level: Granite only points at the data)
        Vulkan::BufferCreateInfo bi = {};
        bi.domain = Vulkan::BufferDomain::Host;
        bi.size = staging.host.size;
        bi.usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
        item.from = dev.create_buffer(bi, staging.host.data);
    }
    auto ci = info;             // made without a command buffer: the batch lays it out
    ci.initial_layout = VK_IMAGE_LAYOUT_UNDEFINED;
    ci.usage |= VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    item.image = dev.create_image(ci);
    if (!item.image || !item.from) return dev.create_image(info, data);
    auto image = item.image;
    const VkDeviceSize size = item.from->get_create_info().size;
    std::lock_guard<std::mutex> l(g_lock);
    if (g_items.empty()) g_first = Clock::now(), g_bytes = 0;
    g_dev = &dev, g_bytes += size;
    g_items.push_back(std::move(item));
    g_any.store(true, std::memory_order_release);
    return image;
}

void Flush() {
    if (!g_any.load(std::memory_order_acquire)) return;
    std::lock_guard<std::mutex> l(g_lock);
    if (g_items.empty()) return;
    auto cmd = g_dev->request_command_buffer();
    std::vector<VkImageMemoryBarrier2> b(g_items.size(), {VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2});
    for (size_t i = 0; i < g_items.size(); ++i) {
        const Vulkan::Image& image = *g_items[i].image;
        b[i].image = image.get_image();
        b[i].subresourceRange = {Vulkan::format_to_aspect_mask(image.get_format()), 0, image.get_create_info().levels, 0,
                                 image.get_create_info().layers};
        b[i].srcQueueFamilyIndex = b[i].dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        b[i].oldLayout = VK_IMAGE_LAYOUT_UNDEFINED, b[i].newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
        b[i].dstStageMask = VK_PIPELINE_STAGE_2_COPY_BIT, b[i].dstAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
    }
    cmd->image_barriers(uint32_t(b.size()), b.data());
    for (const Item& it : g_items) cmd->copy_buffer_to_image(*it.image, *it.from, unsigned(it.blits.size()), it.blits.data());
    for (size_t i = 0; i < g_items.size(); ++i) {
        b[i].oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, b[i].newLayout = g_items[i].layout;
        b[i].srcStageMask = VK_PIPELINE_STAGE_2_COPY_BIT, b[i].srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
        b[i].dstStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, b[i].dstAccessMask = VK_ACCESS_2_MEMORY_READ_BIT;
    }
    cmd->image_barriers(uint32_t(b.size()), b.data());
    g_dev->submit(cmd);
    g_items.clear();            // (Granite keeps the staging buffers until the card is past this frame)
    g_any.store(false, std::memory_order_release);
}

bool Due() {
    if (!g_any.load(std::memory_order_acquire)) return false;
    std::lock_guard<std::mutex> l(g_lock);
    return g_items.size() >= kItems || g_bytes >= kBytes || Clock::now() - g_first >= kAge;
}

}  // namespace eg::upload
