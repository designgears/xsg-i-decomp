/* Where streamed buffers go (stream_domain.h). */
#include "stream_domain.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>

#include "device.hpp"
#include "menu/cfg.h"

namespace xsgmem {

Vulkan::BufferDomain StreamDomain(const Vulkan::Device& dev, bool prefer_device) {
    static int bar = -1;   // 1: a large host-visible VRAM heap
    if (bar < 0) {
        const VkPhysicalDeviceMemoryProperties& mp = dev.get_memory_properties();
        VkDeviceSize best = 0;
        for (uint32_t i = 0; i < mp.memoryTypeCount; ++i) {
            const VkMemoryPropertyFlags f = mp.memoryTypes[i].propertyFlags;
            if ((f & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT) && (f & VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT))
                best = std::max(best, mp.memoryHeaps[mp.memoryTypes[i].heapIndex].size);
        }
        bar = best > (1ull << 30) ? 1 : 0;
        if (const char* s = xsgcfg::CStr("debug.rebar"); s && *s) bar = std::atoi(s) != 0;
        std::fprintf(stderr, "[native] host-visible VRAM heap %llu MiB: streamed buffers in %s\n", (unsigned long long)(best >> 20),
                     bar ? "VRAM (Resizable BAR)" : "host memory (no Resizable BAR)");
    }
    if (!bar) return Vulkan::BufferDomain::Host;
    return prefer_device ? Vulkan::BufferDomain::LinkedDeviceHostPreferDevice : Vulkan::BufferDomain::LinkedDeviceHost;
}

}  // namespace xsgmem
