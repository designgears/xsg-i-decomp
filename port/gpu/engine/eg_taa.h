/*
 * Temporal edge smoothing ([renderer] antialiasing = 3; port/docs/ENGINE.md "Edge smoothing"): the models are drawn a fraction of a pixel aside,
 * another fraction each picture, and each picture is laid over what the ones before it made of the same places, found by the motion target
 * (eg_side.h) or, where that knows nothing, by the camera alone.  What the pictures before have there is held to the colours around the pixel
 * now, so that what moves without telling (effects, sprites) does not trail.
 */
#ifndef XSG_EG_TAA_H
#define XSG_EG_TAA_H

#include "command_buffer.hpp"
#include "device.hpp"

namespace eg {
struct SceneState;
}

namespace eg::taa {

void Init(Vulkan::Device& dev);
/* Once a picture, before it is built: whether it is smoothed over time (Plan::smooth 3); it takes the next fraction then */
void Begin(bool on);
/* A draw of a model into the picture's scene: its placement (eg_part.vert's target, the GS's pixels; sx: ours for one of them) moved aside */
void Shift(float sx, float sy, float* target);
/* The light's hook (eg_light.cpp), each picture: how its pixels lay in the last one, by the camera */
void Saw(const SceneState& s);
/* The finished scene from into to (the same size, RGBA16_UNORM, storage); false: not this time (no room on the card), the caller smooths
   otherwise */
bool Resolve(Vulkan::CommandBuffer& cmd, const Vulkan::Image& to, const Vulkan::Image& from);

}  // namespace eg::taa

#endif
