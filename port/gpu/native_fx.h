/*
 * xsg-gpu native renderer: full-screen effects at high resolution and exact
 * pixel ownership (port/docs/NATIVE_RENDERER.md §7).
 *
 * A second GIF parser over the same stream as paraLLEl-GS decodes every
 * primitive with its GS state.  It drives:
 *
 *   - the ownership GS: a second paraLLEl-GS instance fed the same stream,
 *     except that native batches are drawn in a marker colour (fog forced on
 *     with F = 0 and FOGCOL = marker, blending and dithering off; Z, alpha
 *     test, scissor and masks unchanged).  A pixel is owned by the native
 *     layer exactly when it still holds the marker: the last write to it came
 *     from a native batch.
 *   - the effect replay: once a frame has drawn native batches into buffer F,
 *     the first later draw into F that samples F (or its Z buffer) as a
 *     texture, or covers most of the screen, starts the "post" phase.  The
 *     state of both GSes is snapshotted right before it (colour, Z, owner),
 *     and every later draw into F is recorded and redrawn at the native scale
 *     on the high-resolution composite (native_fx.comp), frame reads sampling
 *     the high-resolution surface.
 *   - XSG_GPU_FX_TRACE=v1,v2,..: a per-draw dump of those vsyncs (stderr).
 */
#ifndef XSG_GPU_NATIVE_FX_H
#define XSG_GPU_NATIVE_FX_H

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "buffer.hpp"
#include "image.hpp"

namespace Vulkan { class Device; class CommandBuffer; class Program; }
namespace ParallelGS { class GSInterface; }

