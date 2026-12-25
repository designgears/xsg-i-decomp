/* The native PC UI: the pause page (page_pause.cpp), what the system screen first shows over a running game, and what
 * it takes from the settings (page_system.cpp). */
#pragma once
#include "ui.h"

namespace pcui {

/* What the player chose on it */
enum class PauseGo { kStay, kSettings, kBindings };
/* The calm list (Resume, Settings, Controls, the ways out), or the controls at a glance.  Resume and the ways out it does
   itself; Back on the list is pcui.cpp's (it closes), on the controls it goes back to the list. */
PauseGo PausePage(const R& body);
void PauseBack();                  // the settings went back to it: the list, with the focus on Settings
const char* PauseTitle();          // the header's: "Paused", "Controls"
const char* SysTitle();            // page_system.cpp: the same, or "Settings"
/* Moving, talking, the menu, pause and fast-forward, by the device in use, at r's top left (the new game's screen); returns the height */
float FirstControls(const R& r);

/* page_system.cpp's, for it */
bool InTheater();                  // a scene of the Theater plays (pm_theater.h): there is nothing to lose
void QuitToTitle();                // asks first where something is lost; from the Theater, back to it
void QuitDesktop();
bool RestartPending();
void RestartNow();                 // asks first

}  // namespace pcui
