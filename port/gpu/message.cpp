// xsg-gpu --message TITLE TEXT: the game stopped and no renderer is there to say so (port/runtime/gpu_stop.cpp), so this
// program shows its words in the system's message box: SDL's, which needs no window of ours, no Vulkan and no shared
// memory (on Windows MessageBox, on Linux the X11 or Wayland one).  Exit code 0 when the box was shown and closed.
#include "message.h"

#include <cstdio>
#include <cstring>
#include <string>

#ifdef XSG_GPU_SDL
#include <SDL3/SDL.h>
#endif
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shellapi.h>
#endif

namespace xsgmsg {

int Run(int argc, char** argv) {
    if (argc < 4 || std::strcmp(argv[1], "--message")) return -1;
    std::string title = argv[2], text = argv[3];
#ifdef _WIN32
    // argv is in the ANSI code page: a report's path under a user name with other letters would come garbled
    int n = 0;
    if (wchar_t** w = CommandLineToArgvW(GetCommandLineW(), &n); w && n >= 4) {
        auto utf8 = [](const wchar_t* s) {
            const int len = WideCharToMultiByte(CP_UTF8, 0, s, -1, nullptr, 0, nullptr, nullptr);
            std::string o(len > 0 ? size_t(len) : 1, '\0');
            if (len > 0) WideCharToMultiByte(CP_UTF8, 0, s, -1, o.data(), len, nullptr, nullptr);
            o.resize(std::strlen(o.c_str()));
            return o;
        };
        title = utf8(w[2]), text = utf8(w[3]);
        LocalFree(w);
    }
#endif
#ifdef XSG_GPU_SDL
    if (SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, title.c_str(), text.c_str(), nullptr)) return 0;
    std::fprintf(stderr, "[xsg-gpu] no message box: %s\n", SDL_GetError());
#else
    std::fprintf(stderr, "[xsg-gpu] no message box in this build\n");
#endif
    return 1;
}

}  // namespace xsgmsg
