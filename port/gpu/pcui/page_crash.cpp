/* The native PC UI: the crash screen.  See crash.h. */
#include "crash.h"

#include "app.h"
#include "icons.h"
#include "../menu/cfg.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>

#ifdef XSG_GPU_SDL
#include <SDL3/SDL.h>
#endif

namespace pcui {
namespace {

struct {
    bool up = false, closed = false;
    GpuCrash c{};
    std::string save_head, save_text, report_head, report_text, small;
    int focus = 1;             // 0 the report's folder, 1 close
} g_cr;

std::string Ago(uint32_t s) {
    char b[64];
    if (s < 60) return "a moment";
    if (s < 3600) std::snprintf(b, sizeof b, "%u minute%s", s / 60, s / 60 == 1 ? "" : "s");
    else if (s < 86400) std::snprintf(b, sizeof b, "%u hour%s", s / 3600, s / 3600 == 1 ? "" : "s");
    else std::snprintf(b, sizeof b, "%u day%s", s / 86400, s / 86400 == 1 ? "" : "s");
    return b;
}

std::string Folder() {
    std::string p = g_cr.c.report;
    const size_t s = p.find_last_of("/\\");
    return s == std::string::npos ? p : p.substr(0, s);
}

void OpenFolder() {
#ifdef XSG_GPU_SDL
    const std::string dir = Folder();
    if (xsgcfg::GetBool("debug.headless")) {   // a test's click: the system's file manager would open on the desktop
        std::fprintf(stderr, "[xsg-gpu] crash screen: headless, %s not opened\n", dir.c_str());
        return;
    }
    std::string url = dir[0] == '/' ? "file://" : "file:///";
    for (const char c : dir) {
        if (c == ' ' || c == '%' || c == '#' || c == '?') {
            char b[4];
            std::snprintf(b, sizeof b, "%%%02X", unsigned(static_cast<unsigned char>(c)));
            url += b;
        } else url += c == '\\' ? '/' : c;
    }
    if (!SDL_OpenURL(url.c_str())) std::fprintf(stderr, "[xsg-gpu] crash screen: cannot open %s: %s\n", url.c_str(), SDL_GetError());
#endif
}

}  // namespace

void CrashOpen(const GpuCrash& c) {
    g_cr = {};
    g_cr.up = true;
    g_cr.c = c;
    g_cr.c.save_name[sizeof c.save_name - 1] = g_cr.c.save_place[sizeof c.save_place - 1] = 0;
    g_cr.c.where[sizeof c.where - 1] = g_cr.c.build[sizeof c.build - 1] = g_cr.c.report[sizeof c.report - 1] = 0;
    const GpuCrash& k = g_cr.c;
    if (k.save_kind) {
        g_cr.save_head = "Your newest save is safe";
        const std::string what = k.save_kind == 3 ? "The quicksave" : k.save_kind == 2 ? "An autosave"
                                 : k.save_name[0] ? std::string("Your save \u201c") + k.save_name + "\u201d" : "Your save";
        g_cr.save_text = what + ", made " + Ago(k.save_age) + " before" + (k.save_place[0] ? std::string(" (") + k.save_place + ")" : "") +
                         ". Start the game again and choose Continue to go on from it.";
    } else {
        g_cr.save_head = "There is no save yet";
        g_cr.save_text = "Start the game again and begin from the title screen.";
    }
    if (k.report[0]) {
        g_cr.report_head = "A report was written";
        g_cr.report_text = std::string(k.report) + "\nTo tell the developers about this, send this file with a few words on what you did.";
    } else {
        g_cr.report_head = "No report could be written";
        g_cr.report_text = "Its folder could not be written to. The log has the same lines.";
        g_cr.focus = 1;
    }
    char b[320];
    std::snprintf(b, sizeof b, "Signal %d at frame %u%s%s%s%s", k.sig, k.vblank, k.where[0] ? " \u00b7 " : "", k.where,
                  k.build[0] ? " \u00b7 build " : "", k.build);
    g_cr.small = b;
}
bool CrashUp() { return g_cr.up; }
bool CrashClosed() { return g_cr.closed; }
void CrashPress(const char* b) {
    if (!std::strcmp(b, "folder") && g_cr.c.report[0]) OpenFolder();
    else if (!std::strcmp(b, "close")) g_cr.closed = true;
}

void PageCrash() {
    Fill({0, 0, ui.W, ui.H}, IM_COL32(9, 13, 22, 255));
    Ambient();
    const bool report = g_cr.c.report[0] != 0;
    const float w = std::min(ui.page.w, 1200.0f);     // as the setup screen: read from the couch too
    const R r{(ui.W - w) * 0.5f, 150, w, 760};
    Panel(r);
    R in = r.in(48, 44);
    Text(kTitle, in.x, in.y + 28, c::kText, "The game stopped");
    in.top(80);
    in.top(Para(kRow, in.x, in.y, in.w, c::kText2,
                g_cr.c.save_kind ? "Something went wrong, and Xenosaga Episode I had to stop. What happened since your newest save is lost."
                                 : "Something went wrong, and Xenosaga Episode I had to stop.") + 30);
    auto well = [&](const R& box, ImU32 col, const char* icon, const std::string& head, const std::string& text) {
        Fill(box, c::kWell, 12);
        Fill({box.x, box.y, 4, box.h}, col);
        Icon(kIcoM, icon, box.x + 48, box.y + 44, col);
        Text(kHead, box.x + 90, box.y + 44, c::kText, head.c_str(), kL, box.w - 110);
        Para(kRow, box.x + 90, box.y + 76, box.w - 110, c::kText2, text.c_str(), 3);
    };
    well(in.top(150, 20), g_cr.c.save_kind ? c::kUp : c::kText3, ic::kFloppyDisk, g_cr.save_head, g_cr.save_text);
    well(in.top(180, 20), report ? c::kText3 : c::kWarn, report ? ic::kInfo : ic::kWarning, g_cr.report_head, g_cr.report_text);
    Para(kLabel, in.x, in.y + 4, in.w, c::kText3, g_cr.small.c_str(), 2);

    if (Hit(kLeft) && report) g_cr.focus = 0;
    if (Hit(kRight)) g_cr.focus = 1;
    if (Hit(kAlt) && report) OpenFolder();
    if (Hit(kBack)) g_cr.closed = true;   // nothing to go back to: Back is Close
    R row{in.x, r.b() - 44 - 58, in.w, 58};
    static const struct { const char* label; const char* icon; float w; } kB[] = {
        {"Open the report's folder", ic::kFolderOpen, 380}, {"Close", ic::kSignOut, 180}};
    for (int i = 0; i < 2; ++i) {
        const R b = row.left(kB[i].w, 16);
        const bool can = i == 1 || report;
        if (can && Clicked(b)) g_cr.focus = i;
        if (!Button(b, kB[i].label, g_cr.focus == i, can, kB[i].icon) || !can) continue;
        if (i == 0) OpenFolder();
        else g_cr.closed = true;
        break;
    }
    Hint(kOk, "Choose");
    if (report) Hint(kAlt, "Open the report's folder");
    Hint(kBack, "Close");
}

}  // namespace pcui
