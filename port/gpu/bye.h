/* How xsg-gpu ends, for the game (gpu_client.cpp CheckChild).
 *
 * Every end of its own marks GpuShm::bye: a return from main and exit() (an atexit handler), SaveAndEnd and the other _Exit's
 * (Leave).  An xsg-gpu that was up and ended without it was ended from outside (SIGKILL, the kernel short of memory, Task
 * Manager), and the game starts it again as after a crash.  Leave also continues a game that is stopped (SIGSTOP, a terminal's
 * Ctrl+Z): it then sees the window's end and ends too, where it would stay behind stopped for good. */
#pragma once

#include <cstdint>
#include <string>

namespace xsgbye {

/* Once the shared memory is mapped; parent: the game's pid (POSIX), 0 where there is none to continue. */
void Start(volatile uint32_t* bye, long parent);
void Leave();

/* The run's mark beside the settings (settings.ini.running), taken away by Leave: made by the run's first xsg-gpu (first: not
   one started again after a crash), which remembers whether the last run left one: it had no end of its own (a power cut, the
   PC's own end, both processes killed). */
void Mark(const std::string& settings, bool first);
bool Unclean();   // so, until the title is left (ui/title.cpp says it there)
void Drop();      // the mark taken away now: the run ends as the player asked, by a way that may not reach Leave
void Seen();

}  // namespace xsgbye
