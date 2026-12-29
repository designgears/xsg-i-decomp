/* One game per settings file.  See once.h. */
#include "once.h"

#include <SDL3/SDL.h>
#include "gpu_ipc.h"
#include "xsg_lang.h"

#include <cstdio>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#endif

namespace xsgonce {

bool Take(const std::string& settings, bool quiet, volatile uint32_t* ready) {
    const std::string lock = settings + ".lock";
#ifdef _WIN32
    const int n = MultiByteToWideChar(CP_UTF8, 0, lock.c_str(), -1, nullptr, 0);
    std::wstring w(n > 0 ? n : 1, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, lock.c_str(), -1, w.data(), n);
    // no sharing: a second open fails while this process lives; Windows closes the handle when it ends
    const auto Held = [&w] {
        return CreateFileW(w.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr) ==
                   INVALID_HANDLE_VALUE && GetLastError() == ERROR_SHARING_VIOLATION;
    };
#else
    const int fd = open(lock.c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0644);
    const auto Held = [fd] { return fd >= 0 && flock(fd, LOCK_EX | LOCK_NB) != 0; };   // (the descriptor stays open: the lock lasts as long as this process)
#endif
    // started again right after quitting: the game before may still be ending (saving, letting go of the card), so it gets a moment.
    // A folder that takes no file (read-only): no lock, and the game runs as before.
    const uint64_t end = SDL_GetTicks() + 6000;
    bool held = Held();
    while (held && SDL_GetTicks() < end) SDL_Delay(100), held = Held();
    if (!held) return true;
    std::fprintf(stderr, "[xsg-gpu] another copy of the game runs with %s: this one ends\n", settings.c_str());
    if (quiet) return false;
    __atomic_store_n(ready, XSG_GPU_READY_TELLS, __ATOMIC_RELEASE);   // (the game waits for this process's end, not for its 20 seconds)
    if (const char* b = SDL_GetBasePath(); b && *b) xsg_lang_set_base(b);
    xsg_lang_poll();   // ([display] language: the settings are read by now)
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_INFORMATION, "Xenosaga Episode I Redux",
                             _("Xenosaga Episode I Redux is already running. Switch to its window to go on playing."), nullptr);
    return false;
}

}  // namespace xsgonce
