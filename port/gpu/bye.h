/* How xsg-gpu ends, for the game (gpu_client.cpp CheckChild).
 *
 * Every end of its own marks GpuShm::bye: a return from main and exit() (an atexit handler), SaveAndEnd and the other _Exit's
 * (Leave).  An xsg-gpu that was up and ended without it was ended from outside (SIGKILL, the kernel short of memory, Task
 * Manager), and the game starts it again as after a crash.  Leave also continues a game that is stopped (SIGSTOP, a terminal's
 * Ctrl+Z): it then sees the window's end and ends too, where it would stay behind stopped for good. */
#pragma once

#include <cstdint>

namespace xsgbye {

/* Once the shared memory is mapped; parent: the game's pid (POSIX), 0 where there is none to continue. */
void Start(volatile uint32_t* bye, long parent);
void Leave();

}  // namespace xsgbye
