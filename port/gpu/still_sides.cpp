/* A picture that is its 4:3 middle alone (still_sides.h). */
#include "still_sides.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace xsgstill {
namespace {

Vulkan::ImageHandle Image(Vulkan::Device& dev, Vulkan::CommandBuffer& cmd, int w, int h) {
    auto ci = Vulkan::ImageCreateInfo::immutable_2d_image(uint32_t(w), uint32_t(h), VK_FORMAT_R8G8B8A8_UNORM);
    ci.usage = VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    ci.initial_layout = VK_IMAGE_LAYOUT_UNDEFINED;
    ci.layout = Vulkan::ImageLayout::General;
    auto img = dev.create_image(ci);
    cmd.image_barrier(*img, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_2_NONE, 0,
                      VK_PIPELINE_STAGE_2_BLIT_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT);
    return img;
}
void Blit(Vulkan::CommandBuffer& cmd, const Vulkan::Image& to, int x, int y, int w, int h, const Vulkan::Image& from, int sx, int sy,
          int sw, int sh) {
    cmd.blit_image(to, from, {x, y, 0}, {w, h, 1}, {sx, sy, 0}, {sw, sh, 1}, 0, 0, 0, 0, 1, VK_FILTER_LINEAR);
    cmd.barrier(VK_PIPELINE_STAGE_2_BLIT_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_BLIT_BIT | VK_PIPELINE_STAGE_2_COPY_BIT,
                VK_ACCESS_2_TRANSFER_READ_BIT | VK_ACCESS_2_TRANSFER_WRITE_BIT);
}
/* src's rectangle at w x h, by halvings first (one linear blit from far larger skips most pixels) */
Vulkan::ImageHandle Small(Vulkan::Device& dev, Vulkan::CommandBuffer& cmd, const Vulkan::Image& src, int sx, int sy, int sw, int sh,
                          int w, int h, std::vector<Vulkan::ImageHandle>& chain) {
    const Vulkan::Image* from = &src;
    while (sw >= 2 * w && sh >= 2 * h) {
        chain.push_back(Image(dev, cmd, sw / 2, sh / 2));
        Blit(cmd, *chain.back(), 0, 0, sw / 2, sh / 2, *from, sx, sy, sw, sh);
        from = chain.back().get(), sx = sy = 0, sw /= 2, sh /= 2;
    }
    auto img = Image(dev, cmd, w, h);
    Blit(cmd, *img, 0, 0, w, h, *from, sx, sy, sw, sh);
    return img;
}

}  // namespace

bool BareSides(Vulkan::Device& dev, const Vulkan::Image& src, int sx, int sy, int sw, int sh, int mid) {
    const int side = (sw - mid) / 2, w = side / 4, h = sh / 4;
    if (w < 1 || h < 1) return false;
    auto cmd = dev.request_command_buffer();
    auto img = Image(dev, *cmd, 2 * w, h);       // a quarter of each side's pixels each way, each the mean of 2 x 2
    Blit(*cmd, *img, 0, 0, w, h, src, sx, sy, side, sh);
    Blit(*cmd, *img, w, 0, w, h, src, sx + sw - side, sy, side, sh);
    Vulkan::BufferCreateInfo bi = {};
    bi.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT;
    bi.domain = Vulkan::BufferDomain::CachedHost;
    bi.size = VkDeviceSize(2 * w) * h * 4;
    auto buf = dev.create_buffer(bi);
    cmd->copy_image_to_buffer(*buf, *img, 0, {}, {uint32_t(2 * w), uint32_t(h), 1}, 0, 0, {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1});
    cmd->barrier(VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_HOST_BIT, VK_ACCESS_HOST_READ_BIT);
    Vulkan::Fence fence;
    dev.submit(cmd, &fence);
    fence->wait();
    const auto* px = static_cast<const uint8_t*>(dev.map_host_buffer(*buf, Vulkan::MEMORY_ACCESS_READ_BIT));
    bool bare = true;
    for (size_t k = 0; bare && k < size_t(2 * w) * h; ++k)
        bare = std::max({px[k * 4], px[k * 4 + 1], px[k * 4 + 2]}) <= 6;      // (a little over black: what the filters leave of it)
    dev.unmap_host_buffer(*buf, Vulkan::MEMORY_ACCESS_READ_BIT);
    return bare;
}

Vulkan::ImageHandle Thumb(Vulkan::Device& dev, Vulkan::CommandBuffer& cmd, const Vulkan::Image& src, int sx, int sy, int sw, int sh,
                          int w, int h, int dw, int mid_dw, std::vector<Vulkan::ImageHandle>& chain) {
    // the display as it covers the thumbnail, and its 4:3 middle in that
    const double k = std::max(1.0, double(w) / dw), m = mid_dw * k, dh = h * k;
    const int x0 = std::max(0, int(std::lround((w - m) / 2))), mw = std::min(w, int(std::lround(m)));
    const int kw = m > w ? std::max(1, int(std::lround(sw * w / m))) : sw, kh = std::max(1, int(std::lround(sh * h / dh)));
    auto out = Image(dev, cmd, w, h);
    if (mw < w) {
        auto blur = Small(dev, cmd, src, sx, sy, sw, sh, 16, 12, chain);
        chain.push_back(blur);
        Blit(cmd, *out, 0, 0, w, h, *blur, 0, 0, 16, 12);
    }
    auto mid = Small(dev, cmd, src, sx + (sw - kw) / 2, sy + (sh - kh) / 2, kw, kh, mw, h, chain);
    chain.push_back(mid);
    Blit(cmd, *out, x0, 0, mw, h, *mid, 0, 0, mw, h);
    return out;
}

}  // namespace xsgstill
