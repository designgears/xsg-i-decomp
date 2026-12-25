/*
 * xsg-gpu native renderer, set 2 (characters) and motion vectors
 * (port/docs/NATIVE_RENDERER.md §7, §8).
 *
 * The game runs the set-2 C references in place of VU1 and sends each vertex
 * batch's inputs (GPU_NATIVE_SET2: streams, ADC bits), its constants and the bone
 * palette when they change (GPU_NATIVE_CONST_SKIN, _SET2_PALETTE).  This module keeps them,
 * keeps last frame's matrix / palette / positions per draw key for motion
 * vectors (set 0 too), binds a draw for native_skin.vert, and resolves the
 * motion-vector target after the live composite (native_mv.comp).
 */
#ifndef XSG_GPU_NATIVE_SKIN_H
#define XSG_GPU_NATIVE_SKIN_H

#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "gpu_ipc.h"
#include "buffer.hpp"
#include "image.hpp"

namespace Vulkan { class Device; class CommandBuffer; class Image; class Program; }

namespace xsgskin {

/* The constants of a run of batches as native_skin.vert reads them (SkinConst). */
struct Const {
    float m[4][4], scale[4], offset[4], lmat[3][4], lcol[4][4], diffuse[4], env[4], eye[4], c970[4], uvo[4],
        c1008[4], mirror[4], e1004[3][4], c1009[4];
    int32_t cfg[4], cfg2[4], cfg3[4];
    float pm[4][4], pmirror[4];
    float fog[4];   // set-0 lit (group 4): per-vertex fog clamp(z + w q, x, y)
};
/* A batch: its triangles in the GPU arena, counted in indices and vertices (n = 0: none), and what it was sent with. */
struct Draw {
    uint32_t n = 0, index = 0, vertex = 0;
    int variant = 0;
    const GpuNativeSkin* b = nullptr;       // until the next batch
};

bool Init(Vulkan::Device* dev);
/* Variant of a set-2 loop: 0 lit, 1 one-pass specular, 2 second specular strip,
   3 env second strip; -1 for anything else. */
int Variant(uint32_t loop);
/* A batch (GPU_NATIVE_SET2, _SET0_LIT) into `d`; false for a palette, constants (kept) and what is no batch. */
bool Message(uint32_t kind, uint32_t nvert, const uint8_t* payload, uint32_t len, Draw* d);
/* The place of the last batch's constants in `v`, a frame's; added when that frame (`serial`) has not got them yet. */
uint32_t ConstIn(std::vector<Const>& v, uint32_t serial);
/* Room in the arena (GPU memory, only ever written) for n things of `size` bytes; *first: their number from its start. */
uint8_t* Put(uint32_t n, uint32_t size, uint32_t* first);
/* How far the arena and the palettes are, for a frame that starts; whether all since then is still there. */
struct Mark { uint64_t arena = 0, pal = 0; };
Mark Now();
bool Live(const Mark& m);
/* Set 0 motion history: records this batch; when the key was drawn last frame, writes last frame's
   positions into out[i].pad and its matrix into mprev (returns true). */
bool Set0Prev(const GpuNativeHead& h, const float m[4][4], const GpuNativeVertex* v, uint32_t n, GpuNativeVertex* out, float mprev[4][4]);
/* Start of a render pass: the draws' constants (a frame's, in `buf`), palettes (others than those sent) and indices for all of it. */
void Begin(Vulkan::CommandBuffer& cmd, const Vulkan::Buffer& buf, VkDeviceSize at, VkDeviceSize size, const Vulkan::Buffer* palettes = nullptr);
/* The program and the vertices, before a run of these draws; the arena as the strips' vertices.  late: over the
   composite (native.cpp DrawLate).  mid: of an in-between picture. */
void Bind(Vulkan::CommandBuffer& cmd, bool late = false, bool mid = false);
/* In-between pictures (native.cpp Between): their programs, made when they are first wanted; the palettes on their way from one
   to another (Const.cfg2[3], the older's first) at t, one after the other. */
void MidInit();
Vulkan::Program* MidProgram();
constexpr uint32_t kPalette = GPU_SKIN_PAL_NQW;   // quadwords
Vulkan::BufferHandle Palettes(Vulkan::CommandBuffer& cmd, const std::vector<std::array<uint32_t, 2>>& pairs, float t);
const Vulkan::Buffer& Arena();
/* A run's constants for the shadow map: the light's matrix and screen in place of the camera's. */
void ShadowConst(Const& c, const float m[4][4], const float scale[4], const float offset[4]);
/* After composite.comp wrote `out` (GENERAL): the motion-vector target. */
void ResolveMv(Vulkan::CommandBuffer& cmd, Vulkan::Image& out, Vulkan::Image& color, Vulkan::Image& depth,
               const Vulkan::ImageHandle& mv, const Vulkan::Buffer& gs, int scale, float zmul, bool own, int gw = 0,
               int mx = 0);   // gw: the GS frame's width (1x); mx: widescreen side bands (1x, each side)
/* Whether anything reads them: [debug] mv_view, native_shot.  Else no history is kept, the vertices carry no
   previous position and the render has no motion target. */
bool MvWanted();
/* The resolved motion vectors of the last live composite (RG16F, high-res pixels). */
const Vulkan::ImageHandle& MvImage();
/* Diagnostic: <prefix>mv.png (colour view) and <prefix>mv.f32 (w, h, then RG floats) of the
   resolved vectors; <prefix>mvraw.* of the native render's own (before the resolve). */
void ShotMv(const std::string& prefix);
void Vsync(uint32_t frame);

}  // namespace xsgskin

#endif
