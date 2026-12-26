/* The inspector (port/docs/MENU.md "Looking inside"): a panel over the running game with the room, its people, the scripts that
 * run, the sounds and the files read, from the game's runtime/inspect.cpp (inspect_shared.h).  [display] inspector turns it on;
 * the ` key (or View with LB and RB held) opens and closes it.  It takes the input while open; the game goes on. */
#pragma once

#include "hud.h"

union SDL_Event;

namespace xsgui {

void InspectInit(void* shm_base);       // hud.cpp HudInit's
bool InspectReady();                    // [display] inspector is on
bool InspectUp();
void InspectOpen(bool open);
void InspectDraw(const HudFrame& f);    // menu.cpp's, while InspectUp and no menu is open
bool InspectEvent(const SDL_Event& e);  // ... with the window's input (the rest is pcui::Event's)
bool InspectLines();                    // the Lines tab has a switch on (and [display] inspector is): ...
void InspectWorld(const HudFrame& f);   // ... menu.cpp draws them under the HUD, while no menu, map or photo mode is up
void InspectPreview(const char* s);     // the test controller's (pcui::PreviewPress): "inspect", "inspect tab=N", "inspect lines=BITS"

}  // namespace xsgui