namespace xsgfx {

#if XSG_CLASSIC
bool Init(Vulkan::Device* dev);
/* The compute programs, for native.cpp BuildPipelines. */
std::vector<Vulkan::Program*> Programs();
/* Before the device's frame advances: the ownership GS has no command buffer open (it shares the device). */
void Quiesce();
/* One GPU_MSG_GIF: parse it and hand it to paraLLEl-GS (gs) and to the
   ownership GS, split where a snapshot has to be taken. */
/* pre: called with each qword before it is parsed here (native.cpp's register state and upload
   mirror), so a draw recorded mid-message sees the textures uploaded before it in that message,
   not the last upload of the message (one texture area is reloaded many times per message).
   pre_image: optional bulk form for IMAGE data: offered nq qwords of an IMAGE transfer, it takes
   them all and returns nq if its own parser is inside an IMAGE transfer of at least nq qwords,
   else takes none and returns 0 (then they go through pre one at a time).
   pre_skip: nq qwords of vertices follow that pre would only count; false: it wants them. */
void Gif(uint32_t path, const uint8_t* data, uint32_t len, ParallelGS::GSInterface& gs,
         void (*pre)(void* ctx, const uint8_t* q) = nullptr, void* ctx = nullptr,
         uint32_t (*pre_image)(void* ctx, const uint8_t* q, uint32_t nq) = nullptr,
         bool (*pre_skip)(void* ctx, uint32_t nq) = nullptr);
/* GPU_MSG_NATIVE arrived: the next `ntags` PATH1 GIF tags are that batch's
   output (set 0: one; set-2 two-pass programs: both tags of their packet). */
/* plain: whatever their texture has, they leave the same alpha as without one.  The ownership GS draws them in one colour,
   and need not look at the texture then: it has them all uploaded over each other, and waits for each. */
void NativeNext(uint32_t ntags = 1, bool plain = false);
/* ... and the frame and Z buffer it draws into (native.cpp knows them). */
void NativeFbp(uint32_t fbp, uint32_t zbp);
void Vsync(uint32_t frame, ParallelGS::GSInterface& gs);

struct Surface { uint32_t fbp, fbw, psm, zbp, zpsm, w, h; };

/* The GS frame the composite starts from, for its shaders: w*h colours (RGBA8, the GS's alpha), w*h Z and
   w*h ownership (1: native owns the pixel), one after the other, taken out of the GSes' memory on the GPU by
   the commands recorded here.  Of a frame with a post phase the one just before it; of one with deferred
   effects (Overlay) the one without them.  False when ownership is off (XSG_GPU_NATIVE_OWNER=0).  The buffer is good until
   the next call, or for good (keep). */
bool Planes(Vulkan::CommandBuffer& cmd, const Surface& sf, ParallelGS::GSInterface& gs, Vulkan::BufferHandle* out, bool keep = false);
/* The same brought to the CPU (diagnostics: it waits for the GPU). */
std::vector<uint32_t> ReadPlanes(const Surface& sf, ParallelGS::GSInterface& gs, bool* own);
/* A texture a GS drew into, decoded out of its memory on the GPU (RGBA8, the GS's alpha): the upload mirror does
   not have it.  clut: the 256 colours of an indexed format (xsgnative::ClutColours).  img: made if null, else
   written again; GENERAL. */
void DecodeTexture(Vulkan::CommandBuffer& cmd, const Vulkan::Buffer& mem, uint64_t tex0, uint64_t texa, const uint32_t* clut,
                   Vulkan::ImageHandle& img, uint32_t base = 0, bool mirror = false);   // the upload mirror's: `mem` begins with byte `base`
enum class Post { None, Replay, Unsupported };
Post PostState(uint32_t fbp, const char** why = nullptr);
size_t PostCount(uint32_t fbp);
const char* PostTrigger(uint32_t fbp);   // the draw that started the post phase
/* Record the replay of the post draws on (color, z) at scale s; both images
   in GENERAL layout, and they stay there. */
/* The renderer turned on mid-game: the ownership GS starts from the main GS memory. */
void SeedOwn(const uint8_t* vram);
/* mx ([display] widescreen): the images have mx native-only columns on each side
   ((w + 2 mx) * s wide); full-width sprites (fades, the defocus blur) are stretched across them. */
struct Late;
void Replay(Vulkan::CommandBuffer& cmd, uint32_t fbp, int s, uint32_t w, uint32_t h, const Vulkan::Image& color,
            const Vulkan::Image& z, uint32_t mx = 0, const Late* late = nullptr);
/* Deferred effects (native_fx.cpp g_ov): the displayed buffer's frame has some.  Replay()
   redraws them (before any post phase). */
bool Overlay(uint32_t fbp);
/* How many there are by now in the frame being drawn into this buffer; loose: up to the last that is not tested against depth, or
   leaves some.  Deferrals: a count of all that changes with every one. */
uint32_t Deferred(uint32_t fbp, bool loose = false);
uint64_t Deferrals();
/* The native batches that follow some of them (native.cpp): draw(k) draws those that come before effect at[k] (or, when
   there is none any more, after the last) over `color` and `z`, storage to storage.  kind: composite.comp o_kind. */
struct Late {
    const Vulkan::Image& kind;
    std::vector<uint32_t> at;
    std::function<void(size_t)> draw;
};
/* A texture the GS rendered (a render target drawn into after the last upload of its pages):
   the upload mirror does not have it; decode it from the GS memory instead. */
bool GsRenderedTexture(uint64_t tex0);
/* The PMODE circuit blend over `color`, when the read circuits ask for one. */
bool Pmode(Vulkan::CommandBuffer& cmd, const ParallelGS::GSInterface& gs, int s, uint32_t w, uint32_t h,
           const Vulkan::Image& color, const Vulkan::Image& z);

/* What a buffer holds, as a picture of ours (NATIVE_RENDERER.md §13).  Made: the composite of the native batches last drawn into it.
   Still: what the game has made of such pictures since, with copies of buffers and sprites over them, and no scene of its own: a
   pause, a fade-out, a battle's opening.  At scale s and with side bands of mx where it is full-width; w, h, margin as
   native.h LiveImage's.  Null: there is nothing of ours in it, or batches that have not been put together. */
void Made(uint32_t fbp, const ParallelGS::GSInterface& gs, const Vulkan::ImageHandle& img, int s, uint32_t w, uint32_t h, uint32_t mx);
Vulkan::ImageHandle Still(const ParallelGS::GSInterface& gs, uint32_t fbp, int s, uint32_t mx, uint32_t* w, uint32_t* h, uint32_t* margin);
/* Once a vsync: whether (on) a native menu lies over the picture, and nobody sees it.  True: the game has changed the one on display
   nevertheless, and it has to be put together for when the menu closes. */
bool Covered(bool on, uint32_t fbp);

/* In-between pictures (native.cpp Between).  All of the above that a game picture took, kept: its replayed effects, whose textures
   that replay has made, and its circuit blend. */
struct Kept;
std::shared_ptr<const Kept> Keep(uint32_t fbp, const ParallelGS::GSInterface& gs);
bool Overlay(const Kept& k);
void Replay(Vulkan::CommandBuffer& cmd, const Kept& k, int s, uint32_t w, uint32_t h, const Vulkan::Image& color,
            const Vulkan::Image& z, uint32_t mx, const Late* late = nullptr);
bool Pmode(Vulkan::CommandBuffer& cmd, const Kept& k, int s, uint32_t w, uint32_t h, const Vulkan::Image& color, const Vulkan::Image& z);
/* From the pixels and Z of one picture to where another camera has the same point: clip = (pixel - offset) / scale, times m. */
struct Seen {
    bool on = false;
    double m[4][4];
    double scale[3], offset[3];
};
/* Two of them: which effect of the older one is which of the newer.  across: from the older one's picture into the newer's. */
struct Pair;
std::shared_ptr<Pair> Match(std::shared_ptr<const Kept> a, std::shared_ptr<const Kept> b, const Seen& across);
bool Apart(const Pair& p);   // one has something over all of the picture (post-processing, a dark screen) and the other not: nothing goes between them
/* ... and what is there at t (0 the older, 1 the newer), from either picture's pixels into that of the camera then.  Until the next call. */
const Kept& At(Pair& p, float t, const Seen& from_a, const Seen& from_b);
std::string Describe(const Pair& p);   // for the log
/* Validation: the effects replayed at 1x on the GS frame without them vs the
   final paraLLEl-GS frame (RGBA8).  hist: exact, <=2, <=8, >8. */
bool Validate1x(const Surface& sf, ParallelGS::GSInterface& gs, const std::vector<uint32_t>& final, uint64_t hist[4], std::vector<uint32_t>* img);

#else
inline void Quiesce() {}   // (built without the classic renderer: there is no ownership GS)
#endif

}  // namespace xsgfx

#endif
