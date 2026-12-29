/* The native PC UI: the crash screen.  See crash.h. */
#include "crash.h"

#include "app.h"
#include "icons.h"
#include "../menu/cfg.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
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
    std::string save_head, save_text, report_head, report_path, report_text, small;
    int focus = 1;             // 0 the report's folder, 1 close
} g_cr;

std::string Ago(uint32_t s) {
    char b[64];
    if (s < 60) return _("a moment");
    if (s < 3600) TFN(b, sizeof b, long(s / 60), "%u minute", "%u minutes", s / 60);
    else if (s < 86400) TFN(b, sizeof b, long(s / 3600), "%u hour", "%u hours", s / 3600);
    else TFN(b, sizeof b, long(s / 86400), "%u day", "%u days", s / 86400);
    return b;
}

std::string Folder() {
    std::string p = g_cr.c.report;
    const size_t s = p.find_last_of("/\\");
    return s == std::string::npos ? p : p.substr(0, s);
}

/* the report's path as the screen shows it: the home folder as ~ (Linux, macOS), so that a picture of the screen does not
   name the account; the report itself and its folder's button keep the whole path */
std::string Shown(const std::string& p) {
#ifndef _WIN32
    const char* h = std::getenv("HOME");
    size_t n = h ? std::strlen(h) : 0;
    while (n > 1 && h[n - 1] == '/') --n;
    if (n > 1 && p.size() > n && p[n] == '/' && p.compare(0, n, h, n) == 0) return "~" + p.substr(n);
#endif
    return p;
}

