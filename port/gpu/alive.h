/* The renderer's sign of life while its window holds the main thread.
 *
 * A title bar or a window edge held with the mouse, the window's own menu (Windows) and an open menu of the menu bar (the
 * Mac) keep the thread that reads the game's pictures inside the system's loop for as long as the player likes.  The game's
 * hang watch (gpu_client.cpp Watch) would take that for a hang.  A timer of that thread, which those loops run too, counts
 * GpuShm::alive on once a second; in a real hang nothing runs it. */
#pragma once

#include <cstdint>

namespace xsgalive {

/* On the thread that has the window.  Nothing to do on Linux, where no such loop exists. */
void Start(volatile uint32_t* count);

}  // namespace xsgalive
