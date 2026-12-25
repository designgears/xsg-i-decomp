/*
 * The skies: the game marks their batches (port/runtime/sky_kinds.h).  Without the GS's coarse filter always; with [renderer] sky =
 * enhanced from pictures made here, once, out of the game's own texture.  For the classic native renderer (native_sky.h) and the new
 * one (engine/, which has its own program) alike.
 */
#ifndef XSG_GPU_SKY_H
#define XSG_GPU_SKY_H

#include <cstdint>
#include <functional>
#include <memory>
#include <vector>

namespace Vulkan { class Device; class CommandBuffer; class Program; }

namespace xsgsky {

struct Sky;   // one texture of one kind of sky, as it lies on the model (CLAMP)

/* The sky a batch with this mark (GPU_NATIVE_SKY) and GS state belongs to.  content: what tells its texture from others; decode:
   that as RGBA8, asked for once.  Null: the mark is none. */
std::shared_ptr<Sky> Take(uint32_t mark, uint64_t tex0, uint64_t clamp, uint64_t content, const std::function<std::vector<uint32_t>(uint32_t*, uint32_t*)>& decode);
/* Take, as soon as the renderer knows of the batch (the new one, engine/eg_ahead.h): decode and all that is made of it on other threads,
   onto the card as well; content: the set that decode reads.  Give waits for what is not ready yet. */
void Ahead(uint32_t mark, uint64_t tex0, uint64_t clamp, uint64_t content, std::function<std::vector<uint32_t>(uint32_t*, uint32_t*)> decode);
/* What a program for its batches reads (set 1 of sky.glsl and engine/eg_part.*).  vp, inv: the scene camera, or null; frame:
   the game's, for the wind; scale: high-res pixels per GS pixel. */
void Give(Vulkan::CommandBuffer& cmd, const Sky& sky, const float (*vp)[4], const float (*inv)[4], double frame, float scale);
void InitPictures(Vulkan::Device* dev);     // all that needs
bool Enhanced();                            // [renderer] sky
/* One of a kind, for building its pipelines ahead. */
std::shared_ptr<Sky> Sample();
void Vsync();

}  // namespace xsgsky

#endif