/* p in at most `lines` lines of w: the middle cut out ("…") where it is longer, its start and its file's name kept */
std::string Fit(const std::string& p, float w, int lines) {
    const float most = float(lines) * LineH(kRow) + 0.5f;
    if (Para(kRow, 0, 0, w, 0, p.c_str(), 99, false) <= most) return p;
    const size_t name = p.find_last_of("/\\");
    const std::string tail = "\u2026" + (name == std::string::npos ? std::string() : p.substr(name));
    size_t lo = 0, hi = name == std::string::npos ? 0 : name;   // how much of the start is kept: the most that fits
    while (lo < hi) {
        size_t mid = (lo + hi + 1) / 2;
        while (mid > lo && (static_cast<unsigned char>(p[mid]) & 0xC0) == 0x80) --mid;   // whole UTF-8 characters
        if (mid == lo) break;
        if (Para(kRow, 0, 0, w, 0, (p.substr(0, mid) + tail).c_str(), 99, false) <= most) lo = mid;
        else hi = mid - 1;
    }
    return p.substr(0, lo) + tail;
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
        g_cr.save_head = _("Your newest save is safe");
        const std::string what = k.save_kind == 3 ? _("The quicksave") : k.save_kind == 2 ? _("An autosave")
                                 : k.save_name[0] ? TS("Your save \u201c%s\u201d", k.save_name) : std::string(_("Your save"));
        const std::string ago = Ago(k.save_age);
        g_cr.save_text = k.save_place[0]
            ? TS("%s, made %s before (%s). Start the game again and choose Continue to go on from it.", what.c_str(), ago.c_str(), k.save_place)
            : TS("%s, made %s before. Start the game again and choose Continue to go on from it.", what.c_str(), ago.c_str());
    } else {
        g_cr.save_head = _("There is no save yet");
        g_cr.save_text = _("Start the game again and begin from the title screen.");
    }
    if (k.report[0]) {
        g_cr.report_head = _("A report was written");
        g_cr.report_path = Shown(k.report);
        g_cr.report_text = _("To tell the developers about this, send this file with a few words on what you did.");
    } else {
        g_cr.report_head = _("No report could be written");
        g_cr.report_text = _("Its folder could not be written to. The log has the same lines.");
        g_cr.focus = 1;
    }
    // signal 0: no fault, the game's own thread hung
    std::string small = k.sig ? TS("Signal %d at frame %u", k.sig, k.vblank) : TS("Not responding at frame %u", k.vblank);
    if (k.where[0]) small += " \u00b7 " + std::string(k.where);
    if (k.build[0]) small += TS(" \u00b7 build %s", k.build);
    g_cr.small = small;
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
    const char* intro = g_cr.c.save_kind
                            ? _("Something went wrong, and Xenosaga Episode I Redux had to stop. What happened since your newest save is lost.")
                            : _("Something went wrong, and Xenosaga Episode I Redux had to stop.");
    // each well as tall as its text (a path over two lines, a long one on Windows, a larger text size), the panel as tall
    // as they make it; where that is more than the screen has above its hints, the path's middle is left out
    const float tw = w - 96 - 110, text_y = std::round(44 + LineH(kHead) * 0.5f + 10);   // the text under the head, at its size
    auto well_h = [&](const std::string& t) { return std::max(150.0f, text_y + Para(kRow, 0, 0, tw, 0, t.c_str(), 99, false) + 40); };
    const float room = 1008 - 16 - 20;   // from the screen's top to the hints (Footer)
    const float rest = 44 + 80 + Para(kRow, 0, 0, w - 96, 0, intro, 99, false) + 30 + well_h(g_cr.save_text) + 20 + 20 + 4 +
                       Para(kLabel, 0, 0, w - 96, 0, g_cr.small.c_str(), 2, false) + 24 + 58 + 44;
    std::string report_text = g_cr.report_path.empty() ? g_cr.report_text : g_cr.report_path + "\n" + g_cr.report_text;
    for (int lines = 2; lines > 0 && !g_cr.report_path.empty() && rest + well_h(report_text) > room; --lines)
        report_text = Fit(g_cr.report_path, tw, lines) + "\n" + g_cr.report_text;
    const float report_h = well_h(report_text), h = std::max(760.0f, rest + report_h);
    const R r{(ui.W - w) * 0.5f, std::max(20.0f, std::min(150.0f, (room - h) * 0.5f + 20)), w, h};
    Panel(r);
    R in = r.in(48, 44);
    Text(kTitle, in.x, in.y + 28, c::kText, _("The game stopped"));
    in.top(80);
    in.top(Para(kRow, in.x, in.y, in.w, c::kText2, intro) + 30);
    auto well = [&](const R& box, ImU32 col, const char* icon, const std::string& head, const std::string& text) {
        Fill(box, c::kWell, 12);
        Fill({box.x, box.y, 4, box.h}, col);
        Icon(kIcoM, icon, box.x + 48, box.y + 44, col);
        Text(kHead, box.x + 90, box.y + 44, c::kText, head.c_str(), kL, box.w - 110);
        Para(kRow, box.x + 90, box.y + text_y, box.w - 110, c::kText2, text.c_str());
    };
    well(in.top(well_h(g_cr.save_text), 20), g_cr.c.save_kind ? c::kUp : c::kText3, ic::kFloppyDisk, g_cr.save_head, g_cr.save_text);
    well(in.top(report_h, 20), report ? c::kText3 : c::kWarn, report ? ic::kInfo : ic::kWarning, g_cr.report_head, report_text);
    Para(kLabel, in.x, in.y + 4, in.w, c::kText3, g_cr.small.c_str(), 2);

    if (Hit(kLeft) && report) g_cr.focus = 0;
    if (Hit(kRight)) g_cr.focus = 1;
    if (Hit(kAlt) && report) OpenFolder();
    if (Hit(kBack)) g_cr.closed = true;   // nothing to go back to: Back is Close
    R row{in.x, r.b() - 44 - 58, in.w, 58};
    static const struct { const char* label; const char* icon; float w; } kB[] = {
        {N_("Open the report's folder"), ic::kFolderOpen, 380}, {N_("Close"), ic::kSignOut, 180}};
    for (int i = 0; i < 2; ++i) {
        const R b = row.left(std::max(kB[i].w, TextW(kRowB, _(kB[i].label)) + 38 + 64), 16);   // its label at any text size
        const bool can = i == 1 || report;
        if (can && Clicked(b)) g_cr.focus = i;
        if (!Button(b, _(kB[i].label), g_cr.focus == i, can, kB[i].icon) || !can) continue;
        if (i == 0) OpenFolder();
        else g_cr.closed = true;
        break;
    }
    Hint(kOk, _("Choose"));
    if (report) Hint(kAlt, _("Open the report's folder"));
    Hint(kBack, _("Close"));
}

}  // namespace pcui
