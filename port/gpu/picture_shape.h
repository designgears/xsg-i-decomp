/*
 * The shape and size of the picture the engine (engine/) draws beyond the GS's ([display] widescreen, [renderer] native_scale), from
 * the window's.
 */
#ifndef XSG_GPU_PICTURE_SHAPE_H
#define XSG_GPU_PICTURE_SHAPE_H

#include <cstdint>

namespace xsgshape {

/* The window, in pixels: the shape a [display] widescreen picture takes and the height native_scale = auto goes by.  Once per
   vsync. */
void SetWindow(int w, int h);
/* The picture's width now, in PS2 pixels at the 4:3 display's pixel aspect: 512 (4:3) up to 1024 (24:9); 512 while only the GS
   draws, which cannot draw wider. */
int WideW();
/* The picture shown now is a cutscene drawn narrower ([display] cutscene_shape): its width in PS2 pixels, 0 none.  Set as it is shown */
void Shown(int w);
/* What the HUD stands within: WideW, or that cutscene's width */
int ShownW();
/* [renderer] native_scale, with auto by the window's height */
int ScaleWanted();

}  // namespace xsgshape

#endif
