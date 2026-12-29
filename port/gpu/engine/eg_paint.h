/*
 * Where the light comes from that a room is painted with (port/docs/spec/RENDER2_LIGHT.md L12).
 */
#ifndef XSG_EG_PAINT_H
#define XSG_EG_PAINT_H

namespace eg {
struct SceneState;
namespace paint {

/* The room's parts in this picture: what is new of them is kept, for the thread that looks for the light */
void See(const SceneState& s);
/* Toward the light at a place 1 m over the floor, y up: as long as the paint is sure of it (0: says nothing, 1: sure), 0 until it is known */
struct Told { float x, y, z; };
Told Toward(float x, float y, float z);

}  // namespace paint
}  // namespace eg

#endif
