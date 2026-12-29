/*
 * Where the light comes from that a room is painted with (port/docs/spec/RENDER2_LIGHT.md L12).
 */
#ifndef XSG_EG_PAINT_H
#define XSG_EG_PAINT_H

#include <cstdint>

namespace eg {
struct SceneState;
namespace paint {

/* The room's parts in this picture: what is new of them is kept, for the thread that looks for the light */
void See(const SceneState& s);
/* Toward the light at a place 1 m over the floor, y up: as long as the paint is sure of it (0: says nothing, 1: sure), 0 until it is known */
struct Told { float x, y, z; };
Told Toward(float x, float y, float z);

/* The room's level floors at a place: the highest at y (a centimetre and a half is let through) or under it, the lowest solid one over it that
   is no water; -1e30, 1e30: none.  false: the room has none there.  The picture's thread only */
bool Ground(float x, float y, float z, float* under, float* over);

/* A block of the room that has moved: a lift, a door */
bool Moves(uint32_t mesh);

}  // namespace paint
}  // namespace eg

#endif
