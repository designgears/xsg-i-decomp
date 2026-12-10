/*
 * The in-game menu (menu.h, port/docs/MENU.md).
 *
 * Modelled on TotK Recomp's runtime/ui/menu.cpp and menu_sdl.cpp
 * (https://github.com/valentderah/totk-pc-recomp, MIT, Copyright (c) 2026
 * Valiantsin Dzerakh): open / close keys and the gamepad combo, the game
 * kept running with neutral input, gamepad navigation with the stick mapped
 * to the D-pad with hysteresis, tabs on LB / RB, the two-pane option pages,
 * the debounced save and save on close, the F10 overlay (fps, then a full
 * panel with 1% / 0.1% lows and a frame-time graph) and the per-tab
 * screenshot test hook.  The look (indigo "virtual space" panels, thin cyan
 * outlines, corner brackets, grid backdrop) follows Xenosaga's own UI.
 */
#include "menu.h"

#include "cfg.h"
#include "menu_render.h"
#include "option_rows.h"
#include "../xsg_input.h"

#include "imgui.h"
#include "imgui_internal.h"
#include "../ui/dialog.h"
#include "../ui/style.h"
#include "../ui/art.h"
#include "../ui/menus.h"
#include "../ui/pointer.h"
#include "../ui/prompts.h"
#include "xsg_iso_check.h"
#ifdef XSG_GPU_SDL
#include "imgui_impl_sdl3.h"
#include <SDL3/SDL.h>
#endif

#include "command_buffer.hpp"
#include "device.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <mutex>
#include <string>
#include <sys/stat.h>
#include <vector>

extern char** environ;

#ifndef XSG_BUILD_VERSION
#define XSG_BUILD_VERSION "unknown"
#endif

