/*
 * xsg-gpu native renderer: the skies (sky.h).  They are drawn like the rest of the scenery, with native.vert and native.frag, but for
 * what native_sky.glsl adds.
 */
#ifndef XSG_GPU_NATIVE_SKY_H
#define XSG_GPU_NATIVE_SKY_H

#include "sky.h"

namespace xsgsky {

void Init(Vulkan::Device* dev);
void MidInit();   // the programs of in-between pictures
/* The program for its batches and what that reads (Give). */
void Bind(Vulkan::CommandBuffer& cmd, const Sky& sky, const float (*vp)[4], const float (*inv)[4], double frame, int scale, bool mid, bool late);

}  // namespace xsgsky

#endif
