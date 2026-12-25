/*
 * The shape and size of the picture the renderers draw beyond the GS's ([display] widescreen, [renderer] native_scale), from the
 * window's: for the classic native renderer (native.cpp) and the new one (engine/) alike.
 */
#ifndef XSG_GPU_PICTURE_SHAPE_H
#define XSG_GPU_PICTURE_SHAPE_H

#include <cstdint>

namespace xsgshape {

/* The window, in pixels: the shape a [display] widescreen picture takes and the height native_scale = auto goes by.  Once per
   vsync; true when the scale auto picks has changed. */
bool SetWindow(int w, int h);
/* The margin that widens a 512-wide frame to the window's shape, in 1x pixels on each side (the game's culling is widened by as
   much, runtime/settings.c xsg_widescreen_cull). */
uint32_t Margin();
/* The picture's width now, in PS2 pixels at the 4:3 display's pixel aspect: 512 (4:3) up to 1024 (24:9); 512 while only the GS
   draws, which cannot draw wider. */
int WideW();
/* [renderer] native_scale, with auto by the window's height */
int ScaleWanted();

}  // namespace xsgshape

#endif