namespace xsgmenu {
namespace {

const unsigned char kFontBody[] = {
#include "Rajdhani-Medium.ttf.inc"
};
const unsigned char kFontHead[] = {
#include "Rajdhani-SemiBold.ttf.inc"
};
const unsigned char kGameBody[] = {
#include "Exo2-Medium.ttf.inc"
};
const unsigned char kGameBold[] = {
#include "Exo2-Medium.ttf.inc"   // the original's game text is a regular weight
};
const unsigned char kGameLabel[] = {
#include "SairaSemiCondensed-Medium.ttf.inc"   // the original's tall, condensed labels (regular weight)
};
const unsigned char kGameNumber[] = {
#include "SairaSemiCondensed-ExtraBold.ttf.inc"   // the battle HUD's heavy labels and digits (kFontNumber)
};

void Log(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
void Log(const char* fmt, ...) {
    char b[1024];
    va_list ap;
    va_start(ap, fmt);
    std::vsnprintf(b, sizeof b, fmt, ap);
    va_end(ap);
    std::fprintf(stderr, "[xsg-gpu] menu: %s\n", b);
}

double Now() {
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

Vulkan::Device* g_dev;
GpuSettings* g_shared;
Host g_host;
bool g_ok;
#ifdef XSG_GPU_SDL
SDL_Window* g_win;
#endif

bool g_open;
bool g_visible;           // the last Frame() laid out something to draw
uint64_t g_ui_hash;       // of the last Frame()'s draw data (UiHash)
double g_open_t;          // when it opened (fade-in)
float g_fade;             // 0..1 this frame
bool g_reset;             // opened / closed since the last layout: drop stale input
int g_tab, g_tab_req = -1;
int g_overlay;            // 0 off, 1 fps, 2 full
unsigned g_seen_ver;
float g_font_scale;       // scale the atlas was built for
ImFont* g_head;
ImFont* g_small;
Stats g_st;
std::string g_shot_note;
double g_shot_note_t;

// restart-pending: the after-restart settings as they were at start
std::vector<std::pair<std::string, std::string>> g_boot_values;

enum { TAB_DISPLAY, TAB_RENDERER, TAB_GAME, TAB_CONTROLS, TAB_INFO, TAB_DEBUG, TAB_COUNT };
const char* const kTabNames[TAB_COUNT] = {"DISPLAY", "RENDERER", "GAME", "CONTROLS", "INFO", "DEBUG"};

/* ------------------------------------------------------------- perf overlay */
std::vector<float> g_ft;      // frame times (ms), last 2048 presents
size_t g_ft_pos;
double g_last_frame_t;
double g_fps_t0;
int g_fps_n;
float g_fps_shown;

void PerfTick() {
    double t = Now();
    if (g_last_frame_t > 0) {
        float ms = float((t - g_last_frame_t) * 1000.0);
        if (ms < 2000) {
            if (g_ft.size() < 2048) g_ft.push_back(ms);
            else g_ft[g_ft_pos] = ms;
            g_ft_pos = (g_ft_pos + 1) % 2048;
        }
    }
    g_last_frame_t = t;
    g_fps_n++;
    if (t - g_fps_t0 >= 0.5) {
        g_fps_shown = float(g_fps_n / (t - g_fps_t0));
        g_fps_t0 = t;
        g_fps_n = 0;
    }
}

/* ------------------------------------------------------------- gamepad input */
uint32_t g_pad_prev;
int g_stick_dir = -1;   // ImGuiKey of the D-pad direction the stick holds, -1 none
bool g_combo_prev;

/* Past half way the stick holds the D-pad direction of its larger axis, kept
   until that axis falls under 0.35 (hysteresis, as TotK Recomp's menu.cpp). */
int StickToDpad(int lx, int ly) {
    float x = lx / 32767.0f, y = -ly / 32767.0f;   // y up
    float along = g_stick_dir == ImGuiKey_GamepadDpadLeft ? -x : g_stick_dir == ImGuiKey_GamepadDpadRight ? x
                : g_stick_dir == ImGuiKey_GamepadDpadUp ? y : g_stick_dir == ImGuiKey_GamepadDpadDown ? -y : 0;
    if (g_stick_dir >= 0 && along > 0.35f) return g_stick_dir;
    if (std::fmax(std::fabs(x), std::fabs(y)) < 0.5f) return -1;
    return std::fabs(x) > std::fabs(y) ? (x < 0 ? ImGuiKey_GamepadDpadLeft : ImGuiKey_GamepadDpadRight)
                                       : (y > 0 ? ImGuiKey_GamepadDpadUp : ImGuiKey_GamepadDpadDown);
}

/* ------------------------------------------------------------- binds capture */
enum { CAP_NONE, CAP_KEY, CAP_PAD };
int g_cap;            // waiting for a press
uint32_t g_cap_mask;  // the action
int g_cap_old;        // the binding the cell had (-1 none)
double g_cap_t;
uint32_t g_cap_pad_prev;

/* ------------------------------------------------------------- test hook */
struct TestSet { uint32_t vsync; std::vector<std::pair<std::string, std::string>> kv; };
struct {
    uint32_t at = 0, per = 30, w = 1280, h = 960;
    int page = -1;          // the page being shown, -1 none
    uint32_t page_t = 0;
    std::string dir = ".";
    std::vector<TestSet> sets;
    size_t next_set = 0;
    int saved_overlay = 0;
    std::string shot;
} g_test;

void TestParse() {
    if (const char* s = xsgcfg::CStr("debug.menu_test"); s && *s) {
        unsigned a = 0, p = 0, w = 0, h = 0;
        int n = std::sscanf(s, "%u:%u:%ux%u", &a, &p, &w, &h);
        if (n >= 1) g_test.at = a ? a : 1;
        if (n >= 2 && p) g_test.per = p;
        if (n >= 4 && w && h) { g_test.w = w; g_test.h = h; }
        if (const char* d = xsgcfg::CStr("debug.menu_test_dir"); d && *d) g_test.dir = d;
        Log("test hook: open at vsync %u, %u vsyncs per page, %ux%u -> %s", g_test.at, g_test.per, g_test.w, g_test.h,
            g_test.dir.c_str());
    }
    if (const char* s = xsgcfg::CStr("debug.menu_test_set"); s && *s) {
        std::string all = s;
        size_t i = 0;
        while (i < all.size()) {
            size_t j = all.find(';', i);
            if (j == std::string::npos) j = all.size();
            std::string e = all.substr(i, j - i);
            i = j + 1;
            size_t c = e.find(':');
            if (c == std::string::npos) continue;
            TestSet t;
            t.vsync = uint32_t(std::strtoul(e.c_str(), nullptr, 0));
            std::string rest = e.substr(c + 1);
            size_t k = 0;
            while (k < rest.size()) {
                size_t m = rest.find(',', k);
                if (m == std::string::npos) m = rest.size();
                std::string kv = rest.substr(k, m - k);
                k = m + 1;
                size_t eq = kv.find('=');
                if (eq != std::string::npos) t.kv.push_back({kv.substr(0, eq), kv.substr(eq + 1)});
            }
            g_test.sets.push_back(t);
        }
        std::sort(g_test.sets.begin(), g_test.sets.end(), [](const TestSet& a, const TestSet& b) { return a.vsync < b.vsync; });
        Log("test hook: %zu timed settings changes", g_test.sets.size());
    }
}

void Publish(bool restart = false);
/* ------------------------------------------------------------- open / close */
void SetOpen(bool open) {
    if (open == g_open) return;
    g_open = open;
    g_reset = true;
    if (open) {
        g_open_t = Now();
        g_tab_req = g_tab_req >= 0 ? g_tab_req : g_tab;
        opt_focus_first();
    } else {
        g_cap = CAP_NONE;
        xsgcfg::SaveTick(true);   // the last change goes to settings.ini now
    }
    xsginput::SetMenuOpen(open);
    Publish();   // menu_open: the game reads it (the title's idle timer)
    Log("%s", open ? "open (game input neutral)" : "closed");
}

/* ------------------------------------------------------------- settings -> game */
/* Fast-forward (Tab, #6 / #8): the game's vblank period divided by [game] turbo_speed while held
   (or toggled on).  The game's logic, animation and script waits all run on vblanks, so everything
   speeds up together; the sound driver keeps real time. */
bool g_turbo = false;
uint32_t FrameUs() {
    std::string v = xsgcfg::Get("game.fps_limit");
    if (v == "uncapped") return 0;
    int fps = std::atoi(v.c_str());
    if (fps <= 0) return XSG_GPU_FRAME_US_KEEP;
    if (g_turbo) {   // a multiple of the FPS limit
        const std::string t = xsgcfg::Get("game.turbo_speed");
        if (t == "uncapped") return 0;
        fps *= std::max(2, std::atoi(t.c_str()));
    }
    return uint32_t(1000000 / fps);   // 60 -> 16666 (kernel.c maps it to its default 16666667 ns)
}

void Publish(bool restart) {
    if (!g_shared) return;
    GpuSettings* p = g_shared;
    const uint32_t s = p->seq;
    __atomic_store_n(&p->seq, s + 1, __ATOMIC_RELAXED);
    __atomic_thread_fence(__ATOMIC_RELEASE);
    p->frame_us = FrameUs();
    // audio.enabled=0 at start opens no device at all (audio.c); live, it mutes the mix
    p->audio_on = xsgcfg::GetBool("audio.enabled") ? 1 : 0;
    p->vol[0] = uint32_t(xsgcfg::GetInt("audio.master"));
    p->vol[1] = uint32_t(xsgcfg::GetInt("audio.music"));
    p->vol[2] = uint32_t(xsgcfg::GetInt("audio.effects"));
    p->vol[3] = uint32_t(xsgcfg::GetInt("audio.voice"));
    p->menu_open = g_open;

    if (restart) p->restart = 1;
    p->valid = 1;
    __atomic_store_n(&p->seq, s + 2, __ATOMIC_RELEASE);
}

int OverlayMode() {
    std::string m = xsgcfg::Get("overlay.mode");
    return m == "full" ? 2 : m == "fps" ? 1 : 0;
}

void ApplyCfg() {
    if (xsgcfg::Version() == g_seen_ver) return;
    g_seen_ver = xsgcfg::Version();
    g_overlay = OverlayMode();
    xsginput::SetDeadzone(xsgcfg::GetInt("gamepad.deadzone"), xsgcfg::GetInt("gamepad.trigger_threshold"));
    Publish();
    if (g_host.apply_video) g_host.apply_video();
}

bool RestartPending() {
    for (auto& [k, v] : g_boot_values)
        if (xsgcfg::Get(k.c_str()) != v) return true;
    return false;
}

/* ------------------------------------------------------------- style */
float g_style_scale;
ImGuiStyle g_base;

void StyleInit(ImGuiStyle& s) {
    ImGui::StyleColorsDark(&s);
    s.WindowRounding = 0;
    s.ChildRounding = 0;
    s.FrameRounding = 0;
    s.PopupRounding = 0;
    s.ScrollbarRounding = 0;
    s.GrabRounding = 0;
    s.WindowBorderSize = 0;
    s.ChildBorderSize = 0;
    s.PopupBorderSize = 1;
    s.WindowPadding = ImVec2(28, 20);
    s.FramePadding = ImVec2(12, 6);
    s.ItemSpacing = ImVec2(12, 10);
    s.ScrollbarSize = 10;
    ImVec4* c = s.Colors;
    auto C = [](ImU32 u) { return ImGui::ColorConvertU32ToFloat4(u); };
    c[ImGuiCol_Text] = C(col::kText);
    c[ImGuiCol_TextDisabled] = C(col::kTextDim);
    c[ImGuiCol_WindowBg] = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_ChildBg] = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_PopupBg] = C(IM_COL32(16, 15, 44, 245));
    c[ImGuiCol_Border] = C(col::kFrameDim);
    c[ImGuiCol_ScrollbarBg] = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_ScrollbarGrab] = C(IM_COL32(150, 180, 235, 70));
    c[ImGuiCol_ScrollbarGrabHovered] = C(IM_COL32(118, 214, 255, 140));
    c[ImGuiCol_ScrollbarGrabActive] = C(col::kCyan);
    c[ImGuiCol_NavCursor] = C(col::kCyan);
    c[ImGuiCol_Button] = C(IM_COL32(30, 32, 80, 200));
    c[ImGuiCol_ButtonHovered] = C(IM_COL32(60, 76, 150, 220));
    c[ImGuiCol_ButtonActive] = C(IM_COL32(80, 110, 190, 255));
    c[ImGuiCol_PlotLines] = C(col::kCyan);
    c[ImGuiCol_FrameBg] = C(IM_COL32(10, 10, 34, 160));
    c[ImGuiCol_ModalWindowDimBg] = C(IM_COL32(4, 4, 16, 120));
}

/* Fonts: Rajdhani (SIL OFL 1.1, fonts/OFL.txt) at 26 px per 1080 lines;
   re-rasterised when the scale changes. */
void FontsUp(float scale, float fb) {
    ImGuiIO& io = ImGui::GetIO();
    io.Fonts->Clear();
    static const ImWchar kRanges[] = {0x0020, 0x00FF, 0x2010, 0x2027, 0x2190, 0x2193, 0x25B2, 0x25CF, 0};
    ImFontConfig cfg;
    cfg.FontDataOwnedByAtlas = false;
    cfg.OversampleH = 2;
    float px = std::round(27.0f * scale * fb);
    io.Fonts->AddFontFromMemoryTTF((void*)kFontBody, int(sizeof kFontBody), px, &cfg, kRanges);
    g_head = io.Fonts->AddFontFromMemoryTTF((void*)kFontHead, int(sizeof kFontHead), std::round(44.0f * scale * fb), &cfg, kRanges);
    g_small = io.Fonts->AddFontFromMemoryTTF((void*)kFontHead, int(sizeof kFontHead), std::round(20.0f * scale * fb), &cfg, kRanges);
    {   // the game UI's fonts: rasterised at the game image's text size (window height / 448 * 18)
        const float gpx = std::round(std::clamp(io.DisplaySize.y * fb / 448.0f * 20.0f, 24.0f, 96.0f));
        xsgui::g_ui_font[xsgui::kFontBody] = io.Fonts->AddFontFromMemoryTTF((void*)kGameBody, int(sizeof kGameBody), gpx, &cfg, kRanges);
        xsgui::g_ui_font[xsgui::kFontBodyBold] = io.Fonts->AddFontFromMemoryTTF((void*)kGameBold, int(sizeof kGameBold), gpx, &cfg, kRanges);
        xsgui::g_ui_font[xsgui::kFontLabel] = io.Fonts->AddFontFromMemoryTTF((void*)kGameLabel, int(sizeof kGameLabel), gpx, &cfg, kRanges);
        xsgui::g_ui_font[xsgui::kFontNumber] = io.Fonts->AddFontFromMemoryTTF((void*)kGameNumber, int(sizeof kGameNumber), gpx, &cfg, kRanges);
    }
    io.Fonts->Build();
    io.FontGlobalScale = 1.0f / fb;
    RenderFonts();
    g_font_scale = scale * fb;
}

float MenuScale(float h) { return std::max(h, 600.0f) / 1080.0f; }

/* ------------------------------------------------------------- drawing helpers */
void Backdrop(ImDrawList* dl, ImVec2 sz, float scale, float a) {
    // dim the game, then a faint grid and scanlines: the "virtual space" look
    dl->AddRectFilled(ImVec2(0, 0), sz, IM_COL32(4, 5, 22, int(120 * a)));
    dl->AddRectFilledMultiColor(ImVec2(0, 0), sz, IM_COL32(30, 30, 90, int(60 * a)), IM_COL32(30, 30, 90, int(60 * a)),
                                IM_COL32(0, 0, 10, int(90 * a)), IM_COL32(0, 0, 10, int(90 * a)));
    float step = std::round(48 * scale);
    ImU32 g = IM_COL32(110, 130, 220, int(22 * a));
    for (float x = std::fmod(sz.x * 0.5f, step); x < sz.x; x += step) dl->AddLine(ImVec2(x, 0), ImVec2(x, sz.y), g);
    for (float y = std::fmod(sz.y * 0.5f, step); y < sz.y; y += step) dl->AddLine(ImVec2(0, y), ImVec2(sz.x, y), g);
    ImU32 sl = IM_COL32(0, 0, 0, int(28 * a));
    for (float y = 0; y < sz.y; y += 4) dl->AddLine(ImVec2(0, y), ImVec2(sz.x, y), sl);
}

/* An indigo panel with a periwinkle frame, an inner grid and corner brackets. */
void Panel(ImDrawList* dl, ImVec2 a, ImVec2 b, float scale, float alpha, bool grid = true) {
    auto A = [&](ImU32 c) { return (c & 0x00ffffff) | (ImU32(((c >> 24) & 0xff) * alpha) << 24); };
    dl->AddRectFilledMultiColor(a, b, A(IM_COL32(26, 25, 66, 232)), A(IM_COL32(26, 25, 66, 232)), A(IM_COL32(14, 13, 40, 240)),
                                A(IM_COL32(14, 13, 40, 240)));
    if (grid) {
        float step = std::round(24 * scale);
        for (float x = a.x + step; x < b.x; x += step) dl->AddLine(ImVec2(x, a.y), ImVec2(x, b.y), A(col::kGrid));
        for (float y = a.y + step; y < b.y; y += step) dl->AddLine(ImVec2(a.x, y), ImVec2(b.x, y), A(col::kGrid));
    }
    // a doubled frame: thin outer periwinkle, glossy inner edge like the minimap
    dl->AddRect(a, b, A(IM_COL32(150, 180, 235, 150)), 0, 0, 1.0f);
    dl->AddRect(ImVec2(a.x + 3 * scale, a.y + 3 * scale), ImVec2(b.x - 3 * scale, b.y - 3 * scale), A(IM_COL32(150, 180, 235, 40)));
    DrawBrackets(dl, ImVec2(a.x - 4 * scale, a.y - 4 * scale), ImVec2(b.x + 4 * scale, b.y + 4 * scale), A(col::kFrame),
                 22 * scale, 2.0f * scale);
}

/* ------------------------------------------------------------- pages */
std::string g_mc_dir;

/* Presets: whole looks, from the PS2 as it was to the most modern.  Each sets every key
   it lists; the row shows "Custom" when the settings match none of them. */
struct Preset { const char* name; const char* desc; const char* kv[16][2]; };
const Preset kPresets[] = {
    {"Original", "The PS2's own picture and 2D, unchanged.",
     {{"renderer.native", "0"}, {"display.ui", "original"}, {"display.crt", "off"}, {"renderer.ssaa", "1"},
      {"renderer.ssaa_textures", "0"}, {"renderer.hires_scanout", "0"}, {"display.filter", "linear"}, {"display.aspect", "4:3"},
      {"display.widescreen", "0"}, {"renderer.lighting", "ps2"}, {"renderer.shadows", "0"}, {"display.ui_layout", "game"}}},
    {"Original + CRT", "The original picture on a consumer CRT TV.",
     {{"renderer.native", "0"}, {"display.ui", "original"}, {"display.crt", "consumer"}, {"display.crt_strength", "100"},
      {"renderer.ssaa", "1"}, {"renderer.ssaa_textures", "0"}, {"renderer.hires_scanout", "0"}, {"display.filter", "linear"},
      {"display.aspect", "4:3"}, {"display.widescreen", "0"}, {"renderer.lighting", "ps2"}, {"renderer.shadows", "0"},
      {"display.ui_layout", "game"}}},
    {"Sharp", "The original look, super-sampled 4x: cleaner edges, nothing else changed.",
     {{"renderer.native", "0"}, {"display.ui", "original"}, {"display.crt", "off"}, {"renderer.ssaa", "4"},
      {"renderer.ssaa_textures", "1"}, {"renderer.hires_scanout", "1"}, {"display.filter", "linear"}, {"display.aspect", "4:3"},
      {"display.widescreen", "0"}, {"renderer.lighting", "ps2"}, {"renderer.shadows", "0"}, {"display.ui_layout", "game"}}},
    {"Native", "The 3D drawn natively at 4x resolution; the PS2's 2D.",
     {{"renderer.native", "1"}, {"renderer.native_scale", "4"}, {"display.ui", "original"}, {"display.crt", "off"},
      {"renderer.ssaa", "1"}, {"display.filter", "linear"}, {"display.aspect", "4:3"}, {"display.widescreen", "0"},
      {"renderer.lighting", "ps2"}, {"renderer.shadows", "0"}, {"display.ui_layout", "game"}}},
    {"Native + CRT", "The native 3D on a Trinitron-style tube.",
     {{"renderer.native", "1"}, {"renderer.native_scale", "4"}, {"display.ui", "original"}, {"display.crt", "trinitron"},
      {"display.crt_strength", "100"}, {"renderer.ssaa", "1"}, {"display.filter", "linear"}, {"display.aspect", "4:3"},
      {"display.widescreen", "0"}, {"renderer.lighting", "ps2"}, {"renderer.shadows", "0"}, {"display.ui_layout", "game"}}},
    {"Native + rebuilt UI", "Native 3D and the game's menus, dialog and HUD redrawn sharp.",
     {{"renderer.native", "1"}, {"renderer.native_scale", "4"}, {"display.ui", "rebuilt"}, {"display.crt", "off"},
      {"renderer.ssaa", "1"}, {"display.filter", "linear"}, {"display.aspect", "4:3"}, {"display.widescreen", "0"},
      {"renderer.lighting", "ps2"}, {"renderer.shadows", "0"}, {"display.ui_layout", "game"}}},
    {"Enhanced", "Native 3D, rebuilt UI, per-pixel character lighting and real shadows.",
     {{"renderer.native", "1"}, {"renderer.native_scale", "4"}, {"display.ui", "rebuilt"}, {"display.crt", "off"},
      {"renderer.ssaa", "1"}, {"display.filter", "linear"}, {"display.aspect", "4:3"}, {"display.widescreen", "0"},
      {"renderer.lighting", "perpixel"}, {"renderer.shadows", "60"}, {"display.ui_layout", "game"}}},
    {"Widescreen", "Enhanced, in native 16:9 with the UI at the picture's edges.",
     {{"renderer.native", "1"}, {"renderer.native_scale", "4"}, {"display.ui", "rebuilt"}, {"display.crt", "off"},
      {"renderer.ssaa", "1"}, {"display.filter", "linear"}, {"display.aspect", "16:9"}, {"display.widescreen", "1"},
      {"renderer.lighting", "perpixel"}, {"renderer.shadows", "60"}, {"display.ui_layout", "wide"}}},
};
constexpr int kNumPresets = int(sizeof kPresets / sizeof kPresets[0]);

int PresetNow() {
    for (int i = 0; i < kNumPresets; ++i) {
        bool all = true;
        for (const auto& kv : kPresets[i].kv)
            if (kv[0] && xsgcfg::Get(kv[0]) != kv[1]) { all = false; break; }
        if (all) return i;
    }
    return -1;
}

void PresetRow() {
    static const char* names[kNumPresets];
    static std::string desc;
    if (desc.empty()) {
        desc = "A whole look in one step, from the PS2 as it was to the most modern:";
        for (int i = 0; i < kNumPresets; ++i) {
            names[i] = kPresets[i].name;
            desc += std::string("\n") + kPresets[i].name + ": " + kPresets[i].desc;
        }
        desc += "\nChanging any setting below shows Custom.";
    }
    int cur = PresetNow();
    if (opt_list("preset", "Preset", names, kNumPresets, &cur, "Custom", desc.c_str()))
        for (const auto& kv : kPresets[cur].kv)
            if (kv[0]) xsgcfg::Set(kv[0], kv[1]);
}

void TabDisplay(float scale) {
    opt_begin("##display", scale);
    opt_group("LOOK");
    PresetRow();
    opt_group("WINDOW");
    opt_toggle("display.fullscreen", "Fullscreen",
               "Borderless fullscreen on the current display. F11 toggles it at any time.");
    if (xsgcfg::GetBool("display.fullscreen")) opt_disable_next("The window size applies in windowed mode.");
    opt_slider("display.window_scale", "Window size", 1, 4, 1, "%dx",
               "The window's size as a multiple of the PS2 frame (512 x 448). The window can also be resized freely.");
    static const char* kPresent[] = {"Mailbox", "FIFO (vsync)", "Immediate", "Auto"};
    opt_choice("display.present", "Present mode", kPresent,
               "Mailbox: no tearing, the game's own 59.94 Hz timer paces everything (default).\n"
               "FIFO: waits for the display's refresh. Use it on a display at 60 Hz or faster.\n"
               "Immediate: lowest latency, may tear.\nThe swapchain is recreated at once.");
    opt_group("PICTURE");
    static const char* kAspect[] = {"4:3", "16:9", "Stretch"};
    opt_choice("display.aspect", "Aspect ratio", kAspect,
               "4:3 is the original picture, letter- or pillarboxed. 16:9 stretches it to a wide frame (the game does not "
               "render more of the scene). Stretch fills the window.");
    opt_toggle("display.widescreen", "Widescreen",
               "Native 16:9 (needs the native renderer): the 3D scene is drawn wider, the PS2's 2D stays in the "
               "centre 4:3 and edge UI moves to the picture's edges. Frames the native renderer cannot draw "
               "are shown 4:3 with black bars. Overrides the aspect ratio.");
    static const char* kScale[] = {"Fit", "Integer"};
    opt_choice("display.scale_mode", "Scaling", kScale,
               "Fit: as large as the window allows. Integer: the largest whole multiple of the scanout height that fits "
               "(sharp pixels; falls back to fit below 1x).");
    static const char* kFilter[] = {"Linear", "Nearest"};
    opt_choice("display.filter", "Filter", kFilter, "How the picture is scaled to the window: smooth (linear) or sharp (nearest).");
    opt_group("GAME UI");
    static const char* kUi[] = {"Original", "Rebuilt"};
    opt_choice("display.ui", "Game UI", kUi,
               "Original: the game's own 2D, drawn for a TV at 512 x 448.\n"
               "Rebuilt: redrawn by the port, sharp at any window size: dialog, menus, shops, save screens and the "
               "battle HUD.");
    static const char* kPrompts[] = {"Auto", "Xbox", "PlayStation", "Nintendo", "Keyboard"};
    opt_choice("display.prompts", "Button prompts", kPrompts,
               "Which buttons the game's prompts show. Auto: the connected controller ([gamepad] layout), the keyboard "
               "when none is connected.");
    static const char* kPromptStyle[] = {"Default", "Light", "Retro", "Alt", "Alt 2", "Drawn"};
    opt_choice("display.prompt_style", "Prompt style", kPromptStyle,
               "The icon set's style (JulioCacko's Free Input Prompts, CC0). Drawn: the port's own simple glyphs.");
    static const char* kLayout[] = {"Game", "Wide"};
    opt_choice("display.ui_layout", "UI layout", kLayout,
               "Game: the rebuilt UI sits on the picture, as on the PS2.\n"
               "Wide: edge UI moves out to the window's edges (left panels left, right panels right); the "
               "groundwork for widescreen.");
    opt_group("CRT FILTER");
    static const char* kCrt[] = {"Off", "Scanlines", "Consumer TV", "Trinitron", "PVM", "Shadow mask"};
    const std::string crt_before = xsgcfg::Get("display.crt");
    opt_choice("display.crt", "CRT filter", kCrt,
               "The picture as on the tube television the game was made for: beams at the PS2's line structure, "
               "a phosphor mask, glow and a soft composite signal. The game's fonts and HUD were drawn for it.\n"
               "Scanlines: dark gaps only. Consumer TV: soft composite, slot mask, curved glass. Trinitron: aperture "
               "grille, sharper. PVM: a studio monitor, crisp lines, fine grille. Shadow mask: dot triads, the most glow.");
    if (xsgcfg::Get("display.crt") != crt_before)   // a new style: its own tuning
        for (const char* k : {"display.crt_scanlines", "display.crt_mask", "display.crt_halation", "display.crt_bloom",
                              "display.crt_curvature"})
            xsgcfg::Set(k, "-1");
    const bool crt_on = xsgcfg::Get("display.crt") != "off";
    if (!crt_on) opt_disable_next("Only with a CRT filter.");
    opt_slider("display.crt_strength", "CRT strength", 0, 100, 5, "%d%%", "How much of the CRT look is mixed in.");
    if (!crt_on) opt_disable_next("Only with a CRT filter.");
    opt_toggle("display.crt_interlace", "Interlace blend",
               "One beam per field line, averaging the frame's odd and even lines as an interlaced TV did: the "
               "fonts' striped fill reads solid. Off: one beam per frame line.");
    static const struct { const char* key; const char* label; const char* desc; } kTune[] = {
        {"display.crt_scanlines", "Scanlines", "How dark the gaps between beams are. -1: the style's."},
        {"display.crt_mask", "Phosphor mask", "Strength of the fine pattern of stripes or dots. -1: the style's."},
        {"display.crt_halation", "Halation", "The wide glow of light scattered in the glass. -1: the style's."},
        {"display.crt_bloom", "Bloom", "How far bright areas spread softly. -1: the style's."},
        {"display.crt_curvature", "Curvature", "The screen's bulge. -1: the style's."},
    };
    for (const auto& t : kTune) {
        if (!crt_on) opt_disable_next("Only with a CRT filter.");
        opt_slider(t.key, t.label, -1, 100, 1, "%d", t.desc);
    }
    opt_end();
}

void TabRenderer(float scale) {
    opt_begin("##renderer", scale);
    opt_group("GS BACKEND");
    static const char* kGs[] = {"GPU (paraLLEl-GS)", "Software", "Both (compare)"};
    opt_choice("renderer.gs", "GS backend", kGs,
               "GPU: the xsg-gpu process renders with paraLLEl-GS (this window and menu).\n"
               "Software: the port's software GS; no window and no menu (change it back in settings.ini).\n"
               "Both: both run and are compared (a debugging mode).");
    opt_group("RENDERER");
    static const char* kRenderer[] = {"paraLLEl-GS", "Native"};
    opt_choice("renderer.native", "Renderer", kRenderer,
               "paraLLEl-GS emulates the PS2 GS exactly at 512 x 448.\n"
               "Native redraws the 3D scenery and characters with the port's own Vulkan pipeline at a higher internal "
               "resolution and composites them over the paraLLEl-GS frame (port/docs/NATIVE_RENDERER.md).");
    if (!xsgcfg::GetBool("renderer.native")) opt_disable_next("Only with the native renderer.");
    opt_slider("renderer.native_scale", "Native internal scale", 1, 8, 1, "%dx",
               "The native renderer's resolution as a multiple of the PS2 frame. 4x is about 2048 x 1792.");
    static const char* kLighting[] = {"PS2 (per vertex)", "Per pixel"};
    if (!xsgcfg::GetBool("renderer.native")) opt_disable_next("Only with the native renderer.");
    opt_choice("renderer.lighting", "Character lighting", kLighting,
               "PS2: the game's lights evaluated per vertex, as the VU1 programs did.\n"
               "Per pixel: the same lights, colours and specular evaluated for every pixel from the interpolated "
               "normal: smoother shading on characters, the same look otherwise.");
    if (!xsgcfg::GetBool("renderer.native")) opt_disable_next("Only with the native renderer.");
    opt_toggle("renderer.native_edge_fx", "Sharp character edges",
               "The game draws a soft-edge pass over every character that reads back the frame. On: it is redrawn at "
               "native resolution, so characters stay sharp. Off: it runs on the PS2 "
               "GS, which leaves blocky 1x pixels across the characters but keeps the soft contact shadow under "
               "some of them.");
    if (!xsgcfg::GetBool("renderer.native")) opt_disable_next("Only with the native renderer.");
    opt_slider("renderer.shadows", "Real shadows", 0, 100, 5, "%d%%",
               "Characters cast real shadows (a shadow map from the scene's key light) onto the floor, each other "
               "and themselves; the game's round blob shadows are turned off. 0: off (the game's blobs).");
    if (!xsgcfg::GetBool("renderer.native") || xsgcfg::GetInt("renderer.shadows") == 0) opt_disable_next("Only with real shadows.");
    opt_slider("renderer.shadow_angle", "Shadow light angle", 0, 85, 5, "%d\xc2\xb0",
               "The game lights characters from straight above, which would put every shadow under their feet. "
               "The shadow light leans this far from vertical, so shadows fall beside them.");
    if (!xsgcfg::GetBool("renderer.native") || xsgcfg::GetInt("renderer.shadows") == 0) opt_disable_next("Only with real shadows.");
    opt_slider("renderer.shadow_azimuth", "Shadow light direction", 0, 355, 5, "%d\xc2\xb0",
               "Which way the shadows fall (one light for every character, fixed in the world).");
    opt_group("PARALLEL-GS");
    static const char* kSsaa[] = {"Off", "2x", "4x", "8x", "16x"};
    opt_choice("renderer.ssaa", "Super-sampling", kSsaa,
               "paraLLEl-GS super-sampling: smoother edges at a GPU cost. Affects the window only; screenshots read "
               "single-sampled VRAM.");
    if (xsgcfg::GetInt("renderer.ssaa") < 2) opt_disable_next("Needs super-sampling 2x or more.");
    opt_toggle("renderer.ssaa_textures", "Super-sampled textures", "Textures are sampled at the super-sampled rate too.");
    if (xsgcfg::GetInt("renderer.ssaa") < 4) opt_disable_next("Needs super-sampling 4x or more.");
    opt_toggle("renderer.hires_scanout", "High-resolution scanout",
               "Scans out the super-sampled frame at full resolution instead of resolving it to 512 x 448.");
    if (RestartPending()) opt_text("Renderer changes apply after a restart: use Restart now below.", true);
    opt_end();
}

void TabGame(float scale) {
    opt_begin("##game", scale);
    opt_group("SPEED");
    static const char* kFps[] = {"60 (normal)", "30 (half speed)", "120 (double speed)", "Uncapped"};
    opt_choice("game.fps_limit", "FPS limit", kFps,
               "The game's vblank rate. The game logic runs per vblank, so this is also the game speed: 60 is normal, "
               "uncapped runs as fast as the PC allows (fast-forward). Applied live by the game process.");
    static const char* kText[] = {"Normal", "Fast", "Instant"};
    opt_choice("game.text_speed", "Text speed", kText,
               "How fast the field dialogue window types out: Normal as on the PS2, Fast three times as fast, Instant a "
               "whole line at once. Cutscene subtitles always appear whole; battle tutorial pages keep their own speed.");
    static const char* kTurbo[] = {"2x", "3x", "4x", "8x", "Uncapped"};
    opt_choice("game.turbo_speed", "Fast-forward speed", kTurbo,
               "Tab fast-forwards: the FPS limit times this while it is held. Uncapped runs as fast as the PC allows. "
               "Music and voices keep normal speed, so a voice line can be cut short.");
    static const char* kTurboPad[] = {"None", "L3 (left stick press)", "R3 (right stick press)"};
    opt_choice("game.turbo_button", "Fast-forward on gamepad", kTurboPad,
               "A gamepad button that fast-forwards like Tab (held, or toggled with the setting below). The game no "
               "longer sees that button.");
    opt_toggle("game.turbo_toggle", "Tab toggles fast-forward", "On: Tab (and the gamepad button) switches fast-forward on "
               "and off. Off: only while it is held.");
    opt_group("MOVIES");
    opt_toggle("game.movies", "Play movies", "The FMV cutscenes. Off skips them.");
    if (!xsgcfg::GetBool("game.movies")) opt_disable_next("Movies are off.");
    opt_toggle("game.uncensored", "Uncensored 3039C",
               "Censored / uncensored version of the 3039C scene. On plays 3039C_un.pss from the uncensored "
               "folder (the Japanese release's uncut picture with the English voices) in place of the disc's "
               "3039C.pss (no file: the disc's). Applies the next time the scene plays.");
    if (!xsgcfg::GetBool("game.movies") || !xsgcfg::GetBool("game.uncensored"))
        opt_disable_next("Uncensored is off.");
    opt_toggle("game.uncensored_subs", "English subtitles (3039C)",
               "The uncensored 3039C is the Japanese release's picture (Japanese subtitles burned in) with the US "
               "release's English voices. On shows the English subtitles at the top of the screen "
               "(uncensored/3039C_un.cap).");
    if (!xsgcfg::GetBool("game.movies") || !xsgcfg::GetBool("game.uncensored"))
        opt_disable_next("Uncensored is off.");
    opt_edit("game.uncensored_dir", "Uncensored folder", "Where 3039C_un.pss and 3039C_un.cap are looked for. Empty: the uncensored "
             "folder in the install root (next to xsg.exe, or in the AppImage), else uncensored in the game folder.");
    opt_group("AUDIO");
    opt_toggle("audio.enabled", "Audio", "Mutes or unmutes the game's sound output (live). Off at start opens no "
               "audio device at all.");
    opt_toggle("audio.sound_driver", "Sound driver",
               "Runs the game's IOP sound driver (RSSD). Off: no music, effects or voices are produced at all.");
    if (!xsgcfg::GetBool("audio.enabled")) opt_disable_next("Audio is muted.");
    opt_slider("audio.master", "Master volume", 0, 100, 5, "%d %%", "The whole mix, after the SPU2.");
    if (!xsgcfg::GetBool("audio.enabled")) opt_disable_next("Audio is muted.");
    opt_slider("audio.music", "Music", 0, 100, 5, "%d %%",
               "Sequenced music: the voices the sound driver plays on SPU2 core 0 (field and battle BGM).");
    if (!xsgcfg::GetBool("audio.enabled")) opt_disable_next("Audio is muted.");
    opt_slider("audio.effects", "Effects", 0, 100, 5, "%d %%", "Sound effects: SPU2 core 1 voices 0-19.");
    if (!xsgcfg::GetBool("audio.enabled")) opt_disable_next("Audio is muted.");
    opt_slider("audio.voice", "Voice and movies", 0, 100, 5, "%d %%",
               "The streamed audio: scene voice and movie soundtracks (SPU2 core 1 stream voices and AutoDMA). Scenes mix "
               "their background music into the same stream.");
    opt_group("MEMORY CARD");
    opt_toggle("game.memcard", "Memory card", "A memory card in slot 1. Off: the game sees no card.");
    if (!xsgcfg::GetBool("game.memcard")) opt_disable_next("No memory card.");
    opt_edit("game.memcard_dir", "Memory card folder",
             ("Where slot 1's saves are kept. Empty: " + g_mc_dir + ".").c_str());
    opt_group("GAME FILES");
    opt_edit("game.game_dir", "Game folder", "The folder with iso/ (the disc image) and, optionally, extracted-iso/ (SLUS_204.69). "
             "Empty: the folder the port was built with.");
    opt_edit("game.iso", "Disc image", "The disc image. Empty: the first image in <game folder>/iso.");
    opt_edit("game.elf", "Main executable", "SLUS_204.69. Empty: <game folder>/extracted-iso/SLUS_204.69, else the copy on the disc image.");
    opt_end();
}

struct Action { const char* name; const char* label; };
const Action kActions[] = {
    {"CIRCLE", "Circle (confirm)"}, {"CROSS", "Cross (cancel)"}, {"TRIANGLE", "Triangle"}, {"SQUARE", "Square"},
    {"START", "Start"}, {"SELECT", "Select"}, {"UP", "D-pad up"}, {"DOWN", "D-pad down"}, {"LEFT", "D-pad left"},
    {"RIGHT", "D-pad right"}, {"L1", "L1"}, {"R1", "R1"}, {"L2", "L2"}, {"R2", "R2"}, {"L3", "L3"}, {"R3", "R3"},
    {"LS_UP", "Left stick up"}, {"LS_DOWN", "Left stick down"}, {"LS_LEFT", "Left stick left"},
    {"LS_RIGHT", "Left stick right"}, {"RS_UP", "Right stick up"}, {"RS_DOWN", "Right stick down"},
    {"RS_LEFT", "Right stick left"}, {"RS_RIGHT", "Right stick right"},
};

#ifdef XSG_GPU_SDL
std::string PadLabel(int b) {
    std::string layout = xsgcfg::Get("gamepad.layout");
    static const char* kXbox[] = {"A", "B", "X", "Y"};
    static const char* kPs[] = {"Cross", "Circle", "Square", "Triangle"};
    static const char* kNin[] = {"B", "A", "Y", "X"};
    if (b >= 0 && b < 4) return layout == "playstation" ? kPs[b] : layout == "nintendo" ? kNin[b] : kXbox[b];
    switch (b) {
    case SDL_GAMEPAD_BUTTON_BACK: return layout == "playstation" ? "Share" : layout == "nintendo" ? "Minus" : "Back";
    case SDL_GAMEPAD_BUTTON_START: return layout == "playstation" ? "Options" : layout == "nintendo" ? "Plus" : "Start";
    case SDL_GAMEPAD_BUTTON_GUIDE: return "Guide";
    case SDL_GAMEPAD_BUTTON_LEFT_STICK: return "L-stick press";
    case SDL_GAMEPAD_BUTTON_RIGHT_STICK: return "R-stick press";
    case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER: return layout == "playstation" ? "L1" : layout == "nintendo" ? "L" : "LB";
    case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER: return layout == "playstation" ? "R1" : layout == "nintendo" ? "R" : "RB";
    case SDL_GAMEPAD_BUTTON_DPAD_UP: return "D-pad up";
    case SDL_GAMEPAD_BUTTON_DPAD_DOWN: return "D-pad down";
    case SDL_GAMEPAD_BUTTON_DPAD_LEFT: return "D-pad left";
    case SDL_GAMEPAD_BUTTON_DPAD_RIGHT: return "D-pad right";
    case SDL_GAMEPAD_BUTTON_COUNT: return layout == "playstation" ? "L2" : layout == "nintendo" ? "ZL" : "LT";
    case SDL_GAMEPAD_BUTTON_COUNT + 1: return layout == "playstation" ? "R2" : layout == "nintendo" ? "ZR" : "RT";
    default: return xsginput::PadButtonName(b);
    }
}

void BindRows(float scale) {
    (void)scale;
    auto keys = xsginput::KeyBinds();
    auto pads = xsginput::PadBinds();
    opt_bind_header("KEY 1", "KEY 2", "GAMEPAD");
    for (const Action& a : kActions) {
        uint32_t m = xsginput::TargetMask(a.name);
        std::vector<int> ks;
        for (auto& [sc, mm] : keys)
            if (mm == m) ks.push_back(sc);
        int pb = -1;
        for (auto& [b, mm] : pads)
            if (mm == m) { pb = b; break; }
        std::string c0 = ks.size() > 0 ? SDL_GetScancodeName(SDL_Scancode(ks[0])) : "";
        std::string c1 = ks.size() > 1 ? SDL_GetScancodeName(SDL_Scancode(ks[1])) : "";
        std::string c2 = pb >= 0 ? PadLabel(pb) : "";
        const char* cells[3] = {c0.c_str(), c1.c_str(), c2.c_str()};
        const bool en[3] = {true, true, true};
        std::string desc = std::string("DualShock 2 ") + a.label +
                           ".\n\nSelect a cell and press Enter / A, then the new key or button (Esc cancels). Delete, "
                           "Backspace or the gamepad's left face button clears a cell.";
        int r = opt_bind_row(a.name, a.label, desc.c_str(), cells, en);
        if (r < 0) continue;
        int cell = r % 10;
        int old = cell == 0 ? (ks.size() > 0 ? ks[0] : -1) : cell == 1 ? (ks.size() > 1 ? ks[1] : -1) : pb;
        if (r >= 10) {   // clear
            if (old >= 0) {
                if (cell < 2) xsginput::SetKeyBind(old, 0);
                else xsginput::SetPadBind(old, 0);
                xsginput::SaveBinds();
            }
        } else {
            g_cap = cell < 2 ? CAP_KEY : CAP_PAD;
            g_cap_mask = m;
            g_cap_old = old;
            g_cap_t = Now();
            int lx, ly;
            xsginput::MenuPad(&g_cap_pad_prev, &lx, &ly);
        }
    }
}

void FinishCapture(int code) {
    if (g_cap == CAP_KEY) {
        if (g_cap_old >= 0) xsginput::SetKeyBind(g_cap_old, 0);
        xsginput::SetKeyBind(code, g_cap_mask);
        Log("bind: key %s -> %s", SDL_GetScancodeName(SDL_Scancode(code)), xsginput::TargetNames(g_cap_mask).c_str());
    } else {
        for (auto& [b, mm] : xsginput::PadBinds())
            if (mm == g_cap_mask) xsginput::SetPadBind(b, 0);
        xsginput::SetPadBind(code, g_cap_mask);
        Log("bind: gamepad %s -> %s", xsginput::PadButtonName(code), xsginput::TargetNames(g_cap_mask).c_str());
    }
    xsginput::SaveBinds();
    g_cap = CAP_NONE;
}
#endif

void TabControls(float scale) {
    opt_begin("##controls", scale);
    opt_group("GAMEPAD");
    static const char* kLayout[] = {"Xbox", "PlayStation", "Nintendo"};
    opt_choice("gamepad.layout", "Button labels", kLayout,
               "How the gamepad's buttons are named here. Nintendo also swaps confirm and back in this menu (A on the "
               "right). Game bindings are by position, so the game is unaffected.");
    opt_slider("gamepad.deadzone", "Stick dead zone", 0, 32000, 500, "%d",
               "Stick travel (of 32767) ignored around the centre. Default 8000.");
    opt_slider("gamepad.trigger_threshold", "Trigger threshold", 0, 32000, 500, "%d",
               "Trigger travel that counts as an L2 / R2 press. Default 8000.");
    opt_group("MOUSE");
    opt_toggle("mouse.enabled", "Mouse control",
               "Play with the mouse. Left click: select and confirm. Right click: back. Middle click: the camp menu. "
               "Wheel: up / down. Side buttons: L1 / R1.");
    const bool mouse_on = xsgcfg::GetBool("mouse.enabled");
    const char* const off_note = mouse_on ? nullptr : "MOUSE CONTROL IS OFF";
    auto gate = [&](const char* also = nullptr) { if (off_note) opt_disable_next(off_note); else if (also) opt_disable_next(also); };
    gate();
    opt_toggle("mouse.hover", "Point to select", "Pointing at a menu entry selects it. Off: a click selects it, a second click confirms.");
    static const char* kClick[] = {"Does nothing", "Confirms"};   // mouse.click_advances: 0 | 1
    gate();
    opt_choice("mouse.click_advances", "Click on nothing", kClick,
               "A left click with nothing clickable under the pointer. Confirms: it advances text, talks, examines.");
    static const char* kField[] = {"Off", "Hold the button", "Click a spot"};
    gate();
    opt_choice("mouse.field", "Walk with the mouse",  kField,
               "Hold the button: the player walks toward the pointer while the left button is held (runs when it is far); "
               "a click talks or examines. Click a spot: click where to walk, or a person to walk up and talk; holding also walks.");
    gate(xsgcfg::Get("mouse.field") == "off" ? "WALKING IS OFF" : nullptr);
    opt_slider("mouse.run_radius", "Run beyond", 16, 400, 8, "%d px",
               "Pointer distance from the player (game pixels) past which walking becomes running.");
    gate();
    opt_slider("mouse.hide_after", "Hide idle pointer", 0, 30, 1, "%d s", "Hidden after this many seconds without movement. "
               "It also hides when a key or gamepad button is pressed, and returns when moved.", "Never");
    opt_group("BINDINGS");
#ifdef XSG_GPU_SDL
    BindRows(scale);
    if (opt_button("##reset_binds", "Reset all bindings", "Back to the default keyboard and gamepad layout "
                   "(port/docs/STAGE10_INPUT.md section 2)."))
        xsginput::ResetBinds();
#else
    opt_text("Rebinding needs SDL3.");
#endif
    opt_end();
}

void TabInfo(float scale) {
    opt_begin("##info", scale);
    opt_group("OVERLAY");
    static const char* kOverlay[] = {"Off", "FPS", "Full"};
    opt_choice("overlay.mode", "Performance overlay", kOverlay,
               "F10 cycles it: off, the frame rate, or a full panel with 1% / 0.1% lows, a frame-time graph, resolutions, "
               "present mode, GPU and the renderer's counters.");
    std::string sv = g_shot_note.empty() || Now() - g_shot_note_t > 4 ? "" : g_shot_note;
    if (opt_button("##shot", "Take screenshot", "Writes a PNG of the current game frame (without the menu) to "
                   "[game] screenshot_dir, default ~/Pictures/xsg (Debug tab).", sv.empty() ? "PNG" : sv.c_str()) &&
        g_host.screenshot) {
        std::string dir;
        if (const char* d = xsgcfg::CStr("game.screenshot_dir")) dir = d;
#ifdef _WIN32
        else if (std::string u = XsgWinDir("USERPROFILE"); !u.empty()) dir = u + "/Pictures/xsg";
#else
        else if (const char* h = std::getenv("HOME"); h && *h) dir = std::string(h) + "/Pictures/xsg";
#endif
        else dir = ".";
        char name[64];
        std::time_t t = std::time(nullptr);
        std::strftime(name, sizeof name, "/xsg_%Y%m%d_%H%M%S.png", std::localtime(&t));
        g_host.screenshot(dir + name);
        g_shot_note = "SAVED";
        g_shot_note_t = Now();
    }
    opt_group("BUILD");
    opt_info("##ver", "Version", XSG_BUILD_VERSION, "The port's git revision at build time.");
    static std::string imv = std::string("Dear ImGui ") + IMGUI_VERSION;
    opt_info("##imgui", "Menu", imv.c_str(), "The menu is drawn with Dear ImGui (MIT) through Granite.");
    static std::string gpu = g_dev ? g_dev->get_gpu_properties().deviceName : "";
    opt_info("##gpu", "GPU", gpu.c_str(), "The Vulkan device xsg-gpu renders on.");
    std::string path = xsgcfg::Path();
    opt_info("##ini", "Settings file", path.c_str(), "Every setting of the port is kept here and every one can be changed "
             "in this menu. XSG_CONFIG=<file> picks another file; no other environment variable sets anything.");
    if (!xsgcfg::IgnoredEnv().empty()) {
        opt_group("IGNORED XSG_* ENVIRONMENT");
        opt_text("These are no longer read: set them in settings.ini (or here) instead.", true);
        for (auto& l : xsgcfg::IgnoredEnv()) opt_text(l.c_str());
    }
    opt_end();
}

/* Every [debug] key of the table (port/runtime/xsg_settings_table.h), in its
   order, each with the row its value list calls for. */
void TabDebug(float scale) {
    opt_begin("##debug", scale);
    opt_group("RUNTIME");
    static const char* kOverlay[] = {"Off", "FPS", "Full"};
    opt_choice("overlay.mode", "Performance overlay", kOverlay, "F10 cycles it.");
    opt_edit("game.screenshot_dir", "Screenshot folder", "Where Take screenshot (Info) writes. Empty: ~/Pictures/xsg.");
    opt_group("DEVELOPER SWITCHES (AFTER RESTART)");
    opt_text("Traces, captures, logs and test hooks. They are read when the game starts.");
    for (int i = 0; const xsgcfg::Meta* m = xsgcfg::At(i); ++i) {
        if (std::strncmp(m->key, "debug.", 6)) continue;
        opt_auto(m->key, m->key + 6, m->desc);
    }
    if (RestartPending()) opt_text("Changes apply after a restart: use Restart now below.", true);
    opt_end();
}

/* ------------------------------------------------------------- overlay */
void Percentiles(float* avg, float* low1, float* low01, float* maxms) {
    // lows over the last ~10 s of presents (TotK Recomp's perfmon: the frame rate of the slowest 1% / 0.1% frames)
    std::vector<float> v(g_ft.begin(), g_ft.end());
    *avg = *low1 = *low01 = *maxms = 0;
    if (v.empty()) return;
    double sum = 0;
    for (float f : v) sum += f;
    *avg = float(sum / v.size());
    std::sort(v.begin(), v.end(), std::greater<float>());
    auto low = [&](double frac) {
        size_t n = std::max<size_t>(1, size_t(v.size() * frac));
        double s = 0;
        for (size_t i = 0; i < n; ++i) s += v[i];
        return float(1000.0 / (s / n));
    };
    *low1 = low(0.01);
    *low01 = low(0.001);
    *maxms = v[0];
}

/* Everything the frame's draw lists hold (vertices, indices, commands with their clip rects and
   textures): ~20 us for a full menu. */
uint64_t HashDrawData(const ImDrawData* dd) {
    if (!dd || !dd->Valid || dd->TotalVtxCount == 0) return 0;
    uint64_t h = 0x9E3779B97F4A7C15ull ^ uint64_t(dd->CmdListsCount);
    auto mix = [&](const void* p, size_t n) {
        const uint8_t* b = static_cast<const uint8_t*>(p);
        size_t i = 0;
        for (; i + 8 <= n; i += 8) {
            uint64_t w;
            std::memcpy(&w, b + i, 8);
            h = (h ^ w) * 0x100000001B3ull;
            h ^= h >> 29;
        }
        uint64_t w = 0;
        std::memcpy(&w, b + i, n - i);
        h = (h ^ w ^ n) * 0x100000001B3ull;
    };
    mix(&dd->DisplaySize, sizeof dd->DisplaySize);
    for (const ImDrawList* l : dd->CmdLists) {
        mix(l->VtxBuffer.Data, size_t(l->VtxBuffer.Size) * sizeof(ImDrawVert));
        mix(l->IdxBuffer.Data, size_t(l->IdxBuffer.Size) * sizeof(ImDrawIdx));
        for (const ImDrawCmd& c : l->CmdBuffer) {
            mix(&c.ClipRect, sizeof c.ClipRect);
            const ImTextureID t = c.GetTexID();
            mix(&t, sizeof t);
            mix(&c.ElemCount, sizeof c.ElemCount);
        }
    }
    return h ? h : 1;
}

/* Fast-forward badge, top left: two arrows and the speed. */
void TurboDraw(float scale) {
    const std::string t = xsgcfg::Get("game.turbo_speed");
    char txt[24];
    std::snprintf(txt, sizeof txt, t == "uncapped" ? "MAX" : "x%d", std::max(2, std::atoi(t.c_str())));
    ImDrawList* dl = ImGui::GetForegroundDrawList();
    const ImVec2 ts = ImGui::CalcTextSize(txt);
    const float pad = 7 * scale, aw = ts.y * 0.55f, gap = 4 * scale;
    const ImVec2 a(14 * scale, 14 * scale), b(a.x + pad * 2 + aw * 2 + gap + ts.x + 2 * gap, a.y + ts.y + pad * 2);
    dl->AddRectFilled(a, b, IM_COL32(14, 13, 44, 190));
    dl->AddRect(a, b, IM_COL32(150, 180, 235, 120));
    DrawBrackets(dl, a, b, col::kCyan, 6 * scale, 1.5f * scale);
    const float y0 = a.y + pad, y1 = y0 + ts.y;
    for (int i = 0; i < 2; ++i) {
        const float x = a.x + pad + i * aw;
        dl->AddTriangleFilled(ImVec2(x, y0 + ts.y * 0.15f), ImVec2(x + aw, (y0 + y1) * 0.5f), ImVec2(x, y1 - ts.y * 0.15f), col::kCyan);
    }
    dl->AddText(ImVec2(a.x + pad + aw * 2 + gap * 2, y0), col::kText, txt);
}

void OverlayDraw(float scale) {
    if (!g_overlay) return;
    ImVec2 sz = ImGui::GetIO().DisplaySize;
    ImDrawList* dl = g_open ? ImGui::GetBackgroundDrawList() : ImGui::GetForegroundDrawList();
    if (g_overlay == 1) {
        char t[48];
        std::snprintf(t, sizeof t, "%.0f FPS", g_fps_shown);
        ImVec2 ts = ImGui::CalcTextSize(t);
        float pad = 7 * scale;
        ImVec2 a(sz.x - 14 * scale - ts.x - pad * 2, 14 * scale), b(sz.x - 14 * scale, 14 * scale + ts.y + pad * 2);
        dl->AddRectFilled(a, b, IM_COL32(14, 13, 44, 190));
        dl->AddRect(a, b, IM_COL32(150, 180, 235, 120));
        DrawBrackets(dl, a, b, col::kCyan, 6 * scale, 1.5f * scale);
        dl->AddText(ImVec2(a.x + pad, a.y + pad), col::kText, t);
        return;
    }
    ImGui::SetNextWindowPos(ImVec2(sz.x - 14 * scale, 14 * scale), ImGuiCond_Always, ImVec2(1, 0));
    ImGui::SetNextWindowSize(ImVec2(420 * scale, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(14 * scale, 10 * scale));
    ImGui::Begin("##perf", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoNav |
                                        ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoSavedSettings |
                                        ImGuiWindowFlags_AlwaysAutoResize);
    ImGui::PopStyleVar();
    if (g_open) ImGui::BringWindowToDisplayBack(ImGui::GetCurrentWindow());
    else ImGui::BringWindowToDisplayFront(ImGui::GetCurrentWindow());
    ImGuiWindow* w = ImGui::GetCurrentWindow();
    Panel(ImGui::GetWindowDrawList(), w->Pos, ImVec2(w->Pos.x + w->Size.x, w->Pos.y + w->Size.y), scale * 0.6f, 0.9f, false);
    ImGui::PushFont(g_small);
    float avg, l1, l01, mx;
    Percentiles(&avg, &l1, &l01, &mx);
    const ImVec4 lab = ImGui::ColorConvertU32ToFloat4(col::kSteel), cy = ImGui::ColorConvertU32ToFloat4(col::kCyan);
    ImGui::TextColored(cy, "XSG-GPU  PERFORMANCE");
    auto row = [&](const char* l, const char* fmt, ...) {
        char b[128];
        va_list ap;
        va_start(ap, fmt);
        std::vsnprintf(b, sizeof b, fmt, ap);
        va_end(ap);
        ImGui::TextColored(lab, "%s", l);
        ImGui::SameLine(150 * scale);
        ImGui::TextUnformatted(b);
    };
    row("FPS", "%.1f    1%% low %.1f    0.1%% low %.1f", g_fps_shown, l1, l01);
    row("FRAME", "%.2f ms avg    %.1f ms max", avg, mx);
    // frame-time graph, last 240 presents
    {
        float vals[240];
        int n = int(std::min<size_t>(240, g_ft.size()));
        for (int i = 0; i < n; ++i) vals[i] = g_ft[(g_ft_pos + g_ft.size() - n + i) % g_ft.size()];
        float top = std::max(34.0f, mx);
        ImGui::PlotLines("##ft", vals, n, 0, nullptr, 0, top, ImVec2(-FLT_MIN, 54 * scale));
    }
    row("WINDOW", "%u x %u", g_st.target_w, g_st.target_h);
    row("IMAGE", "%u x %u   (scanout %u x %u)", g_st.image_w, g_st.image_h, g_st.scan_w, g_st.scan_h);
    row("PRESENT", "%s", g_st.present);
    static std::string gpu;
    static double vram_gb;
    if (gpu.empty() && g_dev) {
        gpu = g_dev->get_gpu_properties().deviceName;
        VkPhysicalDeviceMemoryProperties mp;
        vkGetPhysicalDeviceMemoryProperties(g_dev->get_physical_device(), &mp);
        uint64_t v = 0;
        for (uint32_t h = 0; h < mp.memoryHeapCount; h++)
            if (mp.memoryHeaps[h].flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT) v = std::max<uint64_t>(v, mp.memoryHeaps[h].size);
        vram_gb = v / double(1u << 30);
    }
    row("GPU", "%s", gpu.c_str());
    row("VRAM", "%.1f GB", vram_gb);
    row("RING", "%.2f MB / %u MB (%.1f%%)", g_st.ring_used / 1048576.0, g_st.ring_size >> 20,
        g_st.ring_size ? 100.0 * g_st.ring_used / g_st.ring_size : 0.0);
    row("VSYNCS", "%llu   presents %llu", (unsigned long long)g_st.vsyncs, (unsigned long long)g_st.presents);
    if (g_st.native_on)
        row("NATIVE", "%u batches/frame   frames native %llu / VU1+GS %llu", g_st.native_batches,
            (unsigned long long)g_st.native_presents, (unsigned long long)(g_st.presents - g_st.native_presents));
    else
        row("NATIVE", "off (all 3D through VU1 + paraLLEl-GS)");
    ImGui::PopFont();
    ImGui::End();
}

/* ------------------------------------------------------------- the menu window */
ImGuiID g_footer_first;   // CONTINUE, where Down from the last option row lands
ImGuiID g_footer[3];      // CONTINUE, RESTART NOW, QUIT GAME
ImGuiWindow* g_footer_row_win;

/* Keyboard / gamepad focus for the footer buttons (CONTINUE, RESTART NOW, QUIT
   GAME).  Down past the last option row has nothing below it inside the rows'
   scroll area, so ImGui's move request ends without a result: it lands on
   CONTINUE here.  On the footer, Left/Right step between the buttons and Up goes
   back to the row it came from (handled here: ImGui's own move requests find
   nothing from a programmatic focus outside the rows' scope). */
ImGuiID g_footer_row;   // the option row Down left from

void FooterNav() {
    ImGuiContext& g = *GImGui;
    ImGuiWindow* menu = ImGui::FindWindowByName("##menu");
    if (!g_footer[0] || !menu) return;
    int on = -1;
    for (int i = 0; i < 3; ++i)
        if (g_footer[i] && g.NavId == g_footer[i]) on = i;
    auto pressed = [](ImGuiKey a, ImGuiKey b) { return ImGui::IsKeyPressed(a, true) || ImGui::IsKeyPressed(b, true); };
    auto focus = [&](ImGuiID id, ImGuiWindow* w) {
        ImGui::NavMoveRequestCancel();
        ImGui::SetFocusID(id, w);
        ImGui::SetNavCursorVisible(true);
    };
    if (on >= 0) {
        if (pressed(ImGuiKey_LeftArrow, ImGuiKey_GamepadDpadLeft)) focus(g_footer[(on + 2) % 3], menu);
        else if (pressed(ImGuiKey_RightArrow, ImGuiKey_GamepadDpadRight)) focus(g_footer[(on + 1) % 3], menu);
        else if (pressed(ImGuiKey_UpArrow, ImGuiKey_GamepadDpadUp)) {
            if (g_footer_row) {
                ImGui::NavMoveRequestCancel();
                ImGui::SetFocusID(g_footer_row, g_footer_row_win);
                ImGui::SetNavCursorVisible(true);
            }
        } else if (g.NavMoveDir != ImGuiDir_None) ImGui::NavMoveRequestCancel();   // Down: the bottom row, no wrap
        return;
    }
    if (g.NavMoveDir != ImGuiDir_Down || !g.NavMoveScoringItems || !g.NavWindow) return;
    if (g.NavMoveResultLocal.ID || g.NavMoveResultLocalVisible.ID || g.NavMoveResultOther.ID) return;
    g_footer_row = g.NavId;
    g_footer_row_win = g.NavWindow;
    focus(g_footer[0], menu);
}

void Bottom(float scale, float w) {
    float bh = std::round(44 * scale), bw = std::round(190 * scale);
    auto button = [&](const char* id, const char* label, bool accent) {
        ImVec2 p = ImGui::GetCursorScreenPos();
        bool click = ImGui::InvisibleButton(id, ImVec2(bw, bh));
        bool sel = ImGui::IsItemHovered() || (ImGui::IsItemFocused() && GImGui->NavCursorVisible);
        ImDrawList* dl = ImGui::GetWindowDrawList();
        ImVec2 b(p.x + bw, p.y + bh);
        dl->AddRectFilled(p, b, sel ? IM_COL32(60, 76, 150, 200) : IM_COL32(14, 14, 44, 200));
        dl->AddRect(p, b, sel ? col::kCyan : accent ? col::kWarn : col::kFrameDim);
        if (sel) DrawBrackets(dl, ImVec2(p.x - 3, p.y - 3), ImVec2(b.x + 3, b.y + 3), col::kCyan, 7 * scale, 1.5f * scale);
        ImVec2 ts = ImGui::CalcTextSize(label);
        dl->AddText(ImVec2(p.x + (bw - ts.x) * 0.5f, p.y + (bh - ts.y) * 0.5f), accent && !sel ? col::kWarn : col::kText, label);
        return click;
    };
    if (button("##continue", "CONTINUE", false)) SetOpen(false);
    g_footer_first = g_footer[0] = ImGui::GetItemID();
    ImGui::SameLine();
    bool pend = RestartPending();
    const bool restart_click = button("##restart", pend ? "RESTART NOW  *" : "RESTART NOW", pend);
    g_footer[1] = ImGui::GetItemID();
    if (restart_click) {
        xsgcfg::SaveNow();
        Log("restart: asking the game to restart");
        Publish(true);
    }
    ImGui::SameLine();
    const bool quit_click = button("##quit", "QUIT GAME", false);
    g_footer[2] = ImGui::GetItemID();
    if (quit_click && g_host.quit) {
        xsgcfg::SaveNow();
        g_host.quit();
    }
    ImGui::SameLine();
    const char* hint = g_cap ? "Press the new key or button.   Esc / wait: cancel"
                             : "LB / RB  Q / E  tabs      A / Enter  change      B / Esc  close";
    ImGui::PushFont(g_small);
    ImVec2 ts = ImGui::CalcTextSize(hint);
    ImVec2 c = ImGui::GetCursorScreenPos();
    float right = ImGui::GetWindowPos().x + w - ImGui::GetStyle().WindowPadding.x;
    ImGui::GetWindowDrawList()->AddText(ImVec2(std::max(c.x + 12 * scale, right - ts.x), c.y + (bh - ts.y) * 0.5f),
                                        col::kTextDim, hint);
    ImGui::PopFont();
}

void TabBar(float scale, float w) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 p = ImGui::GetCursorScreenPos();
    float x = p.x, h = std::round(40 * scale);
    for (int i = 0; i < TAB_COUNT; ++i) {
        ImVec2 ts = ImGui::CalcTextSize(kTabNames[i]);
        float tw = ts.x + 40 * scale;
        ImGui::SetCursorScreenPos(ImVec2(x, p.y));
        ImGui::PushID(i);
        if (ImGui::InvisibleButton("##tab", ImVec2(tw, h), ImGuiButtonFlags_None) && g_tab != i) {
            g_tab_req = i;
        }
        bool hov = ImGui::IsItemHovered();
        ImGui::PopID();
        bool cur = g_tab == i;
        ImVec2 a(x, p.y), b(x + tw, p.y + h);
        if (cur) {
            dl->AddRectFilledMultiColor(a, b, IM_COL32(118, 214, 255, 10), IM_COL32(118, 214, 255, 10),
                                        IM_COL32(118, 214, 255, 60), IM_COL32(118, 214, 255, 60));
            dl->AddLine(ImVec2(a.x, b.y - 1), ImVec2(b.x, b.y - 1), col::kCyan, 2.5f * scale);
            DrawBrackets(dl, a, b, col::kCyan, 6 * scale, 1.2f * scale);
        } else if (hov) {
            dl->AddRectFilled(a, b, IM_COL32(150, 180, 235, 20));
        }
        dl->AddText(ImVec2(x + 20 * scale, p.y + (h - ts.y) * 0.5f), cur ? col::kText : hov ? col::kText : col::kTextDim,
                    kTabNames[i]);
        x += tw + 6 * scale;
    }
    dl->AddLine(ImVec2(p.x, p.y + h), ImVec2(p.x + w, p.y + h), col::kFrameDim);
    ImGui::SetCursorScreenPos(ImVec2(p.x, p.y + h + 14 * scale));
}

void LayoutMenu(float scale) {
    ImGuiIO& io = ImGui::GetIO();
    ImVec2 sz = io.DisplaySize;
    float a = g_fade;
    Backdrop(ImGui::GetBackgroundDrawList(), sz, scale, a);
    float w = std::min(sz.x - 40 * scale, std::round(1500 * scale)), h = std::min(sz.y - 40 * scale, std::round(900 * scale));
    float slide = (1 - a) * 16 * scale;   // a quick fade and rise on opening
    ImGui::SetNextWindowPos(ImVec2(std::round((sz.x - w) * 0.5f), std::round((sz.y - h) * 0.5f + slide)));
    ImGui::SetNextWindowSize(ImVec2(w, h));
    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, a);
    ImGui::Begin("##menu", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings |
                                        ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoScrollWithMouse);
    ImGuiWindow* win = ImGui::GetCurrentWindow();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    Panel(dl, win->Pos, ImVec2(win->Pos.x + w, win->Pos.y + h), scale, a);
    // header: title, a thin rule and a status tag
    ImGui::PushFont(g_head);
    ImVec2 tp = ImGui::GetCursorScreenPos();
    dl->AddText(tp, col::kText, "XENOSAGA EPISODE I \xe2\x80\x94 PC");
    float th = ImGui::GetFontSize();
    ImGui::PopFont();
    ImGui::PushFont(g_small);
    const char* tag = "SYSTEM CONFIGURATION";
    ImVec2 tg = ImGui::CalcTextSize(tag);
    float rx = win->Pos.x + w - ImGui::GetStyle().WindowPadding.x;
    dl->AddText(ImVec2(rx - tg.x, tp.y + th - tg.y - 4 * scale), col::kSteel, tag);
    ImGui::PopFont();
    dl->AddLine(ImVec2(tp.x, tp.y + th + 6 * scale), ImVec2(rx, tp.y + th + 6 * scale), col::kFrameDim);
    dl->AddRectFilled(ImVec2(tp.x, tp.y + th + 5 * scale), ImVec2(tp.x + 120 * scale, tp.y + th + 8 * scale), col::kCyan);
    ImGui::SetCursorScreenPos(ImVec2(tp.x, tp.y + th + 18 * scale));
    float cw = w - ImGui::GetStyle().WindowPadding.x * 2;
    TabBar(scale, cw);
    opt_reserve_bottom(std::round(44 * scale) + 18 * scale);
    switch (g_tab) {
    case TAB_DISPLAY: TabDisplay(scale); break;
    case TAB_RENDERER: TabRenderer(scale); break;
    case TAB_GAME: TabGame(scale); break;
    case TAB_CONTROLS: TabControls(scale); break;
    case TAB_INFO: TabInfo(scale); break;
    default: TabDebug(scale); break;
    }
    ImGui::SetCursorScreenPos(ImVec2(tp.x, win->Pos.y + h - ImGui::GetStyle().WindowPadding.y - std::round(44 * scale)));
    Bottom(scale, w);
    FooterNav();
    // the capture prompt
    if (g_cap) {
        ImVec2 c(win->Pos.x + w * 0.5f, win->Pos.y + h * 0.5f);
        ImVec2 pa(c.x - 260 * scale, c.y - 60 * scale), pb(c.x + 260 * scale, c.y + 60 * scale);
        ImDrawList* fg = ImGui::GetForegroundDrawList();
        fg->AddRectFilled(ImVec2(0, 0), sz, IM_COL32(0, 0, 10, 110));
        Panel(fg, pa, pb, scale, 1.0f);
        const char* t1 = g_cap == CAP_KEY ? "PRESS A KEY" : "PRESS A GAMEPAD BUTTON";
        std::string t2 = "for " + xsginput::TargetNames(g_cap_mask) + "   (Esc cancels)";
        ImVec2 s1 = ImGui::CalcTextSize(t1), s2 = ImGui::CalcTextSize(t2.c_str());
        fg->AddText(ImVec2(c.x - s1.x * 0.5f, c.y - s1.y - 4 * scale), col::kCyan, t1);
        fg->AddText(ImVec2(c.x - s2.x * 0.5f, c.y + 4 * scale), col::kTextDim, t2.c_str());
    }
    ImGui::End();
    ImGui::PopStyleVar();

