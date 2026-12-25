/*
 * xsg-gpu native renderer, first slice (port/docs/NATIVE_RENDERER.md).
 *
 * XSG_GPU_NATIVE=1: the game sends the inputs of every set-0 strip batch
 * (GPU_MSG_NATIVE, ahead of the batch's own GIF output, which paraLLEl-GS
 * still draws); this module tracks the GS register state from the GIF
 * stream, redraws the displayed buffer's batches with its own Vulkan
 * pipeline at XSG_GPU_NATIVE_SCALE x the PS2 resolution, and composites them
 * over the paraLLEl-GS frame at every vsync (LiveImage, presented in the
 * window).  XSG_GPU_NATIVE_SHOT lists vsyncs whose diagnostic images go to
 * XSG_GPU_NATIVE_DIR.
 */
#ifndef XSG_GPU_NATIVE_H
#define XSG_GPU_NATIVE_H

#include <cstdint>
#include <functional>
#include <memory>
#include <vector>

#include "image.hpp"
#include "buffer.hpp"
#include "eye.h"
#include "picture_shape.h"
#include "stream_domain.h"

namespace Vulkan { class Device; }
namespace ParallelGS { class GSInterface; }

namespace xsgnative {

using xsgshape::WideW;
using xsglook::Eye;     // (eye.h)
using xsgmem::StreamDomain;     // (stream_domain.h)
struct Picture;
struct Between;

#if XSG_CLASSIC
bool Init(Vulkan::Device* dev, bool later = false);   // false: [debug] classic is off; later: what it needs is made by Wake
bool Wake();                                          // false: that failed
bool On();
/* xsg_gpu.cpp: the device's frame context is about to advance (begin_frame / next_frame_context).
   Images RenderGpu reuses wait for 4 of these: their frame's fence has been waited for then. */
void FrameAdvance();
/* Live [debug] classic / [renderer] native_scale (after a settings change). */
void Apply(ParallelGS::GSInterface& gs);
/* xsgshape::SetWindow (picture_shape.h); true when the scale has to be applied again. */
bool SetWindow(int w, int h);
/* ---- Pictures between the game's ([display] frame_rate, port/docs/NATIVE_RENDERER.md §11).  While they are wanted, every game
   picture is kept with all it was made from.  Those between two of them are for a thread of its own (xsg_gpu.cpp); all else in
   this file stays with the main thread. */
void KeepPictures(bool on);
bool Keeping();                                    // it is so, and their batches have to say which they are
std::shared_ptr<const Picture> LastPicture();      // the one LiveImage() shows; null: nothing can be drawn beside it
/* xsg_frame when the game drew it (the interface it published then belongs to it), and where its camera was (camera -> world). */
uint32_t Made(const Picture& p);
bool EyeOf(const Picture& p, float at[4][4]);
/* What there is between two pictures, the older first.  before: how far the scenery went on the screen between the two before them
   (Shift), < 0 when that is not known.  jump: 0: they are one shot however far that is, 1: they are not, -1: to be found out. */
std::shared_ptr<Between> MakeBetween(std::shared_ptr<const Picture> older, std::shared_ptr<const Picture> newer, double before, int jump = -1);
const char* Cut(const Between& b);                 // why nothing can be drawn between them; null: it can
double Shift(const Between& b);
/* t: 0 the older, 1 the newer.  As LiveImage(); good until the next one.  Null: not at this moment. */
Vulkan::ImageHandle DrawBetween(Between& b, double t, const Eye* eye = nullptr);
/* One GPU_MSG_GIF: tracked here, then handed to paraLLEl-GS (gs) by native_fx. */
void Gif(uint32_t path, const uint8_t* data, uint32_t len, ParallelGS::GSInterface& gs);
void Batch(uint32_t kind, uint32_t nvert, const uint8_t* payload, uint32_t len);
/* show = false: a native menu covers all of the picture; the live composite (the
   expensive part) is skipped, the bookkeeping is not. */
void Vsync(uint32_t frame, ParallelGS::GSInterface& gs, bool show = true);
/* The live composite of the displayed buffer (GENERAL layout, frame
   buffer size x Scale()), or null when this vsync had no native layer.
   *margin ([display] widescreen): native-only columns on each side (1x pixels); the
   image is then (fb_w + 2 margin) x Scale() wide, the GS frame starting at margin. */
const Vulkan::ImageHandle& LiveImage(uint32_t* fb_w, uint32_t* fb_h, uint32_t* margin = nullptr);
int Scale();
/* A TEX0 texture decoded from the GS-memory mirror (RGBA8), and the mirror's upload generation. */
std::vector<uint32_t> DecodeMirrorTexture(uint64_t tex0, uint64_t texa, uint32_t* w, uint32_t* h);
/* TEX0 with its size as large as what CLAMP lets a draw read: the region modes go by texels, whatever TW and TH say, and
   the game keeps parts of its texture areas below the size it gives (the white floor of ev2561).  For decoding; S and T,
   repeat and clamp go by the size as it is. */
uint64_t RegionTex0(uint64_t tex0, uint64_t clamp);
uint32_t MirrorGen();
/* The GS CLUT buffer's content hash now (indexed textures' colours), and the up to 256 colours an indexed
   TEX0 texture has with it (RGBA8). */
uint64_t ClutHash();
void ClutColours(uint64_t tex0, uint64_t texa, uint32_t out[256]);
/* The newest upload generation of a TEX0 texture's pages (and its CLUT's). */
uint32_t TextureGen(uint64_t tex0);
/* The oldest upload generation among a texture's pages (its CLUT not included). */
uint32_t TextureGenMin(uint64_t tex0);
uint32_t PageGen(uint32_t page);
/* The image data tracked last (the callback of xsgfx::Gif) was a whole texture that is kept: its bytes, and the address of
   its copy in GPU memory.  False: it was not. */
bool KnownImage(const uint8_t** data, uint64_t* gpu);
uint32_t UploadGen();   // bumped by every host->local transfer (any page may have changed since)
/* A content hash of a texture's pages (its CLUT not included; per-page hashes are cached until an
   upload touches the page). */
uint64_t TextureHash(uint64_t tex0);
#else
/* Built without it (XSG_CLASSIC off): off, as with [debug] classic = 0.  The window's shape is still the engine's. */
inline bool Init(Vulkan::Device*, bool = false) { return false; }
inline bool Wake() { return true; }
inline bool On() { return false; }
inline void FrameAdvance() {}
inline void Apply(ParallelGS::GSInterface&) {}
inline bool SetWindow(int w, int h) { xsgshape::SetWindow(w, h); return false; }
inline void KeepPictures(bool) {}
inline bool Keeping() { return false; }
inline std::shared_ptr<const Picture> LastPicture() { return nullptr; }
inline uint32_t Made(const Picture&) { return 0; }
inline bool EyeOf(const Picture&, float[4][4]) { return false; }
inline std::shared_ptr<Between> MakeBetween(std::shared_ptr<const Picture>, std::shared_ptr<const Picture>, double, int = -1) { return nullptr; }
inline const char* Cut(const Between&) { return "no classic renderer"; }
inline double Shift(const Between&) { return -1; }
inline Vulkan::ImageHandle DrawBetween(Between&, double, const Eye* = nullptr) { return {}; }
inline void Gif(uint32_t, const uint8_t*, uint32_t, ParallelGS::GSInterface&) {}
inline void Batch(uint32_t, uint32_t, const uint8_t*, uint32_t) {}
inline void Vsync(uint32_t, ParallelGS::GSInterface&, bool = true) {}
inline const Vulkan::ImageHandle& LiveImage(uint32_t*, uint32_t*, uint32_t* = nullptr) { static const Vulkan::ImageHandle none; return none; }
inline int Scale() { return xsgshape::ScaleWanted(); }
#endif

}  // namespace xsgnative

#endif
