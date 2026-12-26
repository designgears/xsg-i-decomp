/* One game per settings file: a second start while the first runs (a launcher clicked twice) says so and ends, instead of a
 * second window that plays along and writes the same settings and autosaves.  Runs with settings of their own (tests, a
 * second profile) are not held up. */
#pragma once

#include <cstdint>
#include <string>

namespace xsgonce {

/* False: another xsg-gpu holds these settings; the player was told, and this one ends with XSG_GPU_RUNNING.  The lock
   is a file beside the settings (settings.ini.lock), held until this process ends, a crash included.
   quiet: no message box (headless runs).  ready: GpuShm::ready, told that the player reads the box. */
bool Take(const std::string& settings, bool quiet, volatile uint32_t* ready);

}  // namespace xsgonce
