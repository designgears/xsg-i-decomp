/*
 * [display] flashes: full-screen flashes (the light of a blow in a fight, a white-out in a scene) at part of their strength, for
 * players whom bright flashes hurt.  The flash is still drawn, the picture under it only brightens less (eg_flash.cpp).
 */
#ifndef XSG_EG_FLASH_H
#define XSG_EG_FLASH_H

#include "eg_frame.h"

namespace eg::flash {

/* How much of a flash's light is left, 1: all of it, as the game draws it.  Read once per picture. */
float Strength();
/* A prim drawn onto the screen: if it lightens all of it, its light is cut to `strength` (its vertices, a copy of the frame's) */
void Soften(const Prim& p, PrimVertex* v, float strength);

}  // namespace eg::flash

#endif