    // tab switching and closing (not while a binding waits for its press or a text field is open)
    if (!g_cap && !opt_editing()) {
        // the mouse as in the game: side buttons L1 / R1, right click back (not while a popup is open)
        const bool popup = ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId);
        if (ImGui::IsKeyPressed(ImGuiKey_GamepadL1, false) || ImGui::IsKeyPressed(ImGuiKey_Q, false) || ImGui::IsMouseClicked(3))
            g_tab_req = (g_tab + TAB_COUNT - 1) % TAB_COUNT;
        if (ImGui::IsKeyPressed(ImGuiKey_GamepadR1, false) || ImGui::IsKeyPressed(ImGuiKey_E, false) || ImGui::IsMouseClicked(4))
            g_tab_req = (g_tab + 1) % TAB_COUNT;
        if (ImGui::IsKeyPressed(ImGuiKey_GamepadFaceRight, false) || ImGui::IsKeyPressed(ImGuiKey_Escape, false) ||
            (!popup && ImGui::IsMouseClicked(ImGuiMouseButton_Right)))
            SetOpen(false);
    }
}

}  // namespace
static void PadFrame();
namespace {

/* ------------------------------------------------------------- first-run setup (port/docs/SETUP.md)
   A full-window screen in the menu's style, shown when the game has no usable disc image
   (GPU_MSG_SETUP): Choose disc image... (SDL's file dialog, the XDG portal on Linux), or an
   .iso dropped on the window; Continue once xsg_iso_check accepts it (saved as [game] iso). */
struct {
    bool active;
    int result;               // 1 continue, -1 quit
    std::string path;         // the candidate (or what the game tried)
    std::string search_dir;
    int code = XSG_ISO_NONE;
    std::string status, detail;
    int focus = -1;           // a button to focus at the next layout (0 choose, 1 continue, 2 quit)
    bool dialog_open;
    std::mutex m;             // the dialog's callback may run on another thread
    bool dialog_done;
    std::string dialog_pick;  // "" cancelled
    std::string dialog_err;
} g_setup;

void SetupCandidate(const std::string& path, bool initial = false) {
    XsgIsoInfo info;
    g_setup.path = path;
    g_setup.code = xsg_iso_check(path.c_str(), &info);
    char msg[4400];
    xsg_iso_message(g_setup.code, &info, path.c_str(), msg, sizeof msg);
    g_setup.status = msg;
    switch (g_setup.code) {
    case XSG_ISO_OK: g_setup.detail = path; break;
    case XSG_ISO_GONE:
        g_setup.status = initial ? "The disc image set before is gone" : "No such file";
        g_setup.detail = path + (initial ? " was moved or deleted. Choose it again." : "");
        break;
    case XSG_ISO_WRONG_GAME: g_setup.detail = path; break;
    case XSG_ISO_NOT_ISO:
        g_setup.detail = "A disc image is an .iso (or a .bin / .img with 2048-byte sectors, or a CHD from chdman createdvd) dumped from the game disc.";
        break;
    default: g_setup.detail = path; break;
    }
    if (g_setup.code == XSG_ISO_OK) g_setup.focus = 1;
    Log("setup: %s -> %s", path.c_str(), g_setup.status.c_str());
}

#ifdef XSG_GPU_SDL
void SDLCALL SetupDialogDone(void*, const char* const* files, int) {
    std::lock_guard<std::mutex> l(g_setup.m);
    g_setup.dialog_done = true;
    g_setup.dialog_pick = files && files[0] ? files[0] : "";
    g_setup.dialog_err = files ? "" : SDL_GetError();
}
#endif

void SetupChoose() {
#ifdef XSG_GPU_SDL
    if (g_setup.dialog_open) return;
    static const SDL_DialogFileFilter kFilters[] = {{"Disc images (*.iso, *.chd, *.bin, *.img)", "iso;chd;bin;img"}, {"All files", "*"}};
    std::string start;
    if (size_t sl = g_setup.path.rfind('/'); sl != std::string::npos && sl > 0) start = g_setup.path.substr(0, sl + 1);
#ifdef _WIN32
    else if (std::string u = XsgWinDir("USERPROFILE"); !u.empty()) start = u + "/";
    if (size_t sl = start.find_last_of("/\\"); sl != std::string::npos && sl > 0 && sl + 1 == start.size())
        start.pop_back();   // the CRT's stat() refuses a directory with a trailing separator
#else
    else if (const char* h = std::getenv("HOME"); h && *h) start = std::string(h) + "/";
#endif
    struct stat st;
    if (!start.empty() && (::stat(start.c_str(), &st) != 0 || !S_ISDIR(st.st_mode))) start.clear();
    g_setup.dialog_open = true;
    Log("setup: file dialog");
#ifdef _WIN32
    for (char& c : start) if (c == '/') c = '\\';   // the common dialog takes "C:\dir\" as a folder, "C:/dir/" as a file name
#endif
    SDL_ShowOpenFileDialog(SetupDialogDone, nullptr, g_win, kFilters, 2, start.empty() ? nullptr : start.c_str(), false);
#endif
}

/* The dialog's answer, on the main thread. */
void SetupPollDialog() {
    std::string pick, err;
    {
        std::lock_guard<std::mutex> l(g_setup.m);
        if (!g_setup.dialog_done) return;
        g_setup.dialog_done = false;
        pick.swap(g_setup.dialog_pick);
        err.swap(g_setup.dialog_err);
    }
    g_setup.dialog_open = false;
    if (!pick.empty()) SetupCandidate(pick);
    else if (!err.empty()) {
        Log("setup: file dialog failed: %s", err.c_str());
        g_setup.status = "The file dialog could not open";
        g_setup.detail = "Drop the .iso or .chd file on this window instead.  (" + err + ")";
        g_setup.code = XSG_ISO_NONE;
    }
}

void SetupContinue() {
    if (g_setup.code != XSG_ISO_OK) return;
    // checked again now: the file may have gone since it was picked
    SetupCandidate(g_setup.path);
    if (g_setup.code != XSG_ISO_OK) return;
    xsgcfg::Set("game.iso", g_setup.path);
    xsgcfg::SaveNow();
    g_setup.result = 1;
}

void LayoutSetup(float scale) {
    ImGuiIO& io = ImGui::GetIO();
    ImVec2 sz = io.DisplaySize;
    ImDrawList* bg = ImGui::GetBackgroundDrawList();
    bg->AddRectFilledMultiColor(ImVec2(0, 0), sz, IM_COL32(12, 12, 40, 255), IM_COL32(12, 12, 40, 255), IM_COL32(3, 3, 14, 255),
                                IM_COL32(3, 3, 14, 255));
    Backdrop(bg, sz, scale, 1.0f);
    float w = std::min(sz.x - 40 * scale, std::round(1180 * scale)), h = std::min(sz.y - 40 * scale, std::round(470 * scale));
    ImGui::SetNextWindowPos(ImVec2(std::round((sz.x - w) * 0.5f), std::round((sz.y - h) * 0.5f)));
    ImGui::SetNextWindowSize(ImVec2(w, h));
    ImGui::Begin("##setup", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoMove |
                                         ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoScrollbar);
    ImGuiWindow* win = ImGui::GetCurrentWindow();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    Panel(dl, win->Pos, ImVec2(win->Pos.x + w, win->Pos.y + h), scale, 1.0f);
    const float pad = ImGui::GetStyle().WindowPadding.x;
    const float rx = win->Pos.x + w - pad, cw = w - 2 * pad;
    // header, as the settings menu's
    ImGui::PushFont(g_head);
    ImVec2 tp = ImGui::GetCursorScreenPos();
    dl->AddText(tp, col::kText, "XENOSAGA EPISODE I \xe2\x80\x94 PC");
    float th = ImGui::GetFontSize();
    ImGui::PopFont();
    ImGui::PushFont(g_small);
    const char* tag = "FIRST-TIME SETUP";
    ImVec2 tg = ImGui::CalcTextSize(tag);
    dl->AddText(ImVec2(rx - tg.x, tp.y + th - tg.y - 4 * scale), col::kSteel, tag);
    ImGui::PopFont();
    dl->AddLine(ImVec2(tp.x, tp.y + th + 6 * scale), ImVec2(rx, tp.y + th + 6 * scale), col::kFrameDim);
    dl->AddRectFilled(ImVec2(tp.x, tp.y + th + 5 * scale), ImVec2(tp.x + 120 * scale, tp.y + th + 8 * scale), col::kCyan);
    ImGui::SetCursorScreenPos(ImVec2(tp.x, tp.y + th + 30 * scale));

    auto group = [&](const char* title) {   // the option pages' small-caps cyan group label
        ImVec2 p = ImGui::GetCursorScreenPos();
        ImFont* f = ImGui::GetFont();
        const float fs = ImGui::GetFontSize() * 0.8f;
        dl->AddRectFilled(ImVec2(p.x + 3 * scale, p.y + fs * 0.25f), ImVec2(p.x + 3 * scale + fs * 0.5f, p.y + fs * 0.75f), col::kCyan);
        dl->AddText(f, fs, ImVec2(p.x + 3 * scale + fs * 0.9f, p.y), col::kCyan, title);
        const float tw = f->CalcTextSizeA(fs, FLT_MAX, 0, title).x;
        dl->AddLine(ImVec2(p.x + 3 * scale + fs * 1.4f + tw, p.y + fs * 0.55f), ImVec2(p.x + cw - 3 * scale, p.y + fs * 0.55f), col::kFrameDim);
        ImGui::Dummy(ImVec2(cw, fs * 1.25f));
    };
    group("DISC IMAGE");
    ImGui::PushTextWrapPos(win->Pos.x + w - pad);
    ImGui::PushStyleColor(ImGuiCol_Text, ImGui::ColorConvertU32ToFloat4(col::kTextDim));
    ImGui::TextUnformatted("The game runs from your own copy of the disc. Choose its disc image (.iso or .chd), "
                           "or drop the file on this window.");
    ImGui::PopStyleColor();
    ImGui::Dummy(ImVec2(0, 14 * scale));
    group("STATUS");
    {   // the status box: cyan when the image is good, amber when not
        const bool ok = g_setup.code == XSG_ISO_OK;
        const char* line = g_setup.dialog_open ? "Waiting for the file dialog\xe2\x80\xa6" : g_setup.status.c_str();
        ImVec2 p = ImGui::GetCursorScreenPos();
        const float bh = std::round(96 * scale);
        ImVec2 b(p.x + cw, p.y + bh);
        dl->AddRectFilled(p, b, IM_COL32(10, 10, 34, 170));
        dl->AddRect(p, b, ok ? col::kCyanDim : IM_COL32(244, 196, 98, 90));
        dl->AddRectFilled(p, ImVec2(p.x + 4 * scale, b.y), ok ? col::kCyan : col::kWarn);
        ImGui::SetCursorScreenPos(ImVec2(p.x + 22 * scale, p.y + 14 * scale));
        ImGui::PushTextWrapPos(b.x - 16 * scale);
        ImGui::PushStyleColor(ImGuiCol_Text, ImGui::ColorConvertU32ToFloat4(ok ? col::kCyan : col::kWarn));
        ImGui::TextUnformatted(line);
        ImGui::PopStyleColor();
        ImGui::SetCursorScreenPos(ImVec2(p.x + 22 * scale, ImGui::GetCursorScreenPos().y + 2 * scale));
        ImGui::PushFont(g_small);
        ImGui::PushStyleColor(ImGuiCol_Text, ImGui::ColorConvertU32ToFloat4(col::kTextDim));
        if (!g_setup.dialog_open) ImGui::TextUnformatted(g_setup.detail.c_str());
        ImGui::PopStyleColor();
        ImGui::PopFont();
        ImGui::PopTextWrapPos();
        ImGui::SetCursorScreenPos(ImVec2(p.x, b.y + 18 * scale));
    }
    ImGui::PopTextWrapPos();

    // the buttons, at the bottom as the menu's footer
    const float bh = std::round(44 * scale);
    ImGui::SetCursorScreenPos(ImVec2(tp.x, win->Pos.y + h - ImGui::GetStyle().WindowPadding.y - bh));
    auto button = [&](int idx, const char* id, const char* label, float bw, bool enabled, bool primary) {
        if (g_setup.focus == idx) {
            ImGui::SetKeyboardFocusHere();
            ImGui::SetNavCursorVisible(true);
            g_setup.focus = -1;
        }
        ImVec2 p = ImGui::GetCursorScreenPos();
        ImGui::BeginDisabled(!enabled);
        bool click = ImGui::InvisibleButton(id, ImVec2(bw, bh));
        ImGui::EndDisabled();
        bool sel = enabled && (ImGui::IsItemHovered() || (ImGui::IsItemFocused() && GImGui->NavCursorVisible));
        ImVec2 b(p.x + bw, p.y + bh);
        dl->AddRectFilled(p, b, sel ? IM_COL32(60, 76, 150, 200) : primary && enabled ? IM_COL32(26, 40, 90, 220) : IM_COL32(14, 14, 44, 200));
        dl->AddRect(p, b, sel ? col::kCyan : primary && enabled ? col::kCyanDim : col::kFrameDim);
        if (sel) DrawBrackets(dl, ImVec2(p.x - 3, p.y - 3), ImVec2(b.x + 3, b.y + 3), col::kCyan, 7 * scale, 1.5f * scale);
        ImVec2 ts = ImGui::CalcTextSize(label);
        dl->AddText(ImVec2(p.x + (bw - ts.x) * 0.5f, p.y + (bh - ts.y) * 0.5f), enabled ? col::kText : col::kTextOff, label);
        return click && enabled;
    };
    if (button(0, "##choose", "CHOOSE DISC IMAGE\xe2\x80\xa6", std::round(300 * scale), !g_setup.dialog_open, false)) SetupChoose();
    ImGui::SameLine();
    if (button(1, "##continue", "CONTINUE", std::round(190 * scale), g_setup.code == XSG_ISO_OK, true)) SetupContinue();
    ImGui::SameLine();
    if (button(2, "##quit", "QUIT", std::round(190 * scale), true, false)) g_setup.result = -1;
    ImGui::SameLine();
    {
        const char* hint = "A / Enter  select      Ctrl+O  choose";
        ImGui::PushFont(g_small);
        ImVec2 ts = ImGui::CalcTextSize(hint);
        ImVec2 c = ImGui::GetCursorScreenPos();
        dl->AddText(ImVec2(std::max(c.x + 12 * scale, rx - ts.x), c.y + (bh - ts.y) * 0.5f), col::kTextDim, hint);
        ImGui::PopFont();
    }
    ImGui::End();
    if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_O) || ImGui::IsKeyPressed(ImGuiKey_GamepadFaceUp, false)) SetupChoose();
}

