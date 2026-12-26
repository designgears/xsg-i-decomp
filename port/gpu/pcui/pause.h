/* The native PC UI: the pause page (page_pause.cpp), what the system screen first shows over a running game, and what
 * it takes from the settings (page_system.cpp). */
#pragma once
#include "ui.h"

namespace pcui {

/* What the player chose on it */
enum class PauseGo { kStay, kSettings, kBindings };
/* The calm list (Resume, Settings, Controls, Help, Load, the ways out), the controls at a glance, or the saves to load.  Resume and the ways out it does
   itself; Back on the list is pcui.cpp's (it closes), on the controls it goes back to the list. */
PauseGo PausePage(const R& body);
void PauseBack();                  // the settings went back to it: the list, with the focus on Settings
const char* PauseTitle();          // the header's: "Paused", "Controls", "Help", "Load"
const char* SysTitle();            // page_system.cpp: the same, or "Settings"
/* Moving, talking, the menu, pause and fast-forward, by the device in use, at r's top left (the new game's screen); returns the height */
float FirstControls(const R& r);
/* The pause button of the device in use (Esc, or the pad's), centred on cy from x; returns its width */
float PauseButton(float x, float cy, float h, bool draw = true);

/* page_system.cpp's, for it */
bool InTheater();                  // a scene of the Theater plays (pm_theater.h): there is nothing to lose
void QuitToTitle();                // asks first where something is lost; from the Theater, back to it
void QuitDesktop();
bool RestartPending();
void RestartNow();                 // asks first

}  // namespace pcui
