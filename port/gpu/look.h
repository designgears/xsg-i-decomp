/*
 * The third-person camera (port/runtime/freecam.c) in the pictures between the game's ([display] frame_rate,
 * port/docs/NATIVE_RENDERER.md §11).  The world in them is one picture of the game's behind; whoever turns the camera
 * would feel that.  So she and what the camera does by itself come from the two game pictures, and the mouse as it is now.
 */
#ifndef XSG_LOOK_H
#define XSG_LOOK_H

#include "hud_shared.h"
#include "native.h"

namespace xsglook {

/* The camera's own account (HudShared look) of a picture whose camera is at `at` (camera -> world).  False: it had another camera. */
bool Find(const HudShared& hud, const float at[4][4], HudLook* out);
/* Where it is at t between two of them, with the mouse's sums (xsg_input.h LookSums) as they are now.  dist: how far from her it was in
   the picture before, `ms` ago, and is now; < 0: there was none. */
xsgnative::Eye Between(const HudLook& a, const HudLook& b, double t, const double mouse[2], double* dist, double ms);

}  // namespace xsglook

#endif
