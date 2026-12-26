/* What the new engine needs of the graphics card.  See eg_card.h. */
#include "eg_card.h"

#include <algorithm>
#include <cstdio>
#include <string>

#include "../menu/cfg.h"
#include "xsg_lang.h"

namespace eg::card {
namespace {

std::string g_why;       // what it lacks (the formats' names, English), or empty
bool g_stopped;          // Stopped(): the engine crashed at the start
bool g_basic;
uint32_t g_most = 4096;
Vulkan::Device* g_dev;

/* The formats the engine draws into or reads in a way the Vulkan specification does not promise on every card (the rest it does
   promise).  A card without one gets a message and the PS2 graphics chip's look instead of a crash. */
struct Need { VkFormat format; VkFormatFeatureFlags2 features; const char* name; };
const Need kNeeds[] = {
    {VK_FORMAT_R16G16_SNORM, VK_FORMAT_FEATURE_2_COLOR_ATTACHMENT_BIT, "R16G16_SNORM targets (the surfaces' directions)"},
    {VK_FORMAT_R8G8B8A8_SNORM, VK_FORMAT_FEATURE_2_COLOR_ATTACHMENT_BIT | VK_FORMAT_FEATURE_2_STORAGE_IMAGE_BIT, "R8G8B8A8_SNORM targets (ambient occlusion)"},
    {VK_FORMAT_D32_SFLOAT_S8_UINT, VK_FORMAT_FEATURE_2_DEPTH_STENCIL_ATTACHMENT_BIT, "D32_SFLOAT_S8_UINT depth (the scene)"},
    {VK_FORMAT_D32_SFLOAT, VK_FORMAT_FEATURE_2_DEPTH_STENCIL_ATTACHMENT_BIT | VK_FORMAT_FEATURE_2_SAMPLED_IMAGE_BIT, "D32_SFLOAT depth to read back (shadows, occlusion)"},
};

}  // namespace

void Check(Vulkan::Device& dev) {
    g_dev = &dev;
    const VkPhysicalDeviceProperties& p = dev.get_gpu_properties();
    g_most = p.limits.maxImageDimension2D;
    for (const Need& n : kNeeds)
        if (!dev.image_format_is_supported(n.format, n.features)) g_why += g_why.empty() ? n.name : std::string(", ") + n.name;
    if (p.limits.maxColorAttachments < 5) g_why += std::string(g_why.empty() ? "" : ", ") + "five targets at once";
    if (!g_why.empty()) std::fprintf(stderr, "[engine] This graphics card cannot draw %s. The PS2 graphics chip draws the game instead.\n", g_why.c_str());

    /* The optional ones: each has a way without it, so a card that lacks one still runs.  card_basic takes them away here, after
       the device was made (taking a feature away from what is enabled is always allowed). */
    auto& f = const_cast<Vulkan::DeviceFeatures&>(dev.get_device_features());
    /* blend: only blending set while drawing, as the Mac's drivers lack it, to record the pipelines such a card meets (eg_warm.cpp) */
    const bool blend = xsgcfg::Get("debug.card_basic") == "blend";
    g_basic = !blend && xsgcfg::GetBool("debug.card_basic");
    if (blend) f.xsg_dynamic3_features.extendedDynamicState3ColorBlendEnable = VK_FALSE;
    if (g_basic) {
        f.xsg_dynamic3_features.extendedDynamicState3ColorBlendEnable = VK_FALSE;
        f.enabled_features.textureCompressionBC = VK_FALSE;
        f.enabled_features.samplerAnisotropy = VK_FALSE;
        f.enabled_features.dualSrcBlend = VK_FALSE;
        f.vk14_features.hostImageCopy = VK_FALSE;
    }
    const auto& d3 = f.xsg_dynamic3_features;
    /* which driver runs it, named by the driver (Vulkan 1.2's properties; an older one gives only its number) */
    const VkPhysicalDeviceVulkan12Properties& v12 = f.vk12_props;
    const std::string driver = *v12.driverName ? std::string(v12.driverName) + (*v12.driverInfo ? std::string(" ") + v12.driverInfo : "")
                                               : "number " + std::to_string(int(f.driver_id));
    std::fprintf(stderr, "[engine] driver: %s\n", driver.c_str());
    std::fprintf(stderr, "[engine] card: %s, Vulkan %u.%u, images up to %u; blending set while drawing %s, BC textures %s, anisotropic filtering %s, "
                 "copies from the CPU %s, dual-source blending %s%s\n", p.deviceName, VK_API_VERSION_MAJOR(p.apiVersion), VK_API_VERSION_MINOR(p.apiVersion), g_most,
                 d3.extendedDynamicState3ColorBlendEnable && d3.extendedDynamicState3ColorBlendEquation && d3.extendedDynamicState3ColorWriteMask
                     ? "yes" : "no (a pipeline for each mix)",
                 f.enabled_features.textureCompressionBC ? "yes" : "no (enhanced textures stay uncompressed)",
                 f.enabled_features.samplerAnisotropy ? "yes" : "no", f.vk14_features.hostImageCopy ? "yes" : "no",
                 f.enabled_features.dualSrcBlend ? "yes" : "no (some prims are two draws)",
                 g_basic ? " (debug.card_basic: the optional features are off, 16 bit targets too)"
                         : blend ? " (debug.card_basic = blend: blending set while drawing is off)" : "");
}

/* Measured in the square (cf2560, ENGINE.md "Presets"): a card of its own draws Ultra in 0.7 ms at 1920 x 1080 (RTX 5090), and one with less
   than 4 GB is too small for it; on a chip that shares the processor's memory Ultra took three times Standard (Raphael, 2 CUs, 25 ms at
   1280 x 800), so there Standard, which resolution = auto holds near 60 pictures a second. */
const char* Look() {
    if (!g_dev || Why() || g_basic || g_dev->get_gpu_properties().deviceType != VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU) return "pc";
    const VkPhysicalDeviceMemoryProperties& mem = g_dev->get_memory_properties();
    VkDeviceSize own = 0;
    for (uint32_t i = 0; i < mem.memoryHeapCount; ++i)
        if (mem.memoryHeaps[i].flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT) own = std::max(own, mem.memoryHeaps[i].size);
    return own >= (VkDeviceSize(4) << 30) - (VkDeviceSize(256) << 20) ? "ultra" : "pc";     // (a 4 GB card reports a little less)
}

const char* Name() { return g_dev ? g_dev->get_gpu_properties().deviceName : ""; }
const char* Why() {   // in the language in use (the settings translate a reason with _(): of this one there is nothing to find)
    if (g_stopped) return N_("The new graphics engine crashed three times as the game started, so the PS2 graphics chip draws it until you start the game again.");
    if (g_why.empty()) return nullptr;
    static std::string said;
    static unsigned of = ~0u;
    if (of != xsg_lang_gen()) of = xsg_lang_gen(), said = TS("This graphics card cannot draw %s.", g_why.c_str());   // TR: %s: technical names of what it lacks
    return said.c_str();
}
void Stopped() { g_stopped = true; }
bool Basic() { return g_basic; }
uint32_t Most() { return g_most; }

}  // namespace eg::card