void SetupFrame(const Stats& s) {
    SetupPollDialog();
    ImGuiIO& io = ImGui::GetIO();
    float fb = 1.0f;
    if (!s.windowed) {
        io.DisplaySize = ImVec2(float(s.target_w), float(s.target_h));
        io.DisplayFramebufferScale = ImVec2(1, 1);
        io.DeltaTime = 1 / 60.0f;
    }
#ifdef XSG_GPU_SDL
    else if (g_win) {
        ImGui_ImplSDL3_NewFrame();
        fb = io.DisplayFramebufferScale.y > 0 ? io.DisplayFramebufferScale.y : 1.0f;
        static bool shown;
        if (!shown) { SDL_ShowCursor(); SDL_SetCursor(SDL_GetDefaultCursor()); shown = true; }
    }
#endif
    g_visible = false;
    if (io.DisplaySize.x <= 0 || io.DisplaySize.y <= 0) return;
    float scale = MenuScale(io.DisplaySize.y);
    if (g_font_scale != scale * fb) FontsUp(scale, fb);
    if (g_style_scale != scale) {
        ImGui::GetStyle() = g_base;
        ImGui::GetStyle().ScaleAllSizes(scale);
        g_style_scale = scale;
    }
    if (g_reset) {
        io.ClearInputKeys();
        io.ClearInputMouse();
    }
    PadFrame();
    g_reset = false;
    ImGui::NewFrame();
    LayoutSetup(scale);
    ImGui::Render();
    g_visible = ImGui::GetDrawData()->TotalVtxCount > 0;
}

}  // namespace

