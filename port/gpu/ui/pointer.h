/* The native mouse, xsg-gpu's side (port/docs/MOUSE.md).
 *
 * The pointer goes to the game (gpu_ipc.h GpuMouse): its position in the game's 512 x 448
 * space, its buttons and wheel, and the [mouse] options.  What the game draws itself (the
 * original UI, the minigames, the field) it hit-tests against its own geometry
 * (port/runtime/mouse.cpp).  Where the modern UI draws something in a layout of its own
 * (choices, the title's rows, the battle's moves) it reports what the pointer is over here,
 * as ui_kind / ui_index.  Coordinates are ImGui's (window logical pixels). */
#pragma once
#include <string>
#include "imgui.h"
#include <cstdint>

namespace xsgui {

void PointerInit(void* shm_base);
/* Input (menu.cpp, while the settings menu is closed). button: SDL_BUTTON_* (1 left,
   2 middle, 3 right, 4 / 5 side). */
void PointerMove(float x, float y);
void PointerButton(int button, bool down);
void PointerWheel(float dy);
void PointerLeave();
/* The window lost the focus: the pointer is out and held buttons are released. */
void PointerFocusLost();
/* A key or gamepad button was pressed: the pointer hides until it moves again. */
void PointerHide();

/* Once per UI frame, before the HUD draws. */
void PointerBegin();
/* Something the game acts on, drawn in the UI's own layout: kind (GPU_MOUSE_UI_*), index. */
void PointerHit(ImVec2 a, ImVec2 b, int kind, int index);
/* A UI panel on screen: the 3D scene under it is not pickable. */
void PointerBlock(ImVec2 a, ImVec2 b);
/* A clickable area that opens the system screen (the pause card's Settings). */
void PointerSettings(ImVec2 a, ImVec2 b);
/* The minimap: a click on it is xsg-gpu's (it opens the large map), not the game's.  Clicked: once a click. */
void PointerMap(ImVec2 a, ImVec2 b);
bool PointerMapClicked();
/* Fast-forward's button (beside Hold to skip, with the mouse): a click on it is xsg-gpu's.  Clicked: once a click. */
void PointerTurbo(ImVec2 a, ImVec2 b);
bool PointerTurboClicked();
/* After the draws: publishes the pointer.  (gx, gy, gw, gh): the game picture on screen (its 4:3 part); blocked: a
   native menu is open.  True when the system screen should open. */
bool PointerEnd(float gx, float gy, float gw, float gh, bool blocked);
/* Whether the OS pointer should show. */
bool PointerVisible();
/* The pointer is over something clickable (the hand cursor). */
bool PointerHot();
/* Under the hand, a door (1) or a terminal, desk or switch (2), which have no outline (GpuMouse g_use), else 0; *at: the pointer, window px. */
uint32_t PointerUse(ImVec2* at);
/* Hold to skip (gpu_ipc.h GpuMouse g_skip): bits 0-7 progress, bit 8 a skippable scene, bit 9 show. */
uint32_t PointerSkip();
/* The movie caption the game asks for now (GpuMouse g_caption; UTF-8, '\n' between lines), "" none. */
const std::string& PointerCaption();
/* The new engine (engine/eg_mouse.cpp): the pointer in the game's 512 x 448 frame (x may lie in the
   widescreen margins, < 0 or >= 512; false when the mouse is off, outside, or over a UI panel), the object ids the game wants outlined, and the object id it found
   under the pointer (-1 unknown: no native frame). */
bool PointerGame(int* x, int* y);
void PointerOutlineIds(int* selected, int* hovered);
/* The inspector's (ui/inspect.cpp): an object id outlined as the selected one instead of the game's, 0 none */
void PointerMark(int id);
void PointerSetPick(int id);
/* The engine's shadows (engine/eg_light.cpp): the object ids (bit = id) it saw and cast no shadow for, to the game (GpuMouse.marks) */
void PointerSetMarks(const uint32_t* mask8);
/* Actors (bit = index) the renderer outlines when they are under the pointer, without waiting for the game. */
void PointerHoverable(uint32_t* mask8);
/* Last frame's report: the pointer was over the hit (kind, index); *pressed: with the left
   button held.  The HUD draws its hover state from this. */
bool PointerHovered(int kind, int index, bool* pressed);

}  // namespace xsgui
