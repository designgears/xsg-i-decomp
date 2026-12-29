/*
 * From the scene to the screen (port/docs/spec/RENDER2_PICTURE.md): how large a picture's scene is drawn, how it comes to the window's
 * size with clean edges, and the last step to eight bits.
 *
 * A picture has two phases.  The scene, up to the last draw that needs its depth, is drawn at `sw` x `sh`; what comes after it (the
 * interface, fades) at the window's size, and is never scaled.  A buffer that is touched in the other phase is brought over first.
 */
#ifndef XSG_EG_PICTURE_H
#define XSG_EG_PICTURE_H

#include "command_buffer.hpp"
#include "device.hpp"
#include "eg_frame.h"

namespace eg::picture {

struct Plan {
    uint32_t w = 512, h = 448;          /* the picture, as it lies in the window */
    uint32_t sw = 512, sh = 448;        /* its scene */
    float wide = 512;                   /* its width in the GS's pixels */
    bool exact = true;                  /* [renderer] resolution = exact: 448 lines times native_scale, eight bits, one phase */
    int smooth = 0;                     /* the edges smoothed, where the scene has no more samples than the window has pixels: 1 Fast, 2 Fine, 3 over time */
    bool glow = false;                  /* eg_glow.h, onto the finished scene */
    VkFormat format = VK_FORMAT_R8G8B8A8_UNORM;         /* of the buffers.  16 bits stop at 1.0 after every draw as the GS does; a float would not */
};
void Init(Vulkan::Device& dev);
/* Once a vblank: the picture's width in GS pixels, native_scale, and its place in the window */
void Window(uint32_t wide, int scale, uint32_t w, uint32_t h);
/* For a picture shown for so long (ns; 0: not known): `auto` goes by the time it has */
Plan Next(int64_t period = 0);
unsigned Version();                     /* another number when the next picture would come out otherwise */
/* The pictures are 448 lines times native_scale: only such a one is enlarged to the window afterwards (the others come at its size) */
bool Exact();
/* Photo mode (eg_photo.cpp): k > 0: the pictures are the window's size times k, whatever [renderer] resolution says (exact: native_scale
   times k); 0: as it says */
void Enlarge(int k);

/* The first item of the second phase; 0: the picture has no scene */
size_t SceneEnds(const Frame& f);

/* The game's soft focus lays the picture over itself, a few of the PS2's pixels aside: at our size a second outline around everything.
   Its blur is left out (not in exact), its tint is not: the prim's vertices read each pixel's own place.  True: nothing is left of it */
bool Unblurred(const Prim& p, PrimVertex* v);

/* The card's own memory: what this process has on it, and what it may have (the driver's budget; [debug] card_mb's cap), bytes */
struct Card { uint64_t used = 0, budget = 0, granite = 0; };   /* granite: of used, what Granite took from the driver */
Card Memory();
/* Buffers' images, GENERAL; one that is given back may be taken again by the commands that follow.  Empty when the card has no room
   (told to eg_room.h): the caller goes on without it */
Vulkan::ImageHandle Take(uint32_t w, uint32_t h, VkFormat format, bool stored = false);
void Give(Vulkan::ImageHandle&& img);
/* The card's memory is full: the targets kept for Take go (eg_room.cpp) */
void LetGo();
/* [debug] engine_kept: the targets kept for Take, and the MB they take */
size_t Spares(double* mb);
/* One into the other, whatever their sizes and formats (outside of a pass; the barriers are in it).  scene: it is the finished scene,
   and gets its filter, its smoothing (Plan::smooth) and its glow */
void Convert(Vulkan::CommandBuffer& cmd, const Vulkan::Image& to, const Vulkan::Image& from, bool scene, int smooth, bool glow = false);
/* What is shown: eight bits, dithered */
Vulkan::ImageHandle Finish(Vulkan::CommandBuffer& cmd, const Vulkan::Image& from, const Plan& p);

/* Around a picture's commands: the card's time for it */
void Began(Vulkan::CommandBuffer& cmd, const Plan& p, uint32_t parts);
void SceneEnded(Vulkan::CommandBuffer& cmd);
void Ended(Vulkan::CommandBuffer& cmd);
/* [debug] gpu_prof: the card's time since the last lap (or Began) was this pass's */
enum Pass { kSidesPass, kPartsPass, kPrimsPass, kFullPass, kEndPass, kAfterPass, kFinishPass, kPasses };
void Lap(Vulkan::CommandBuffer& cmd, int pass);

}  // namespace eg::picture

#endif
