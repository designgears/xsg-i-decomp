/*
 * The 3D picture's last touches before the interface is drawn over it (port/docs/ENGINE.md): depth of field in cutscene close-ups
 * ([renderer] depth_of_field) and a gentle film look ([renderer] color_grade).  Both run in picture::Convert on the scene at the window's
 * size, so no text, menu or subtitle is blurred or graded.
 */
#ifndef XSG_EG_POST_H
#define XSG_EG_POST_H

#include "eg_side.h"

namespace eg::post {

void Init(Vulkan::Device& dev);
/* Once a picture, before it is built: whether either is wanted (depth of field asks for the side targets) */
bool Wanted();
/* The light's hook (eg_light.cpp), each picture: its camera's lens and whether it is a cutscene's, for Lay */
void Saw(const SceneState& s);
/* Onto img (the window's size, GENERAL, storage, RGBA16_UNORM), whose scene was drawn sw x sh; with no pass open.  sides: the last
   picture's, null when nobody asked for them */
void Lay(Vulkan::CommandBuffer& cmd, const Vulkan::Image& img, const Sides* sides, uint32_t sw, uint32_t sh);

}  // namespace eg::post

#endif
