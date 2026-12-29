/*
 * The draws a picture's parts come to (eg_scene.cpp makes them from the models), for all who draw parts: the picture itself, the
 * side targets and Light's maps (eg_side.cpp).
 */
#ifndef XSG_EG_DRAW_H
#define XSG_EG_DRAW_H

#include "command_buffer.hpp"
#include "device.hpp"
#include "eg_frame.h"
#include "eg_prim.h"
#include "eg_surface.h"

namespace xsgsky { struct Sky; }

namespace eg {

/* What kind of surface a draw is (RENDER2.md A3) */
enum class Class : uint8_t {
    kOpaque = 0, kCutout = 1,
    kCover = 2,         /* blended, but with depth: the figures' hair */
    kBlended = 3, kAdditive = 4, kSubtractive = 5, kShadow = 6, kSky = 7,
};
enum : uint8_t { kGlows = 1, kGlass = 2, kFigure = 4, kFace = 8, kBeside = 16,      /* flags beside it; kBeside: EG_KIND_BESIDE */
                 kMarkOnly = 32, kNoAlpha = 64,                      /* FBA under a blend that reads the alpha: the mark, the colour (Add) */
                 kMetal = 128 };                                     /* named metal by the artists: bit 8 of the side targets' class (eg_detail.frag) */

struct GpuDraw { int32_t at[4], mode[4], wrap[4], region[4], window[4]; float fogcol[4], pic[4]; int32_t side[4]; };       /* eg_texture.glsl */
struct Draw {
    uint32_t first, n;
    int32_t base;                       /* vertices */
    bool own;                           /* vertices made for this picture (morphed) */
    std::shared_ptr<Image> image;
    surface::Look look;                 /* what to read in place of the image, or nothing */
    std::shared_ptr<xsgsky::Sky> sky;   /* one of the game's skies, drawn better ([renderer] sky) */
    int32_t source;                     /* or the buffer that is the texture, -1: none */
    State s;
    uint32_t part;                      /* in Frame::parts */
    Class cls;
    uint8_t flags;
    int8_t strip;                       /* 0 the surface; 1, 2: what is laid over it a second time */
    bool screen;                        /* into the picture, not a work buffer */
    struct Piece { uint32_t n; bool solid; };
    Piece pieces[4] = {};               /* its indices in turn, each drawn with or without discard (eg_scene.cpp Pieces); none: all with */
    uint8_t npieces = 0;
    bool fringe = false;                /* a hair card's soft edges, drawn after the last surface that covers (eg_kind.h) */
    bool Mapped() const { return look.normals || look.metal_rough || look.surface.kind; }    /* drawn by the programs of MAPS (eg_part.frag) */
};
struct Built {
    std::vector<float> quads;
    std::vector<GpuDraw> gpu;
    std::vector<Draw> draws;
    std::vector<Vertex> own;
    uint32_t unnamed;                   /* draws left out because nobody knows their texture */
};
struct PartBuffers { Vulkan::BufferHandle quads, gpu, own; };

/* The state a draw of parts needs, whatever the program: buffers, vertices, no culling */
void Bind(Vulkan::CommandBuffer& cmd, const PartBuffers& pb);
/* ... and the draw: its texture, its vertices */
void Issue(Vulkan::CommandBuffer& cmd, const PartBuffers& pb, const Draw& d, uint32_t index);
/* ... of n of its indices from first on */
void Issue(Vulkan::CommandBuffer& cmd, const PartBuffers& pb, const Draw& d, uint32_t index, uint32_t first, uint32_t n);
/* Where the vertices of a draw go in a picture w x h pixels large (eg_part.vert, Pass::target); wide: how much it shows of the GS's */
void Place(const Stage& st, const State& s, uint32_t w, uint32_t h, float target[4]);

}  // namespace eg

#endif
