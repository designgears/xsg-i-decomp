/* See bye.h. */
#include "bye.h"

#include <cstdio>
#include <cstdlib>
#include <string>

#ifndef _WIN32
#include <csignal>
#include <unistd.h>
#endif

namespace xsgbye {

namespace {
volatile uint32_t* g_bye;
long g_parent;
std::string g_mark;
bool g_unclean;
}  // namespace

void Start(volatile uint32_t* bye, long parent) {
    g_bye = bye, g_parent = parent;
    std::atexit(Leave);
}

void Mark(const std::string& settings, bool first) {
    g_mark = settings + ".running";
    if (std::FILE* f = first ? std::fopen(g_mark.c_str(), "r") : nullptr) {
        g_unclean = true, std::fclose(f);
        std::fprintf(stderr, "[xsg-gpu] the last run had no end of its own (%s was left): the title says so\n", g_mark.c_str());
    }
    if (std::FILE* f = std::fopen(g_mark.c_str(), "a")) std::fclose(f);   // (a folder that allows no writing: never a word)
}
bool Unclean() { return g_unclean; }
void Seen() { g_unclean = false; }
void Drop() {
    if (!g_mark.empty()) std::remove(g_mark.c_str());
}

void Leave() {
    if (g_bye) __atomic_store_n(g_bye, 1u, __ATOMIC_RELEASE);
    Drop();
#ifndef _WIN32
    if (g_parent > 1 && getppid() == pid_t(g_parent)) kill(pid_t(g_parent), SIGCONT);   // (nothing to a game that runs)
#endif
}

}  // namespace xsgbye