/* ======================================================================== API */
#ifdef XSG_GPU_SDL
void Init(Vulkan::Device* dev, SDL_Window* win, GpuSettings* shared, const Host& host) {
    g_win = win;
#else
void Init(Vulkan::Device* dev, void*, GpuSettings* shared, const Host& host) {
#endif
    g_dev = dev;
    g_shared = shared;
    g_host = host;
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.LogFilename = nullptr;
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_NavEnableGamepad;
    io.ConfigNavEscapeClearFocusItem = false;
    StyleInit(g_base);
    ImGui::GetStyle() = g_base;
#ifdef XSG_GPU_SDL
    if (win) {
        ImGui_ImplSDL3_InitForVulkan(win);
        ImGui_ImplSDL3_SetGamepadMode(ImGui_ImplSDL3_GamepadMode_Manual, nullptr, 0);   // fed from xsg_input (menu.cpp)
    }
#endif
    io.BackendPlatformName = io.BackendPlatformName ? io.BackendPlatformName : "xsg_menu";
    io.BackendRendererName = "xsg_menu_granite";
    io.BackendFlags |= ImGuiBackendFlags_RendererHasVtxOffset;
    g_ok = RenderInit(dev);
    if (!g_ok) Log("renderer set-up failed; the menu stays closed");
    TestParse();
    // read-only facts for the pages
#ifdef _WIN32
    if (std::string l = XsgWinDir("LOCALAPPDATA"); !l.empty()) g_mc_dir = l + "/xsg/mc0";   // %LOCALAPPDATA%\xsg\mc0
#else
    if (const char* h = std::getenv("HOME"); h && *h) g_mc_dir = std::string(h) + "/.local/share/xsg/mc0";   // the default
#endif
    for (int i = 0; const xsgcfg::Meta* m = xsgcfg::At(i); ++i)
        if (!m->live) g_boot_values.push_back({m->key, xsgcfg::Get(m->key)});
    g_overlay = OverlayMode();
    g_seen_ver = xsgcfg::Version();
    xsginput::SetDeadzone(xsgcfg::GetInt("gamepad.deadzone"), xsgcfg::GetInt("gamepad.trigger_threshold"));
    Publish();
    Log("ready: F1 / Esc or Back+Start opens, F10 overlay (%s); settings %s", xsgcfg::Get("overlay.mode").c_str(),
        xsgcfg::Path().c_str());
}

bool IsOpen() { return g_open; }

#ifdef XSG_GPU_SDL
bool Event(const SDL_Event& ev) {
    if (!g_ok) return false;
    SDL_Event e = ev;
    // synthetic key events (XSG_GPU_INPUT_TEST) carry no window; the SDL3 backend drops those
    if ((e.type == SDL_EVENT_KEY_DOWN || e.type == SDL_EVENT_KEY_UP) && !e.key.windowID && g_win)
        e.key.windowID = SDL_GetWindowID(g_win);
    if (g_setup.active) {   // the setup screen has all the input; drops are disc images
        switch (e.type) {
        case SDL_EVENT_DROP_FILE:
            if (e.drop.data) SetupCandidate(e.drop.data);
            return true;
        case SDL_EVENT_KEY_DOWN:
        case SDL_EVENT_KEY_UP:
        case SDL_EVENT_TEXT_INPUT:
        case SDL_EVENT_MOUSE_MOTION:
        case SDL_EVENT_MOUSE_BUTTON_DOWN:
        case SDL_EVENT_MOUSE_BUTTON_UP:
        case SDL_EVENT_MOUSE_WHEEL:
            if (g_win) ImGui_ImplSDL3_ProcessEvent(&e);
            return true;
        case SDL_EVENT_WINDOW_MOUSE_LEAVE:
        case SDL_EVENT_WINDOW_FOCUS_LOST:
        case SDL_EVENT_WINDOW_FOCUS_GAINED:
            if (g_win) ImGui_ImplSDL3_ProcessEvent(&e);
            return false;
        default: return false;
        }
    }
    switch (e.type) {
    case SDL_EVENT_KEY_DOWN: {
        const SDL_Scancode sc = e.key.scancode;
        if (!e.key.repeat && !g_open) xsgui::PointerHide();   // playing on the keyboard: the pointer goes until it moves
        if (g_cap == CAP_KEY && !e.key.repeat) {
            if (sc == SDL_SCANCODE_ESCAPE) g_cap = CAP_NONE;
            else if (sc != SDL_SCANCODE_F1 && sc != SDL_SCANCODE_F10 && sc != SDL_SCANCODE_F11) FinishCapture(sc);
            return true;
        }
        if (g_cap == CAP_PAD && sc == SDL_SCANCODE_ESCAPE) { g_cap = CAP_NONE; return true; }
        if (!e.key.repeat && sc == SDL_SCANCODE_F1) { SetOpen(!g_open); return true; }
        if (!e.key.repeat && sc == SDL_SCANCODE_ESCAPE && !g_open) {
            bool bound = false;
            for (auto& [k, m] : xsginput::KeyBinds()) bound |= k == SDL_SCANCODE_ESCAPE;
            if (!bound) { SetOpen(true); return true; }
            return false;
        }
        if (sc == SDL_SCANCODE_TAB && !g_open) {
            bool bound = false;
            for (auto& [k, m] : xsginput::KeyBinds()) bound |= k == SDL_SCANCODE_TAB;
            if (!bound) {
                if (!e.key.repeat) {
                    const bool on = xsgcfg::GetBool("game.turbo_toggle") ? !g_turbo : true;
                    if (on != g_turbo) { g_turbo = on; Publish(); Log("fast-forward %s (vblank %u us)", on ? "on" : "off", FrameUs()); }
                }
                return true;
            }
        }
        if (sc == SDL_SCANCODE_F10) {
            if (!e.key.repeat) {
                static const char* kModes[] = {"off", "fps", "full"};
                xsgcfg::Set("overlay.mode", kModes[(OverlayMode() + 1) % 3]);
            }
            return true;
        }
        if (!g_open) return false;
        if (g_win) ImGui_ImplSDL3_ProcessEvent(&e);
        return true;
    }
    case SDL_EVENT_KEY_UP:
        if (e.key.scancode == SDL_SCANCODE_TAB && g_turbo && !xsgcfg::GetBool("game.turbo_toggle")) {
            g_turbo = false;
            Publish();
            Log("fast-forward off");
            return true;
        }
        if (!g_open) return false;
        if (g_win) ImGui_ImplSDL3_ProcessEvent(&e);
        return true;
    case SDL_EVENT_MOUSE_MOTION:
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
    case SDL_EVENT_MOUSE_BUTTON_UP:
    case SDL_EVENT_MOUSE_WHEEL:
        if (!g_open) {   // the game's own UI: the mouse drives the pad (ui/pointer.h)
            if (e.type == SDL_EVENT_MOUSE_MOTION) xsgui::PointerMove(e.motion.x, e.motion.y);
            else if (e.type == SDL_EVENT_MOUSE_WHEEL) xsgui::PointerWheel(e.wheel.y);
            else {
                xsgui::PointerMove(e.button.x, e.button.y);
                xsgui::PointerButton(e.button.button, e.type == SDL_EVENT_MOUSE_BUTTON_DOWN);
            }
            // only the position goes to ImGui (current when the menu opens): buttons and the wheel
            // would wait in its event queue while no ImGui frame runs and replay into the menu
            if (g_win && e.type == SDL_EVENT_MOUSE_MOTION) ImGui_ImplSDL3_ProcessEvent(&e);
            return true;
        }
        // a release of a press the game saw (the click that opened the menu) still ends it there
        if (e.type == SDL_EVENT_MOUSE_BUTTON_UP) xsgui::PointerButton(e.button.button, false);
        if (g_win) ImGui_ImplSDL3_ProcessEvent(&e);
        return true;
    case SDL_EVENT_TEXT_INPUT:
        if (!g_open) return false;
        if (g_win) ImGui_ImplSDL3_ProcessEvent(&e);
        return true;
    case SDL_EVENT_WINDOW_MOUSE_LEAVE:
        xsgui::PointerLeave();
        if (g_win) ImGui_ImplSDL3_ProcessEvent(&e);
        return false;
    case SDL_EVENT_WINDOW_FOCUS_LOST:
        xsgui::PointerFocusLost();   // no button stays held while the window is away
        if (g_win) ImGui_ImplSDL3_ProcessEvent(&e);
        return false;
    case SDL_EVENT_WINDOW_FOCUS_GAINED:
        if (g_win) ImGui_ImplSDL3_ProcessEvent(&e);
        return false;
    default: return false;
    }
}
#endif

static bool g_game_menu_up;   // a rebuilt game menu / the pause screen is showing
static void PadFrame() {
#ifdef XSG_GPU_SDL
    uint32_t b = 0;
    int lx = 0, ly = 0;
    bool have = xsginput::MenuPad(&b, &lx, &ly);
    xsgui::PromptsFrame(have);
    ImGuiIO& io = ImGui::GetIO();
    if (have) io.BackendFlags |= ImGuiBackendFlags_HasGamepad;
    else io.BackendFlags &= ~ImGuiBackendFlags_HasGamepad;
    {   // playing on the gamepad: the pointer goes until it moves
        static uint32_t prev;
        if ((b & ~prev) && !g_open) xsgui::PointerHide();
        prev = b;
    }
    // the open combo: Back + Start (or Guide), on the press
    bool combo = ((b >> SDL_GAMEPAD_BUTTON_BACK) & 1) && ((b >> SDL_GAMEPAD_BUTTON_START) & 1);
    combo = combo || ((b >> SDL_GAMEPAD_BUTTON_GUIDE) & 1);
    // with a game menu or the pause screen up (rebuilt UI), View / Back alone opens the settings
    // (the menus show it as a "Settings" hint)
    static bool back_prev;
    const bool back = (b >> SDL_GAMEPAD_BUTTON_BACK) & 1;
    if (back && !back_prev && !((b >> SDL_GAMEPAD_BUTTON_START) & 1) && g_game_menu_up && !g_open && !g_cap && !g_setup.active) SetOpen(true);
    back_prev = back;
    if (combo && !g_combo_prev && !g_cap && !g_setup.active) SetOpen(!g_open);
    g_combo_prev = combo;
    if (g_cap == CAP_PAD) {
        uint32_t nb = b & ~g_cap_pad_prev;
        g_cap_pad_prev = b;
        for (int i = 0; i < SDL_GAMEPAD_BUTTON_COUNT && i < 32; ++i)
            if ((nb >> i) & 1) { FinishCapture(i); g_pad_prev = b; return; }
        // triggers: read through the binds' pseudo buttons via the pad state is not exposed; use the axes of SDL
        int n = 0;
        if (SDL_JoystickID* ids = SDL_GetGamepads(&n)) {
            for (int i = 0; i < n; ++i)
                if (SDL_Gamepad* gp = SDL_GetGamepadFromID(ids[i])) {
                    if (SDL_GetGamepadAxis(gp, SDL_GAMEPAD_AXIS_LEFT_TRIGGER) > 16000) { FinishCapture(SDL_GAMEPAD_BUTTON_COUNT); break; }
                    if (SDL_GetGamepadAxis(gp, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) > 16000) { FinishCapture(SDL_GAMEPAD_BUTTON_COUNT + 1); break; }
                }
            SDL_free(ids);
        }
        if (Now() - g_cap_t > 8) g_cap = CAP_NONE;   // nothing pressed: give up
        g_pad_prev = b;
        return;
    }
    if (g_cap == CAP_KEY && Now() - g_cap_t > 8) g_cap = CAP_NONE;
    {   // fast-forward on a gamepad button ([game] turbo_button), as Tab (#8)
        static bool turbo_prev;
        const int tb = xsginput::TurboButton();
        const bool down = tb >= 0 && ((b >> tb) & 1);
        if (!g_open && !g_setup.active && down != turbo_prev) {
            const bool toggle = xsgcfg::GetBool("game.turbo_toggle");
            const bool on = down ? (toggle ? !g_turbo : true) : (toggle ? g_turbo : false);
            if (on != g_turbo) { g_turbo = on; Publish(); Log("fast-forward %s (gamepad, vblank %u us)", on ? "on" : "off", FrameUs()); }
        }
        turbo_prev = down;
    }
    if (!g_open && !g_setup.active) { g_pad_prev = b; g_stick_dir = -1; return; }
    g_stick_dir = StickToDpad(lx, ly);
    uint32_t eff = b;
    if (g_stick_dir == ImGuiKey_GamepadDpadUp) eff |= 1u << SDL_GAMEPAD_BUTTON_DPAD_UP;
    if (g_stick_dir == ImGuiKey_GamepadDpadDown) eff |= 1u << SDL_GAMEPAD_BUTTON_DPAD_DOWN;
    if (g_stick_dir == ImGuiKey_GamepadDpadLeft) eff |= 1u << SDL_GAMEPAD_BUTTON_DPAD_LEFT;
    if (g_stick_dir == ImGuiKey_GamepadDpadRight) eff |= 1u << SDL_GAMEPAD_BUTTON_DPAD_RIGHT;
    if (g_reset) { g_pad_prev = eff; return; }   // a button held when the menu opened counts once released
    const bool nin = xsgcfg::Get("gamepad.layout") == "nintendo";
    const struct { int bit; ImGuiKey key; } map[] = {
        {SDL_GAMEPAD_BUTTON_SOUTH, nin ? ImGuiKey_GamepadFaceRight : ImGuiKey_GamepadFaceDown},
        {SDL_GAMEPAD_BUTTON_EAST, nin ? ImGuiKey_GamepadFaceDown : ImGuiKey_GamepadFaceRight},
        {SDL_GAMEPAD_BUTTON_WEST, ImGuiKey_GamepadFaceLeft}, {SDL_GAMEPAD_BUTTON_NORTH, ImGuiKey_GamepadFaceUp},
        {SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, ImGuiKey_GamepadL1}, {SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, ImGuiKey_GamepadR1},
        {SDL_GAMEPAD_BUTTON_DPAD_UP, ImGuiKey_GamepadDpadUp}, {SDL_GAMEPAD_BUTTON_DPAD_DOWN, ImGuiKey_GamepadDpadDown},
        {SDL_GAMEPAD_BUTTON_DPAD_LEFT, ImGuiKey_GamepadDpadLeft}, {SDL_GAMEPAD_BUTTON_DPAD_RIGHT, ImGuiKey_GamepadDpadRight},
    };
    for (auto& k : map) {
        uint32_t m = 1u << k.bit;
        if ((eff ^ g_pad_prev) & m) io.AddKeyEvent(k.key, (eff & m) != 0);
    }
    g_pad_prev = eff;
#endif
}

void Frame(uint32_t vsync, const Stats& s) {
    if (!g_ok) return;
    g_st = s;
    PerfTick();
    // test hook: timed settings and the per-tab pages
    while (g_test.next_set < g_test.sets.size() && vsync >= g_test.sets[g_test.next_set].vsync) {
        for (auto& [k, v] : g_test.sets[g_test.next_set].kv) {
            if (k == "SAVE") xsgcfg::SaveNow();
            else if (k == "OPEN") SetOpen(v != "0");
            else if (k == "TAB") g_tab_req = std::atoi(v.c_str());
            else if (k == "SHOT" && g_host.screenshot) g_host.screenshot(v);
            else if (k == "RESTART") { xsgcfg::SaveNow(); Publish(true); }
            else if (k == "SETUP_DROP") { if (g_setup.active) SetupCandidate(v); Log("test: setup drop %s at vsync %u", v.c_str(), vsync); }
            else if (k == "SETUP") {   // continue | quit | choose: a button of the setup screen
                if (g_setup.active && v == "continue") SetupContinue();
                else if (g_setup.active && v == "quit") g_setup.result = -1;
                else if (g_setup.active && v == "choose") SetupChoose();
                Log("test: setup %s at vsync %u", v.c_str(), vsync);
            }
            else if (k == "MOVE" || k == "CLICK" || k == "WHEEL" || k == "PRESS" || k == "RELEASE") {   // the mouse at game x/y (512 x 448)[/button]
                float gx = 0, gy = 0;
                int btn = 1;
                std::sscanf(v.c_str(), "%f/%f/%d", &gx, &gy, &btn);
                const float fb = ImGui::GetIO().DisplayFramebufferScale.y > 0 ? ImGui::GetIO().DisplayFramebufferScale.y : 1.0f;
                const float sx = (s.game_x + gx * s.game_w / 512.0f) / fb, sy = (s.game_y + gy * s.game_h / 448.0f) / fb;
                if (k == "WHEEL") { xsgui::PointerWheel(gx); continue; }
                xsgui::PointerMove(sx, sy);
                if (k == "CLICK") xsgui::PointerButton(btn, true), xsgui::PointerButton(btn, false);
                if (k == "PRESS") xsgui::PointerButton(btn, true);
                if (k == "RELEASE") xsgui::PointerButton(btn, false);
                Log("test: mouse %s %s at vsync %u", k.c_str(), v.c_str(), vsync);
            }
            else { xsgcfg::Set(k.c_str(), v); Log("test: %s = %s at vsync %u", k.c_str(), v.c_str(), vsync); }
        }
        g_test.next_set++;
    }
    if (g_setup.active) {
        SetupFrame(s);
        return;
    }
    g_test.shot.clear();
    if (g_test.at && vsync >= g_test.at && g_test.page < 0) {
        g_test.at = 0;
        g_test.page = 0;
        g_test.page_t = vsync;
        g_test.saved_overlay = g_overlay;
        g_tab_req = 0;
        SetOpen(true);
    }
    if (g_test.page >= 0 && vsync >= g_test.page_t + g_test.per) {
        static const char* kNames[] = {"display", "renderer", "game", "controls", "info", "debug", "overlay"};
        g_test.shot = g_test.dir + "/menu_" + std::to_string(g_test.page) + "_" + kNames[g_test.page] + ".png";
        g_test.page_t = vsync;
        // the shot is of this frame; the next page starts at the next one (handled after the layout below)
    }
    ApplyCfg();
    if (g_test.page == TAB_COUNT) g_overlay = 2;   // the overlay page: menu closed, full panel
    xsgcfg::SaveTick(false);
    if (g_open) g_fade = float(std::min(1.0, (Now() - g_open_t) / 0.16));
    g_visible = false;
    const bool rebuilt = xsgcfg::Get("display.ui") == "rebuilt" && s.game_w > 0;
    const bool dialog = rebuilt && xsgui::DialogActive(vsync);
    const bool battle = rebuilt && xsgui::BattleActive(vsync);
    const bool menus = rebuilt && xsgui::MenuActive(vsync);
    const bool skip = xsgui::SkipActive();   // hold to skip: a cutscene the game can skip (any UI mode)
    g_game_menu_up = menus && xsgui::MenuWantsSettings();
    if (g_shared) {   // the game asked for the settings menu (the title's Settings choice)
        static uint32_t seen = ~0u;
        const uint32_t r = __atomic_load_n(&g_shared->open_req, __ATOMIC_ACQUIRE);
        if (seen == ~0u) seen = r;
        else if (r != seen) { seen = r; if (!g_open) SetOpen(true); }
    }
#ifdef XSG_GPU_SDL
    {   // the OS pointer: shown while the mouse is in use or the settings menu is open
        static int shown = -1;
        const int want = g_open || xsgui::PointerVisible();
        if (g_win && want != shown) { want ? SDL_ShowCursor() : SDL_HideCursor(); shown = want; }
        // the hand over anything clickable (last frame's report), the arrow elsewhere
        static SDL_Cursor *arrow, *hand;
        static int cur = -1;
        if (g_win && !arrow) {
            arrow = SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_DEFAULT);
            hand = SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_POINTER);
        }
        const int hot = !g_open && xsgui::PointerHot();
        if (g_win && arrow && hand && hot != cur) { SDL_SetCursor(hot ? hand : arrow); cur = hot; }
    }
