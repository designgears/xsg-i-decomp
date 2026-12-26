/*
 * Glow ([renderer] glow): lamps, screens and other bright things shine a little past their edges.  Laid onto the finished scene before the interface
 * is drawn over it, so text and menus never glow; only what the side targets say shines takes part (eg_glow.comp BRIGHT).
 */
#ifndef XSG_EG_GLOW_H
#define XSG_EG_GLOW_H

#include "eg_side.h"

namespace eg::glow {

void Init(Vulkan::Device& dev);
/* Once a picture, before it is built: whether it is wanted (it asks for the side targets) */
bool Wanted();
/* Onto img (the window's size, GENERAL, storage), whose scene was drawn sw x sh with these side targets; with no pass open */
void Lay(Vulkan::CommandBuffer& cmd, const Vulkan::Image& img, const Sides& sides, uint32_t sw, uint32_t sh);

}  // namespace eg::glow

#endif
