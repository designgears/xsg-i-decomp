/* The page that sets up a controller the game knows no layout for, or one whose buttons are wrong (pad_setup.cpp):
   press each button it asks for in turn.  The layout is saved per controller ([gamepad_mappings], xsg_input.h). */
#pragma once
#include <string>

#include "ui.h"

namespace pcui {

/* Drawn over System (page_system.cpp) in place of it while on; true: it is, the page draws nothing else. */
bool PadSetupDraw(const R& body);
bool PadSetupUp();              // on and drawn: the gamepads' buttons are its own (menu.cpp, pcui.cpp PadInput)
void PadSetupStart(int id);     // a controller of xsginput::Controllers()
/* A controller without a layout pressed something (menu.cpp): the page comes up for it, also over the game */
void PadSetupOffer(int id);
/* The controller played with was disconnected (menu.cpp): the game pauses ([gamepad] pause_on_disconnect) and says so */
void PadLost(const std::string& name);
/* Controls' row: which controllers there are, and set one up or give it back its own layout */
std::string PadSetupName();
void PadSetupMenu();

}  // namespace pcui
