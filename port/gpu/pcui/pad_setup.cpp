/* The native PC UI: setting up a controller (port/docs/STAGE10_INPUT.md, "Controllers without a layout").  SDL knows
 * the layout of most gamepads; a cheap DirectInput one it knows nothing of is only a joystick to it, and the game would
 * not see it at all.  This page asks for each button in turn and gives SDL the layout made of the answers, saved per
 * controller ([gamepad_mappings]); it also fixes a known controller whose buttons come out wrong.  It is offered by
 * itself when an unknown controller presses something, and Controls has it ("Set up a controller").  The keyboard and
 * the mouse work it (Skip, Back, Cancel); on the controller a button already set skips the one asked for, so the
 * controller alone gets through too.  While it is up, no gamepad moves the menus. */
#include "pad_setup.h"

#include "app.h"
#include "controls.h"
#include "pcui.h"
#include "../menu/cfg.h"
#include "../xsg_input.h"

#ifdef XSG_GPU_SDL
#include <SDL3/SDL.h>
#endif

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <set>
#include <vector>

namespace pcui {

#ifdef XSG_GPU_SDL
namespace {

enum Kind { kButton, kTrigger, kStick };
struct Step {
    const char* el;     // SDL's mapping word
    Kind kind;
    const char* name;   // the list's
    const char* ask;
    int button;         // the picture: SDL_GamepadButton, -1 none
};
const Step kSteps[] = {
    {"a", kButton, N_("Bottom face button"), N_("Press the bottom face button: A on an Xbox controller, Cross on a PlayStation one."), SDL_GAMEPAD_BUTTON_SOUTH},
    {"b", kButton, N_("Right face button"), N_("Press the right face button: B on an Xbox controller, Circle on a PlayStation one."), SDL_GAMEPAD_BUTTON_EAST},
    {"x", kButton, N_("Left face button"), N_("Press the left face button: X on an Xbox controller, Square on a PlayStation one."), SDL_GAMEPAD_BUTTON_WEST},
    {"y", kButton, N_("Top face button"), N_("Press the top face button: Y on an Xbox controller, Triangle on a PlayStation one."), SDL_GAMEPAD_BUTTON_NORTH},
    {"dpup", kButton, N_("D-pad up"), N_("Press up on the D-pad."), SDL_GAMEPAD_BUTTON_DPAD_UP},
    {"dpdown", kButton, N_("D-pad down"), N_("Press down on the D-pad."), SDL_GAMEPAD_BUTTON_DPAD_DOWN},
    {"dpleft", kButton, N_("D-pad left"), N_("Press left on the D-pad."), SDL_GAMEPAD_BUTTON_DPAD_LEFT},
    {"dpright", kButton, N_("D-pad right"), N_("Press right on the D-pad."), SDL_GAMEPAD_BUTTON_DPAD_RIGHT},
    {"leftshoulder", kButton, N_("Left bumper"), N_("Press the left bumper (LB or L1)."), SDL_GAMEPAD_BUTTON_LEFT_SHOULDER},
    {"rightshoulder", kButton, N_("Right bumper"), N_("Press the right bumper (RB or R1)."), SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER},
    {"lefttrigger", kTrigger, N_("Left trigger"), N_("Pull the left trigger (LT or L2) all the way."), -1},
    {"righttrigger", kTrigger, N_("Right trigger"), N_("Pull the right trigger (RT or R2) all the way."), -1},
    {"leftx", kStick, N_("Left stick right"), N_("Push the left stick to the right."), -1},
    {"lefty", kStick, N_("Left stick down"), N_("Push the left stick down."), -1},
    {"rightx", kStick, N_("Right stick right"), N_("Push the right stick to the right."), -1},
    {"righty", kStick, N_("Right stick down"), N_("Push the right stick down."), -1},
    {"leftstick", kButton, N_("Left stick press"), N_("Press the left stick in (L3)."), SDL_GAMEPAD_BUTTON_LEFT_STICK},
    {"rightstick", kButton, N_("Right stick press"), N_("Press the right stick in (R3)."), SDL_GAMEPAD_BUTTON_RIGHT_STICK},
    {"back", kButton, N_("View or Select"), N_("Press the left one of the two small buttons in the middle: View, Select or Share."), SDL_GAMEPAD_BUTTON_BACK},
    {"start", kButton, N_("Menu or Start"), N_("Press the right one of the two small buttons in the middle: Menu, Start or Options."), SDL_GAMEPAD_BUTTON_START},
    {"guide", kButton, N_("Home button"), N_("Press the Home or Guide button. Skip this if the controller has none."), SDL_GAMEPAD_BUTTON_GUIDE},
};
constexpr int kN = int(sizeof kSteps / sizeof kSteps[0]);
constexpr double kQuiet = 0.35;    // s after an answer in which nothing counts (a stick springing back past its middle)

struct {
    bool on = false;
    int id = 0;
    std::string name;
    int step = 0;
    std::vector<std::string> got;    // per step: what was heard, "" skipped
    double quiet = 0;                // ui.t until which nothing counts
    double started = 0, drawn = 0;   // Now()
    bool offer = false;              // it came by itself (PadSetupOffer)
    bool opened = false;             // it opened the system screen itself (an offer): it closes it again
    int focus = 0;                   // 0 Skip, 1 Back, 2 Cancel
    bool stick_said = false;         // a button came for a stick: say so once
} g;

double Now() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

bool IsAxis(const std::string& h) { return !h.empty() && (h[0] == 'a' || h[0] == '+' || h[0] == '-'); }
int AxisOf(const std::string& h) { return std::atoi(h.c_str() + (h[0] == 'a' ? 1 : 2)); }

/* Whether it was given to a step already: an axis that is a stick or a trigger as a whole is all of it, a half of
   one only that half */
bool Used(const std::string& h) {
    for (int i = 0; i < g.step && i < int(g.got.size()); ++i) {
        const std::string& u = g.got[size_t(i)];
        if (u.empty()) continue;
        if (u == h) return true;
        if (!IsAxis(u) || !IsAxis(h) || AxisOf(u) != AxisOf(h)) continue;
        const bool whole_u = u[0] == 'a' || kSteps[i].kind == kStick, whole_h = h[0] == 'a';
        if (whole_u || whole_h) return true;
    }
    return false;
}

/* What it heard, in words */
std::string Said(const std::string& h) {
    char b[8];
    int n = 0, v = 0;
    if (h.empty()) return _("Skipped");
    // TR: what a controller sent, as SDL numbers it: a button, the hat (a D-pad that is one control) or an axis
    if (std::sscanf(h.c_str(), "b%d", &n) == 1) return TS("Button %d", n + 1);
    if (std::sscanf(h.c_str(), "h%d.%d", &n, &v) == 2) return v == 1 ? _("Hat up") : v == 2 ? _("Hat right") : v == 4 ? _("Hat down") : _("Hat left");
    std::snprintf(b, sizeof b, "%s", h[0] == '+' ? " +" : h[0] == '-' ? " -" : "");
    return TS("Axis %d%s", AxisOf(h) + 1, b);
}

/* The mapping's word for a step's answer */
std::string Element(int i, const std::string& h) {
    if (kSteps[i].kind == kStick && h[0] == '+') return h.substr(1);
    if (kSteps[i].kind == kStick && h[0] == '-') return h.substr(1) + "~";
    return h;
}

void Stop() {
    xsginput::ListenTo(0);
    g.on = false;
    if (g.opened) CloseMenu();
    g.opened = false;
}

void Finish() {
    std::string els;
    for (int i = 0; i < kN; ++i)
        if (!g.got[size_t(i)].empty()) els += std::string(kSteps[i].el) + ":" + Element(i, g.got[size_t(i)]) + ",";
    if (els.empty()) {
        Toast(_("Nothing was set, so the controller stays as it was."), true);
        Stop();
        return;
    }
    if (xsginput::SaveLayout(g.id, els)) Toast(_("The controller is set up."), false), Sfx(PM_SFX_OK);
    else Toast(_("The controller could not be set up."), true);
    Stop();
}

void Next(const std::string& h) {
    g.got[size_t(g.step)] = h;
    g.quiet = ui.t + kQuiet;
    g.stick_said = false;
    if (++g.step >= kN) Finish();
    else Sfx(PM_SFX_MOVE);
}

/* What the controller pressed since the last frame */
void Listen() {
    std::string h;
    while (g.on && xsginput::TakeHeard(&h)) {
        if (ui.t < g.quiet) continue;
        if (Used(h)) { Next(""); continue; }   // a button already set: this one is skipped
        if (kSteps[g.step].kind == kStick && h[0] != '+' && h[0] != '-') {
            if (!g.stick_said) Toast(_("Move the stick for this one, or skip it."), true, false);
            g.stick_said = true;
            continue;
        }
        Next(h);
    }
}

}  // namespace

bool PadSetupUp() {
    if (!g.on) return false;
    const double now = Now();
    if (now - g.drawn < 0.5 || now - g.started < 2) return true;
    xsginput::ListenTo(0);   // the system screen never came (another of the game's menus is open): not up at all
    g.on = false;
    return false;
}

void PadSetupStart(int id) {
    for (const auto& c : xsginput::Controllers())
        if (c.id == id) g.name = c.name;
    g.on = true, g.id = id, g.step = 0, g.focus = 0, g.opened = g.offer = false, g.stick_said = false;
    g.got.assign(size_t(kN), "");
    g.started = g.drawn = Now();
    g.quiet = ui.t + kQuiet;
    xsginput::ListenTo(id);
}

void PadSetupOffer(int id) {
    if (g.on) return;
    PadSetupStart(id);
    g.offer = true;
    if (!Active()) SystemAsk(true), g.opened = true;
}

bool PadSetupDraw(const R& body) {
    if (!g.on) return false;
    g.drawn = Now();
    bool there = false;
    for (const auto& c : xsginput::Controllers()) there |= c.id == g.id;
    if (!there) {
        Toast(_("The controller was disconnected."), true);
        Stop();
        return true;
    }
    Listen();
    if (!g.on) return true;
    const auto cancel = [] {   // turned down: not offered again by itself, Controls still has it
        if (g.offer) xsginput::NotAsked(g.id), Toast(_("You can set it up later in Settings, Controls."), false);
        Stop();
    };
    if (Back()) {
        cancel();
        return true;
    }
    Panel(body);
    R in = body.in(44, 34);
    Text(kTitle, in.x, in.y + 34, c::kText, _("Set up a controller"));
    Text(kRow, in.x, in.y + 92, c::kText2, g.name.c_str(), kL, in.w);
    in.top(130);
    const R list = in.left(std::clamp(in.w * 0.34f, 360.0f, 520.0f), 40);
    const float rh = std::min(34.0f, list.h / float(kN));
    for (int i = 0; i < kN; ++i) {
        const R row{list.x, list.y + float(i) * rh, list.w, rh - 2};
        const bool now = i == g.step;
        if (now) Slab(row, kFocus, 6);
        const ImU32 ink = now ? c::kInk : i < g.step ? c::kText2 : c::kText3;
        Text(kLabel, row.x + 14, row.cy(), ink, _(kSteps[i].name), kL, row.w * 0.6f);
        if (i < g.step) Text(kLabel, row.r() - 14, row.cy(), g.got[size_t(i)].empty() ? c::kText3 : c::kText2, Said(g.got[size_t(i)]).c_str(), kRt);
    }
    if (!g.on) return true;
    Text(kLabel, in.x, in.y + 12, c::kText3, TS("Step %d of %d", g.step + 1, kN).c_str());
    float y = in.y + 44;
    y += Para(kHead, in.x, y, in.w, c::kText, _(kSteps[g.step].ask), 3) + 26;
    if (const int b = kSteps[g.step].button; b >= 0)
        if (const int p = xsginput::PromptOfPadButton(b); p >= 0) PadButton(p, in.x, y + 36, 72), y += 100;
    y += Para(kBody, in.x, y, in.w, c::kText2, _("If the controller lacks this one, press Skip, or press a button that is set already."), 3) + 12;
    Para(kBody, in.x, y, in.w, c::kText3, _("The layout is saved for this controller. Controls, Set up a controller can give it back its own."), 3);
    // Skip, Back, Cancel: by the keyboard (left, right, Enter) or the mouse
    if (Hit(kLeft)) g.focus = (g.focus + 2) % 3, Sfx(PM_SFX_MOVE);
    if (Hit(kRight)) g.focus = (g.focus + 1) % 3, Sfx(PM_SFX_MOVE);
    const float bw = 200, bh = 56, by = in.b() - bh;
    static const char* const kNames[3] = {N_("Skip"), N_("Back"), N_("Cancel")};
    for (int k = 0; k < 3; ++k) {
        const R r{in.x + float(k) * (bw + 16), by, bw, bh};
        if (!Button(r, _(kNames[k]), g.focus == k, k != 1 || g.step > 0)) continue;
        Eat();
        if (k == 0) Next("");
        else if (k == 1 && g.step > 0) g.got[size_t(--g.step)].clear(), g.quiet = ui.t + kQuiet, Sfx(PM_SFX_BACK);
        else if (k == 2) cancel(), Sfx(PM_SFX_BACK);
        break;
    }
    if (ui.device != kPad) Hint(kBack, _("Cancel"));   // (a gamepad's buttons are answers here)
    return true;
}

void PadLost(const std::string&) {
    if (BindPadCancel()) {   // what was held of a combination when it went is no binding
        Toast(_("The controller was disconnected, so nothing was bound."), true, false);
        return;
    }
    const bool pause = xsgcfg::GetBool("gamepad.pause_on_disconnect") && !Active();
    if (pause) SystemAsk(true);
    Toast(pause ? _("The controller was disconnected, so the game is paused. Connect it again, or play on with the keyboard.")
                : _("The controller was disconnected."), true, false);
}

std::string PadSetupName() {
    const auto cs = xsginput::Controllers();
    for (const auto& c : cs)
        if (!c.mapped && c.pad) return _("One needs setting up");
    return cs.empty() ? _("None connected") : cs.front().name;
}

void PadSetupMenu() {
    const auto cs = xsginput::Controllers();
    if (cs.empty()) { Toast(_("Connect a controller first."), true); return; }
    std::vector<std::string> names;
    for (const auto& c : cs) names.push_back(c.name);
    AskChoice(_("Set up a controller"), names, [cs](int k) {
        const auto& c = cs[size_t(k)];
        if (!c.mine) { PadSetupStart(c.id); return; }
        AskChoice(c.name, {_("Set up its buttons again"), _("Use its own layout again")}, [c](int w) {
            if (!w) { PadSetupStart(c.id); return; }
            Toast(xsginput::ForgetLayout(c.id) ? _("The controller has its own layout again.")
                                               : _("The controller gets its own layout back the next time you start the game."), false);
        });
    });
}

#else
bool PadSetupDraw(const R&) { return false; }
bool PadSetupUp() { return false; }
void PadSetupStart(int) {}
void PadSetupOffer(int) {}
void PadLost(const std::string&) {}
std::string PadSetupName() { return _("None connected"); }
void PadSetupMenu() {}
#endif

}  // namespace pcui
