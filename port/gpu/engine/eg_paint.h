/*
 * Where the light comes from that a room is painted with (port/docs/spec/RENDER2_LIGHT.md L12).
 */
#ifndef XSG_EG_PAINT_H
#define XSG_EG_PAINT_H

#include <cstdint>
#include <vector>

namespace eg {
struct SceneState;
namespace paint {

/* The room's parts in this picture: what is new of them is kept, for the thread that looks for the light */
void See(const SceneState& s);
/* Toward the light at a place 1 m over the floor, y up: as long as the paint is sure of it (0: says nothing, 1: sure), 0 until it is known */
struct Told { float x, y, z; bool whole = false; };         /* whole: all that is to be known there is */
Told Toward(float x, float y, float z);

/* The air round a place, lit where the paint under it or beside it is bright (eg_beam.cpp): a box of kWide x kTall x kWide bits of kBit metres,
   x first, then y, then z; RGBA8.  Made on a thread; true: *out is new since *serial.  The picture's thread only */
struct Air {
    static constexpr int kWide = 72, kTall = 24;
    static constexpr float kBit = 0.75f;
    int32_t at[3];                      /* its corner, in bits */
    std::vector<uint32_t> rgba;
    bool any;                           /* something in it is lit */
    float share;                        /* how much of the air over floors is lit, 0..1 */
};
bool AirRound(const float mid[3], uint32_t* serial, Air* out);

/* The room's level floors at a place: the highest at y (a centimetre and a half is let through) or under it, the lowest solid one over it that
   is no water; -1e30, 1e30: none.  false: the room has none there.  The picture's thread only */
bool Ground(float x, float y, float z, float* under, float* over);

/* Counts the rooms: what was found in one says nothing in the next */
uint32_t Rooms();

/* A block of the room that has moved: a lift, a door */
bool Moves(uint32_t mesh);

}  // namespace paint
}  // namespace eg

#endif
