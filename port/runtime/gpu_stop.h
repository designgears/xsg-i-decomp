/* The game stops because its renderer cannot start or come back: what the player is told (gpu_stop.cpp) */
#pragma once

#include <string>

namespace xsggpu {
/* WHY in the player's words: a report (crash.c), the words on stderr, and a message box shown by BIN (xsg-gpu --message)
   unless headless; returns once the player has closed it.  The caller then ends the game. */
void Tell(const char* why, const std::string& bin);
}
