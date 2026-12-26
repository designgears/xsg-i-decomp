/* The new renderer ([renderer] engine = new; port/docs/spec/RENDER2.md): what xsg_gpu.cpp calls. */
#ifndef XSG_EG_H
#define XSG_EG_H

#include <cstdint>
#include <vector>

#include "../../runtime/gpu_ipc.h"
#include "image.hpp"

namespace eg {

void Init(Vulkan::Device* dev, const GpuShm* shm);
bool On();
/* GPU_MSG_EG (eg_ipc.h), and every GPU_MSG_GIF as well, in the order of the ring. */
void Message(uint32_t kind, uint32_t id, const uint8_t* payload, uint32_t len);
void Gif(uint32_t path, const uint8_t* data, uint32_t len);
/* GPU_MSG_KICKS: whose the PATH1 packets after it are (GPU_KICKS_*). */
void Kicks(uint32_t kind);
/* GPU_MSG_PRIV: a register of the PCRTC as the game wrote it (eg_display.cpp) */
void Priv(uint32_t off, uint64_t v);
/* The end of a vblank, and how large pictures are from now on: the width in GS pixels and native_scale, and the place in the window.  (A step is drawn when it is complete, EG_STEP; in a recording without those: here.)
   covered: a native menu is over the picture, which the window does not show then; its steps are drawn when it goes. */
void Vsync(uint32_t frame, uint32_t wide, int scale, uint32_t w, uint32_t h, bool covered);
/* The game sends only what is needed here (EG_ALONE): the GS stands still. */
bool Alone();
/* The GS's registers as they are now, as a packet: for a GS that has stood still */
const std::vector<uint64_t>& Registers();
/* GPU_MSG_READ_FIFO while the GS stands still: the transfer TRXDIR asked for, out of our buffers.  false: not ours */
bool ReadFifo(uint8_t* out, uint32_t qwords);
/* The last step's picture (GENERAL layout), or null. */
const Vulkan::ImageHandle& Picture();
/* One of the 4:3 frame alone (a film: nothing was drawn beside it), or a cutscene drawn narrower ([display] cutscene_shape), to be shown
   between black bars; else it is as wide as the window */
bool Narrow(const Vulkan::Image& picture);
/* Its width in the GS's pixels, 0: as wide as the window; shape: the cutscene's shape it is shown in, 0 none */
uint32_t NarrowWide(const Vulkan::Image& picture, uint32_t* shape = nullptr);

/* What is seen at a moment (eg_time.h), for [display] frame_rate's thread. */
struct Seen {
    uint32_t older = 0, newer = 0;      /* xsg_frame of the game's steps around it */
    double t = 0, faster = 0;           /* between them, and how much that grows in a ns */
    double sign = 0;                    /* the same number: the same picture */
    int64_t moment = 0;                 /* the time in the game it shows: that of the pad it answers, CLOCK_MONOTONIC ns */
    bool between = false;               /* made between the steps, not one of the steps as it came */
};
/* The picture for the time `ns`; mouse: the third-person camera's, as it is now.  Null: not one of ours. */
Vulkan::ImageHandle Show(int64_t ns, const double mouse[2], Seen* seen);
void Steered(int64_t ns);               /* before it: when the walking input last changed (xsg_input.h Steered) */
void Presented();                       /* ... and it has reached the screen */
/* The test link's shot: the picture at t between the last two steps, as Show would give it then.  Null: there are not two. */
Vulkan::ImageHandle ShowAt(double t, Seen* seen);

}  // namespace eg

#endif
