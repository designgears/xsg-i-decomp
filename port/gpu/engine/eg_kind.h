/*
 * Hair, skin, cloth and eyes of a mod's models (MODS.md "Models", hair, skin, cloth and eyes; eg_surface.h Surface says which a draw is): what
 * eg_kind.glsl needs beside the draw, and the shadow such a figure throws on itself.  Nothing here runs in a picture without them.
 *
 * Hair is drawn twice.  Its core, alpha of a half and more, is a cut-out like the game's own: it has depth, so everything that asks for
 * depth (shadows, occlusion, outlines, edge smoothing) sees one clean surface, in any order of the cards.  Its soft edges are blended over
 * the finished opaque picture, tested against that depth and writing none, their alpha stretched so that it reaches 1 where the core begins.
 */
#ifndef XSG_EG_KIND_H
#define XSG_EG_KIND_H

#include <cstdint>

namespace Vulkan { class Device; class CommandBuffer; class ImageView; }

namespace eg {
struct Built;
struct Draw;
struct GpuDraw;
struct SceneState;
struct State;

namespace kind {

void Init(Vulkan::Device& dev);
/* The state a hair card's core, or its edges, are drawn with, out of its part's */
State Hair(const State& s, bool edges);
/* The draw's place for what eg_kind.glsl reads (GpuDraw::pic[3]); the shadow is put in by Plan */
void Add(Built& b, const Draw& d, GpuDraw& g);
/* When all parts are built, before their numbers go to the card: whose shadow falls on itself, along which light */
void Plan(Built& b, const SceneState& s);
/* Before the picture's first draw, with no pass open: those shadow maps */
void Shadows(Vulkan::CommandBuffer& cmd, const SceneState& s);
/* What the shader reads as the shadow map */
const Vulkan::ImageView& Map();

}  // namespace kind
}  // namespace eg

#endif
