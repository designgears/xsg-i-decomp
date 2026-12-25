/* What the mouse can use in the field (port/docs/MOUSE.md): people, symbols (save points, shops, exits),
   boxes and switches, doors, and the floor's button locators (a terminal, a desk).  mouse.cpp walks the player
   there; this file knows the game's data. */
#pragma once

#include <cstdint>

struct FieldUse {
    int kind = 0;           // 0 nothing, then the kinds below
    int index = -1;         // the actor, the map unit or the locator
    int id = 0;             // its object id when its model draws one (the outline), else 0
    float x = 0, z = 0;     // where to walk
    float fx = 0, fz = 0;   // what to face there
    float arrive = 0.35f;   // close enough to stop walking
};
enum { kUsePerson = 1, kUseSymbol, kUseBox, kUseDoor, kUseSpot };

// the camera's projection onto the game's 512 x 448 picture (mouse.cpp)
bool FieldProject(const uint8_t* cam, float x, float y, float z, float* sx, float* sy);
// an object id drawn in the last few frames (mouse.cpp, from the model slots)
bool FieldIdDrawn(int id);

// the usable thing under the pointer (px, py in game pixels; pick: the engine's object id, -1 without it)
FieldUse FieldUseAt(const uint8_t* cam, const float* player, int pick, float px, float py);
// the object ids of every usable thing, for the renderer to outline at once under the pointer
void FieldUseIds(const float* player, uint32_t* bits);
// still there and usable (a person may walk off, a box be opened)
bool FieldUseStill(const FieldUse& u, const float* player);
// CIRCLE now would use exactly this one (game.c GameFieldUseNow, and her distance to a symbol or door)
bool FieldUseReady(const FieldUse& u, const float* player);
