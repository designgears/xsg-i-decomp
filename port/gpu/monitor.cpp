/* [display] monitor (monitor.h). */
#include "monitor.h"

#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <mutex>

#include "menu/cfg.h"
#ifdef XSG_GPU_SDL
#include <SDL3/SDL.h>
#endif

namespace xsgmonitor {
namespace {
[[maybe_unused]] void Log(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
void Log(const char* fmt, ...) {
    char b[512];
    va_list ap;
    va_start(ap, fmt);
    std::vsnprintf(b, sizeof b, fmt, ap);
    va_end(ap);
    std::fprintf(stderr, "[xsg-gpu] monitor: %s\n", b);
}
std::mutex g_lock;
std::vector<std::string> g_names;   // (g_lock)
std::string g_placed = "\x01";      // display.monitor as Place last went by
bool g_wayland;

#ifdef XSG_GPU_SDL
struct Display {
    SDL_DisplayID id;
    std::string name;
};
std::vector<Display> List() {
    std::vector<Display> out;
    std::vector<std::string> plain;     // the system's names
    int n = 0;
    SDL_DisplayID* const ids = SDL_GetDisplays(&n);
    for (int i = 0; ids && i < n; ++i) {
        const char* const s = SDL_GetDisplayName(ids[i]);
        plain.push_back(s && *s ? s : "Display");
        const auto same = std::count(plain.begin(), plain.end(), plain.back());
        out.push_back({ids[i], same > 1 ? plain.back() + " " + std::to_string(same) : plain.back()});
    }
    SDL_free(ids);
    std::lock_guard<std::mutex> l(g_lock);
    g_names.clear();
    for (const Display& d : out) g_names.push_back(d.name);
    return out;
}
// The name, else one that begins with it or that it begins with, up to a space: the same display under another of SDL's drivers
// (KWin's under Wayland "Virtual-1", under X11 "Virtual-1 169093200\"")
SDL_DisplayID Find(const std::vector<Display>& all, const std::string& name) {
    if (name.empty()) return 0;
    for (const Display& d : all)
        if (d.name == name) return d.id;
    const auto starts = [](const std::string& a, const std::string& b) { return a.size() > b.size() && a.compare(0, b.size(), b) == 0 && a[b.size()] == ' '; };
    for (const Display& d : all)
        if (starts(d.name, name) || starts(name, d.name)) return d.id;
    return 0;
}
const char* Name(const std::vector<Display>& all, SDL_DisplayID id) {
    for (const Display& d : all)
        if (d.id == id) return d.name.c_str();
    return "?";
}
#endif
}  // namespace

std::vector<std::string> Names() {
    std::lock_guard<std::mutex> l(g_lock);
    return g_names;
}
bool Wayland() { return g_wayland; }

#ifdef XSG_GPU_SDL
void Refresh() {
    const char* const v = SDL_GetCurrentVideoDriver();
    g_wayland = v && !std::strcmp(v, "wayland");
    std::string all;
    for (const Display& d : List()) all += (all.empty() ? "" : ", ") + d.name;
    Log("%s, displays: %s", v ? v : "?", all.c_str());
}

bool Place(SDL_Window* win) {
    const std::vector<Display> all = List();
    const std::string want = g_placed = xsgcfg::Get("display.monitor");
    SDL_DisplayID d = want == "last" ? 0 : Find(all, want);
    if (!d) d = Find(all, xsgcfg::Get("display.monitor_last"));
    if (!d) return false;
    Log("%s wanted: to %s from %s", want.c_str(), Name(all, d), Name(all, SDL_GetDisplayForWindow(win)));
    if (d != SDL_GetDisplayForWindow(win)) {
        // A full screen stays on its display (SDL goes by the display it was made on, not the position): out of it, moved, back in.
        // (Wayland: the move is refused for a window, but kept for the full screen that may follow: SDL asks for it on that display)
        const bool full = SDL_GetWindowFlags(win) & SDL_WINDOW_FULLSCREEN;
        if (full) SDL_SetWindowFullscreen(win, false), SDL_SyncWindow(win);
        SDL_SetWindowPosition(win, int(SDL_WINDOWPOS_CENTERED_DISPLAY(d)), int(SDL_WINDOWPOS_CENTERED_DISPLAY(d)));
        SDL_SyncWindow(win);
        if (full) SDL_SetWindowFullscreen(win, true), SDL_SyncWindow(win);
    }
    return true;
}

bool Changed() { return xsgcfg::Get("display.monitor") != g_placed; }

void Moved(SDL_Window* win) {
    const SDL_DisplayID now = SDL_GetDisplayForWindow(win);
    for (const Display& d : List())
        if (d.id == now) {
            if (d.name != xsgcfg::Get("display.monitor_last")) Log("now on %s", d.name.c_str()), xsgcfg::Set("display.monitor_last", d.name);
            return;
        }
}
#else
void Refresh() {}
bool Place(SDL_Window*) { return false; }
bool Changed() { return false; }
void Moved(SDL_Window*) {}
#endif

}  // namespace xsgmonitor
