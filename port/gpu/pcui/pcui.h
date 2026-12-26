/* The native PC UI: the menus xsg-gpu draws and runs by itself (port/runtime/pcmenu/pm.h).
 *
 * menu.cpp calls it: Event for the window's input while a menu is open, PadFrame for the gamepad,
 * Draw once per frame inside ImGui's frame.  The pages are page_*.cpp. */
#pragma once
#include <cstdint>

#include "imgui.h"

union SDL_Event;
namespace Vulkan { class Device; class CommandBuffer; }

namespace pcui {

/* shm_base: the shared memory. */
void Init(void* shm_base);
/* The game has a native menu open: it is drawn over everything, takes all the input, and the game's picture
   is only its backdrop.  Checked once per frame (Poll) before anything else asks. */
bool Poll();
bool Active();
/* The window's events while Active: true when taken. */
bool Event(const SDL_Event& e);
/* The gamepad's buttons (SDL_GamepadButton bits, triggers as bits kPadLT / kPadRT) and left stick. */
constexpr uint32_t kPadLT = 1u << 30, kPadRT = 1u << 31;
void PadInput(uint32_t buttons, int lx, int ly);
/* The menu, or without one the notices.  w, h: ImGui's pixels; fb: framebuffer pixels per one of them. */
void Draw(ImDrawList* dl, float w, float h, float fb, double now);
/* A message from the game is up ("Autosaved."): Draw is wanted even with no menu open. */
bool NoticeUp(double now);
bool MouseInUse();             // the pointer is what was used last
/* The system screen (page_system.cpp), over whatever the game is doing: F1, Esc, View.  In the game's own menu it
   is the last page.  menu.cpp holds the game while it is wanted (GpuSettings.hold), and the game answers by opening
   PM_SCREEN_SYSTEM. */
void SystemAsk(bool open);
bool SystemWanted();
bool BindWaiting();            // a binding there waits for a key: every key is Event's then
/* The window is in the background and the game stands still: Draw says so. */
void Away(bool away);
/* A line over whatever is on the screen ("Screenshot saved."). */
void Say(const char* msg, bool bad, double now);
/* A text field is open: the window has to send what is typed (SDL_StartTextInput). */
bool TextWanted();
/* A view of its own over the window that is not one of the menus (ui/log.cpp): Event and PadInput collect its input as
   theirs, ViewBegin starts its frame with it.  ViewOpen: nothing pressed before counts. */
void ViewOpen();
void ViewBegin(ImDrawList* dl, float w, float h, float fb, double now);
/* The setup screen (setup.h) alone in the window. */
void DrawSetup(ImDrawList* dl, float w, float h, float fb, double now);
/* A key or a click, outside the menus: prompts change from the gamepad's to the keyboard's.  (The gamepad: PadInput.) */
void KeyboardUsed();
void PadUsed();                // and back: the gamepad taken up outside the menus (the field's hints)
void FieldInput(bool mouse);    // the mouse or the keyboard used outside the menus, so the field's hints follow it
void QuickKey(bool load);      // F5 / F9 in the field: the quicksave
void QuickHeal();              // H, or [game] heal_button, in the field: PM_ITEMS_HEAL with no menu ([game] quick_heal)
bool Exploring();              // the field is the player's: no fight, event, menu or large map
void NextProfile();            // the next control profile (controls.cpp), on its key or button
void MinimapSwitch();          // the minimap on or off ([display] minimap), on its key or button
/* The story's current goal over the field (hud_goal.cpp): GoalUp is part of NoticeUp, GoalShow is the Log key's (J, or
   [game] log_button), GoalDraw is Draw's with no menu open. */
bool GoalUp(double now);
void GoalShow();
void GoalDraw();
/* The first-time control hints (hud_hint.cpp): HintUp is part of NoticeUp, HintDraw is Draw's with no menu open,
   HintsAgain is Settings' "Show the hints again". */
bool HintUp(double now);
void HintDraw();
void HintsAgain();
void HintShortcutUsed();      // View with the d-pad did one of its shortcuts: their hint is done

/* The pictures of the U.M.N. text being read (GPU_MSG_UI_DOC; page_umn.cpp). */
void UmnPictures(uint32_t serial, uint32_t files, const uint8_t* payload, uint32_t len);

/* The scene behind the menu that is about to open, w x h RGB: what a save made in it will show (GPU_MSG_THUMB). */
void ScenePicture(const uint8_t* rgb, int w, int h);

/* The test controller's input (GPU_MSG_UI_PRESS). */
void PreviewPress(const char* button);   // "ok", "back", "up", "next", ... or "mouse=X/Y", "click"

}  // namespace pcui
