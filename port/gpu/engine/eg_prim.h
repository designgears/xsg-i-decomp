/*
 * What the game sends as GIF packets: prims between the parts, uploads, copies (eg_prim.cpp); and the buffers all of a picture is
 * drawn into.  A buffer is a picture of ours of the window's size for each place the GS draws at; it stays from picture to picture.
 */
#ifndef XSG_EG_PRIM_H
#define XSG_EG_PRIM_H

#include "command_buffer.hpp"
#include "device.hpp"
#include "eg_frame.h"
#include "eg_picture.h"

namespace eg {

/* Collecting: the sink of the packets that are not a part's own */
Sink* Prims(Frame& f, Regs& g);
/* The prims so far are one item: before a part (its registers follow: its buffer is named too), and at a picture's end */
void EndPrims(Frame& f, const State* part);

/* Drawing: the pass that is open, and who draws in it */
struct Stage {
    Vulkan::CommandBuffer* cmd;
    const picture::Plan* plan;
    size_t late_prim = 0;               /* the first of the phase after the scene (eg_picture.h) */
    bool late = false;
    uint32_t w = 0, h = 0;              /* a screen's size in this phase */
    float sx = 1, sy = 1, wide = 512;   /* pixels of ours for one of the GS's; the picture's width in the GS's */
    int32_t target = -1;
    enum Who { kNobody, kParts, kPrims } who = kNobody;

    /* The pass into the buffer a FRAME names; true: the commands' state is to be set anew */
    bool Use(uint64_t frame, Who by);
    bool Use(int32_t buffer, Who by);
    void Leave();                       /* no pass, and what was drawn can be read */
    void Read(int32_t buffer);          /* it is a texture now: it has something in it, and this phase's size */
    void Phase(bool after);
};
/* Something is drawn into a screen beside its 4:3 frame: a part, a prim over the whole width (BeginPrims) or past the frame's edges */
bool Beside(const Frame& f);
/* Into the screens it draws nothing but clears and fades over the whole width, which Beside does not count: what shows is the picture
   before, as wide as that was (the first pictures of a load during play) */
bool OnlyOver(const Frame& f);
/* The scene is finished: the screen it is in gets the window's size, by its filter */
void EndScene(Stage& st, const Frame& f, size_t end);
/* At a picture's end: what a later one may go on from is kept at the window's size, not the scene's */
void Settle(Stage& st);
void InitPrims(Vulkan::Device& dev);
bool BeginPrims(Stage& st, const Frame& f);   /* their buffers; false: no memory */
void BeginBuffers(Stage& st, const Frame& f);   /* before the first draw and after the last: whose buffers these are (Frame::before) */
void EndBuffers(const Frame& f);
void DrawPrim(Stage& st, const Prim& p, uint32_t index);
/* Soft particles (renderer.soft_particles): what this picture's effects fade against, the side targets' depth and base (eg_side.h: the
   opaque surfaces as `cam` sees them, `margin` around the picture); null: nothing */
void SoftUnder(const Vulkan::Image* depth, const Vulkan::Image* base, uint32_t margin, const EgCamera* cam);
/* A part has written alpha that nobody knows (for the stencil) */
void AlphaWritten(Stage& st);
/* A part with DATE is next, into the buffer that FRAME names: the stencil holds the top bit of its alpha */
void DateReady(Stage& st, uint64_t frame);
/* The buffer a TEX0 names at this place in the stream (-1: none), and its picture while a Frame is drawn */
int32_t BufferNamed(uint64_t tex0);
int32_t FrameBuffer(uint64_t frame);     /* ... and that a FRAME names */
const Vulkan::Image* BufferImage(int32_t buffer);
/* [debug] engine_kept: the MB the GS's buffers of ours take (bufs), their copies for the moments beside a step (again), the depths, and the
   copies made for reading the alpha (scratch) */
struct BuffersMB { double bufs, again, depth, scratch; uint32_t n, n_again; };
BuffersMB BuffersKept();
/* A buffer as a texture: a place of the GS's (u, v in its pixels) is at (uv - 0.5 + (pic.y, 0)) * pic.xz + 0.5 in its picture;
   window: the pixels of it that CLAMP allows, first and last.  Its alpha is 1 where the GS has 0x80. */
void ReadBuffer(const Stage& st, int32_t buffer, const State& s, int32_t window[4], float pic[4]);
/* SCISSOR in a buffer's pixels; one that takes the whole width takes ours.  false: nothing is left */
bool Scissor(const Stage& st, int32_t buffer, const State& s, VkRect2D* o);
/* The buffer the picture is in (the last of the two screens that was drawn into), or null */
const Vulkan::Image* Shown(const Frame& f);
/* Copies of all buffers that have something in them: a Frame with these is drawn without a trace */
void KeepAll(Vulkan::CommandBuffer& cmd, Before& was);
/* The buffers a picture reads, or draws over in part, before it has drawn all of them (need); if asked, leans: those of them but the
   screens it only draws over, wrote: all it draws into */
void NeedsBefore(const Frame& f, std::vector<int32_t>& need, std::vector<int32_t>* leans, std::vector<int32_t>* wrote);
/* Copies of those it needs as they are now, as its first drawing takes them (BeginBuffers): drawn later, it leaves no trace */
void KeepBefore(Vulkan::CommandBuffer& cmd, const Frame& f, const std::vector<int32_t>& need);
/* A local->host transfer (TRXDIR 1) out of the buffer at bp, bw: the pixels of ours under x, y, w, h of the GS's are copied into `buf`, which the
   host reads once the commands are done.  false: no buffer of ours with something in it lies there */
struct Readback {
    Vulkan::BufferHandle buf;
    int32_t x0, y0, w, h;               /* what of ours was copied */
    float sx, sy, ox;                   /* our pixels for one of the GS's; the GS's x = 0 is at ox of its pixels */
    bool fine;                          /* 16 bits a channel */
};
bool ReadBack(Stage& st, uint32_t bp, uint32_t bw, int32_t x, int32_t y, int32_t w, int32_t h, Readback* o);

}  // namespace eg

#endif
