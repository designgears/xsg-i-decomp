/* The new engine on a graphics card whose memory is full (ENGINE.md, A full card).
 *
 * What the card had no room for (a texture, a target, a buffer) is told here; the picture goes on without it (each place that makes one
 * checks it).  Once a picture, Check looks at that and at how full the card is, and answers a step at a time, a few seconds apart:
 * it lets go of what is not in use (the targets kept for reuse, the textures no picture drew for a while), then lowers the render scale to
 * 100, the textures to the original ones, the effects that need targets of their own (shadows, occlusion, bounce light, glow, soft effects,
 * fine edges) to off, and the render scale to 50.  What it turns down is held for this run (xsgcfg::Lower: the Graphics page shows it, and
 * a choice made there lifts it), and the player is told once, in a line over the screen, when the steps have stopped. */
#ifndef XSG_EG_ROOM_H
#define XSG_EG_ROOM_H

#include <cstdint>

namespace Vulkan { class Device; }

namespace eg::room {

/* The card had no room for something (any thread) */
void Failed();
/* Once a picture, on the draw thread, before it is drawn */
void Check(Vulkan::Device& dev);
/* Pictures since the start (Check's count): when a texture that found no room may be tried again */
uint32_t Picture();
/* The wait before a texture that found no room is tried again, in pictures: longer each time it fails (tries: how often it has) */
uint32_t Wait(uint32_t tries);
/* A buffer of the GS's that a picture cannot do without found no room, and there was none of the size before: that picture is not made
   (eg_scene.cpp Render catches it; the one before stays on the screen) */
struct NoPicture {};

}  // namespace eg::room

#endif
