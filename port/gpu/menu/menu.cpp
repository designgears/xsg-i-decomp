/*
 * The UI's host in xsg-gpu (menu.h, port/docs/MENU.md): ImGui's frame and font atlas, the window's input and who
 * gets it (the native menus of pcui/, the HUD of ui/, the game), the keys that are the port's own, and
 * the settings the game process applies.
 *
 * The idea of a menu process over the running game, the debounced save and the F10 figures come from TotK Recomp's
 * runtime/ui/menu.cpp (https://github.com/valentderah/totk-pc-recomp, MIT, Copyright (c) 2026 Valiantsin Dzerakh).
 */
#include "menu.h"
#include "../bye.h"
#include "xsg_lang.h"

#include "cfg.h"
#include "menu_render.h"
#include "../xsg_input.h"

#include "imgui.h"
#include "../pcui/aloud.h"
#include "../pcui/crash.h"
#include "../pcui/file_dialog.h"
#include "../pcui/overlay.h"
#include "../pcui/pad_setup.h"
#include "../pcui/pcui.h"
#include "../pcui/pointer_art.h"
#include "../pcui/setup.h"
#include "../pcui/ui.h"
#include "../ui/hud.h"
#include "../ui/inspect.h"
#include "../ui/photo.h"
#include "../ui/pointer.h"
#include "../ui/prompts.h"
#include "xsg_mods.h"
#ifdef XSG_GPU_SDL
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
#include <vector>

#ifndef XSG_BUILD_VERSION
#define XSG_BUILD_VERSION "unknown"
#endif