#endif
    xsgui::PointerBegin();
    g_ui_hash = 0;
    if (!g_open && !g_overlay && !g_turbo && !dialog && !battle && !menus && !skip) {
        {   // no UI drawn: the pointer still goes to the game (the field, the original UI)
            const float fbs = ImGui::GetIO().DisplayFramebufferScale.y > 0 ? ImGui::GetIO().DisplayFramebufferScale.y : 1.0f;
            if (xsgui::PointerEnd(nullptr, s.game_x / fbs, s.game_y / fbs, s.game_w / fbs, s.game_h / fbs, rebuilt, false))
                SetOpen(true);
        }
        PadFrame();
        return;
    }

    ImGuiIO& io = ImGui::GetIO();
    float fb = 1.0f;
    uint32_t tw = s.target_w, th = s.target_h;
    if (g_test.page >= 0 || !s.windowed) {
        io.DisplaySize = ImVec2(float(tw), float(th));
        io.DisplayFramebufferScale = ImVec2(1, 1);
        static double last;
        double t = Now();
        io.DeltaTime = last > 0 ? float(std::max(1e-4, std::min(0.1, t - last))) : 1 / 60.0f;
        last = t;
    }
#ifdef XSG_GPU_SDL
    else if (g_win) {
        ImGui_ImplSDL3_NewFrame();
        fb = io.DisplayFramebufferScale.y > 0 ? io.DisplayFramebufferScale.y : 1.0f;
    }
