/*
 * What light, anti-aliasing in time and picking want to know of a pixel's surface beside its colour (RENDER2.md A4), and the parts drawn
 * from any other view (shadow maps).  Nobody asks: nothing is drawn, and the picture is the same to the bit.
 *
 * The side targets are filled by a pass of their own before the picture's: the opaque and cut-out parts once more, with a depth of their own.
 */
#ifndef XSG_EG_SIDE_H
#define XSG_EG_SIDE_H

#include <functional>

#include "eg_draw.h"
#include "eg_time.h"

namespace eg {

/* All of the scene's size and `margin` more on each side, in GENERAL layout, to be read by every stage: a pixel of the scene is at
   (x + margin, y + margin) in them */
struct Sides {
    Vulkan::ImageHandle depth;          /* D32F, Z / 2^24, larger is nearer; 0: nothing there.  Of the opaque and cut-out surfaces only */
    Vulkan::ImageHandle base;           /* RGBA8: the texture before any light; a = Class | flags << 4 */
    Vulkan::ImageHandle normal;         /* RG16_SNORM: of the world, octahedral, toward the camera */
    Vulkan::ImageHandle motion;         /* RG16F: where this point was in the picture presented last, less where it is; pixels; NaN: not known */
    Vulkan::ImageHandle object;         /* R16_UINT: number in Frame::parts + 1 (its slot, block and flags stand there); 0: none */
    Vulkan::ImageHandle share;          /* RG8: the part of the pixel's light that is ambient, and that of light 0, both without the fog's part; what glows: 0 */
    uint32_t margin = 0;
};

/* A picture that is being drawn, for whoever takes part in it */
struct SceneState {
    uint32_t w, h;                      /* of all targets */
    float sx, sy, wide;                 /* pixels of ours for one of the GS's; the picture's width in the GS's */
    const Frame* frame;
    const EgCamera* cam;                /* the one most parts are seen by; null: none */
    const Built* built;                 /* the draws, in order */
    const Sides* sides;                 /* null: nobody asked */
    const Vulkan::Image* color;         /* the buffer the picture is in, RGBA8 or (not exact) RGBA16_UNORM (AfterOpaque) */
    PartBuffers parts;
};

void InitSides(Vulkan::Device& dev);
/* Who needs them says so, once for all: each its own bit.  (Light 1, Picture 2, picking 4, tests 8, the enemy book 16, soft
   particles 32, the edges 64: when they are alone, only what they read is drawn; glow 128, depth of field 256, edge smoothing over time 512.) */
void WantSides(uint32_t who, bool on);
bool SidesWanted();
/* Occlusion looks beyond the picture's edge: the targets get a margin, so that it does not change when something comes into view */
void WantMargin(bool on);

/* The class of a draw, by its registers */
Class ClassOf(const State& s, bool shadow, bool sky);

/* What the last picture had; null: nobody asked, or there was none */
const Sides* LastSides();
/* eg_scene.cpp: before the first draw */
void DrawSides(Stage& st, SceneState& scene);

/* Called where the last opaque surface of the picture has been drawn and what is seen through begins, with no pass open.  Light's:
   it may write scene.color, which it leaves in GENERAL layout.  Null: nobody. */
extern std::function<void(Vulkan::CommandBuffer& cmd, const SceneState& scene)> g_after_opaque;
/* Called before the picture's first draw, with no pass open: shadow maps.  Null: nobody. */
extern std::function<void(Vulkan::CommandBuffer& cmd, const SceneState& scene)> g_before;
/* Called after the picture's last draw, with no pass open: the enemy book's pictures (eg_book.cpp).  Null: nobody. */
extern std::function<void(Vulkan::CommandBuffer& cmd, const SceneState& scene)> g_after;

/* The parts' depth from another view.  The caller has begun a pass with a depth attachment (and none for colour), and set viewport, scissor,
   depth test and compare, depth bias and culling as he wants them; this sets program, buffers and draws.
   view: world -> clip as Vulkan has it (depth 0 to 1), by columns.  `which`: the number of a draw in scene.built->draws; those that do not
   cover (blended, shadows, the sky, second strips) are never asked for.
   other: a second depth of the same size; only what has a smaller (kLess) or a greater depth than it (kGreater) is drawn. */
enum class Against { kNothing = 0, kLess = 1, kGreater = 2 };
void DrawParts(Vulkan::CommandBuffer& cmd, const SceneState& scene, const float view[16], const std::function<bool(uint32_t)>& which,
               const Vulkan::ImageView* other = nullptr, Against against = Against::kNothing);
/* model -> world of a part, by columns; false: it is not seen by a camera (a shadow's silhouette) */
bool ToWorld(const EgPart& p, const EgCamera& cam, float world[16]);

}  // namespace eg

#endif
