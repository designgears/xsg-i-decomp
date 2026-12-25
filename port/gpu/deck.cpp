/* The Steam Deck.  See deck.h. */
#include "deck.h"

#include "menu/cfg.h"

#ifdef XSG_GPU_SDL
#include <SDL3/SDL.h>
#endif

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#ifdef _WIN32
#include <windows.h>
#endif

namespace xsgdeck {
namespace {

bool Model(const std::string& maker, const std::string& model) {
    return maker == "Valve" && (model == "Jupiter" || model == "Galileo");
}

#ifdef _WIN32
std::string Bios(const char* name) {
    char v[128];
    DWORD n = sizeof v;
    if (RegGetValueA(HKEY_LOCAL_MACHINE, "HARDWARE\\DESCRIPTION\\System\\BIOS", name, RRF_RT_REG_SZ, nullptr, v, &n) != ERROR_SUCCESS) return "";
    return v;
}
#else
std::string Dmi(const char* name) {
    char v[128] = "";
    if (FILE* f = std::fopen((std::string("/sys/class/dmi/id/") + name).c_str(), "r")) {
        if (!std::fgets(v, sizeof v, f)) v[0] = 0;
        std::fclose(f);
    }
    v[std::strcspn(v, "\r\n")] = 0;
    return v;
}
#endif

bool Detect() {
    if (const char* s = std::getenv("SteamDeck"); s && !std::strcmp(s, "1")) return true;   // Steam sets it on one
#ifdef _WIN32
    return Model(Bios("SystemManufacturer"), Bios("SystemProductName"));
#elif defined(__APPLE__)
    return false;
#else
    return Model(Dmi("sys_vendor"), Dmi("product_name"));
#endif
}

}  // namespace

bool IsDeck() {
    static const bool deck = Detect();
    return deck;
}

void Start() {
    if (!IsDeck()) return;
    std::fprintf(stderr, "[xsg-gpu] a Steam Deck\n");
#ifdef XSG_GPU_SDL
    /* Steam sets this for what it starts in Gaming Mode; started by Steam on the desktop the game asks for its keyboard too
       (a Deck has no other).  Not without Steam: nothing would answer. */
    if (std::getenv("SteamGameId") || std::getenv("SteamAppId")) SDL_SetHint(SDL_HINT_ENABLE_STEAM_SCREEN_KEYBOARD, "1");
#endif
    if (xsgcfg::FirstStart()) {
        pcui::ApplyLook("deck");
        xsgcfg::Set("display.fullscreen", "1");
        xsgcfg::SaveNow();   // the game reads the renderer's keys from the file, and the setup screen may be left by quitting
        std::fprintf(stderr, "[xsg-gpu] first start: the Steam Deck preset\n");
    }
}

}  // namespace xsgdeck
