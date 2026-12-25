/*
 * The mouse on a picture of the new renderer (port/docs/MOUSE.md): the object under the pointer, read back for the game, and outlines
 * around the hovered and the selected one.
 */
#ifndef XSG_EG_MOUSE_H
#define XSG_EG_MOUSE_H

#include "eg_side.h"

namespace eg::mouse {

void Init(Vulkan::Device& dev);
/* Before a picture: whether the pointer or the game asks for anything on it (then the side targets are drawn) */
void Ask();
/* Over the finished picture (GENERAL, with storage), which shows `wide` x 448 of the GS's pixels */
void Draw(Vulkan::CommandBuffer& cmd, const Frame& f, const Sides* sides, const Vulkan::Image& out, float wide);
/* The commands are given to the card here: the read-back wants to know when they are done */
void Submit(Vulkan::CommandBufferHandle& cmd);

}  // namespace eg::mouse

#endif
