/* xsg-gpu on macOS: see mac.h. */
#include "mac.h"

#include <SDL3/SDL.h>
#include <mach-o/dyld.h>
#include <sys/event.h>
#include <sys/stat.h>

#include <climits>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <thread>
#include <unistd.h>

namespace xsgmac {

void EndWithParent(pid_t parent) {
    const int kq = kqueue();
    struct kevent ev;
    EV_SET(&ev, parent, EVFILT_PROC, EV_ADD | EV_ONESHOT, NOTE_EXIT, 0, nullptr);
    if (kq < 0 || kevent(kq, &ev, 1, nullptr, 0, nullptr) < 0) {   // gone already (or no kqueue): the vsync loop's getppid() check
        if (kq >= 0) close(kq);
        return;
    }
    std::thread([kq] {
        struct kevent got;
        while (kevent(kq, nullptr, 0, &got, 1, nullptr) < 0) {}
        kill(getpid(), SIGTERM);
    }).detach();
}

namespace {
bool Exists(const std::string& p) {
    struct stat st;
    return stat(p.c_str(), &st) == 0;
}
}  // namespace

void UseBundledVulkan() {
    char raw[PATH_MAX], real[PATH_MAX];
    uint32_t n = sizeof raw;
    if (_NSGetExecutablePath(raw, &n) != 0 || !realpath(raw, real)) return;
    std::string dir = real;
    dir.resize(dir.rfind('/'));
    // a folder with xsg-gpu and its libraries, or an app's Contents/MacOS with them in Contents/Frameworks
    for (const std::string& d : {dir, dir + "/../Frameworks"}) {
        if (!Exists(d + "/libvulkan.1.dylib")) continue;
        if (!std::getenv("GRANITE_VULKAN_LIBRARY")) setenv("GRANITE_VULKAN_LIBRARY", (d + "/libvulkan.1.dylib").c_str(), 1);
        /* Both drivers on Metal, the M1 seen twice: KosmicKrisp first (its compute runs the texture network some forty
           times faster), MoltenVK where KosmicKrisp cannot run.  The bundled loader lists the files from the last one on
           and Granite takes the first of equal GPUs, so KosmicKrisp is named last; [renderer] gpu = 1 picks MoltenVK. */
        std::string icds;
        for (const char* name : {"MoltenVK_icd.json", "KosmicKrisp_icd.json"})
            if (const std::string icd = d + "/vulkan/icd.d/" + name; Exists(icd)) icds += (icds.empty() ? "" : ":") + icd;
        if (!std::getenv("VK_DRIVER_FILES") && !std::getenv("VK_ICD_FILENAMES") && !icds.empty())
            setenv("VK_DRIVER_FILES", icds.c_str(), 1);
        std::fprintf(stderr, "[xsg-gpu] Vulkan: %s, drivers %s\n", std::getenv("GRANITE_VULKAN_LIBRARY"),
                     std::getenv("VK_DRIVER_FILES") ? std::getenv("VK_DRIVER_FILES") : std::getenv("VK_ICD_FILENAMES") ? std::getenv("VK_ICD_FILENAMES") : "(the loader's search)");
        return;
    }
}

void ShowIcon(SDL_Window* win) {
    const char* base = SDL_GetBasePath();   // Contents/Resources/gpu/ in the app
    if (!base || !*base) return;
    if (SDL_Surface* icon = SDL_LoadPNG((std::string(base) + "../xsg.png").c_str())) {
        if (!SDL_SetWindowIcon(win, icon)) std::fprintf(stderr, "[xsg-gpu] Dock icon: %s\n", SDL_GetError());
        SDL_DestroySurface(icon);
    }
}

}  // namespace xsgmac