namespace xsgmenu {
namespace {

void Log(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
void Log(const char* fmt, ...) {
    char b[1024];
    va_list ap;
    va_start(ap, fmt);
    std::vsnprintf(b, sizeof b, fmt, ap);
    va_end(ap);
    std::fprintf(stderr, "[xsg-gpu] menu: %s\n", b);
}

double Seconds() {
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

Vulkan::Device* g_dev;
GpuSettings* g_shared;
Host g_host;
bool g_ok;
#ifdef XSG_GPU_SDL
SDL_Window* g_win;
#endif

bool g_visible;           // the last Frame() laid out something to draw
uint64_t g_ui_hash;       // of the last Frame()'s draw data (UiHash)
double g_now;             // the UI's clock this frame
bool g_unfocused;         // the window is in the background
bool g_away;              // ... and not because of a dialog of ours
int g_overlay;            // 0 off, 1 fps, 2 full
unsigned g_seen_ver;
Stats g_st;

// the after-restart settings as they were at start
std::vector<std::pair<std::string, std::string>> g_boot_values;

/* ------------------------------------------------------------- performance figures */
std::vector<float> g_ft;      // frame times (ms), last 2048 presents
size_t g_ft_pos;
double g_last_frame_t;
double g_fps_t0;
int g_fps_n;
float g_fps_shown;

void PerfAdd(double t) {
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

std::mutex g_presented_lock;
std::vector<double> g_presented;       // when, since the last Frame()

void PerfTick() {
    static std::vector<double> now;
    now.clear();
    {
        std::lock_guard<std::mutex> l(g_presented_lock);
        now.swap(g_presented);
    }
    if (!g_st.own_rate) PerfAdd(Seconds());
    else for (double t : now) PerfAdd(t);
}

pcui::PerfInfo Perf() {
    pcui::PerfInfo p;
    p.fps = g_fps_shown;
    p.full = g_overlay == 2;
    if (!p.full || g_ft.empty()) return p;
    std::vector<float> v(g_ft.begin(), g_ft.end());
    double sum = 0;
    for (float f : v) sum += f;
    p.avg_ms = float(sum / double(v.size()));
    std::sort(v.begin(), v.end(), std::greater<float>());
    auto low = [&](double frac) {
        const size_t n = std::max<size_t>(1, size_t(double(v.size()) * frac));
        double s = 0;
        for (size_t i = 0; i < n; ++i) s += v[i];
        return float(1000.0 / (s / double(n)));
    };
    p.low1 = low(0.01);
    p.low01 = low(0.001);
    p.max_ms = v[0];
    const size_t n = std::min<size_t>(240, g_ft.size());
    for (size_t i = 0; i < n; ++i) p.ms.push_back(g_ft[(g_ft_pos + g_ft.size() - n + i) % g_ft.size()]);
    char b[160];
    auto row = [&](const char* name, const char* fmt, auto... a) {
        std::snprintf(b, sizeof b, fmt, a...);
        p.rows.push_back({name, b});
    };
    row("Window", "%u x %u", g_st.target_w, g_st.target_h);
    row("Picture", "%u x %u,  console's %u x %u", g_st.image_w, g_st.image_h, g_st.scan_w, g_st.scan_h);
    row("Screen sync", "%s", g_st.present);
    if (g_st.own_rate) row("Game", "%.0f pictures a second", g_st.game_rate);
    row("Graphics engine", "%s", g_st.engine_on ? "PC" : "Original (PS2)");
    row("Queue", "%.2f of %u MB", g_st.ring_used / 1048576.0, g_st.ring_size >> 20);
    row("Graphics card", "%s", GpuName().c_str());
    return p;
}

/* ------------------------------------------------------------- settings -> game */
/* Fast-forward (Tab, #6 / #8): the game's vblank period divided by [game] turbo_speed while held
   (or toggled on).  The game's logic, animation and script waits all run on vblanks, so everything
   speeds up together; the sound driver keeps real time. */
bool g_turbo = false;
uint32_t FrameUs() {
    std::string v = xsgcfg::Get("game.fps_limit");
    if (xsgui::PhotoPace() == 2) {   // photo mode's one-third speed: each vblank three times as long
        const int fps = std::atoi(v.c_str());
        return uint32_t(3000000 / (fps > 0 ? fps : 60));
    }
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

void Publish(bool restart = false) {
    if (!g_shared) return;
    GpuSettings* p = g_shared;
    const uint32_t s = p->seq;
    __atomic_store_n(&p->seq, s + 1, __ATOMIC_RELAXED);
    __atomic_thread_fence(__ATOMIC_RELEASE);
    p->frame_us = FrameUs();
    // audio.enabled=0 at start opens no device at all (audio.c); live, it mutes the mix
    p->audio_on = xsgcfg::GetBool("audio.enabled") && !(g_away && xsgcfg::Get("game.unfocused") == "mute");
    p->vol[0] = uint32_t(xsgcfg::GetInt("audio.master"));
    p->vol[1] = uint32_t(xsgcfg::GetInt("audio.music"));
    p->vol[2] = uint32_t(xsgcfg::GetInt("audio.effects"));
    p->vol[3] = uint32_t(xsgcfg::GetInt("audio.voice"));
    p->vol[4] = uint32_t(xsgcfg::GetInt("audio.movie"));
    if (restart) p->restart = 1;
    p->valid = 1;
    __atomic_store_n(&p->seq, s + 2, __ATOMIC_RELEASE);
}

void Turbo(bool on) {
    if (on == g_turbo) return;
    g_turbo = on;
    Publish();
    Log("fast-forward %s (vblank %u us)", on ? "on" : "off", FrameUs());
}

/* A screenshot on its key or button, and where it went */
void Shot() {
    const std::string path = Screenshot();
    pcui::Say(TS("Screenshot saved: %s", path.substr(path.find_last_of('/') + 1).c_str()).c_str(), false, g_now);
}

/* The inspector on its key or button ([display] inspector), also to close it */
void Inspector() { xsgui::MapOpen(false), xsgui::PhotoOpen(false), xsgui::InspectOpen(!xsgui::InspectUp()); }

/* What the game stands still for (pcmenu/pm_system.c). */
void HoldFrame() {
    const bool away = g_unfocused && !pcui::FileDialogUp();
    if (away != g_away) { g_away = away; Publish(); }
    const bool still = away && xsgcfg::Get("game.unfocused") == "pause";
    pcui::Away(still);
    if (pcui::SystemWanted()) xsgui::LogOpen(false), xsgui::MapOpen(false), xsgui::PhotoOpen(false);
    static int pace;
    if (const int p = xsgui::PhotoPace(); p != pace) pace = p, Publish();   // the pacing, for the one-third speed
    if (g_shared)
        __atomic_store_n(&g_shared->hold, (pcui::SystemWanted() ? XSG_GPU_HOLD_SCREEN : 0) | (still ? XSG_GPU_HOLD_AWAY : 0) |
                                               (xsgui::LogUp() ? XSG_GPU_HOLD_LOG : 0) |
                                               (xsgui::MapUp() ? XSG_GPU_HOLD_MAP : 0) | (xsgui::PhotoUp() && !xsgui::PhotoPace() ? XSG_GPU_HOLD_PHOTO : 0),
                       __ATOMIC_RELEASE);
}

int OverlayMode() {
    std::string m = xsgcfg::Get("overlay.mode");
    return m == "full" ? 2 : m == "fps" ? 1 : 0;
}

void ApplyCfg() {
    if (xsgcfg::Version() == g_seen_ver) return;
    g_seen_ver = xsgcfg::Version();
    g_overlay = OverlayMode();
    xsginput::SettingsChanged();
    Publish();
    if (g_host.apply_video) g_host.apply_video();
    xsg_mods_refresh();   // textures and fonts follow [mods] at once, the Mods page or not
    if (xsg_lang_poll()) Publish();   // [display] language, and a mod's ui/
}

/* ------------------------------------------------------------- test hook: [debug] menu_test_set */
struct TestSet { uint32_t vsync; std::vector<std::pair<std::string, std::string>> kv; };
std::vector<TestSet> g_test_sets;
size_t g_test_next;

void TestParse() {
    const char* s = xsgcfg::CStr("debug.menu_test_set");
    if (!s || !*s) return;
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
        g_test_sets.push_back(t);
    }
    std::sort(g_test_sets.begin(), g_test_sets.end(), [](const TestSet& a, const TestSet& b) { return a.vsync < b.vsync; });
    Log("test hook: %d timed settings changes", int(g_test_sets.size()));
}

void TestRun(uint32_t vsync, const Stats& s) {
    for (; g_test_next < g_test_sets.size() && vsync >= g_test_sets[g_test_next].vsync; ++g_test_next)
        for (auto& [k, v] : g_test_sets[g_test_next].kv) {
            if (k == "SAVE") xsgcfg::SaveNow();
            else if (k == "OPEN") pcui::SystemAsk(v != "0");
            else if (k == "AWAY") g_unfocused = v != "0";
            else if (k == "SHOT" && g_host.screenshot) g_host.screenshot(v);
            else if (k == "RESTART") Restart();
            else if (k == "QUIT") Quit();
            else if (k == "SET" && v.find('=') != std::string::npos)   // any setting, from a test driving the game live (TestNow)
                xsgcfg::Set(v.substr(0, v.find('=')).c_str(), v.substr(v.find('=') + 1));
            else if (k == "TURN") xsginput::FightTurn(float(std::atof(v.c_str())));   // the mouse in the A.G.W.S. Battle
            else if (k == "LOOK") {                                                    // ... and the third-person camera's
                float dx = 0, dy = 0, wheel = 0;
                std::sscanf(v.c_str(), "%f/%f/%f", &dx, &dy, &wheel);
                xsginput::Look(dx, dy, wheel);
            } else if (k == "LOOKDOWN" || k == "LOOKUP") xsginput::LookMouse(std::atoi(v.c_str()), k == "LOOKDOWN");
            else if (k == "FIRE" || k == "CEASE") xsginput::FightMouse(std::atoi(v.c_str()), k == "FIRE");
            else if (k == "KEY" || k == "KEYUP") xsginput::TestKey(v.c_str(), k == "KEY");
            else if (k == "SETUP_DROP") { if (pcui::SetupUp()) pcui::SetupTake(v); }
            else if (k == "SETUP") { if (pcui::SetupUp()) pcui::SetupPress(v.c_str()); }   // continue | quit | choose
            else if (k == "CRASH") { if (pcui::CrashUp()) pcui::CrashPress(v.c_str()); }   // folder | close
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
            } else xsgcfg::Set(k.c_str(), v);
            Log("test: %s = %s at vsync %u", k.c_str(), v.c_str(), vsync);
        }
}

/* ------------------------------------------------------------- fonts */
/* Rasterised for the window's height: again when that changes. */
void Fonts(float fb) {
    static float made;
    ImGuiIO& io = ImGui::GetIO();
    const float h = io.DisplaySize.y * fb;
    const bool mod_fonts = pcui::ModFontsChanged();
    const bool lang_fonts = pcui::LangFontsChanged();   // the letters of the language in use
    if (made == h && !mod_fonts && !lang_fonts) return;
    made = h;
    io.Fonts->Clear();
    ImFontConfig cfg;
    cfg.FontDataOwnedByAtlas = false;
    pcui::AddFonts(io.Fonts, h / 1080.0f, cfg);
    io.Fonts->Build();
    io.FontGlobalScale = 1.0f / fb;
    RenderFonts();
    io.Fonts->ClearTexData();   // it is on the GPU: ~16 MB twice over
}

/* ImGui's frame set-up for this target; returns the framebuffer pixels per ImGui pixel, 0: nothing to draw on. */
float FrameBegin(const Stats& s) {
    static double last;
    ImGuiIO& io = ImGui::GetIO();
    float fb = 1.0f;
    io.DisplaySize = ImVec2(float(s.target_w), float(s.target_h));
#ifdef XSG_GPU_SDL
    if (s.windowed && g_win) {   // the pointer is in the window's own units
        int w = 0, h = 0;
        SDL_GetWindowSize(g_win, &w, &h);
        if (w > 0 && h > 0) {
            fb = float(s.target_h) / float(h);
            io.DisplaySize = ImVec2(float(s.target_w) / fb, float(s.target_h) / fb);
        }
    }
#endif
    io.DisplayFramebufferScale = ImVec2(fb, fb);
    io.DeltaTime = last > 0 ? float(std::clamp(g_now - last, 1e-4, 0.1)) : 1 / 60.0f;
    last = g_now;
    if (io.DisplaySize.x <= 0 || io.DisplaySize.y <= 0) return 0;
    Fonts(fb);
    return fb;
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

void FrameEnd() {
    ImGui::Render();
    g_visible = ImGui::GetDrawData()->TotalVtxCount > 0;
    g_ui_hash = HashDrawData(ImGui::GetDrawData());
}

/* ------------------------------------------------------------- the gamepad's own buttons, once per frame */
void PadFrame() {
#ifdef XSG_GPU_SDL
    static uint32_t prev;
    uint32_t b = 0;
    int lx = 0, ly = 0;
    xsginput::MenuPad(&b, &lx, &ly);
    xsgui::PromptsFrame(xsginput::UsingPad());
    static bool pad_was;     // the gamepad taken up in the field: the hints over it change at once, not at the next menu
    if (xsginput::UsingPad() && !pad_was) pcui::PadUsed();
    pad_was = xsginput::UsingPad();
    const uint32_t hit = b & ~prev, gone = prev & ~b;
    prev = b;
    if (pcui::SetupUp() || pcui::CrashUp()) { pcui::PadInput(b, lx, ly); return; }
    // a controller without a layout pressed something: the page to set it up; the one played with went: a pause
    if (const int id = xsginput::TakeUnknown()) pcui::PadSetupOffer(id);
    if (std::string lost; xsginput::TakeLost(&lost)) pcui::PadLost(lost);
    if (pcui::PadSetupUp()) { pcui::PadInput(b, lx, ly); return; }
    if (hit) xsgui::PointerHide();   // playing on the gamepad: the pointer goes until it moves
    auto down = [&](uint32_t m, int i) { return ((m >> i) & 1) != 0; };
    if (down(hit, SDL_GAMEPAD_BUTTON_BACK) && down(b, SDL_GAMEPAD_BUTTON_LEFT_SHOULDER) && down(b, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER) &&
        (xsgui::InspectUp() || (xsgui::InspectReady() && !pcui::Active()))) {
        Inspector();   // View with LB and RB held: its button besides those bound to it
        return;
    }
    // the system screen: View (Back) unless the player gave it to the game, View and Menu together, Guide
    const uint32_t select = xsginput::TargetMask("SELECT");
    bool view_free = true;
    for (auto& [btn, m] : xsginput::PadBinds())
        if (btn == SDL_GAMEPAD_BUTTON_BACK) view_free = m == select || !m;
    const bool both = down(b, SDL_GAMEPAD_BUTTON_BACK) && down(b, SDL_GAMEPAD_BUTTON_START) &&
                      (down(hit, SDL_GAMEPAD_BUTTON_BACK) || down(hit, SDL_GAMEPAD_BUTTON_START));
    /* View in a combination (View + the d-pad, xsg_input DefaultPadActs) is its modifier: the screen comes when View is let
       go with nothing else pressed while it was held */
    static bool view_alone;
    const uint32_t view = 1u << SDL_GAMEPAD_BUTTON_BACK;
    if (hit & view) view_alone = b == view;
    else if ((b & view) && (b & ~view)) view_alone = false;
    const bool view_go = xsginput::PadCombined(SDL_GAMEPAD_BUTTON_BACK) ? (gone & view) && view_alone : (hit & view) != 0;
    if (down(hit, SDL_GAMEPAD_BUTTON_GUIDE) || both || (view_free && view_go))
        pcui::SystemAsk(!pcui::SystemWanted());
    uint32_t held = 0;   // the port's own actions on the gamepad ([gamepad_actions])
    const uint32_t acts = xsginput::PadActs(b, hit, &held);
    if (acts & xsginput::kScreenshot) Shot();
    if (acts & xsginput::kNextProfile) pcui::NextProfile();
    if (acts & xsginput::kMinimap) pcui::MinimapSwitch();
    if (acts & xsginput::kPauseMenu) pcui::SystemAsk(!pcui::SystemWanted());
    if (acts & xsginput::kPhotoMode && (xsgui::PhotoUp() || xsgui::PhotoReady())) {
        xsgui::MapOpen(false), xsgui::PhotoOpen(!xsgui::PhotoUp());   // photo mode on its button(s), also to close it
        return;
    }
    if (acts & xsginput::kInspector && (xsgui::InspectUp() || (xsgui::InspectReady() && !pcui::Active()))) { Inspector(); return; }
    if (xsgui::PhotoUp() && !pcui::Active()) { xsgui::PhotoPad(b); return; }
    if (acts & xsginput::kLargeMap && (xsgui::MapUp() || xsgui::MapReady())) {
        xsgui::MapOpen(!xsgui::MapUp());   // the large map on its button, also to close it
        return;
    }
    if (pcui::Active() || xsgui::LogUp() || xsgui::MapUp() || xsgui::InspectUp()) { pcui::PadInput(b, lx, ly); return; }
    {   // fast-forward on a gamepad button, as Tab (#8)
        static bool was;
        const bool on = held & xsginput::kFastForward;
        if (on != was) {
            const bool toggle = xsgcfg::GetBool("game.turbo_toggle");
            if (on) Turbo(toggle ? !g_turbo : true);
            else if (!toggle) Turbo(false);
        }
        was = on;
    }
    if (acts & (xsginput::kGoal | xsginput::kQuickHeal | xsginput::kQuickSave | xsginput::kFastForward) && (b & view))
        pcui::HintShortcutUsed();
    if (acts & xsginput::kGoal) pcui::GoalShow();
    if (acts & xsginput::kQuickHeal && pcui::Exploring()) pcui::QuickHeal();
    if (acts & xsginput::kQuickSave && xsgcfg::ModernUi()) pcui::QuickKey(false);
#endif
}

#ifdef XSG_GPU_SDL
/* The A.G.W.S. Battle's fight has the mouse to itself: it turns and fires, and the pointer is not on the screen. */
void Capture(bool on) {
    if (!g_win) return;
    if (on != SDL_GetWindowRelativeMouseMode(g_win)) SDL_SetWindowRelativeMouseMode(g_win, on);
}

/* The OS pointer: shown while the mouse is in use; the hand over anything clickable in the game (last frame's report). */
void Cursor(bool native_ui) {
    static int shown = -1, shape = -1;
    static float made = -1;
    static SDL_Cursor *arrow, *hand;
    if (!g_win) return;
    if (const float k = pcui::PointerScale() * SDL_GetWindowDisplayScale(g_win); k != made) {   // [mouse] pointer_size: the system's, or ours drawn larger
        made = k, shape = -1;
        SDL_Cursor* const was[] = {arrow, hand};
        for (const bool h : {false, true}) {
            SDL_Cursor*& c = h ? hand : arrow;
            c = nullptr;
            if (k > 0) {
                pcui::PointerArt a = pcui::DrawPointer(h, k);
                if (!h) Log("pointer drawn at %.1fx: %dx%d", k, a.w, a.h);
                if (SDL_Surface* s = SDL_CreateSurfaceFrom(a.w, a.h, SDL_PIXELFORMAT_ARGB8888, a.argb.data(), a.w * 4)) {
                    c = SDL_CreateColorCursor(s, a.hot_x, a.hot_y);
                    SDL_DestroySurface(s);
                }
            }
            if (!c) c = SDL_CreateSystemCursor(h ? SDL_SYSTEM_CURSOR_POINTER : SDL_SYSTEM_CURSOR_DEFAULT);
        }
        SDL_SetCursor(arrow);
        for (SDL_Cursor* c : was) if (c) SDL_DestroyCursor(c);
    }
    const int want = pcui::SetupUp() || pcui::CrashUp() || g_unfocused || (native_ui ? pcui::MouseInUse() : xsgui::PointerVisible());
    if (want != shown) want ? SDL_ShowCursor() : SDL_HideCursor(), shown = want;
    const int hot = !native_ui && xsgui::PointerHot();
    if (arrow && hand && hot != shape) SDL_SetCursor(hot ? hand : arrow), shape = hot;
    const bool text = pcui::TextWanted();
    if (text != SDL_TextInputActive(g_win)) text ? SDL_StartTextInput(g_win) : SDL_StopTextInput(g_win);
}

/* The keys that are the port's own, whatever is open; true: taken.  F1, F5, F9, F10 always are; the others are bindings
   ([keyboard_actions]): with the game's binding on the same key, the game has it while the action cannot be done. */
bool OwnKey(const SDL_KeyboardEvent& k) {
    switch (k.scancode) {
    case SDL_SCANCODE_F1: pcui::SystemAsk(!pcui::SystemWanted()); return true;
    case SDL_SCANCODE_R:   // reading aloud on or off, for whoever cannot see the menus to find it (Command + Option + R on a Mac)
        if (!(k.mod & (SDL_KMOD_CTRL | SDL_KMOD_GUI)) || !(k.mod & SDL_KMOD_ALT)) break;
        pcui::AloudToggle();
        return true;
#ifdef __APPLE__
    case SDL_SCANCODE_COMMA:   // Command + , : a Mac app's settings (SDL's own Preferences item has nothing behind it)
        if (!(k.mod & SDL_KMOD_GUI)) break;
        pcui::SystemAsk(true);
        return true;
#endif
    case SDL_SCANCODE_F10: {
        static const char* const kModes[] = {"off", "fps", "full"};
        xsgcfg::Set("overlay.mode", kModes[(OverlayMode() + 1) % 3]);
        return true;
    }
    default: break;
    }
    const uint32_t a = xsginput::KeyActs(k.scancode);
    if (a & xsginput::kScreenshot) { Shot(); return true; }
    if (a & xsginput::kPhotoMode && !pcui::Active() && (xsgui::PhotoUp() || xsgui::PhotoReady())) {
        xsgui::MapOpen(false), xsgui::PhotoOpen(!xsgui::PhotoUp());
        return true;
    }
    if (a & xsginput::kInspector && (xsgui::InspectUp() || (xsgui::InspectReady() && !pcui::Active()))) { Inspector(); return true; }
    if (a & xsginput::kLargeMap && !xsgui::PhotoUp() && !xsgui::InspectUp() && (xsgui::MapUp() || xsgui::MapReady())) {
        xsgui::MapOpen(!xsgui::MapUp());
        return true;
    }
    if (pcui::Active() || xsgui::LogUp() || xsgui::MapUp() || xsgui::InspectUp()) return false;
    if (a & xsginput::kNextProfile) { pcui::NextProfile(); return true; }
    if (a & xsginput::kMinimap) { pcui::MinimapSwitch(); return true; }
    switch (k.scancode) {
    case SDL_SCANCODE_F5:
    case SDL_SCANCODE_F9:
        if (!xsgcfg::ModernUi()) return false;
        pcui::QuickKey(k.scancode == SDL_SCANCODE_F9);
        return true;
    default: break;
    }
    if (a & xsginput::kPauseMenu) { pcui::SystemAsk(true); return true; }
    if (a & xsginput::kQuickSave && xsgcfg::ModernUi()) { if (!k.repeat) pcui::QuickKey(false); return true; }
    if (a & xsginput::kGoal && xsgcfg::ModernUi()) { pcui::GoalShow(); return true; }
    if (a & xsginput::kQuickHeal && xsgcfg::ModernUi() && xsgcfg::Get("game.quick_heal") != "off") {
        if (!k.repeat) pcui::QuickHeal();
        return true;
    }
    if (a & xsginput::kFastForward) { Turbo(xsgcfg::GetBool("game.turbo_toggle") ? !g_turbo : true); return true; }
    return false;
}
#endif

}  // namespace

/* (from the renderer's thread: the line is put up at the menu's next frame) */
namespace { std::mutex g_say_lock; std::string g_say; }
void Say(const char* msg) {
    std::lock_guard<std::mutex> l(g_say_lock);
    g_say = msg;
}

/* ======================================================================== API */
#ifdef XSG_GPU_SDL
void Init(Vulkan::Device* dev, SDL_Window* win, GpuSettings* shared, const Host& host) {
    g_win = win;
    pcui::FileDialogInit(win);
#else
void Init(Vulkan::Device* dev, void*, GpuSettings* shared, const Host& host) {
#endif
    g_dev = dev;
    g_shared = shared;
    xsgui::PhotoInit(shared);
    g_host = host;
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.LogFilename = nullptr;
    io.BackendPlatformName = "xsg_menu";
    io.BackendRendererName = "xsg_menu_granite";
    io.BackendFlags |= ImGuiBackendFlags_RendererHasVtxOffset;
    g_ok = RenderInit(dev);
    if (!g_ok) Log("renderer set-up failed; there is no UI");
    TestParse();
    for (int i = 0; const xsgcfg::Meta* m = xsgcfg::At(i); ++i)
        if (!m->live) g_boot_values.push_back({m->key, xsgcfg::Get(m->key)});
    g_overlay = OverlayMode();
    g_seen_ver = xsgcfg::Version();
    xsg_mods_refresh();
#ifdef XSG_GPU_SDL
    if (const char* b = SDL_GetBasePath(); b && *b) xsg_lang_set_base(b);
#endif
    xsg_lang_poll();
    Publish();
    Log("ready; settings %s", xsgcfg::Path().c_str());
}

void TestNow(const char* set) {
    const std::string s = set;
    const size_t eq = s.find('=');
    if (eq != std::string::npos) g_test_sets.insert(g_test_sets.begin() + ptrdiff_t(g_test_next), TestSet{0, {{s.substr(0, eq), s.substr(eq + 1)}}});
}
bool RestartPending() {
    for (auto& [k, v] : g_boot_values)
        if (std::strncmp(k.c_str(), "debug.", 6) && xsgcfg::Get(k.c_str()) != v) return true;
    return false;
}
void Restart() {
    xsgcfg::SaveNow();
    xsgbye::Drop();   // an end the player asked for (on Windows the game ends this xsg-gpu from outside)
    Log("asking the game to restart");
    Publish(true);
}
void Quit() {
    xsgcfg::SaveNow();
    if (g_host.quit) g_host.quit();
}
std::string Screenshot() {
    std::string dir = xsgcfg::Get("game.screenshot_dir");
    if (dir.empty()) {
#ifdef _WIN32
        dir = XsgWinPictures();   // where OneDrive or the user put it, not always under %USERPROFILE%
#else
        const char* h = std::getenv("HOME");
        dir = h && *h ? std::string(h) + "/Pictures" : "";
#endif
        dir = dir.empty() ? "." : dir + "/xsg";
    }
    for (char& c : dir) if (c == '\\') c = '/';
    char name[64];
    static int n;
    const std::time_t t = std::time(nullptr);
    std::strftime(name, sizeof name, "/xsg_%Y%m%d_%H%M%S", std::localtime(&t));
    const std::string path = dir + name + "_" + std::to_string(++n) + ".png";   // two in a second are two files
    if (g_host.screenshot) g_host.screenshot(path);
    return path;
}
std::string Version() {   // "<revision> (<day>)"; a build outside of git has only the day
    const std::string v = XSG_BUILD_VERSION;
    return v.compare(0, 2, " (") ? v : "Built " + v.substr(2, v.size() - 3);
}
std::string GpuName() {   // with its driver: a Mac has two for one GPU (MACOS.md), a PC may have Mesa's and the maker's
    if (!g_dev) return "";
    std::string s = g_dev->get_gpu_properties().deviceName;
    if (const char* d = g_dev->get_device_features().vk12_props.driverName; *d) s += std::string(" (") + d + ")";
    return s;
}

#ifdef XSG_GPU_SDL
bool Event(const SDL_Event& e) {
    if (!g_ok) return false;
    xsginput::Watch(e);
    switch (e.type) {
    case SDL_EVENT_WINDOW_FOCUS_LOST:
        g_unfocused = true;
        xsgui::PointerFocusLost();   // no button stays held while the window is away
        if (!xsgcfg::GetBool("game.turbo_toggle")) Turbo(false);
        return false;
    case SDL_EVENT_WINDOW_FOCUS_GAINED: g_unfocused = false; return false;
    case SDL_EVENT_WINDOW_MOUSE_LEAVE: xsgui::PointerLeave(); return false;
    case SDL_EVENT_KEY_DOWN:
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
        xsginput::KeyboardUsed();
        pcui::KeyboardUsed();
        break;
    default: break;
    }
    if (pcui::CrashUp()) return pcui::Event(e);   // the crash screen has all the input
    // outside the menus (they see these themselves): the field's hints show the mouse's way or the keys'
    static float mx, my;    // a motion counts when the pointer went somewhere (a window's own warp does not)
    const bool moved = e.type == SDL_EVENT_MOUSE_MOTION && std::fabs(e.motion.x - mx) + std::fabs(e.motion.y - my) >= 1;
    if (e.type == SDL_EVENT_MOUSE_MOTION) mx = e.motion.x, my = e.motion.y;
    if (moved) xsginput::KeyboardUsed();   // the mouse taken up after the pad: its prompts go at once, not at the first click
    if (!pcui::Active() && ((e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat) || e.type == SDL_EVENT_MOUSE_BUTTON_DOWN || moved))
        pcui::FieldInput(e.type != SDL_EVENT_KEY_DOWN);
    if (pcui::SetupUp()) {   // the setup screen has all the input; drops are disc images
        if (e.type == SDL_EVENT_DROP_FILE) {
            if (e.drop.data) pcui::SetupTake(e.drop.data);
            return true;
        }
        return pcui::Event(e);
    }
    if (e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat && !pcui::BindWaiting() && OwnKey(e.key)) return true;
    if (e.type == SDL_EVENT_KEY_UP && g_turbo && !xsgcfg::GetBool("game.turbo_toggle") && xsginput::KeyHas(e.key.scancode, xsginput::kFastForward)) Turbo(false);
    if (xsgui::PhotoUp() && !pcui::Active()) return xsgui::PhotoEvent(e);
    if (xsgui::InspectUp() && !pcui::Active()) return xsgui::InspectEvent(e);
    if (pcui::Active() || xsgui::LogUp() || xsgui::MapUp()) {
        // a release of a press the game saw (the click that opened the menu) still ends it there
        if (e.type == SDL_EVENT_MOUSE_BUTTON_UP) xsgui::PointerButton(e.button.button, false);
        return pcui::Event(e);
    }
    if (xsginput::Fighting() && xsgcfg::GetBool("mouse.enabled")) {
        if (e.type == SDL_EVENT_MOUSE_MOTION) { xsginput::FightTurn(e.motion.xrel); return true; }
        if (e.type == SDL_EVENT_MOUSE_BUTTON_DOWN || e.type == SDL_EVENT_MOUSE_BUTTON_UP) {
            xsginput::FightMouse(e.button.button, e.type == SDL_EVENT_MOUSE_BUTTON_DOWN);
            return true;
        }
        if (e.type == SDL_EVENT_MOUSE_WHEEL) return true;
    }
    if (xsginput::Looking()) {
        if (e.type == SDL_EVENT_MOUSE_MOTION) { xsginput::Look(e.motion.xrel, e.motion.yrel, 0); return true; }
        if (e.type == SDL_EVENT_MOUSE_WHEEL) { xsginput::Look(0, 0, e.wheel.y); return true; }
        if (e.type == SDL_EVENT_MOUSE_BUTTON_DOWN || e.type == SDL_EVENT_MOUSE_BUTTON_UP) {
            xsginput::LookMouse(e.button.button, e.type == SDL_EVENT_MOUSE_BUTTON_DOWN);
            return true;
        }
    }
    switch (e.type) {
    case SDL_EVENT_KEY_DOWN:
        if (!e.key.repeat) xsgui::PointerHide();   // playing on the keyboard: the pointer goes until it moves
        return false;
    // the game's own UI and the field: the mouse drives them (ui/pointer.h)
    case SDL_EVENT_MOUSE_MOTION: xsgui::PointerMove(e.motion.x, e.motion.y); return true;
    case SDL_EVENT_MOUSE_WHEEL:
        if (e.wheel.y > 0 && xsgui::HudTalking()) xsgui::LogOpen(true);   // back through what was said
        else xsgui::PointerWheel(e.wheel.y);
        return true;
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
    case SDL_EVENT_MOUSE_BUTTON_UP:
        xsgui::PointerMove(e.button.x, e.button.y);
        xsgui::PointerButton(e.button.button, e.type == SDL_EVENT_MOUSE_BUTTON_DOWN);
        return true;
    default: return false;
    }
}
#endif

void Frame(uint32_t vsync, const Stats& s) {
    if (!g_ok) return;
    g_st = s;
    g_now = s.windowed ? Seconds() : double(s.vsyncs) / 60.0;   // headless: the same picture at any speed
    if (std::lock_guard<std::mutex> l(g_say_lock); !g_say.empty()) pcui::Say(_(g_say.c_str()), true, g_now), g_say.clear();
    PerfTick();
    TestRun(uint32_t(s.vsyncs), s);
    pcui::FileDialogPoll();
    g_visible = false;
    g_ui_hash = 0;
    if (pcui::SetupUp() || pcui::CrashUp()) {
        if (const float fb = FrameBegin(s); fb > 0) {
            PadFrame();
            ImGui::NewFrame();
            pcui::DrawSetup(ImGui::GetBackgroundDrawList(), ImGui::GetIO().DisplaySize.x, ImGui::GetIO().DisplaySize.y, fb, g_now);
            FrameEnd();
        }
#ifdef XSG_GPU_SDL
        Cursor(true);
#endif
        return;
    }
    ApplyCfg();
    xsgcfg::SaveTick(false);
    xsgui::PhotoTick(g_now);
    const bool menu = pcui::Poll(), log = xsgui::LogUp(), map = xsgui::MapUp(), photo = xsgui::PhotoUp() && !menu;
    const bool inspect = xsgui::InspectUp() && !menu;   // over the game's HUD, which stays
    const bool native_ui = menu || log || map || photo || inspect;
    {
        static bool was;
        if (native_ui != was) {
            was = native_ui;
            xsginput::SetMenuOpen(native_ui);
            Turbo(false);
            if (!native_ui) xsgcfg::SaveTick(true);   // the last change goes to settings.ini now
        }
    }
    HoldFrame();
    if (g_shared) {   // the title's Settings choice
        static uint32_t seen = ~0u;
        const uint32_t r = __atomic_load_n(&g_shared->open_req, __ATOMIC_ACQUIRE);
        if (seen != ~0u && r != seen) pcui::SystemAsk(true);
        seen = r;
    }
    if (g_shared) {   // ... and its Quit
        static uint32_t seen = ~0u;
        const uint32_t r = __atomic_load_n(&g_shared->quit_req, __ATOMIC_ACQUIRE);
        if (seen != ~0u && r != seen) Quit();
        seen = r;
    }
    const bool notice = !photo && !inspect && pcui::NoticeUp(g_now);   // (in photo mode and the inspector only their own: the others wait until they close)
    const bool hud = xsgui::HudPoll(vsync, xsgcfg::ModernUi() && s.game_w > 0 && (!native_ui || (inspect && !log && !map && !photo)));
    const bool over = (!native_ui || inspect) && xsgui::HudOverPoll();   // in any UI
    const bool fight = hud && xsgui::HudFighting();
    xsginput::SetFight(fight);
    xsginput::SetPlayers(hud ? xsgui::HudPlayers() : 1);
#ifdef XSG_GPU_SDL
    const bool mouse = !g_unfocused && xsgcfg::GetBool("mouse.enabled");
    const bool look = !native_ui && !fight && xsgui::HudLooking();
    xsginput::SetLook(look, look && mouse);
    Capture(mouse && (fight || xsginput::Looking() || xsgui::PhotoTurning()));
    Cursor(native_ui);
#endif
    xsgui::PointerBegin();
    PadFrame();
    const float fb = FrameBegin(s);
    if (!fb) return;
    const float gx = s.game_x / fb, gy = s.game_y / fb, gw = s.game_w / fb, gh = s.game_h / fb;
    const bool lines = xsgui::InspectLines() && !menu && !map && !photo;   // the inspector's, drawn by the game's camera
    if (!g_overlay && !g_turbo && !hud && !over && !native_ui && !notice && !lines) {
        // no UI drawn: the pointer still goes to the game (the field, the original UI)
        if (xsgui::PointerEnd(gx, gy, gw, gh, false)) pcui::SystemAsk(true);
        return;
    }
    ImGuiIO& io = ImGui::GetIO();
    ImGui::NewFrame();
    ImDrawList* const dl = ImGui::GetBackgroundDrawList();
    const xsgui::HudFrame hf{dl, io.DisplaySize.x, io.DisplaySize.y, fb, g_now, gx, gy, gw, gh, g_turbo};
    if (lines) xsgui::InspectWorld(hf);   // under the HUD
    if (hud) {
        xsgui::HudDraw(hf);
        // the game's screen fade covers it too (the original draws it over everything)
        const uint32_t fade = xsgui::HudFade();
        const float fa = std::min(1.0f, float(fade >> 24) / 128.0f);
        if (fa > 0.0f)
            for (int i = 0; i < dl->VtxBuffer.Size; ++i) {
                ImU32& c = dl->VtxBuffer[i].col;
                auto mix = [&](int sh) { return uint32_t(float((c >> sh) & 255) * (1 - fa) + float((fade >> sh) & 255) * fa) << sh; };
                c = mix(0) | mix(8) | mix(16) | (c & 0xff000000u);
            }
    }
    if (over) xsgui::HudOverDraw(hf);   // over the screen fade: they stay readable on a fade to black
    if (log) xsgui::LogDraw(hf);
    if (map) xsgui::MapDraw(hf);
    if (photo) xsgui::PhotoDraw(hf);
    if (inspect && !photo) xsgui::InspectDraw(hf);
    if (menu || notice) pcui::Draw(dl, io.DisplaySize.x, io.DisplaySize.y, fb, g_now);
    if (xsgui::PointerEnd(gx, gy, gw, gh, native_ui)) pcui::SystemAsk(true);
    if (xsgui::PointerTurboClicked()) Turbo(!g_turbo);   // Hold to skip's fast-forward button (hud.cpp SkipDraw)
    if (g_overlay || g_turbo) {
        const std::string t = xsgcfg::Get("game.turbo_speed");
        const std::string speed = !g_turbo ? "" : t == "uncapped" ? "max" : std::to_string(std::max(2, std::atoi(t.c_str()))) + "x";
        const pcui::PerfInfo perf = g_overlay ? Perf() : pcui::PerfInfo();
        pcui::OverlayDraw(ImGui::GetForegroundDrawList(), io.DisplaySize.x, io.DisplaySize.y, fb, g_now, g_overlay ? &perf : nullptr, speed);
    }
    FrameEnd();
}

void SetupBegin(int reason, const std::string& tried, const std::string& search_dir) { pcui::SetupOpen(reason, tried, search_dir); }
int SetupResult(std::string* path) {
    if (!g_ok) return -1;
    const int r = pcui::SetupAnswer(path);
    if (r) {
        pcui::SetupClose();
        Log("setup screen: %s", r > 0 ? "continue" : "quit");
    }
    return r;
}

uint64_t UiHash() { return Visible() ? g_ui_hash ^ uint64_t(RenderImages()) << 48 : 0; }   // (an image made anew under its old id too)

bool Visible() {
    if (!g_ok) return false;
    ImDrawData* dd = ImGui::GetDrawData();
    return g_visible && dd && dd->Valid;
}

void Draw(Vulkan::CommandBuffer& cmd, uint32_t w, uint32_t h) {
    if (!Visible()) return;
    RenderDraw(cmd, ImGui::GetDrawData(), w, h);
}

struct Drawn {
    ImDrawData dd;                       // of `lists`
    std::vector<ImDrawList*> lists;      // our own copies: ImGui goes on with its own
    Held held;
    uint64_t hash = 0;
    uint32_t images = 0;
};
std::shared_ptr<const Drawn> Take() {
    if (!Visible()) return nullptr;
    static std::vector<std::shared_ptr<Drawn>> all;   // one is free when nobody has it any more
    static std::shared_ptr<Drawn> last;
    if (last && last->hash == g_ui_hash && last->images == RenderImages()) return last;
    last.reset();
    for (auto& d : all) if (d.use_count() == 1) { last = d; break; }
    if (!last) all.push_back(last = std::make_shared<Drawn>());
    Drawn& d = *last;
    const ImDrawData& from = *ImGui::GetDrawData();
    while (int(d.lists.size()) < from.CmdLists.Size) d.lists.push_back(IM_NEW(ImDrawList)(ImGui::GetDrawListSharedData()));
    d.dd = from;
    for (int i = 0; i < from.CmdLists.Size; ++i) {
        ImDrawList& l = *d.lists[size_t(i)];
        l.CmdBuffer = from.CmdLists[i]->CmdBuffer;
        l.IdxBuffer = from.CmdLists[i]->IdxBuffer;
        l.VtxBuffer = from.CmdLists[i]->VtxBuffer;
        d.dd.CmdLists[i] = &l;
    }
    d.held = RenderHold(&d.dd);
    d.hash = g_ui_hash;
    d.images = RenderImages();
    return last;
}
uint64_t UiHash(const Drawn* d) { return d ? d->hash ^ uint64_t(d->images) << 48 : 0; }
void Draw(Vulkan::CommandBuffer& cmd, const Drawn& d, uint32_t w, uint32_t h) { RenderDraw(cmd, &d.dd, w, h, &d.held); }
void Presented() {
    const double t = Seconds();
    std::lock_guard<std::mutex> l(g_presented_lock);
    if (g_presented.size() < 4096) g_presented.push_back(t);
}

}  // namespace xsgmenu