#endif
    if (io.DisplaySize.x <= 0 || io.DisplaySize.y <= 0) return;
    float scale = MenuScale(io.DisplaySize.y);
    if (g_font_scale != scale * fb) FontsUp(scale, fb);
    if (g_style_scale != scale) {
        ImGui::GetStyle() = g_base;
        ImGui::GetStyle().ScaleAllSizes(scale);
        g_style_scale = scale;
    }
    if (g_reset) {
        io.ClearInputKeys();
        io.ClearInputMouse();
    }
    PadFrame();
    g_reset = false;
    if (g_tab_req >= 0) {
        g_tab = g_tab_req;
        g_tab_req = -1;
        opt_focus_first();
    }
    ImGui::NewFrame();
    xsgui::AnimFrame(Now());
    xsgui::ArtFrame();
    xsgui::AnimGc();
    ImDrawList* const ui_dl = ImGui::GetBackgroundDrawList();
    const int ui_v0 = ui_dl->VtxBuffer.Size;
    if (menus)   // the game's menus, under the battle HUD and dialog
        xsgui::MenuDraw(ImGui::GetBackgroundDrawList(), ImGui::GetFont(), s.game_x / fb, s.game_y / fb, s.game_w / fb,
                        s.game_h / fb);
    if (battle)
        xsgui::BattleDraw(ImGui::GetBackgroundDrawList(), ImGui::GetFont(), s.game_x / fb, s.game_y / fb, s.game_w / fb,
                          s.game_h / fb, vsync);
    if (dialog)   // the rebuilt game UI (port/gpu/ui/), under the menu
        xsgui::DialogDraw(ImGui::GetBackgroundDrawList(), ImGui::GetFont(), s.game_x / fb, s.game_y / fb, s.game_w / fb,
                          s.game_h / fb, Now());
    {   // the game's screen fade covers its UI too (the original draws it over everything)
        const uint32_t fade = xsgui::ScreenFade();
        const float fa = std::min(1.0f, float(fade >> 24) / 128.0f);
        if (fa > 0.0f)
            for (int i = ui_v0; i < ui_dl->VtxBuffer.Size; ++i) {
                ImU32& c = ui_dl->VtxBuffer[i].col;
                auto mix = [&](int sh) { return uint32_t(float((c >> sh) & 255) * (1 - fa) + float((fade >> sh) & 255) * fa) << sh; };
                c = mix(0) | mix(8) | mix(16) | (c & 0xff000000u);
            }
    }
    if (!g_open)   // movie subtitles (the uncensored 3039C's English), at the top
        xsgui::CaptionDraw(ImGui::GetBackgroundDrawList(), ImGui::GetFont(), s.game_x / fb, s.game_y / fb, s.game_w / fb,
                           s.game_h / fb);
    if (skip && !g_open)   // over the screen fade: the button stays readable on a fade to black
        xsgui::SkipDraw(ImGui::GetBackgroundDrawList(), ImGui::GetFont(), s.game_x / fb, s.game_y / fb, s.game_w / fb,
                        s.game_h / fb);
    if (xsgui::PointerEnd(ImGui::GetForegroundDrawList(), s.game_x / fb, s.game_y / fb, s.game_w / fb, s.game_h / fb, rebuilt,
                          g_open))
        SetOpen(true);
    if (g_open) LayoutMenu(scale);
    OverlayDraw(scale);
    if (g_turbo && !g_open) TurboDraw(scale);
    ImGui::Render();
    g_visible = ImGui::GetDrawData()->TotalVtxCount > 0;
    g_ui_hash = HashDrawData(ImGui::GetDrawData());
    if (!g_test.shot.empty()) {
        // advance after this frame's shot
        int next = g_test.page + 1;
        if (next < TAB_COUNT) g_tab_req = next;
        else if (next == TAB_COUNT) SetOpen(false);
        if (next > TAB_COUNT) {
            next = -1;
            g_overlay = g_test.saved_overlay;
            Log("test hook: done");
        }
        g_test.page = next;
    }
}

