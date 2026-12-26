/* See bye.h. */
#include "bye.h"

#include <cstdlib>

#ifndef _WIN32
#include <csignal>
#include <unistd.h>
#endif

namespace xsgbye {

namespace {
volatile uint32_t* g_bye;
long g_parent;
}  // namespace

void Start(volatile uint32_t* bye, long parent) {
    g_bye = bye, g_parent = parent;
    std::atexit(Leave);
}

void Leave() {
    if (g_bye) __atomic_store_n(g_bye, 1u, __ATOMIC_RELEASE);
#ifndef _WIN32
    if (g_parent > 1 && getppid() == pid_t(g_parent)) kill(pid_t(g_parent), SIGCONT);   // (nothing to a game that runs)
#endif
}

}  // namespace xsgbye
