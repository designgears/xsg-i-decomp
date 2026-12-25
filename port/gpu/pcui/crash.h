/* The crash screen (port/docs/MENU.md, When the game stops): the game stopped with a fault and waits for xsg-gpu to end
 * (port/runtime/crash.c).  It says so in plain words, which save the player goes on from, and where the report is, until
 * the player closes it.  xsg_gpu.cpp Renderer::Crash drives it as it drives the setup screen. */
#pragma once

#include "crash_shared.h"

namespace pcui {

void CrashOpen(const GpuCrash& c);
bool CrashUp();
bool CrashClosed();
/* The buttons, also for the test hook (menu_test_set CRASH=...): "folder", "close". */
void CrashPress(const char* button);

}  // namespace pcui
