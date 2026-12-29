/*
 * The light the enhanced picture has and the game has not (port/docs/spec/RENDER2_LIGHT.md): shadows of what moves (eg_light.cpp),
 * occlusion (eg_light_ao.cpp).
 */
#ifndef XSG_EG_LIGHT_H
#define XSG_EG_LIGHT_H

#include <cstdint>
#include <functional>

namespace Vulkan { class Device; class CommandBuffer; }

namespace eg {

void InitLight(Vulkan::Device& dev);
/* Before a picture is built: what the settings ask for now */
void LightSettings();
struct SceneState;
/* A pixel of the picture (its middle at .5) and its depth in the side targets -> the place in the world, homogeneous, by columns (out[c * 4 + j]
   takes coordinate c to j), and where the camera stands; false: not known in this picture */
bool PixelsToWorld(const SceneState& s, double out[16], double eye[3]);

/* eg_light_ao.cpp, for eg_light.cpp */
struct SceneState;
void InitOcclusion(Vulkan::Device& dev);
bool OcclusionSettings();               /* true: it is wanted */
void Occlusion(Vulkan::CommandBuffer& cmd, const SceneState& s);
/* renderer.reflections: floors mirror what stands on them (eg_reflect.frag); after the occlusion, onto scene.color */
void Reflect(Vulkan::CommandBuffer& cmd, const SceneState& s);
/* Distance haze ([renderer] haze): last in the light's hook, onto everything opaque and its light */
void Haze(Vulkan::CommandBuffer& cmd, const SceneState& s);
/* Surface detail ([renderer] surface_detail): first in the light's hook, grooves, relief and shine out of the textures (eg_detail.frag) */
void Detail(Vulkan::CommandBuffer& cmd, const SceneState& s);

/* People the game stands over the floor that is drawn, or a little in it, are drawn standing on it (with [renderer] shadows): so many metres lower are
   the poses to come of an actor */
float SetDownBy(uint32_t slot);

/* A figure's parts (EgPart::slot: its actor + 1) that hide what is behind them, or (see_through) those blended over what is behind them,
   and not its picture in a polished floor: draw i of the picture is one.  Its box in the world, from its bones as its shadow is fitted;
   false: none of it is drawn.  (For the enemy book, eg_book.cpp) */
bool FigurePart(const SceneState& s, uint32_t i, uint32_t slot, bool see_through = false);
bool FigureBox(const SceneState& s, uint32_t slot, float lo[3], float hi[3]);
/* The corners of the boxes round what draw i's bones move, in the world */
void PartPoints(const SceneState& s, uint32_t i, const std::function<void(float x, float y, float z)>& point);

/* eg_light_names.cpp: 1: called a lamp, a screen, a flame; -1: a ceiling, a wall, a floor; 0: the name says nothing */
int NamedGlow(const char* block, const char* texture);
bool NamedMetal(const char* block, const char* texture);

}  // namespace eg

#endif
