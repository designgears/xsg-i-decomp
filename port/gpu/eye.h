/* Where the camera is in a picture between the game's ([display] frame_rate): for the classic native renderer and the new one alike. */
#ifndef XSG_EYE_H
#define XSG_EYE_H

namespace xsglook {

/* The camera where it is, instead of on the way between the two pictures': for a player who turns it.  Both camera -> world: where the
   newer picture has it, and now; zoom: the lens against the newer picture's. */
struct Eye { float newer[4][4], now[4][4], zoom; };

}  // namespace xsglook

#endif