void SetupBegin(int reason, const std::string& tried, const std::string& search_dir) {
    g_setup.active = true;
    g_setup.result = 0;
    g_setup.search_dir = search_dir;
    g_setup.focus = 0;
    g_reset = true;
    if (reason == XSG_ISO_NONE || tried.empty()) {
        g_setup.path.clear();
        g_setup.code = XSG_ISO_NONE;
        g_setup.status = "No disc image found";
        g_setup.detail = search_dir.empty() ? std::string("Choose the disc image of Xenosaga Episode I (SLUS-20469).")
                                            : "No .iso or .chd file in " + search_dir + ".";
    } else {
        SetupCandidate(tried, true);
        if (g_setup.code == XSG_ISO_OK) {   // fine here after all (e.g. remounted): let the user confirm
            g_setup.focus = 1;
        }
    }
    Log("setup screen: %s", g_setup.status.c_str());
}

int SetupResult(std::string* path) {
    if (!g_setup.active) return 0;
    if (!g_ok) return -1;
    if (!g_setup.result) return 0;
    const int r = g_setup.result;
    if (r > 0) *path = g_setup.path;
    g_setup.active = false;
    g_reset = true;
    Log("setup screen: %s", r > 0 ? "continue" : "quit");
    return r;
}

uint64_t UiHash() { return Visible() ? g_ui_hash : 0; }

bool Visible() {
    if (!g_ok) return false;
    ImDrawData* dd = ImGui::GetDrawData();
    return g_visible && dd && dd->Valid;
}

void Draw(Vulkan::CommandBuffer& cmd, uint32_t w, uint32_t h) {
    if (!Visible()) return;
    RenderDraw(cmd, ImGui::GetDrawData(), w, h);
}

std::string TestShot(uint32_t* w, uint32_t* h) {
    *w = g_test.w;
    *h = g_test.h;
    return g_test.shot;
}

bool TestRunning(uint32_t* w, uint32_t* h) {
    *w = g_test.w;
    *h = g_test.h;
    return g_test.page >= 0 || (g_test.at && true);
}

}  // namespace xsgmenu
