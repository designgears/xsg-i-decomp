/*
 * [mouse] pointer_size: the mouse pointer drawn larger than the system's, for players who lose sight of it.  An arrow, and the hand
 * over what can be clicked: white with a black edge, as the usual ones, smooth at any size (pointer_art.cpp).
 */
#pragma once

#include <cstdint>
#include <vector>

namespace pcui {

struct PointerArt {
    int w = 0, h = 0, hot_x = 0, hot_y = 0;   // the point that clicks
    std::vector<uint32_t> argb;               // rows of w, 0xAARRGGBB, not premultiplied
};
/* scale 1 is the size of the system's own at 100% */
PointerArt DrawPointer(bool hand, float scale);
/* What [mouse] pointer_size asks for: 0 the system's own pointer, else the scale */
float PointerScale();

}  // namespace pcui
