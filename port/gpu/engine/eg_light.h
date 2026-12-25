/*
 * The light the enhanced picture has and the game has not (port/docs/spec/RENDER2_LIGHT.md): shadows of what moves (eg_light.cpp),
 * occlusion (eg_light_ao.cpp).
 */
#ifndef XSG_EG_LIGHT_H
#define XSG_EG_LIGHT_H

namespace Vulkan { class Device; class CommandBuffer; }

namespace eg {

void InitLight(Vulkan::Device& dev);
/* Before a picture is built: what the settings ask for now */
void LightSettings();

/* eg_light_ao.cpp, for eg_light.cpp */
struct SceneState;
void InitOcclusion(Vulkan::Device& dev);
bool OcclusionSettings();               /* true: it is wanted */
void Occlusion(Vulkan::CommandBuffer& cmd, const SceneState& s);

/* eg_light_names.cpp: 1: called a lamp, a screen, a flame; -1: a ceiling, a wall, a floor; 0: the name says nothing */
int NamedGlow(const char* block, const char* texture);

}  // namespace eg

#endif
