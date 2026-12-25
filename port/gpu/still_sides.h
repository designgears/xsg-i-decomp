/*
 * A picture that is its 4:3 middle alone, laid under a native menu or into a save's thumbnail.  ev1400's save picture is a still the
 * game draws into the 4:3 frame, black beside it; the classic renderer's picture of it was the 4:3 frame, which the menu's backdrop
 * stretched over the whole window.  The new engine's is as wide as the window, so the backdrop and thumbnail had black bars.
 */
#ifndef XSG_GPU_STILL_SIDES_H
#define XSG_GPU_STILL_SIDES_H

#include <vector>

#include "device.hpp"

namespace xsgstill {

/* Whether src's rectangle holds nothing but black beside its middle `mid` pixels (read back and waited for: when a menu opens) */
bool BareSides(Vulkan::Device& dev, const Vulkan::Image& src, int sx, int sy, int sw, int sh, int mid);
/* A w x h thumbnail of the 4:3 middle in src's rectangle as it lies in a display of dw x h: that middle undistorted, beside it the
   same blurred and stretched across, as under a menu.  What it is made from is kept in `chain` until the command buffer is done. */
Vulkan::ImageHandle Thumb(Vulkan::Device& dev, Vulkan::CommandBuffer& cmd, const Vulkan::Image& src, int sx, int sy, int sw, int sh,
                          int w, int h, int dw, int mid_dw, std::vector<Vulkan::ImageHandle>& chain);

}  // namespace xsgstill

#endif
