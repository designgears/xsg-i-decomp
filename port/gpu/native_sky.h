/*
 * xsg-gpu native renderer: the skies.  The game marks their batches (port/runtime/sky_kinds.h); they are drawn like the rest of
 * the scenery, with native.vert and native.frag, but for what native_sky.glsl adds.  Without the GS's coarse filter always;
 * with [renderer] sky = enhanced from pictures made here, once, out of the game's own texture.
 */
#ifndef XSG_GPU_NATIVE_SKY_H
#define XSG_GPU_NATIVE_SKY_H

#include <cstdint>
#include <functional>
#include <memory>
#include <vector>

namespace Vulkan { class Device; class CommandBuffer; class Program; }

namespace xsgsky {

struct Sky;   // one texture of one kind of sky, as it lies on the model (CLAMP)

void Init(Vulkan::Device* dev);
void MidInit();   // the programs of in-between pictures
/* The sky a batch with this mark (GPU_NATIVE_SKY) and GS state belongs to.  content: what tells its texture from others; decode:
   that as RGBA8, asked for once.  Null: the mark is none. */
std::shared_ptr<Sky> Take(uint32_t mark, uint64_t tex0, uint64_t clamp, uint64_t content, const std::function<std::vector<uint32_t>(uint32_t*, uint32_t*)>& decode);
/* The program for its batches and what that reads.  vp, inv: the scene camera, or null; frame: the game's, for the wind; scale:
   high-res pixels per GS pixel. */
void Bind(Vulkan::CommandBuffer& cmd, const Sky& sky, const float (*vp)[4], const float (*inv)[4], double frame, int scale, bool mid, bool late);
/* The same without the program: for the new renderer, which has its own (set 1 of engine/eg_part.*). */
void Give(Vulkan::CommandBuffer& cmd, const Sky& sky, const float (*vp)[4], const float (*inv)[4], double frame, float scale);
void InitPictures(Vulkan::Device* dev);     // all that needs
bool Enhanced();                            // [renderer] sky
/* One of a kind, for building its pipelines ahead. */
std::shared_ptr<Sky> Sample();
void Vsync();

}  // namespace xsgsky

#endif
