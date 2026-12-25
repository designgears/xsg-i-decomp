/*
 * [display] color_safe: the marks that tell things apart by colour alone, in colours that red-green and blue-yellow color blindness
 * keep apart (after Okabe and Ito), and with a shape beside the colour where it is all there was.  Off: the interface's own colours.
 */
#pragma once

#include "imgui.h"

namespace pcui::safe {

bool On();
ImU32 Friend();                 // people on the maps, the party's side of the target bar
ImU32 Foe();                    // enemies on the maps, the enemies' side
ImU32 Lost();                   // what an HP or EP bar just lost
ImU32 Up();                     // a good state, faster turns
ImU32 Down();                   // a bad state, slower turns
/* A move's kind (battle.cpp): 0 physical, 1 Ether, 2 a command */
ImU32 MoveKind(int kind, ImU32 own);

}  // namespace pcui::safe
