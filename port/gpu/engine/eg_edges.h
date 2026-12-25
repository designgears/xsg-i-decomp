/*
 * Where a field room's set ends beside the 4:3 picture (port/docs/CAMERA.md): what lies beyond it is black, and the set's cut edge fades
 * into that softly, rather than a sky nobody inside sees at 4:3, or a hard end.  Beside 4:3 only: what the original shows is not touched.
 */
#ifndef XSG_EG_EDGES_H
#define XSG_EG_EDGES_H

#include "eg_side.h"

namespace eg::edges {

void Init(Vulkan::Device& dev);
/* This picture wants it: a field room by the game's camera, wider than 4:3, whose set ends there, or any when the side targets are drawn
   anyway (sides: others want them) */
bool Wanted(const Frame& f, float wide, bool sides);
/* How many pixels of a picture w wide lie beside 4:3 on each side; the side targets there are all it reads, up to that column */
uint32_t Beside(uint32_t w, float wide);
/* After the last opaque surface (what is seen through it, smoke, glass, comes over the black), with no pass open */
void Lay(Vulkan::CommandBuffer& cmd, const SceneState& s);

}  // namespace eg::edges

#endif
