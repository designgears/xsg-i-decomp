/*
 * HDR output (port/docs/spec/RENDER2_PICTURE.md P7).  With it on, everything the window shows (the game's picture, the CRT filter, the
 * interface) is put together as for SDR, in the same encoded values, in a canvas of 16 bit floats; values above 1 are highlights that
 * only the new engine's picture has (eg_picture.cpp).  The last step brings the canvas to the screen: encoded value -> light by a pure
 * power of 2.2, times paper white, highlights rolled off at the peak; as scRGB or as HDR10.  So SDR is never touched: it has no canvas.
 */
#ifndef XSG_EG_HDR_H
#define XSG_EG_HDR_H

#include <vector>

#include "command_buffer.hpp"
#include "device.hpp"
#include "wsi.hpp"

namespace eg::hdr {

enum class Kind { kNone, kScRgb, kHdr10 };

void Init(Vulkan::Device& dev);
/* What the window's screen says (SDL): whether it is in HDR now, SDR white as a multiple of 80 nits, and how much brighter it can go */
void SetScreen(bool on, float white, float headroom);
bool ScreenOn();
/* The swapchain's formats to try, best first; the last is plain SDR */
std::vector<Vulkan::BackbufferFormat> Formats();
/* The swapchain was made in this colour space: what is shown from now on */
void Took(VkColorSpaceKHR space);
Kind On();
const char* Why();                      /* why the setting does nothing now, or null */
float White();                          /* nits */
float Peak();
VkHdrMetadataEXT Metadata();
/* Without a window ([debug] hdr_test): the format to present into */
VkFormat Format();

/* With HDR on: where the picture and the interface go instead of the window's image, at its size */
const Vulkan::ImageView& Canvas(uint32_t w, uint32_t h);
/* The canvas to `to` (the window's image, or an image of Format()), after everything else of the picture */
void Encode(Vulkan::CommandBuffer& cmd, const Vulkan::ImageView& to);
/* [debug] hdr_test: now and then what was encoded into `out`, read back and written down as a picture */
void Look(Vulkan::Device& dev, const Vulkan::Image& out);

}  // namespace eg::hdr

#endif
