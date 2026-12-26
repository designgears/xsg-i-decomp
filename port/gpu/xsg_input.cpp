/*
 * Stage 10: keyboard and gamepad input for the 64-bit xsg-gpu process.
 *
 * xsg-gpu owns the SDL3 window, so it also owns input.  Pad state is kept
 * from SDL events alone (key down/up, gamepad button/axis), never from
 * SDL_GetKeyboardState, so synthetic events pushed by the [debug] input_test
 * hook go through exactly the same path as real ones.  Once per game vblank
 * the state is published as a DualShock 2 report (buttons, 4 stick bytes,
 * 12 pressure bytes) in GpuPad (gpu_ipc.h); the game's scePadRead
 * (port/runtime/sdk.c) reads it and ORs in its XSG_PAD script.
 *
 * Config: the [keyboard] / [gamepad] sections of
 * ~/.config/xsg/settings.ini (menu/cfg.cpp; input.ini is migrated into it).
 * Format and defaults: port/docs/STAGE10_INPUT.md, port/docs/MENU.md.
 * While the in-game menu is open the game gets a neutral pad.
 */
#include "ui/inspect.h"
#include "ui/prompts.h"
#include "xsg_input.h"
#include "menu/cfg.h"
#include "pcui/pcui.h"
#include "frame_rate.h"

#ifdef XSG_GPU_SDL
#include <SDL3/SDL.h>
#endif

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace xsgui {
bool MapReady();   // ui/minimap.cpp
bool PhotoReady(bool before = false);   // ui/photo.cpp
}

namespace xsginput {
namespace {

void Log(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
void Log(const char* fmt, ...) {
    char b[1024];
    va_list ap;
    va_start(ap, fmt);
    std::vsnprintf(b, sizeof b, fmt, ap);
    va_end(ap);
    std::fprintf(stderr, "[xsg-gpu] input: %s\n", b);
}

/* SCE_PAD masks (low 16 bits) plus keyboard-to-stick pseudo targets. */
enum : uint32_t {
    L2 = 0x0001, R2 = 0x0002, L1 = 0x0004, R1 = 0x0008, TRI = 0x0010, CIR = 0x0020, CRO = 0x0040, SQU = 0x0080,
    SEL = 0x0100, L3 = 0x0200, R3 = 0x0400, STA = 0x0800, UP = 0x1000, RIGHT = 0x2000, DOWN = 0x4000, LEFT = 0x8000,
    LS_UP = 1u << 16, LS_DOWN = 1u << 17, LS_LEFT = 1u << 18, LS_RIGHT = 1u << 19,
    RS_UP = 1u << 20, RS_DOWN = 1u << 21, RS_LEFT = 1u << 22, RS_RIGHT = 1u << 23,
};
const struct { const char* name; uint32_t mask; } kTargets[] = {
    {"CROSS", CRO}, {"X", CRO}, {"CIRCLE", CIR}, {"O", CIR}, {"SQUARE", SQU}, {"TRIANGLE", TRI},
    {"L1", L1}, {"R1", R1}, {"L2", L2}, {"R2", R2}, {"L3", L3}, {"R3", R3},
    {"START", STA}, {"SELECT", SEL}, {"UP", UP}, {"DOWN", DOWN}, {"LEFT", LEFT}, {"RIGHT", RIGHT},
    {"LS_UP", LS_UP}, {"LS_DOWN", LS_DOWN}, {"LS_LEFT", LS_LEFT}, {"LS_RIGHT", LS_RIGHT},
    {"RS_UP", RS_UP}, {"RS_DOWN", RS_DOWN}, {"RS_LEFT", RS_LEFT}, {"RS_RIGHT", RS_RIGHT},
    {"NONE", 0},
    {"TURN_LEFT", kFight | HUD_DO_TURN_LEFT}, {"TURN_RIGHT", kFight | HUD_DO_TURN_RIGHT}, {"WEAPON_LEFT", kFight | HUD_DO_LEFT},
    {"WEAPON_RIGHT", kFight | HUD_DO_RIGHT}, {"WEAPON_BOTH", kFight | HUD_DO_BOTH}, {"BOOST", kFight | HUD_DO_BOOST},
    {"JUMP", kFight | HUD_DO_JUMP}, {"BRAKE", kFight | HUD_DO_BRAKE}, {"THROW", kFight | HUD_DO_THROW},
    {"FAST_FORWARD", kAct | kFastForward}, {"GOAL", kAct | kGoal}, {"QUICK_HEAL", kAct | kQuickHeal}, {"LARGE_MAP", kAct | kLargeMap},
    {"PHOTO_MODE", kAct | kPhotoMode}, {"PAUSE_MENU", kAct | kPauseMenu}, {"SCREENSHOT", kAct | kScreenshot},
    {"NEXT_PROFILE", kAct | kNextProfile}, {"MINIMAP", kAct | kMinimap}, {"INSPECTOR", kAct | kInspector},
    {"QUICK_SAVE", kAct | kQuickSave},
};
/* DS2 pressure byte order. */
const uint32_t kPressBit[12] = {RIGHT, LEFT, UP, DOWN, TRI, CIR, CRO, SQU, L1, R1, L2, R2};

std::string Upper(std::string s) {
    for (auto& c : s) c = char(std::toupper((unsigned char)c));
    return s;
}
std::string Lower(std::string s) {
    for (auto& c : s) c = char(std::tolower((unsigned char)c));
    return s;
}
std::string Trim(const std::string& s) {
    size_t a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n");
    return a == std::string::npos ? std::string() : s.substr(a, b - a + 1);
}
/* "CROSS+UP" -> mask; false on an unknown name. */
bool ParseTargets(const std::string& v, uint32_t* out) {
    uint32_t m = 0;
    size_t i = 0;
    std::string s = Upper(v);
    while (i <= s.size()) {
        size_t j = s.find('+', i);
        if (j == std::string::npos) j = s.size();
        std::string t = Trim(s.substr(i, j - i));
        bool ok = false;
        for (auto& k : kTargets)
            if (t == k.name) { m |= k.mask; ok = true; break; }
        if (!ok) return false;
        i = j + 1;
    }
    *out = m;
    return true;
}

/* A target's space: the game's buttons (0), the A.G.W.S. Battle's (1, kFight), the port's actions (2, kAct) */
int SpaceOf(uint32_t target) { return target & kFight ? 1 : target & kAct ? 2 : 0; }
constexpr uint32_t kFlag[3] = {0, kFight, kAct};

GpuPad* g_pad;
HudBack* g_back;            // what the pad has no room for (hud_shared.h)
bool g_fight;
uint32_t g_fight_mouse;     // HUD_DO_* held on the mouse
double g_fight_turn;        // milliradians
bool g_look, g_look_keys;   // the third-person camera has the mouse; it is on
uint32_t g_look_mouse;      // the pad's buttons held on it
double g_look_x, g_look_y, g_look_wheel;    // milliradians, notches
bool g_fight_by_mouse = true;
int g_players = 1;
bool g_sdl;
bool g_menu_open;
int g_deadzone[2] = {8000, 8000}, g_sens[2] = {100, 100}, g_trigger[2] = {8000, 8000};   // left, right
bool g_invert[4], g_swap;   // lx, ly, rx, ry
std::string g_device = "all";   // [gamepad] device
bool g_using_pad;           // the gamepad was used last, not the keyboard or the mouse

#ifdef XSG_GPU_SDL
constexpr int kLT = SDL_GAMEPAD_BUTTON_COUNT, kRT = SDL_GAMEPAD_BUTTON_COUNT + 1;   // the triggers, as buttons of the bindings
constexpr int64_t kGrace = 60'000'000;     // ns a key or button that is part of a combination waits for the rest of it

/* A binding: one key or button, or several held together (a combination, its codes sorted), and what it does in each
   space: the game's SCE_PAD mask, HUD_DO_* bits, the port's actions.  second: not the one to show first. */
using Codes = std::vector<int>;
struct Does {
    uint32_t m[3] = {};
    bool second[3] = {};
};
std::map<Codes, Does> g_kb, g_pb, g_def_kb, g_def_pb;   // keyboard, gamepad; their defaults
std::vector<Codes> g_def_order[2];                       // the defaults in the order to show them
std::set<int> g_parts[2];                                // codes that are part of a combination
uint8_t g_mode[16], g_rate[16];                          // per SCE_PAD bit: 0 normal, 1 toggle, 2 turbo (presses a second)

bool g_keys[SDL_SCANCODE_COUNT];
bool g_phys[SDL_SCANCODE_COUNT];           // every key held, also those the menus or the port's own actions took (Watch)
bool g_key_eat[SDL_SCANCODE_COUNT];        // part of a combination that was held: not its own until let go
int64_t g_key_t[SDL_SCANCODE_COUNT];       // when it went down
std::map<Codes, bool> g_key_on;            // combinations held at the last Publish
// Presses since the last Publish, to be counted for the game (GpuPad downs): a tap can begin and end between two publishes
uint8_t g_key_downs[SDL_SCANCODE_COUNT];
uint8_t g_mouse_downs[16], g_mouse_do[12];  // LookMouse's per SCE_PAD bit, FightMouse's per HUD_DO_* bit
struct PadState {
    SDL_Gamepad* gp = nullptr;
    std::string guid;
    bool btn[SDL_GAMEPAD_BUTTON_COUNT] = {};
    int axis[SDL_GAMEPAD_AXIS_COUNT] = {};
    uint8_t downs[SDL_GAMEPAD_BUTTON_COUNT + 2] = {};   // ... per button, the triggers last (kLT, kRT)
    uint32_t menu_taps = 0;    // pressed since the last MenuPad, as its bits
    bool stale[SDL_GAMEPAD_BUTTON_COUNT + 2] = {};   // held as a menu closed (the press was the menu's): not the game's until let go
    bool eat[SDL_GAMEPAD_BUTTON_COUNT + 2] = {};     // as g_key_eat
    int64_t t[SDL_GAMEPAD_BUTTON_COUNT + 2] = {};
    std::map<Codes, bool> on;
};
std::map<SDL_JoystickID, PadState> g_pads;
SDL_JoystickID g_last;      // the gamepad used last
/* The gamepads in the order they came; one that went keeps its place for the next to come, so that a second player's
   pad stays the second player's when the first one's is plugged in again (Publish) */
std::vector<SDL_JoystickID> g_slots;
std::string g_lost;         // the name of the gamepad in use that went (TakeLost)
bool g_lost_now, g_unfocused, g_background;   // ([gamepad] background)

/* Joysticks SDL knows no layout for (a cheap DirectInput pad): open as joysticks, so that one that presses something is
   offered the setup page (pcui/pad_setup.cpp), which listens to any joystick (ListenTo) */
struct RawPad { SDL_Joystick* j = nullptr; bool offered = false, pad = false; };   // pad: it may be a gamepad (LooksPad)
std::map<SDL_JoystickID, RawPad> g_raw;
SDL_JoystickID g_unknown;   // one of them pressed something (TakeUnknown)
SDL_JoystickID g_listen;    // the one the setup page listens to
std::vector<std::string> g_heard;
std::vector<int> g_rest;    // its axes where they rest, and whether each is back there (a push counts once)
std::vector<bool> g_armed;
std::map<std::string, std::string> g_orig;   // a gamepad's layout of SDL's, before the player's replaced it (ForgetLayout)
constexpr char kMaps[] = "gamepad_mappings";    // settings.ini: GUID = name,elements (SDL's mapping words)
constexpr char kNotAsked[] = "gamepad_not_asked";   // GUID = its name: the player turned the setup page down for it

/* SDL's own names plus the positional ones (its string table spells the
   face buttons a/b/x/y even though they mean south/east/west/north). */
SDL_GamepadButton ButtonFromName(std::string n) {
    for (auto& c : n) c = char(std::tolower((unsigned char)c));
    if (n == "south") n = "a";
    else if (n == "east") n = "b";
    else if (n == "west") n = "x";
    else if (n == "north") n = "y";
    return SDL_GetGamepadButtonFromString(n.c_str());
}

/* The keyboard's defaults, the key to show for a button first.  In the field R2 held walks; the native menus
   follow these bindings (pcui/menu_keys.cpp). */
const struct { SDL_Scancode sc; uint32_t mask; } kDefKeys[] = {
    {SDL_SCANCODE_W, UP}, {SDL_SCANCODE_S, DOWN}, {SDL_SCANCODE_A, LEFT}, {SDL_SCANCODE_D, RIGHT},
    {SDL_SCANCODE_UP, UP}, {SDL_SCANCODE_DOWN, DOWN}, {SDL_SCANCODE_LEFT, LEFT}, {SDL_SCANCODE_RIGHT, RIGHT},
    {SDL_SCANCODE_SPACE, CIR}, {SDL_SCANCODE_RETURN, CIR}, {SDL_SCANCODE_KP_ENTER, CIR},
    {SDL_SCANCODE_X, CRO}, {SDL_SCANCODE_BACKSPACE, CRO}, {SDL_SCANCODE_R, SQU}, {SDL_SCANCODE_F, TRI}, {SDL_SCANCODE_I, TRI},
    {SDL_SCANCODE_Q, L1}, {SDL_SCANCODE_E, R1}, {SDL_SCANCODE_Z, L2}, {SDL_SCANCODE_LSHIFT, R2}, {SDL_SCANCODE_C, R2},
    {SDL_SCANCODE_P, STA}, {SDL_SCANCODE_V, SEL}, {SDL_SCANCODE_1, L3}, {SDL_SCANCODE_3, R3},
    {SDL_SCANCODE_KP_8, RS_UP}, {SDL_SCANCODE_KP_5, RS_DOWN}, {SDL_SCANCODE_KP_4, RS_LEFT}, {SDL_SCANCODE_KP_6, RS_RIGHT},
};

/* The A.G.W.S. Battle's: W A S D walk as ever, the mouse turns and fires, and all of it has keys too. */
const struct { SDL_Scancode sc; uint32_t act; } kDefFight[] = {
    {SDL_SCANCODE_Q, HUD_DO_LEFT}, {SDL_SCANCODE_E, HUD_DO_RIGHT}, {SDL_SCANCODE_R, HUD_DO_BOTH}, {SDL_SCANCODE_LSHIFT, HUD_DO_BOOST},
    {SDL_SCANCODE_SPACE, HUD_DO_JUMP}, {SDL_SCANCODE_X, HUD_DO_BRAKE}, {SDL_SCANCODE_LCTRL, HUD_DO_BRAKE}, {SDL_SCANCODE_F, HUD_DO_THROW},
    {SDL_SCANCODE_LEFT, HUD_DO_TURN_LEFT}, {SDL_SCANCODE_RIGHT, HUD_DO_TURN_RIGHT},
};

/* The port's own keys: Esc the pause screen, Tab fast-forward, M the large map, J the goal, H the quick heal, F12 a
   screenshot, photo mode on [display] photo_key.  One of them that a binding of the game's has (P, say) stays the game's. */
const struct { SDL_Scancode sc; uint32_t act; } kDefActKeys[] = {
    {SDL_SCANCODE_ESCAPE, kPauseMenu}, {SDL_SCANCODE_TAB, kFastForward}, {SDL_SCANCODE_M, kLargeMap}, {SDL_SCANCODE_J, kGoal},
    {SDL_SCANCODE_H, kQuickHeal}, {SDL_SCANCODE_F12, kScreenshot}, {SDL_SCANCODE_GRAVE, kInspector},
};

/* The PS2 game confirms with CIRCLE, on the right.  On a PC the bottom button confirms (Nintendo's A is the right
   one again); [gamepad] confirm = ps2 leaves every button where the PS2 pad had it. */
bool SouthConfirms() { return xsgcfg::Get("gamepad.confirm") != "ps2" && Layout() != kNintendo; }

void DefaultPad() {
    auto P = [](int b, uint32_t m) { g_pb[{b}].m[0] = m; g_def_order[1].push_back({b}); };
    const bool south = SouthConfirms();
    P(SDL_GAMEPAD_BUTTON_SOUTH, south ? CIR : CRO); P(SDL_GAMEPAD_BUTTON_EAST, south ? CRO : CIR);
    P(SDL_GAMEPAD_BUTTON_WEST, SQU); P(SDL_GAMEPAD_BUTTON_NORTH, TRI);
    P(SDL_GAMEPAD_BUTTON_BACK, SEL); P(SDL_GAMEPAD_BUTTON_START, STA);
    P(SDL_GAMEPAD_BUTTON_LEFT_STICK, L3); P(SDL_GAMEPAD_BUTTON_RIGHT_STICK, R3);
    P(SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, L1); P(SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, R1);
    P(SDL_GAMEPAD_BUTTON_DPAD_UP, UP); P(SDL_GAMEPAD_BUTTON_DPAD_DOWN, DOWN);
    P(SDL_GAMEPAD_BUTTON_DPAD_LEFT, LEFT); P(SDL_GAMEPAD_BUTTON_DPAD_RIGHT, RIGHT);
    P(kLT, L2); P(kRT, R2);
}

/* The port's actions on the gamepad, as the older settings chose them ([game] turbo_button, log_button, heal_button,
   [display] map_button, photo_button).  One button does one of them, in this order; fast-forward and the goal take
   theirs from the game, the others only while they can be done (Ready). */
const struct { int b; uint32_t act; } kViewShortcuts[] = {
    {SDL_GAMEPAD_BUTTON_DPAD_UP, kGoal}, {SDL_GAMEPAD_BUTTON_DPAD_DOWN, kQuickHeal},
    {SDL_GAMEPAD_BUTTON_DPAD_LEFT, kQuickSave}, {SDL_GAMEPAD_BUTTON_DPAD_RIGHT, kFastForward},
};
void DefaultPadActs() {
    const int l3 = SDL_GAMEPAD_BUTTON_LEFT_STICK, r3 = SDL_GAMEPAD_BUTTON_RIGHT_STICK;
    const auto stick = [&](const char* key) { const std::string t = xsgcfg::Get(key); return t == "l3" ? l3 : t == "r3" ? r3 : -1; };
    const auto give = [](int b, uint32_t act, bool take) {
        Does& d = g_pb[{b}];
        if (d.m[2]) return;
        d.m[2] = act;
        if (take) d.m[0] = 0;
        g_def_order[1].push_back({b});
    };
    if (xsgcfg::Get("game.turbo_button") == "extra") {   // every usual button is the game's somewhere: those it has no use for
        give(SDL_GAMEPAD_BUTTON_TOUCHPAD, kFastForward, true);
        give(SDL_GAMEPAD_BUTTON_RIGHT_PADDLE1, kFastForward, true);
        give(SDL_GAMEPAD_BUTTON_LEFT_PADDLE1, kFastForward, true);
#ifndef _WIN32   // Windows' Game Bar has Share: held, it records a clip
        give(SDL_GAMEPAD_BUTTON_MISC1, kFastForward, true);
#endif
    } else if (const int b = stick("game.turbo_button"); b >= 0) give(b, kFastForward, true);
    if (const int b = stick("game.log_button"); b >= 0) give(b, kGoal, true);
    if (const int b = stick("game.heal_button"); b >= 0) give(b, kQuickHeal, false);
    if (const int b = stick("display.map_button"); b >= 0) give(b, kLargeMap, false);
    const std::string photo = xsgcfg::Get("display.photo_button");
    if (photo == "l3+r3") {
        g_pb[{l3, r3}].m[2] = kPhotoMode;
        g_def_order[1].push_back({l3, r3});
    } else if (const int b = stick("display.photo_button"); b >= 0) give(b, kPhotoMode, false);
    /* On every pad, View held and the d-pad: the goal, the heal, the quicksave, fast-forward.  The game has no use for SELECT
       but Xenocard's help; View is their modifier (Parts): the d-pad alone walks at once, View alone opens the system
       screen when it is let go (menu.cpp). */
    for (const auto& [b, act] : kViewShortcuts) {
        const Codes c{SDL_GAMEPAD_BUTTON_BACK, b};
        g_pb[c].m[2] = act;
        g_def_order[1].push_back(c);
    }
}

bool g_south;               // SouthConfirms() as the maps were made

/* [gamepad] also holds settings of the table (xsg_settings_table.h) */
bool TableKey(std::string k) {
    for (auto& c : k) c = char(std::tolower((unsigned char)c));
    return xsgcfg::Find(("gamepad." + k).c_str()) != nullptr;
}

/* "L2, second" -> "L2"; whether it said so */
bool TakeSecond(std::string* v) {
    const size_t at = v->find(',');
    if (at == std::string::npos) return false;
    const bool second = Upper(Trim(v->substr(at + 1))) == "SECOND";
    if (second) v->resize(at);
    return second;
}

/* A binding's name in settings.ini: SDL's names, " + " between those held together.  A key's name may have a '+' of its
   own (Keypad +), so a name is cut where both sides are names. */
bool KeyCodes(const std::string& s, Codes* out) {
    if (const SDL_Scancode sc = SDL_GetScancodeFromName(Trim(s).c_str()); sc != SDL_SCANCODE_UNKNOWN) { out->push_back(sc); return true; }
    for (size_t at = s.find(" + "); at != std::string::npos; at = s.find(" + ", at + 1)) {
        const SDL_Scancode sc = SDL_GetScancodeFromName(Trim(s.substr(0, at)).c_str());
        Codes rest;
        if (sc != SDL_SCANCODE_UNKNOWN && KeyCodes(s.substr(at + 3), &rest)) {
            out->push_back(sc);
            out->insert(out->end(), rest.begin(), rest.end());
            return true;
        }
    }
    return false;
}
bool PadCodes(const std::string& s, Codes* out) {
    for (size_t i = 0; i <= s.size();) {
        size_t j = s.find('+', i);
        if (j == std::string::npos) j = s.size();
        const std::string n = Lower(Trim(s.substr(i, j - i)));
        const int b = n == "lefttrigger" ? kLT : n == "righttrigger" ? kRT : int(ButtonFromName(n));
        if (b == SDL_GAMEPAD_BUTTON_INVALID) return false;
        out->push_back(b);
        i = j + 1;
    }
    return true;
}
Codes Sorted(Codes c) {   // Ctrl, Shift, Alt and the system key first, as a combination is named
    const auto rank = [](int x) { return x >= SDL_SCANCODE_LCTRL && x <= SDL_SCANCODE_RGUI ? x - 1000 : x; };
    std::sort(c.begin(), c.end(), [&](int a, int b) { return rank(a) < rank(b); });
    c.erase(std::unique(c.begin(), c.end()), c.end());
    return c;
}
std::string CodesName(bool pad, const Codes& c) {
    std::string s;
    for (int x : c) s += (s.empty() ? "" : " + ") + std::string(pad ? PadButtonName(x) : SDL_GetScancodeName(SDL_Scancode(x)));
    return s;
}

/* [display] photo_key's scancode, 0: none */
int PhotoKey() {
    const std::string t = xsgcfg::Get("display.photo_key");
    return t == "none" ? 0 : int(SDL_GetScancodeFromName(t == "f2" ? "F2" : t == "f3" ? "F3" : t == "f4" ? "F4" : t == "f6" ? "F6" : t == "f7" ? "F7" :
                                                         t == "f8" ? "F8" : t == "p" ? "P" : t == "home" ? "Home" : "Insert"));
}

/* Where each space's bindings are in settings.ini */
const struct { const char* name; bool pad; int space; } kSections[] = {
    {"keyboard", false, 0}, {"keyboard_agws", false, 1}, {"keyboard_actions", false, 2}, {"gamepad", true, 0}, {"gamepad_actions", true, 2},
};

void Parts() {
    for (int d = 0; d < 2; ++d) {
        g_parts[d].clear();
        for (auto& [c, x] : d ? g_pb : g_kb)
            if (c.size() > 1) {   // in one with View, View is the modifier: only it waits for the rest
                const bool view = d && std::count(c.begin(), c.end(), int(SDL_GAMEPAD_BUTTON_BACK));
                for (int k : c)
                    if (!view || k == SDL_GAMEPAD_BUTTON_BACK) g_parts[d].insert(k);
            }
    }
}

/* The defaults, then what settings.ini says. */
void MakeMaps() {
    g_kb.clear();
    g_pb.clear();
    g_def_order[0].clear();
    g_def_order[1].clear();
    for (auto& k : kDefKeys) g_kb[{k.sc}].m[0] = k.mask, g_def_order[0].push_back({k.sc});
    for (auto& k : kDefFight) g_kb[{k.sc}].m[1] = k.act, g_def_order[0].push_back({k.sc});
    const auto act_key = [](int sc, uint32_t act) {
        Does& d = g_kb[{sc}];
        if (!d.m[0]) d.m[2] = act, g_def_order[0].push_back({sc});
    };
    for (auto& k : kDefActKeys) act_key(k.sc, k.act);
    if (const int sc = PhotoKey(); sc > 0) act_key(sc, kPhotoMode);
    DefaultPad();
    DefaultPadActs();
    g_south = SouthConfirms();
    g_def_kb = g_kb;
    g_def_pb = g_pb;
    std::set<Codes> said[2];   // keys and buttons whose actions the file names
    for (auto& s : kSections)
        for (auto [k, v] : xsgcfg::Raw(s.name)) {
            if (s.pad && !s.space && TableKey(k)) continue;
            Codes c;
            const bool second = TakeSecond(&v);
            uint32_t m;
            if (!(s.pad ? PadCodes(k, &c) : KeyCodes(k, &c))) { Log("[%s] unknown key or button \"%s\"", s.name, k.c_str()); continue; }
            if (!ParseTargets(v, &m) || (m && SpaceOf(m) != s.space)) { Log("[%s] %s: unknown button \"%s\"", s.name, k.c_str(), v.c_str()); continue; }
            c = Sorted(c);
            Does& d = (s.pad ? g_pb : g_kb)[c];
            d.m[s.space] = m & ~kFlag[s.space];
            d.second[s.space] = m && second;
            if (s.space == 2) said[s.pad].insert(c);
        }
    for (auto& [c, d] : g_kb)   // a default key of the port's that the player gave to the game
        if (d.m[2] && d.m[0] && !said[0].count(c)) d.m[2] = 0;
    for (auto& [c, d] : g_pb)   // a default View combination that the player gave to the game
        if (c.size() > 1 && d.m[2] && d.m[0] && !said[1].count(c)) d.m[2] = 0;
    std::memset(g_mode, 0, sizeof g_mode);
    for (auto& [k, v] : xsgcfg::Raw("modes")) {
        uint32_t m;
        const std::string how = Lower(Trim(v));
        if (!ParseTargets(k, &m) || !m || m > 0xffff || (m & (m - 1))) { Log("[modes] %s: not one button", k.c_str()); continue; }
        const int b = __builtin_ctz(m);
        if (how == "toggle") g_mode[b] = 1;
        else if (!how.compare(0, 5, "turbo")) g_mode[b] = 2, g_rate[b] = uint8_t(std::clamp(how.size() > 5 ? std::atoi(how.c_str() + 5) : 10, 2, 30));
        else if (how != "normal") Log("[modes] %s: unknown mode \"%s\"", k.c_str(), v.c_str());
    }
    Parts();
}

SDL_Joystick* g_vpad;           // the test link's gamepad of SDL's own (ParseTest "pad")

void Open(SDL_JoystickID id) {
    if (g_pads.count(id) && g_pads[id].gp) return;
    if (g_vpad && !SDL_IsJoystickVirtual(id)) return;   // a test run never takes the machine's own pads
    SDL_Gamepad* gp = SDL_OpenGamepad(id);
    if (!gp) { Log("cannot open gamepad %u: %s", unsigned(id), SDL_GetError()); return; }
    /* A renderer that died left it rumbling: Sony and Xbox pads keep a rumble till told.  SDL sends a stop only to a pad it
       thinks rumbles, so first 1 of 65535 (0 to the motors' bytes), then the stop. */
    SDL_RumbleGamepad(gp, 1, 0, 0);
    SDL_RumbleGamepad(gp, 0, 0, 0);
    g_pads[id] = PadState{};
    g_pads[id].gp = gp;
    char guid[64];
    SDL_GUIDToString(SDL_GetGamepadGUIDForID(id), guid, sizeof guid);
    g_pads[id].guid = guid;
    g_using_pad = true;
    Log("gamepad %u connected: %s (%s)", unsigned(id), SDL_GetGamepadName(gp), guid);
    if (auto r = g_raw.find(id); r != g_raw.end()) {   // it was set up just now: a gamepad from here on
        SDL_CloseJoystick(r->second.j);
        g_raw.erase(r);
    }
    auto free_slot = std::find(g_slots.begin(), g_slots.end(), SDL_JoystickID(0));
    if (free_slot != g_slots.end()) *free_slot = id;
    else g_slots.push_back(id);
    if (SouthConfirms() != g_south) MakeMaps();   // [gamepad] layout = auto, and this one is a Nintendo pad
}

/* Whether a joystick may be a gamepad: not a wheel, a flight stick or a mouse or keyboard that calls itself a joystick.
   Only such a one is offered the setup page by itself; Controls has it for all. */
bool LooksPad(SDL_Joystick* j) {
    const SDL_JoystickType t = SDL_GetJoystickType(j);
    if (t != SDL_JOYSTICK_TYPE_UNKNOWN && t != SDL_JOYSTICK_TYPE_GAMEPAD && t != SDL_JOYSTICK_TYPE_ARCADE_STICK) return false;
    const int b = SDL_GetNumJoystickButtons(j);
    return b >= 6 && b <= 32 && (SDL_GetNumJoystickAxes(j) >= 2 || SDL_GetNumJoystickHats(j) > 0 || b >= 10);
}

/* A joystick that is no gamepad to SDL: kept open for the setup page */
void RawOpen(SDL_JoystickID id) {
    if (g_vpad || SDL_IsGamepad(id) || g_raw.count(id)) return;
    SDL_Joystick* j = SDL_OpenJoystick(id);
    if (!j) return;
    char guid[64];
    SDL_GUIDToString(SDL_GetJoystickGUID(j), guid, sizeof guid);
    RawPad& r = g_raw[id];
    r.j = j, r.pad = LooksPad(j), r.offered = !r.pad || xsgcfg::Raw(kNotAsked).count(guid);
    Log("joystick %u without a gamepad layout: %s (%s), %d buttons, %d axes, %d hats", unsigned(id), SDL_GetJoystickName(j), guid,
        SDL_GetNumJoystickButtons(j), SDL_GetNumJoystickAxes(j), SDL_GetNumJoystickHats(j));
}

/* What a joystick pressed: for the setup page if it listens, else the offer of it for one without a layout */
void Heard(SDL_JoystickID id, const std::string& what) {
    if (id == g_listen) { g_heard.push_back(what); return; }
    auto r = g_raw.find(id);
    if (r != g_raw.end() && !r->second.offered) r->second.offered = true, g_unknown = id;
}
void HeardAxis(SDL_JoystickID id, int axis, int v) {
    if (id != g_listen) return;   // (the offer waits for a button or the hat: an axis may move by itself)
    if (axis < 0 || axis >= int(g_rest.size())) return;
    const int d = v - g_rest[size_t(axis)];
    if (std::abs(d) < 8000) { g_armed[size_t(axis)] = true; return; }
    if (!g_armed[size_t(axis)] || std::abs(d) < 20000) return;
    g_armed[size_t(axis)] = false;
    const bool end = std::abs(g_rest[size_t(axis)]) > 24000;   // a trigger that rests at one end: the whole axis is its way
    char b[16];
    if (!end) std::snprintf(b, sizeof b, "%ca%d", d > 0 ? '+' : '-', axis);
    else std::snprintf(b, sizeof b, g_rest[size_t(axis)] > 0 ? "a%d~" : "a%d", axis);
    g_heard.push_back(b);
}

/* The player's layouts ([gamepad_mappings]) to SDL; it makes gamepads of the joysticks they name */
void LoadLayouts() {
    for (auto& [guid, v] : xsgcfg::Raw(kMaps)) {
        const std::string m = guid + "," + v;
        if (char* o = SDL_GetGamepadMappingForGUID(SDL_StringToGUID(guid.c_str()))) g_orig[guid] = o, SDL_free(o);
        if (SDL_AddGamepadMapping(m.c_str()) < 0) Log("[%s] %s: %s", kMaps, guid.c_str(), SDL_GetError());
    }
}

/* Whether this gamepad plays ([gamepad] device): all of them; the one used last; or the one chosen, while it is there.
   With two players each has his own anyway. */
bool Plays(SDL_JoystickID id) {
    if (g_players > 1 || g_device == "all" || g_device.empty()) return true;
    if (g_device == "last") return !g_pads.count(g_last) || id == g_last;
    for (auto& [i, p] : g_pads)
        if (p.guid == g_device) return i == id;
    return true;
}

/* The player's layouts, then every gamepad and joystick there is; how many gamepads */
int OpenAll() {
    LoadLayouts();
    int n = 0;
    if (SDL_JoystickID* ids = SDL_GetGamepads(&n)) {
        for (int i = 0; i < n; ++i) Open(ids[i]);
        SDL_free(ids);
    }
    int k = 0;
    if (SDL_JoystickID* ids = SDL_GetJoysticks(&k)) {
        for (int i = 0; i < k; ++i) RawOpen(ids[i]);
        SDL_free(ids);
    }
    return n;
}

/* The motors as the game drives them (GpuPad.rumble), on the gamepad in use.  SDL stops a rumble by itself after
   its time, so a held one is given again before that.  Not while the game stands still (it sets the motors with every
   pad read, rumble_beat: a stalled or hung game would leave them running), nor while the window is in the background and
   the pad does not play there. */
void Rumble() {
    static uint32_t last, beat;
    static int age;
    static int64_t beat_t;
    const int64_t now = xsgrate::Ns();
    if (const uint32_t b = __atomic_load_n(&g_pad->rumble_beat, __ATOMIC_RELAXED); b != beat) beat = b, beat_t = now;
    const bool live = now - beat_t < 300'000'000 && !(g_unfocused && !g_background);
    const uint32_t want = g_using_pad && !g_menu_open && live ? __atomic_load_n(&g_pad->rumble, __ATOMIC_RELAXED) : 0;
    if (want == last && (!want || ++age < 6)) return;
    last = want;
    age = 0;
    const auto pct = [](const char* key) { return std::max(0, std::min(100, xsgcfg::GetInt(key))); };
    const int k = pct("gamepad.rumble");   // the large motor jolts, the small one buzzes: each has its own strength too
    const Uint16 low = Uint16((want & 0xff) * 257 * k / 100 * pct("gamepad.rumble_heavy") / 100),
                 high = Uint16(want & 0x100 ? 0x9fff * k / 100 * pct("gamepad.rumble_light") / 100 : 0);
    for (auto& [id, p] : g_pads)
        if (p.gp) {
            const bool on = Plays(id);
            SDL_RumbleGamepad(p.gp, on ? low : 0, on ? high : 0, want && on ? 200 : 0);
        }
}

/* [debug] input_test = FRAME:KIND:NAME[:VALUE]:HOLD,...  pushes synthetic SDL
   events at game vblank FRAME, and the release HOLD vblanks later.
   KIND key (NAME = SDL scancode name, e.g. W, Return), button (SDL gamepad
   button name: south, east, dpup...), axis (leftx, lefty, rightx, righty,
   lefttrigger, righttrigger; VALUE -32768..32767), move (NAME = X/Y, window
   pixels: the pointer goes there), click (the same, and the left button is held
   for HOLD vblanks there; mclick, rclick the middle, the right one), drag / rdrag (from NAME = X/Y with the left / right
   button held, VALUE = DX/DY pixels moved evenly over HOLD vblanks), wheel
   (at NAME = X/Y, VALUE notches, HOLD 0), pad (NAME on, HOLD 0: from then on button and axis entries go to a
   gamepad of SDL's own, a virtual one, which comes in as a real pad does and logs the rumble it is given), devices
   (NAME on, HOLD 0: the machine's gamepads and joysticks, as with a window; only for a run whose /dev/input holds test
   devices alone, .work/tools/pads). */
struct TestEv { uint32_t frame, hold; int kind; int code; int value; float x, y, dx, dy; };
std::vector<TestEv> g_test;
constexpr SDL_JoystickID kTestPad = 0x7e570000;
uint32_t g_vsync;               /* BeginFrame's: the test link's entries count from it */

void ParseTest(const char* s, uint32_t base = 0) {
    std::string all = s;
    size_t i = 0;
    while (i < all.size()) {
        size_t j = all.find(',', i);
        if (j == std::string::npos) j = all.size();
        std::vector<std::string> f;
        std::string e = all.substr(i, j - i);
        for (size_t a = 0;;) {
            size_t b = e.find(':', a);
            f.push_back(Trim(e.substr(a, b == std::string::npos ? std::string::npos : b - a)));
            if (b == std::string::npos) break;
            a = b + 1;
        }
        i = j + 1;
        TestEv t = {};
        bool ok = f.size() >= 4;
        if (ok) {
            t.frame = base + uint32_t(std::strtoul(f[0].c_str(), nullptr, 0));
            t.hold = uint32_t(std::strtoul(f.back().c_str(), nullptr, 0));
            std::string kind = Upper(f[1]);
            if (kind == "KEY") {
                t.kind = 0;
                t.code = SDL_GetScancodeFromName(f[2].c_str());
                ok = t.code != SDL_SCANCODE_UNKNOWN;
            } else if (kind == "BUTTON") {
                t.kind = 1;
                t.code = ButtonFromName(f[2]);
                ok = t.code != SDL_GAMEPAD_BUTTON_INVALID;
            } else if (kind == "AXIS" && f.size() >= 5) {
                t.kind = 2;
                t.code = SDL_GetGamepadAxisFromString(f[2].c_str());
                t.value = std::atoi(f[3].c_str());
                ok = t.code != SDL_GAMEPAD_AXIS_INVALID;
            } else if (kind == "MOVE" || kind == "CLICK" || kind == "MCLICK" || kind == "RCLICK") {   // (middle, right)
                t.kind = kind == "MOVE" ? 3 : 4;
                t.code = kind == "MCLICK" ? SDL_BUTTON_MIDDLE : kind == "RCLICK" ? SDL_BUTTON_RIGHT : SDL_BUTTON_LEFT;
                ok = std::sscanf(f[2].c_str(), "%f/%f", &t.x, &t.y) == 2;
            } else if ((kind == "DRAG" || kind == "RDRAG") && f.size() >= 5) {
                t.kind = 5, t.code = kind == "DRAG" ? SDL_BUTTON_LEFT : SDL_BUTTON_RIGHT;
                ok = std::sscanf(f[2].c_str(), "%f/%f", &t.x, &t.y) == 2 && std::sscanf(f[3].c_str(), "%f/%f", &t.dx, &t.dy) == 2 && t.hold > 0;
            } else if (kind == "PAD") {
                t.kind = 7;
            } else if (kind == "DEVICES") {
                t.kind = 8;
            } else if (kind == "WHEEL" && f.size() >= 5) {
                t.kind = 6, t.value = std::atoi(f[3].c_str());
                ok = std::sscanf(f[2].c_str(), "%f/%f", &t.x, &t.y) == 2;
            } else ok = false;
        }
        if (!ok) { Log("input_test: bad entry \"%s\"", e.c_str()); continue; }
        g_test.push_back(t);
    }
    if (!g_test.empty()) {
        Log("input_test: %zu synthetic events", g_test.size());
        g_pads[kTestPad] = PadState{};  // a virtual gamepad for button/axis entries
    }
}

/* The virtual gamepad: SDL makes it a gamepad of the buttons and axes in SDL_GamepadButton's and SDL_GamepadAxis's order, so that
   an entry's code is its index.  The machine's own pads stay unseen: the hints keep SDL to this one. */
bool VirtualPad() {
    SDL_SetHint(SDL_HINT_JOYSTICK_HIDAPI, "0");
    SDL_SetHint(SDL_HINT_GAMECONTROLLER_IGNORE_DEVICES_EXCEPT, "0x7e57/0x0001");
    if (!SDL_WasInit(SDL_INIT_GAMEPAD) && !SDL_InitSubSystem(SDL_INIT_GAMEPAD)) { Log("test pad: SDL_InitSubSystem: %s", SDL_GetError()); return false; }
    SDL_VirtualJoystickDesc d;
    SDL_INIT_INTERFACE(&d);
    d.type = SDL_JOYSTICK_TYPE_GAMEPAD;
    d.vendor_id = 0x7e57, d.product_id = 0x0001;
    d.nbuttons = SDL_GAMEPAD_BUTTON_TOUCHPAD + 1, d.naxes = SDL_GAMEPAD_AXIS_COUNT;
    d.button_mask = (1u << d.nbuttons) - 1, d.axis_mask = (1u << d.naxes) - 1;
    d.name = "xsg test pad";
    d.Rumble = [](void*, Uint16 low, Uint16 high) {
        Log("test pad rumble: heavy %u light %u", unsigned(low), unsigned(high));
        return true;
    };
    const SDL_JoystickID id = SDL_AttachVirtualJoystick(&d);
    if (id) g_vpad = SDL_OpenJoystick(id);
    if (!g_vpad) { Log("test pad: %s", SDL_GetError()); return false; }
    Log("test pad %u attached", unsigned(id));
    return true;
}

void Push(const TestEv& t, bool down) {
    SDL_Event e;
    SDL_zero(e);
    if (t.kind == 7) {
        if (down && !g_vpad) VirtualPad();
        return;
    }
    if (t.kind == 8) {
        if (down && !g_vpad && !SDL_WasInit(SDL_INIT_GAMEPAD)) {
            if (SDL_InitSubSystem(SDL_INIT_GAMEPAD)) Log("devices: %d gamepad(s)", OpenAll());
            else Log("devices: SDL_InitSubSystem: %s", SDL_GetError());
        }
        return;
    }
    if (g_vpad && (t.kind == 1 || t.kind == 2)) {   // through SDL's gamepad, as a real one's
        if (t.kind == 1) SDL_SetJoystickVirtualButton(g_vpad, t.code, down);
        else SDL_SetJoystickVirtualAxis(g_vpad, t.code, Sint16(down ? t.value : 0));
        return;
    }
    if (t.kind == 6) {
        if (!down) return;
        e.type = SDL_EVENT_MOUSE_WHEEL;
        e.wheel.y = float(t.value), e.wheel.integer_y = t.value;
        e.wheel.mouse_x = t.x, e.wheel.mouse_y = t.y;
    } else if (t.kind == 5) {   // a drag: to its start, the button, then a part of the way each vblank (Drag), and the button up at the end
        if (down) {
            e.type = SDL_EVENT_MOUSE_MOTION;
            e.motion.x = t.x, e.motion.y = t.y;
            if (!SDL_PushEvent(&e)) Log("SDL_PushEvent: %s", SDL_GetError());
            SDL_zero(e);
        }
        e.type = down ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP;
        e.button.button = Uint8(t.code);
        e.button.down = down;
        e.button.clicks = 1;
        e.button.x = t.x + (down ? 0 : t.dx), e.button.y = t.y + (down ? 0 : t.dy);
    } else if (t.kind == 0) {
        e.type = down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
        e.key.scancode = SDL_Scancode(t.code);
        e.key.key = SDL_GetKeyFromScancode(SDL_Scancode(t.code), SDL_KMOD_NONE, false);   // for the menu (ImGui)
        e.key.down = down;
    } else if (t.kind == 1) {
        e.type = down ? SDL_EVENT_GAMEPAD_BUTTON_DOWN : SDL_EVENT_GAMEPAD_BUTTON_UP;
        e.gbutton.which = kTestPad;
        e.gbutton.button = Uint8(t.code);
        e.gbutton.down = down;
    } else if (t.kind >= 3) {   // the mouse: a motion to the place first, as a real pointer arrives before it clicks
        if (down) {
            e.type = SDL_EVENT_MOUSE_MOTION;
            e.motion.x = t.x;
            e.motion.y = t.y;
            if (!SDL_PushEvent(&e)) Log("SDL_PushEvent: %s", SDL_GetError());
        }
        if (t.kind == 3) return;
        SDL_zero(e);
        e.type = down ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP;
        e.button.button = Uint8(t.code);
        e.button.down = down;
        e.button.clicks = 1;
        e.button.x = t.x;
        e.button.y = t.y;
    } else {
        e.type = SDL_EVENT_GAMEPAD_AXIS_MOTION;
        e.gaxis.which = kTestPad;
        e.gaxis.axis = Uint8(t.code);
        e.gaxis.value = Sint16(down ? t.value : 0);
    }
    if (!SDL_PushEvent(&e)) Log("SDL_PushEvent: %s", SDL_GetError());
}

/* A drag's motion in vblank k of its HOLD */
void Drag(const TestEv& t, uint32_t k) {
    SDL_Event e;
    SDL_zero(e);
    const float n = float(t.hold);
    e.type = SDL_EVENT_MOUSE_MOTION;
    e.motion.state = SDL_BUTTON_MASK(t.code);
    e.motion.xrel = t.dx / n, e.motion.yrel = t.dy / n;
    e.motion.x = t.x + t.dx * float(k) / n, e.motion.y = t.y + t.dy * float(k) / n;
    if (!SDL_PushEvent(&e)) Log("SDL_PushEvent: %s", SDL_GetError());
}

/* The presses since the last publish go nowhere: the menu has them */
void Untap() {
    std::memset(g_key_downs, 0, sizeof g_key_downs);
    std::memset(g_mouse_downs, 0, sizeof g_mouse_downs);
    std::memset(g_mouse_do, 0, sizeof g_mouse_do);
    for (auto& [id, p] : g_pads) std::memset(p.downs, 0, sizeof p.downs);
}

/* The sticks as the player set them up: swapped, each axis turned round; order left x, y, right x, y */
void Shape(const int in[4], int out[4]) {
    const int s = g_swap ? 2 : 0;
    const int v[4] = {in[s], in[s + 1], in[2 - s], in[3 - s]};
    for (int i = 0; i < 4; ++i) out[i] = g_invert[i] ? -std::max(v[i], -32767) : v[i];
}
/* An axis for the game, with the stick's sensitivity */
uint8_t AxisByte(int v, int stick) {
    v = std::clamp(v * g_sens[stick] / 100, -32768, 32767);
    int b = (v + 32768) >> 8;
    return uint8_t(b < 0 ? 0 : b > 255 ? 255 : b);
}
/* A stick for the game: at rest inside its dead zone, a circle round the centre; past it as it is, both axes, so that a
   push a little off straight ahead still walks that way (a dead zone per axis would round it to straight). */
void Stick(int x, int y, int stick, uint8_t* bx, uint8_t* by) {
    const int64_t dz = g_deadzone[stick];
    if (int64_t(x) * x + int64_t(y) * y < dz * dz) { *bx = *by = 0x80; return; }
    *bx = AxisByte(x, stick), *by = AxisByte(y, stick);
}
/* rx, ry, lx, ly, as the game has them */
void Sticks(const int ax[SDL_GAMEPAD_AXIS_COUNT], uint8_t st[4]) {
    const int in[4] = {ax[SDL_GAMEPAD_AXIS_LEFTX], ax[SDL_GAMEPAD_AXIS_LEFTY], ax[SDL_GAMEPAD_AXIS_RIGHTX], ax[SDL_GAMEPAD_AXIS_RIGHTY]};
    int v[4];
    Shape(in, v);
    Stick(v[2], v[3], 1, &st[0], &st[1]);
    Stick(v[0], v[1], 0, &st[2], &st[3]);
}
bool Held(const PadState& p, int c) {
    return c < kLT ? p.btn[c] : p.axis[c == kLT ? SDL_GAMEPAD_AXIS_LEFT_TRIGGER : SDL_GAMEPAD_AXIS_RIGHT_TRIGGER] > g_trigger[c - kLT];
}

/* What the pad's block has no room for: the A.G.W.S. Battle's keys, and the second player's gamepad (its buttons m) */
void Second(const PadState* p, uint32_t m, uint32_t doing, const uint8_t taps_do[12], const uint8_t taps2[16]) {
    HudBack* b = g_back;
    if (p) {
        uint8_t st[4];
        Sticks(p->axis, st);
        for (int i = 0; i < 4; ++i) b->stick2[i] = st[i];
    }
    b->buttons2 = p ? m & 0xffff : 0;
    __atomic_store_n(&b->pad2, p ? 1u : 0u, __ATOMIC_RELEASE);
    b->doing = doing;
    for (int i = 0; i < 12; ++i) b->doing_downs[i] = uint8_t(b->doing_downs[i] + taps_do[i]);
    for (int i = 0; i < 16; ++i) b->downs2[i] = uint8_t(b->downs2[i] + taps2[i]);
    b->turned = int32_t(int64_t(g_fight_turn));
    b->look_x = int32_t(int64_t(g_look_x));
    b->look_y = int32_t(int64_t(g_look_y));
    b->look_wheel = int32_t(int64_t(g_look_wheel));
    b->pads = uint32_t(g_pads.size());
}

/* The third-person camera's centring button (freecam.c), as the game's mask; 0: none.  The game has to see it, so photo
   mode leaves a button that has it alone. */
uint32_t CenterMask() {
    if (xsgcfg::Get("game.camera") != "free") return 0;
    const std::string t = xsgcfg::Get("game.camera_center_button");
    return t == "l3" ? L3 : t == "r3" ? R3 : 0;
}
/* A binding's actions that are its to do: photo mode's not on the camera's centring */
uint32_t Live(const Does& d) {
    const uint32_t c = CenterMask();
    return c && (d.m[0] & c) ? d.m[2] & ~kPhotoMode : d.m[2];
}
/* Whether a gamepad binding's action would be done now (menu.cpp PadFrame): then the game does not get the button.
   Fast-forward, the goal, the pause screen, a screenshot, the next profile and the minimap always are; the quick heal while the
   player explores; the large map, photo mode and the inspector while they can open. */
bool Ready(uint32_t act) {
    return (act & (kFastForward | kGoal | kPauseMenu | kScreenshot | kNextProfile | kMinimap)) ||
           (act & kQuickSave && xsgcfg::ModernUi()) ||
           (act & kQuickHeal && pcui::Exploring() && xsgcfg::ModernUi() && xsgcfg::Get("game.quick_heal") != "off") ||
           (act & kLargeMap && xsgui::MapReady()) || (act & kPhotoMode && xsgui::PhotoReady()) ||
           (act & kInspector && xsgui::InspectReady());
}
#endif

}  // namespace

#ifdef XSG_GPU_SDL
void SetFight(bool on) {
    if (on != g_fight) g_fight_mouse = 0;
    g_fight = on;
}
void FightMouse(int button, bool down) {
    const uint32_t a = button == SDL_BUTTON_LEFT ? HUD_DO_LEFT : button == SDL_BUTTON_RIGHT ? HUD_DO_RIGHT : button == SDL_BUTTON_MIDDLE ? HUD_DO_BOTH : 0;
    if (down && a && !(g_fight_mouse & a)) ++g_mouse_do[__builtin_ctz(a)];
    g_fight_mouse = down ? g_fight_mouse | a : g_fight_mouse & ~a;
    if (down) g_fight_by_mouse = true;
}
void TestKey(const char* name, bool down) {
    if (const SDL_Scancode sc = SDL_GetScancodeFromName(name); sc != SDL_SCANCODE_UNKNOWN) {
        if (down && !g_keys[sc]) ++g_key_downs[sc];
        g_keys[sc] = down;
    }
}
void SetLook(bool on, bool mouse) {
    if (mouse != g_look) g_look_mouse = 0;
    g_look = mouse;
    g_look_keys = on;
}
void LookMouse(int button, bool down) {     // what is ahead, shoot, menu, and the shoulders as anywhere (mouse.cpp EndFrame)
    const uint32_t a = button == SDL_BUTTON_LEFT ? CIR : button == SDL_BUTTON_RIGHT ? SQU : button == SDL_BUTTON_MIDDLE ? TRI
                     : button == SDL_BUTTON_X1 ? L1 : button == SDL_BUTTON_X2 ? R1 : 0;
    if (down && a && !(g_look_mouse & a)) ++g_mouse_downs[__builtin_ctz(a)];
    g_look_mouse = down ? g_look_mouse | a : g_look_mouse & ~a;
}
void Look(float dx, float dy, float wheel) {
    g_look_x += double(dx) * 2.1;
    g_look_y += double(dy) * 2.1;
    g_look_wheel += double(wheel);
}
void FightTurn(float dx) {
    g_fight_turn += double(dx) * 2.1 * xsgcfg::GetInt("mouse.turn_speed") / 100;
    if (std::fabs(dx) > 1.5f) g_fight_by_mouse = true;
}
#else
void SetFight(bool on) { g_fight = on; }
void FightMouse(int, bool) {}
void FightTurn(float) {}
void SetLook(bool, bool mouse) { g_look = mouse; }
void Look(float, float, float) {}
void LookMouse(int, bool) {}
void TestKey(const char*, bool) {}
#endif
bool Fighting() { return g_fight; }
bool Looking() { return g_look; }
void LookSums(double* x, double* y) {
#ifdef XSG_GPU_SDL
    *x = g_look_x, *y = g_look_y;
#else
    *x = *y = 0;
#endif
}
uint32_t Given(uint8_t stick[4]) {
    for (int i = 0; i < 4; ++i) stick[i] = g_pad ? g_pad->stick[i] : 0x80;
    return g_pad ? g_pad->buttons : 0;
}
bool FightByMouse() { return g_fight_by_mouse && xsgcfg::GetBool("mouse.enabled"); }
uint32_t FightPad(uint32_t mask) {   // hud_agws.c doing()
    switch (mask & ~kFight) {
    case HUD_DO_LEFT: return L2;
    case HUD_DO_RIGHT: return R2;
    case HUD_DO_BOTH: return R1;
    case HUD_DO_BOOST: return L1;
    case HUD_DO_JUMP: return CIR;
    case HUD_DO_BRAKE: return CRO;
    case HUD_DO_THROW: return TRI;
    default: return 0;
    }
}
void SetPlayers(int n) {
#ifdef XSG_GPU_SDL   // the places of pads that went are given up when the game changes its number of players
    if (n != g_players) g_slots.erase(std::remove(g_slots.begin(), g_slots.end(), SDL_JoystickID(0)), g_slots.end());
#endif
    g_players = n;
}

#ifdef XSG_GPU_SDL
namespace {
template <class F> bool All(const Codes& c, F held) {
    for (int x : c)
        if (!held(x)) return false;
    return true;
}
/* The gamepad settings that are not bindings */
void ReadSettings() {
    g_deadzone[0] = xsgcfg::GetInt("gamepad.deadzone"), g_deadzone[1] = xsgcfg::GetInt("gamepad.deadzone_right");
    g_sens[0] = xsgcfg::GetInt("gamepad.sensitivity_left"), g_sens[1] = xsgcfg::GetInt("gamepad.sensitivity_right");
    g_trigger[0] = xsgcfg::GetInt("gamepad.trigger_threshold"), g_trigger[1] = xsgcfg::GetInt("gamepad.trigger_threshold_right");
    g_invert[0] = xsgcfg::GetBool("gamepad.invert_lx"), g_invert[1] = xsgcfg::GetBool("gamepad.invert_ly");
    g_invert[2] = xsgcfg::GetBool("gamepad.invert_rx"), g_invert[3] = xsgcfg::GetBool("gamepad.invert_ry");
    g_swap = xsgcfg::GetBool("gamepad.swap_sticks");
    g_device = xsgcfg::Get("gamepad.device");
    // SDL keeps a gamepad's input from a window in the background unless asked; [game] unfocused = run or mute plays on
    g_background = xsgcfg::GetBool("gamepad.background");
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, g_background ? "1" : "0");
}
}  // namespace

uint32_t KeyActs(int sc) {
    const Codes* best = nullptr;     // the longest combination this key completes, which has it all to itself
    for (auto& [c, d] : g_kb)
        if (c.size() > 1 && (!best || c.size() > best->size()) && std::count(c.begin(), c.end(), sc) &&
            All(c, [](int x) { return g_phys[x]; }))
            best = &c;
    if (best) return Live(g_kb[*best]);
    auto it = g_kb.find({sc});
    return it == g_kb.end() ? 0 : Live(it->second);
}
bool KeyHas(int sc, uint32_t act) {
    for (auto& [c, d] : g_kb)
        if ((d.m[2] & act) && std::count(c.begin(), c.end(), sc)) return true;
    return false;
}
uint32_t PadActs(uint32_t b, uint32_t hit, uint32_t* held) {
    const auto bit = [](int c) { return c == kLT ? 1u << 30 : c == kRT ? 1u << 31 : 1u << c; };
    uint32_t eaten = 0, press = 0, hold = 0;
    for (auto& [c, d] : g_pb)
        if (c.size() > 1 && All(c, [&](int x) { return (b & bit(x)) != 0; })) {
            bool now = false;
            for (int x : c) eaten |= bit(x), now = now || (hit & bit(x));
            hold |= Live(d);
            if (now) press |= Live(d);
        }
    for (auto& [c, d] : g_pb)
        if (c.size() == 1 && !(eaten & bit(c[0]))) {
            if (b & bit(c[0])) hold |= Live(d);
            if (hit & bit(c[0])) press |= Live(d);
        }
    *held = hold;
    return press;
}
bool ViewShortcuts() {
    for (const auto& [b, act] : kViewShortcuts) {
        const auto it = g_pb.find(Codes{SDL_GAMEPAD_BUTTON_BACK, b});
        if (it == g_pb.end() || it->second.m[2] != act || it->second.m[0]) return false;
    }
    return true;
}
bool PadCombined(int b) { return g_parts[1].count(b) > 0; }
bool PadHas(int b) {
    bool pads = false;
    for (auto& [id, p] : g_pads)
        if (p.gp && Plays(id) && (pads = true) && (b >= kLT || SDL_GamepadHasButton(p.gp, SDL_GamepadButton(b)))) return true;
    return !pads;
}
int ActPad(uint32_t act) {
    int any = -1;
    bool pads = false;
    for (const auto& c : Sources(kAct | act, true)) {
        if (c.size() != 1) continue;
        if (any < 0) any = c[0];
        for (auto& [id, p] : g_pads)   // one this controller has: a Touchpad is no use on an Xbox controller
            if (p.gp && Plays(id) && (pads = true) && (c[0] >= kLT || SDL_GamepadHasButton(p.gp, SDL_GamepadButton(c[0])))) return c[0];
    }
    return pads ? -1 : any;
}
#endif

void Init(GpuPad* pad, HudBack* back, bool sdl) {
    g_pad = pad;
    g_back = back;
    std::memset((void*)pad, 0, sizeof *pad);
    std::memset((void*)back, 0, sizeof *back);
#ifdef XSG_GPU_SDL
    g_sdl = sdl;
    ReadSettings();
    MakeMaps();   // also without SDL events: the menu shows and edits the bindings
    if (!sdl) return;
    if (const char* t = xsgcfg::CStr("debug.input_test"); t && *t) ParseTest(t);
    const int n = SDL_WasInit(SDL_INIT_GAMEPAD) ? OpenAll() : 0;
    Log("ready: keyboard (%zu bindings), %d gamepad(s), hotplug on", g_kb.size(), n);
#else
    (void)sdl;
#endif
}

#ifdef XSG_GPU_SDL
bool Event(const SDL_Event& e) {
    if (!g_sdl) return false;
    switch (e.type) {
    case SDL_EVENT_KEY_DOWN:
    case SDL_EVENT_KEY_UP:
        if (e.key.repeat) return true;   // (a key held through a menu, whose g_keys were cleared, stays up until pressed again)
        if (e.key.scancode < SDL_SCANCODE_COUNT) {
            const int sc = e.key.scancode;
            if (e.type == SDL_EVENT_KEY_DOWN && !g_keys[sc]) ++g_key_downs[sc], g_key_t[sc] = xsgrate::Ns();
            g_keys[sc] = e.type == SDL_EVENT_KEY_DOWN;
            if (!g_keys[sc]) g_key_eat[sc] = false;
        }
        if (g_fight && e.type == SDL_EVENT_KEY_DOWN)   // a key for what the mouse does as well
            if (auto f = g_kb.find({int(e.key.scancode)}); f != g_kb.end() &&
                f->second.m[1] & (HUD_DO_LEFT | HUD_DO_RIGHT | HUD_DO_BOTH | HUD_DO_TURN_LEFT | HUD_DO_TURN_RIGHT)) g_fight_by_mouse = false;
        return true;
    case SDL_EVENT_WINDOW_FOCUS_LOST:
        std::memset(g_keys, 0, sizeof g_keys);  // no stuck keys after alt-tab
        std::memset(g_key_eat, 0, sizeof g_key_eat);
        g_unfocused = true;
        return false;
    case SDL_EVENT_WINDOW_FOCUS_GAINED: g_unfocused = false; return false;
    case SDL_EVENT_GAMEPAD_ADDED: Open(e.gdevice.which); return true;
    case SDL_EVENT_GAMEPAD_REMOVED: {
        const SDL_JoystickID id = e.gdevice.which;
        auto it = g_pads.find(id);
        if (it != g_pads.end()) {
            Log("gamepad %u disconnected", unsigned(id));
            if (it->second.gp) {
                // the one played with went: the menu pauses the game (TakeLost); with two players either one
                if (g_using_pad && (g_players > 1 || id == g_last)) {
                    const char* n = SDL_GetGamepadName(it->second.gp);
                    g_lost = n ? n : "", g_lost_now = true;
                }
                SDL_CloseGamepad(it->second.gp);
            }
            g_pads.erase(it);
            std::replace(g_slots.begin(), g_slots.end(), id, SDL_JoystickID(0));
            if (g_last == id) g_last = 0;
        }
        if (g_listen == id) g_listen = 0;
        return true;
    }
    // joysticks that are no gamepad (RawOpen), and what any joystick does, for the setup page (ListenTo)
    case SDL_EVENT_JOYSTICK_ADDED: RawOpen(e.jdevice.which); return true;
    case SDL_EVENT_JOYSTICK_REMOVED:
        if (auto r = g_raw.find(e.jdevice.which); r != g_raw.end()) {
            SDL_CloseJoystick(r->second.j);
            g_raw.erase(r);
        }
        if (g_listen == e.jdevice.which) g_listen = 0;
        if (g_unknown == e.jdevice.which) g_unknown = 0;
        return true;
    case SDL_EVENT_JOYSTICK_BUTTON_DOWN: {
        char b[16];
        std::snprintf(b, sizeof b, "b%d", int(e.jbutton.button));
        Heard(e.jbutton.which, b);
        return true;
    }
    case SDL_EVENT_JOYSTICK_HAT_MOTION:
        if (const int v = e.jhat.value; v == 1 || v == 2 || v == 4 || v == 8) {
            char b[16];
            std::snprintf(b, sizeof b, "h%d.%d", int(e.jhat.hat), v);
            Heard(e.jhat.which, b);
        }
        return true;
    case SDL_EVENT_JOYSTICK_AXIS_MOTION: HeardAxis(e.jaxis.which, e.jaxis.axis, e.jaxis.value); return true;
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
    case SDL_EVENT_GAMEPAD_BUTTON_UP: {
        auto it = g_pads.find(e.gbutton.which);
        if (it != g_pads.end() && e.gbutton.button < SDL_GAMEPAD_BUTTON_COUNT) {
            PadState& p = it->second;
            if (e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN && !p.btn[e.gbutton.button]) {
                ++p.downs[e.gbutton.button];
                p.t[e.gbutton.button] = xsgrate::Ns();
                if (e.gbutton.button < 30) p.menu_taps |= 1u << e.gbutton.button;
                g_last = e.gbutton.which;
            }
            p.btn[e.gbutton.button] = e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN;
        }
        g_using_pad = true;
        return true;
    }
    case SDL_EVENT_GAMEPAD_AXIS_MOTION: {
        auto it = g_pads.find(e.gaxis.which);
        if (it != g_pads.end() && e.gaxis.axis < SDL_GAMEPAD_AXIS_COUNT) {
            PadState& p = it->second;
            const int t = e.gaxis.axis == SDL_GAMEPAD_AXIS_LEFT_TRIGGER ? 0 : e.gaxis.axis == SDL_GAMEPAD_AXIS_RIGHT_TRIGGER ? 1 : -1;
            if (t >= 0 && p.axis[e.gaxis.axis] <= g_trigger[t] && e.gaxis.value > g_trigger[t]) {   // a trigger pulled is a press too
                ++p.downs[kLT + t];
                p.t[kLT + t] = xsgrate::Ns();
                p.menu_taps |= 1u << (30 + t);
            }
            p.axis[e.gaxis.axis] = e.gaxis.value;
        }
        if (std::abs(int(e.gaxis.value)) > 16000) g_using_pad = true, g_last = e.gaxis.which;   // not a stick that rests off its centre
        return true;
    }
    default: return false;
    }
}

void KeyboardUsed() { g_using_pad = false; }
bool UsingPad() { return g_using_pad && !g_pads.empty(); }

int Layout() {
    const std::string l = xsgcfg::Get("gamepad.layout");
    if (l == "xbox") return kXbox;
    if (l == "playstation") return kPlayStation;
    if (l == "nintendo") return kNintendo;
    for (auto& [id, p] : g_pads) {
        if (!p.gp || !Plays(id)) continue;
        switch (SDL_GetGamepadType(p.gp)) {
        case SDL_GAMEPAD_TYPE_PS3:
        case SDL_GAMEPAD_TYPE_PS4:
        case SDL_GAMEPAD_TYPE_PS5: return kPlayStation;
        case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_PRO:
        case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_LEFT:
        case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_RIGHT:
        case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_PAIR: return kNintendo;
        default: return kXbox;
        }
    }
    return kXbox;
}
/* The pad played with is a DualSense: its Back is Create, the DualShock 4's Share */
bool DualSense() {
    for (auto& [id, p] : g_pads)
        if (p.gp && Plays(id)) return SDL_GetGamepadType(p.gp) == SDL_GAMEPAD_TYPE_PS5;
    return false;
}

void Watch(const SDL_Event& e) {
    if (e.type == SDL_EVENT_WINDOW_FOCUS_LOST) std::memset(g_phys, 0, sizeof g_phys);
    if ((e.type == SDL_EVENT_KEY_DOWN || e.type == SDL_EVENT_KEY_UP) && e.key.scancode < SDL_SCANCODE_COUNT) g_phys[e.key.scancode] = e.key.down;
}

void SettingsChanged() {
    ReadSettings();
    if (SouthConfirms() != g_south) MakeMaps();
}
void Reload() {
    ReadSettings();
    MakeMaps();
}
#else
void KeyboardUsed() {}
bool UsingPad() { return false; }
int Layout() { return kXbox; }
bool DualSense() { return false; }
void SettingsChanged() {}
void Reload() {}
#endif

void BeginFrame(uint32_t frame) {
#ifdef XSG_GPU_SDL
    g_vsync = frame;
    if (!g_sdl) return;
    for (auto& t : g_test) {
        if (frame == t.frame) Push(t, true);
        if (t.kind == 5 && frame > t.frame && frame <= t.frame + t.hold) Drag(t, frame - t.frame);
        if (frame == t.frame + t.hold) Push(t, false);
    }
#else
    (void)frame;
#endif
}

void TestInput(const char* spec) {
#ifdef XSG_GPU_SDL
    // headless: SDL's events begin with the first entry (as a window's would)
    if (!SDL_WasInit(SDL_INIT_EVENTS) && !SDL_Init(SDL_INIT_EVENTS)) { Log("SDL_Init: %s", SDL_GetError()); return; }
    g_sdl = true;
    ParseTest(spec, g_vsync + 1);
#else
    (void)spec;
#endif
}

namespace {
/* Steered's: the stick (LX, LY) and the d-pad as the game is given them */
std::atomic<int64_t> g_steered{0};
void Steer(const uint8_t* st, uint32_t buttons) {
    static float was_x, was_y;
    static uint32_t was_pad;
    const float x = st[2] - 128.0f, y = st[3] - 128.0f, n = std::hypot(x, y), was = std::hypot(was_x, was_y);
    const uint32_t pad = buttons & (UP | RIGHT | DOWN | LEFT);
    // (the stick is 0x80 inside the dead zone: a thumb that rests on it changes nothing; 25 degrees, a third of the way)
    const bool changed = pad != was_pad || (n > 0) != (was > 0) ||
                         (n > 0 && (x * was_x + y * was_y < 0.906f * n * was || std::fabs(n - was) > 0.33f * std::max(n, was)));
    if (!changed) return;
    was_x = x, was_y = y, was_pad = pad;
    g_steered.store(xsgrate::Ns(), std::memory_order_relaxed);
}
#ifdef XSG_GPU_SDL
/* [modes]: a button held by one press and let go by the next (toggle), or pressed again and again while held (turbo) */
uint32_t g_latch;            // toggles that are on
void Modes(uint32_t* m, uint8_t taps[16], int64_t now) {
    static uint32_t was_raw, was_out;
    static int64_t since[16];
    uint32_t out = 0, raw = *m & 0xffff, moded = 0;
    for (int b = 0; b < 16; ++b) {
        const uint32_t bit = 1u << b;
        if (!g_mode[b]) continue;
        moded |= bit;
        if (g_mode[b] == 1) {
            if (taps[b] & 1) g_latch ^= bit;
            out |= g_latch & bit;
        } else if (raw & bit) {
            if (taps[b] || !(was_raw & bit)) since[b] = now;
            if ((now - since[b]) * 2 * g_rate[b] / 1'000'000'000 % 2 == 0) out |= bit;
        } else if (taps[b]) out |= bit;   // a tap shorter than a publish: one press
        taps[b] = out & ~was_out & bit ? 1 : 0;
    }
    g_latch &= moded;
    was_raw = raw, was_out = out;
    *m = (*m & ~moded) | out;
}
#endif
}  // namespace
int64_t Steered() { return g_steered.load(std::memory_order_relaxed); }

void Publish() {
    if (!g_pad) return;
#ifdef XSG_GPU_SDL
    if (!g_sdl) return;  // never active: the game keeps a neutral pad
    Rumble();
    if (g_menu_open) {   // the in-game menu has the input: a neutral pad
        Untap();
        g_back->doing = g_back->buttons2 = 0;
        GpuPad* p = g_pad;
        const uint32_t s = p->seq;
        __atomic_store_n(&p->seq, s + 1, __ATOMIC_RELAXED);
        __atomic_thread_fence(__ATOMIC_RELEASE);
        p->buttons = 0;
        for (int i = 0; i < 4; ++i) p->stick[i] = 0x80;
        for (int i = 0; i < 12; ++i) p->press[i] = 0;
        p->updates = p->updates + 1;
        p->active = 1;
        __atomic_store_n(&p->seq, s + 2, __ATOMIC_RELEASE);
        return;
    }
    uint32_t m = g_look_mouse, doing = g_fight ? g_fight_mouse : 0;
    // the presses since the last publish, per bit: the pad's (SCE_PAD), the fight's (HUD_DO_*), the second player's
    uint8_t taps[16], taps_do[12] = {}, taps2[16] = {};
    std::memcpy(taps, g_mouse_downs, sizeof taps);
    if (g_fight) std::memcpy(taps_do, g_mouse_do, sizeof taps_do);
    std::memset(g_mouse_downs, 0, sizeof g_mouse_downs);
    std::memset(g_mouse_do, 0, sizeof g_mouse_do);
    auto tap = [](uint8_t* t, uint32_t bits, int n) {
        for (int b = 0; b < 16 && n; ++b)
            if (bits >> b & 1) t[b] = uint8_t(t[b] + n);
    };
    const int64_t now = xsgrate::Ns();
    const auto arrow = [](int s) { return s >= SDL_SCANCODE_RIGHT && s <= SDL_SCANCODE_UP; };
    // a key's or a combination's part: the fight's, or of the game's only those that walk and pause, in a fight
    const auto key = [&](const Does& d, bool held, int n) {
        if (g_fight && d.m[1]) {
            if (held) doing |= d.m[1];
            tap(taps_do, d.m[1], n);
            return;
        }
        const uint32_t k = g_fight ? d.m[0] & (0x00ff0000u | UP | DOWN | LEFT | RIGHT | STA | SEL) : d.m[0];
        if (held) m |= k;
        tap(taps, k, n);
    };
    for (auto& [c, d] : g_kb) {   // combinations first: one that is held has its keys until they are let go
        if (c.size() < 2) continue;
        const bool on = All(c, [](int x) { return g_keys[x]; });
        bool& was = g_key_on[c];
        if (on) for (int x : c) g_key_eat[x] = true;
        key(d, on, on && !was);
        was = on;
    }
    for (int s = SDL_SCANCODE_RIGHT; g_look_keys && s <= SDL_SCANCODE_UP; ++s)
        if (g_keys[s] && !g_key_eat[s]) m |= s == SDL_SCANCODE_RIGHT ? RS_RIGHT : s == SDL_SCANCODE_LEFT ? RS_LEFT : s == SDL_SCANCODE_DOWN ? RS_DOWN : RS_UP;
    const auto waits = [&](bool held, int64_t t, int part, int c) { return held && g_parts[part].count(c) && now - t < kGrace; };
    for (auto& [c, d] : g_kb) {
        const int s = c[0];
        if (c.size() != 1 || (!g_keys[s] && !g_key_downs[s]) || g_key_eat[s] || waits(g_keys[s], g_key_t[s], 0, s)) continue;
        if (g_look_keys && arrow(s) && !(g_fight && d.m[1])) continue;
        key(d, g_keys[s], g_key_downs[s]);
    }
    for (int s = 0; s < SDL_SCANCODE_COUNT; ++s)   // (a key waiting for its combination keeps its presses)
        if (!waits(g_keys[s], g_key_t[s], 0, s) || g_key_eat[s]) g_key_downs[s] = 0;
    int ax[SDL_GAMEPAD_AXIS_COUNT] = {};
    uint32_t m2 = 0;
    // the second player's: the one connected last (alone, the only one); it keeps its place while the first one's is away
    const PadState* second = nullptr;
    if (g_players > 1 && !g_slots.empty())
        if (auto it = g_pads.find(g_slots.back()); it != g_pads.end()) second = &it->second;
    bool lt_l2 = false, rt_r2 = false;   // the triggers press L2 and R2: they give their pressure too
    if (auto it = g_pb.find({kLT}); it != g_pb.end()) lt_l2 = it->second.m[0] == L2;
    if (auto it = g_pb.find({kRT}); it != g_pb.end()) rt_r2 = it->second.m[0] == R2;
    for (auto& [id, p] : g_pads) {
        const bool first = &p != second;
        if (first && !Plays(id)) { std::memset(p.downs, 0, sizeof p.downs); continue; }
        uint8_t* t = first ? taps : taps2;
        uint32_t& to = first ? m : m2;
        for (int b = 0; b < kRT + 1; ++b) {   // let go of, or pressed again
            if (p.stale[b] && (p.downs[b] || !Held(p, b))) p.stale[b] = false;
            if (p.eat[b] && !Held(p, b)) p.eat[b] = false;
        }
        for (auto& [c, d] : g_pb) {
            if (c.size() < 2) continue;
            const bool on = All(c, [&](int x) { return Held(p, x) && !(first && p.stale[x]); });
            bool& was = p.on[c];
            if (on) for (int x : c) p.eat[x] = true;
            if (!first || !Ready(Live(d))) {
                if (on) to |= d.m[0];
                tap(t, d.m[0], on && !was);
            }
            was = on;
        }
        for (auto& [c, d] : g_pb) {
            const int b = c[0];
            if (c.size() != 1 || p.eat[b] || (first && waits(Held(p, b), p.t[b], 1, b))) continue;
            if (first && Ready(Live(d))) continue;   // the port's, as long as it can do it (menu.cpp)
            if (Held(p, b) && !(first && p.stale[b])) to |= d.m[0];
            tap(t, d.m[0], p.downs[b]);
        }
        for (int b = 0; b < kRT + 1; ++b)
            if (!first || !waits(Held(p, b), p.t[b], 1, b) || p.eat[b]) p.downs[b] = 0;
        if (!first) continue;
        for (int a = 0; a < SDL_GAMEPAD_AXIS_COUNT; ++a)
            if (std::abs(p.axis[a]) > std::abs(ax[a]) && !(a == SDL_GAMEPAD_AXIS_LEFT_TRIGGER && p.stale[kLT]) &&
                !(a == SDL_GAMEPAD_AXIS_RIGHT_TRIGGER && p.stale[kRT])) ax[a] = p.axis[a];
    }
    Second(second, m2, doing, taps_do, taps2);
    Modes(&m, taps, now);
    uint8_t st[4];
    Sticks(ax, st);
    // Keyboard stick targets push the stick to its edge.
    if (m & LS_LEFT) st[2] = 0x00;
    if (m & LS_RIGHT) st[2] = 0xff;
    if (m & LS_UP) st[3] = 0x00;
    if (m & LS_DOWN) st[3] = 0xff;
    if (m & RS_LEFT) st[0] = 0x00;
    if (m & RS_RIGHT) st[0] = 0xff;
    if (m & RS_UP) st[1] = 0x00;
    if (m & RS_DOWN) st[1] = 0xff;
    const uint32_t buttons = m & 0xffff;
    uint8_t pr[12];
    for (int i = 0; i < 12; ++i) pr[i] = (buttons & kPressBit[i]) ? 0xff : 0;
    // Analog triggers give real L2/R2 pressure when mapped to them.
    auto trig = [](int v) { return uint8_t(v <= 0 ? 0 : v >= 32767 ? 255 : v >> 7); };
    if (lt_l2 && buttons & L2 && ax[SDL_GAMEPAD_AXIS_LEFT_TRIGGER] > g_trigger[0]) pr[10] = trig(ax[SDL_GAMEPAD_AXIS_LEFT_TRIGGER]);
    if (rt_r2 && buttons & R2 && ax[SDL_GAMEPAD_AXIS_RIGHT_TRIGGER] > g_trigger[1]) pr[11] = trig(ax[SDL_GAMEPAD_AXIS_RIGHT_TRIGGER]);
    uint32_t gamepads = 0;
    for (auto& [id, p] : g_pads) gamepads += p.gp != nullptr;

    GpuPad* p = g_pad;
    const uint32_t s = p->seq;
    __atomic_store_n(&p->seq, s + 1, __ATOMIC_RELAXED);
    __atomic_thread_fence(__ATOMIC_RELEASE);
    Steer(st, buttons);
    p->buttons = buttons;
    for (int i = 0; i < 4; ++i) p->stick[i] = st[i];
    for (int i = 0; i < 12; ++i) p->press[i] = pr[i];
    for (int i = 0; i < 16; ++i) p->downs[i] = uint8_t(p->downs[i] + taps[i]);
    p->gamepads = gamepads;
    p->updates = p->updates + 1;
    p->active = 1;
    __atomic_store_n(&p->seq, s + 2, __ATOMIC_RELEASE);
#endif
}

/* ---------------------------------------------------------------- in-game menu */
void SetMenuOpen(bool open) {
#ifdef XSG_GPU_SDL
    // a button that closed a menu is not a press for the game, until it is let go; one pressed after the close is
    // (holding back every button until all were up lost a START pressed at once after closing the camp menu)
    if (g_menu_open && !open)
        for (auto& [id, p] : g_pads) {
            for (int b = 0; b < SDL_GAMEPAD_BUTTON_COUNT; ++b) p.stale[b] = p.btn[b];
            p.stale[kLT] = Held(p, kLT);
            p.stale[kRT] = Held(p, kRT);
        }
#endif
    g_menu_open = open;
#ifdef XSG_GPU_SDL
    std::memset(g_keys, 0, sizeof g_keys);   // no key held across the menu
    std::memset(g_key_eat, 0, sizeof g_key_eat);
    if (open) g_latch = 0;                   // nor a toggle
    Untap();
#endif
}

uint32_t TargetMask(const char* name) {
    uint32_t m = 0;
    return ParseTargets(name, &m) ? m : 0;
}

std::string TargetNames(uint32_t m) {
    if (!m) return "NONE";
    std::string r;
    const uint32_t space = m & (kFight | kAct);     // the fight's and the port's have the bits of the pad's buttons
    for (auto& k : kTargets) {
        if (!k.mask || (k.mask & (kFight | kAct)) != space || !std::strcmp(k.name, "X") || !std::strcmp(k.name, "O")) continue;
        const uint32_t bits = k.mask & ~(kFight | kAct);
        if ((m & bits) == bits) { r += r.empty() ? "" : "+"; r += k.name; m &= ~bits; }
    }
    return r;
}

#ifdef XSG_GPU_SDL
bool MenuPad(uint32_t* buttons, int* lx, int* ly) {
    uint32_t b = 0;
    int x = 0, y = 0;
    bool any = false;
    for (auto& [id, p] : g_pads) {
        any = any || p.gp != nullptr || id == kTestPad;
        if (!Plays(id)) { p.menu_taps = 0; continue; }
        for (int i = 0; i < SDL_GAMEPAD_BUTTON_COUNT && i < 32; ++i)
            if (p.btn[i]) b |= 1u << i;
        if (Held(p, kLT)) b |= 1u << 30;
        if (Held(p, kRT)) b |= 1u << 31;
        b |= p.menu_taps;      // a tap that came and went since the last frame: down for this one, up the next
        p.menu_taps = 0;
        if (std::abs(p.axis[SDL_GAMEPAD_AXIS_LEFTX]) > std::abs(x)) x = p.axis[SDL_GAMEPAD_AXIS_LEFTX];
        if (std::abs(p.axis[SDL_GAMEPAD_AXIS_LEFTY]) > std::abs(y)) y = p.axis[SDL_GAMEPAD_AXIS_LEFTY];
    }
    *buttons = b;
    *lx = x;
    *ly = y;
    return any;
}

void PadAxes(int axes[6]) {
    static const SDL_GamepadAxis kAxes[6] = {SDL_GAMEPAD_AXIS_LEFTX, SDL_GAMEPAD_AXIS_LEFTY, SDL_GAMEPAD_AXIS_RIGHTX, SDL_GAMEPAD_AXIS_RIGHTY,
                                             SDL_GAMEPAD_AXIS_LEFT_TRIGGER, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER};
    for (int k = 0; k < 6; ++k) axes[k] = 0;
    for (auto& [id, p] : g_pads)
        for (int k = 0; k < 6; ++k)
            if (std::abs(p.axis[kAxes[k]]) > std::abs(axes[k])) axes[k] = p.axis[kAxes[k]];
}

std::vector<std::pair<int, uint32_t>> KeyBinds(bool fight) {
    std::vector<std::pair<int, uint32_t>> v;
    for (auto& [c, d] : g_kb)
        if (c.size() == 1 && d.m[fight ? 1 : 0]) v.push_back({c[0], fight ? kFight | d.m[1] : d.m[0]});
    return v;
}
std::vector<std::pair<int, uint32_t>> PadBinds() {
    std::vector<std::pair<int, uint32_t>> v;
    for (auto& [c, d] : g_pb)
        if (c.size() == 1) v.push_back({c[0], d.m[0]});
    return v;
}
const char* PadButtonName(int b) {
    if (b == kLT) return "lefttrigger";
    if (b == kRT) return "righttrigger";
    static const char* kPos[] = {"south", "east", "west", "north"};
    if (b >= 0 && b < 4) return kPos[b];
    const char* n = SDL_GetGamepadStringForButton(SDL_GamepadButton(b));
    return n ? n : "?";
}

int PromptOfPadButton(int b) {
    switch (b) {
    case SDL_GAMEPAD_BUTTON_SOUTH: return xsgui::kSouth;
    case SDL_GAMEPAD_BUTTON_EAST: return xsgui::kEast;
    case SDL_GAMEPAD_BUTTON_WEST: return xsgui::kWest;
    case SDL_GAMEPAD_BUTTON_NORTH: return xsgui::kNorth;
    case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER: return xsgui::kLB;
    case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER: return xsgui::kRB;
    case SDL_GAMEPAD_BUTTON_BACK: return xsgui::kBack;
    case SDL_GAMEPAD_BUTTON_START: return xsgui::kStart;
    case kLT: return xsgui::kLT;
    case kRT: return xsgui::kRT;
    case SDL_GAMEPAD_BUTTON_LEFT_STICK: return xsgui::kPressL;
    case SDL_GAMEPAD_BUTTON_RIGHT_STICK: return xsgui::kPressR;
    case SDL_GAMEPAD_BUTTON_DPAD_UP: return xsgui::kPadUp;
    case SDL_GAMEPAD_BUTTON_DPAD_DOWN: return xsgui::kPadDown;
    case SDL_GAMEPAD_BUTTON_DPAD_LEFT: return xsgui::kPadLeft;
    case SDL_GAMEPAD_BUTTON_DPAD_RIGHT: return xsgui::kPadRight;
    default: return -1;
    }
}
std::string KeyLabel(int scancode) {
    static const struct { SDL_Scancode sc; const char* s; } kShort[] = {
#ifdef __APPLE__   // what a Mac's keys say
        {SDL_SCANCODE_RETURN, "Return"}, {SDL_SCANCODE_LCTRL, "Control"}, {SDL_SCANCODE_RCTRL, "Right Control"},
        {SDL_SCANCODE_LALT, "Option"}, {SDL_SCANCODE_RALT, "Right Option"},
        {SDL_SCANCODE_LGUI, "Command"}, {SDL_SCANCODE_RGUI, "Right Command"},
#else
        {SDL_SCANCODE_RETURN, "Enter"}, {SDL_SCANCODE_LCTRL, "Ctrl"}, {SDL_SCANCODE_RCTRL, "Right Ctrl"},
        {SDL_SCANCODE_LALT, "Alt"}, {SDL_SCANCODE_RALT, "Right Alt"},
#endif
        {SDL_SCANCODE_KP_ENTER, "Num Enter"}, {SDL_SCANCODE_ESCAPE, "Esc"},
        {SDL_SCANCODE_LSHIFT, "Shift"}, {SDL_SCANCODE_RSHIFT, "Right Shift"},
        {SDL_SCANCODE_UP, "\xe2\x86\x91"}, {SDL_SCANCODE_DOWN, "\xe2\x86\x93"}, {SDL_SCANCODE_LEFT, "\xe2\x86\x90"},
        {SDL_SCANCODE_RIGHT, "\xe2\x86\x92"}, {SDL_SCANCODE_SPACE, "Space"},
    };
    for (auto& k : kShort)
        if (k.sc == scancode) return k.s;
    std::string n = SDL_GetScancodeName(SDL_Scancode(scancode));
    if (!n.compare(0, 7, "Keypad ")) return "Num " + n.substr(7);
    // what is printed on the key: W's place reads Z on a French keyboard
    const std::string printed = SDL_GetKeyName(SDL_GetKeyFromScancode(SDL_Scancode(scancode), SDL_KMOD_NONE, false));
    return printed.empty() ? n : printed;
}
/* The bindings that do a target, in the order to show them: those the player chose before the defaults, those in their
   order; what the player gave as its second comes second, if there is another. */
std::vector<std::vector<int>> Sources(uint32_t target, bool pad) {
    const int sp = SpaceOf(target);
    const uint32_t bits = target & ~kFlag[sp];
    std::vector<Codes> first, then;
    if (!bits) return first;
    const auto& map = pad ? g_pb : g_kb;
    const auto& def = pad ? g_def_pb : g_def_kb;
    const auto has = [&](const Does& d) { return (d.m[sp] & bits) == bits; };
    const auto dflt = [&](const Codes& c) { auto it = def.find(c); return it != def.end() && has(it->second); };
    for (auto& [c, d] : map)
        if (has(d) && (d.second[sp] || !dflt(c))) (d.second[sp] ? then : first).push_back(c);
    for (const Codes& c : g_def_order[pad])
        if (auto it = map.find(c); it != map.end() && has(it->second) && dflt(c) && !it->second.second[sp] &&
            std::find(first.begin(), first.end(), c) == first.end()) first.push_back(c);
    if (first.empty()) first.swap(then);
    if (first.empty()) return first;
    then.insert(then.begin(), first[0]);
    then.insert(then.end(), first.begin() + 1, first.end());
    return then;
}
int KeyFor(uint32_t mask, bool second) {
    int n = 0;
    for (const Codes& c : Sources(mask, false))
        if (c.size() == 1 && n++ == int(second)) return c[0];
    return -1;
}
std::string PadLabel(int b, int make) {
    static const char* const kFace[3][4] = {{"A", "B", "X", "Y"}, {"Cross", "Circle", "Square", "Triangle"}, {"B", "A", "Y", "X"}};
    static const struct { int b; const char* s[3]; } kNames[] = {
        {SDL_GAMEPAD_BUTTON_BACK, {"View", "Share", "Minus"}}, {SDL_GAMEPAD_BUTTON_START, {"Menu", "Options", "Plus"}},
        {SDL_GAMEPAD_BUTTON_GUIDE, {"Guide", "PS", "Home"}}, {SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, {"LB", "L1", "L"}},
        {SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, {"RB", "R1", "R"}}, {kLT, {"LT", "L2", "ZL"}}, {kRT, {"RT", "R2", "ZR"}},
        {SDL_GAMEPAD_BUTTON_LEFT_STICK, {"Left stick", "L3", "Left stick"}}, {SDL_GAMEPAD_BUTTON_RIGHT_STICK, {"Right stick", "R3", "Right stick"}},
        {SDL_GAMEPAD_BUTTON_DPAD_UP, {"Pad up", "Pad up", "Pad up"}}, {SDL_GAMEPAD_BUTTON_DPAD_DOWN, {"Pad down", "Pad down", "Pad down"}},
        {SDL_GAMEPAD_BUTTON_DPAD_LEFT, {"Pad left", "Pad left", "Pad left"}}, {SDL_GAMEPAD_BUTTON_DPAD_RIGHT, {"Pad right", "Pad right", "Pad right"}},
        {SDL_GAMEPAD_BUTTON_MISC1, {"Share", "Mic", "Capture"}}, {SDL_GAMEPAD_BUTTON_TOUCHPAD, {"Touchpad", "Touchpad", "Touchpad"}},
        {SDL_GAMEPAD_BUTTON_RIGHT_PADDLE1, {"P1", "P1", "P1"}}, {SDL_GAMEPAD_BUTTON_LEFT_PADDLE1, {"P3", "P3", "P3"}},
    };
    const int l = make >= 0 && make < 3 ? make : Layout();
    if (b >= 0 && b < 4) return kFace[l][b];
    if (b == SDL_GAMEPAD_BUTTON_BACK && l == kPlayStation && DualSense()) return "Create";
    for (auto& n : kNames) if (n.b == b) return n.s[l];
    return PadButtonName(b);
}
std::string SrcLabel(bool pad, const std::vector<int>& codes) {
    std::string s;
    for (int c : codes) s += (s.empty() ? "" : " + ") + (pad ? PadLabel(c) : KeyLabel(c));
    return s;
}
std::string KeyNameFor(uint32_t mask) {
    const auto v = Sources(mask, false);
    return v.empty() ? "" : SrcLabel(false, v[0]);
}
int PadButtonFor(uint32_t mask) {
    if (mask & kFight) {
        mask = FightPad(mask);
        if (!mask) return -1;
    }
    for (const Codes& c : Sources(mask, true))
        if (c.size() == 1) return c[0];
    return -1;
}

std::vector<uint32_t> Targets(bool pad, const std::vector<int>& codes, bool fight) {
    std::vector<uint32_t> v;
    const auto& map = pad ? g_pb : g_kb;
    auto it = map.find(Sorted(codes));
    if (it == map.end()) return v;
    for (auto& k : kTargets) {
        const int sp = SpaceOf(k.mask);
        const uint32_t bits = k.mask & ~kFlag[sp];
        if (bits && (sp == 1) == fight && (bits & (bits - 1)) == 0 && std::strcmp(k.name, "X") && std::strcmp(k.name, "O") &&
            (it->second.m[sp] & bits)) v.push_back(k.mask);
    }
    return v;
}
void Bind(bool pad, const std::vector<int>& codes, uint32_t target, bool only, bool second) {
    const int sp = SpaceOf(target);
    Does& d = (pad ? g_pb : g_kb)[Sorted(codes)];
    if (only && sp == 1) d.m[1] = 0;
    else if (only) d.m[0] = d.m[2] = 0;
    d.m[sp] |= target & ~kFlag[sp];
    d.second[sp] = second;
    Parts();
}
void Unbind(bool pad, const std::vector<int>& codes, uint32_t target) {
    auto& map = pad ? g_pb : g_kb;
    auto it = map.find(Sorted(codes));
    if (it == map.end()) return;
    const int sp = SpaceOf(target);
    Does& d = it->second;
    d.m[sp] &= ~(target & ~kFlag[sp]);
    d.second[sp] = d.second[sp] && d.m[sp];
    if (!d.m[0] && !d.m[1] && !d.m[2] && !g_def_pb.count(it->first) && !g_def_kb.count(it->first)) map.erase(it);
    Parts();
}
void ResetOne(uint32_t target) {
    const int sp = SpaceOf(target);
    const uint32_t bits = target & ~kFlag[sp];
    for (int pad = 0; pad < 2; ++pad) {
        auto& map = pad ? g_pb : g_kb;
        for (auto& [c, d] : map) d.m[sp] &= ~bits, d.second[sp] = d.second[sp] && d.m[sp];
        for (auto& [c, d] : pad ? g_def_pb : g_def_kb)
            if ((d.m[sp] & bits) == bits) map[c].m[sp] |= bits;
    }
    if (!sp && bits <= 0xffff && !(bits & (bits - 1))) g_mode[__builtin_ctz(bits)] = 0;
    Parts();
    SaveBinds();
}
bool IsDefault(uint32_t target) {
    if (Mode(target)) return false;
    const int sp = SpaceOf(target);
    const uint32_t bits = target & ~kFlag[sp];
    for (int pad = 0; pad < 2; ++pad) {
        const auto& map = pad ? g_pb : g_kb;
        const auto& def = pad ? g_def_pb : g_def_kb;
        const auto has = [&](const std::map<Codes, Does>& m, const Codes& c) {
            auto it = m.find(c);
            return it != m.end() && (it->second.m[sp] & bits) == bits;
        };
        for (const auto* m : {&map, &def})
            for (auto& [c, d] : *m)
                if (has(map, c) != has(def, c)) return false;
    }
    return true;
}
int Mode(uint32_t target) {
    if (SpaceOf(target) || !target || target > 0xffff || (target & (target - 1))) return 0;
    const int b = __builtin_ctz(target);
    return g_mode[b] == 2 ? g_rate[b] : g_mode[b];
}
void SetMode(uint32_t target, int mode) {
    if (SpaceOf(target) || !target || target > 0xffff || (target & (target - 1))) return;
    const int b = __builtin_ctz(target);
    g_mode[b] = uint8_t(mode >= 2 ? 2 : mode);
    g_rate[b] = uint8_t(mode >= 2 ? std::clamp(mode, 2, 30) : 10);
    g_latch &= ~target;
    SaveBinds();
}

bool StickView(int raw[6], uint8_t given[4]) {
    int ax[SDL_GAMEPAD_AXIS_COUNT] = {};
    bool any = false;
    for (auto& [id, p] : g_pads) {
        if (!Plays(id) || (!p.gp && id != kTestPad)) continue;
        any = true;
        for (int a = 0; a < SDL_GAMEPAD_AXIS_COUNT; ++a)
            if (std::abs(p.axis[a]) > std::abs(ax[a])) ax[a] = p.axis[a];
    }
    const int k[6] = {SDL_GAMEPAD_AXIS_LEFTX, SDL_GAMEPAD_AXIS_LEFTY, SDL_GAMEPAD_AXIS_RIGHTX, SDL_GAMEPAD_AXIS_RIGHTY,
                      SDL_GAMEPAD_AXIS_LEFT_TRIGGER, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER};
    for (int i = 0; i < 6; ++i) raw[i] = ax[k[i]];
    Sticks(ax, given);
    return any;
}
std::vector<std::pair<std::string, std::string>> PadList() {
    std::vector<std::pair<std::string, std::string>> v;
    for (auto& [id, p] : g_pads)
        if (p.gp) v.push_back({p.guid, SDL_GetGamepadName(p.gp) ? SDL_GetGamepadName(p.gp) : "Controller"});
    return v;
}

/* The bindings as settings.ini entries: only what differs from the defaults (NONE for an unbound default), so the
   defaults can change later. */
void SaveBinds() {
    for (auto& s : kSections) {
        auto& raw = xsgcfg::Raw(s.name);
        for (auto it = raw.begin(); it != raw.end();) it = s.pad && !s.space && TableKey(it->first) ? std::next(it) : raw.erase(it);
        const auto& map = s.pad ? g_pb : g_kb;
        const auto& def = s.pad ? g_def_pb : g_def_kb;
        const int sp = s.space;
        for (auto& [c, d] : def)
            if (auto it = map.find(c); d.m[sp] && (it == map.end() || !it->second.m[sp])) raw[CodesName(s.pad, c)] = "NONE";
        for (auto& [c, d] : map) {
            if (!d.m[sp]) continue;
            auto it = def.find(c);
            const uint32_t was = it == def.end() ? 0 : it->second.m[sp];
            // a key the game has too says its action, or the defaults would give it to the game alone (MakeMaps)
            if (d.second[sp] || was != d.m[sp] || (!s.pad && sp == 2 && d.m[0]))
                raw[CodesName(s.pad, c)] = TargetNames(d.m[sp] | kFlag[sp]) + (d.second[sp] ? ", second" : "");
        }
    }
    auto& modes = xsgcfg::Raw("modes");
    modes.clear();
    for (int b = 0; b < 16; ++b)
        if (g_mode[b]) modes[TargetNames(1u << b)] = g_mode[b] == 1 ? std::string("toggle") : "turbo " + std::to_string(g_rate[b]);
    xsgcfg::RawChanged();
}

void ResetBinds(bool keyboard, bool gamepad) {
    if (keyboard) g_kb = g_def_kb;
    if (gamepad) g_pb = g_def_pb;
    std::memset(g_mode, 0, sizeof g_mode);
    g_latch = 0;
    Parts();
    SaveBinds();
}

/* ------------------------------------------------------------- the setup page's (pcui/pad_setup.cpp) */
std::vector<Controller> Controllers() {
    std::vector<Controller> v;
    const auto& mine = xsgcfg::Raw(kMaps);
    const auto add = [&](SDL_JoystickID id, bool mapped) {
        char guid[64];
        SDL_GUIDToString(SDL_GetJoystickGUIDForID(id), guid, sizeof guid);
        const char* n = SDL_GetJoystickNameForID(id);
        bool own = false;
        for (auto& [k, val] : mine) own |= Lower(k) == Lower(guid);
        const auto r = g_raw.find(id);
        v.push_back({int(id), n && *n ? n : "Controller", guid, mapped, own, mapped || (r != g_raw.end() && r->second.pad)});
    };
    for (auto& [id, p] : g_pads)
        if (p.gp) add(id, true);
    for (auto& [id, r] : g_raw) add(id, false);
    return v;
}

void NotAsked(int id) {
    char guid[64];
    SDL_GUIDToString(SDL_GetJoystickGUIDForID(SDL_JoystickID(id)), guid, sizeof guid);
    std::string n = SDL_GetJoystickNameForID(SDL_JoystickID(id)) ? SDL_GetJoystickNameForID(SDL_JoystickID(id)) : "";
    n.erase(std::remove_if(n.begin(), n.end(), [](char c) { return (unsigned char)c < 0x20; }), n.end());
    xsgcfg::Raw(kNotAsked)[guid] = n.empty() ? "1" : n;
    xsgcfg::RawChanged();
}

void ListenTo(int id) {
    g_listen = SDL_JoystickID(id);
    g_heard.clear();
    g_rest.clear();
    g_armed.clear();
    SDL_Joystick* j = nullptr;
    if (auto r = g_raw.find(g_listen); r != g_raw.end()) j = r->second.j;
    else if (auto p = g_pads.find(g_listen); p != g_pads.end() && p->second.gp) j = SDL_GetGamepadJoystick(p->second.gp);
    if (!j) { g_listen = 0; return; }
    for (int a = 0, n = SDL_GetNumJoystickAxes(j); a < n; ++a) {
        Sint16 v = 0;
        if (!SDL_GetJoystickAxisInitialState(j, a, &v)) v = SDL_GetJoystickAxis(j, a);
        g_rest.push_back(v);
        g_armed.push_back(true);
    }
}

bool TakeHeard(std::string* what) {
    if (g_heard.empty()) return false;
    *what = g_heard.front();
    g_heard.erase(g_heard.begin());
    return true;
}

bool SaveLayout(int id, const std::string& elements) {
    char guid[64];
    SDL_GUIDToString(SDL_GetJoystickGUIDForID(SDL_JoystickID(id)), guid, sizeof guid);
    std::string name = SDL_GetJoystickNameForID(SDL_JoystickID(id)) ? SDL_GetJoystickNameForID(SDL_JoystickID(id)) : "";
    name.erase(std::remove_if(name.begin(), name.end(), [](char c) { return c == ',' || c == '#' || c == '=' || (unsigned char)c < 0x20; }), name.end());
    if (name.empty()) name = "Controller";
    if (!g_orig.count(guid))
        if (char* m = SDL_GetGamepadMappingForGUID(SDL_GetJoystickGUIDForID(SDL_JoystickID(id)))) g_orig[guid] = m, SDL_free(m);
    const std::string value = name + "," + elements;
    if (SDL_AddGamepadMapping((std::string(guid) + "," + value).c_str()) < 0) {
        Log("layout for %s: %s", guid, SDL_GetError());
        return false;
    }
    auto& mine = xsgcfg::Raw(kMaps);
    for (auto it = mine.begin(); it != mine.end();) it = Lower(it->first) == Lower(guid) ? mine.erase(it) : std::next(it);
    mine[guid] = value;
    xsgcfg::RawChanged();
    Log("layout for %s saved: %s", guid, value.c_str());
    return true;
}

bool ForgetLayout(int id) {
    char guid[64];
    SDL_GUIDToString(SDL_GetJoystickGUIDForID(SDL_JoystickID(id)), guid, sizeof guid);
    auto& mine = xsgcfg::Raw(kMaps);
    for (auto it = mine.begin(); it != mine.end();) it = Lower(it->first) == Lower(guid) ? mine.erase(it) : std::next(it);
    xsgcfg::RawChanged();
    auto o = g_orig.find(guid);   // SDL's own comes back now; a pad SDL had none for stays as it was until the game starts again
    return o != g_orig.end() && SDL_AddGamepadMapping(o->second.c_str()) >= 0;
}

int TakeUnknown() {
    const int id = int(g_unknown);
    g_unknown = 0;
    return g_raw.count(SDL_JoystickID(id)) ? id : 0;
}

bool TakeLost(std::string* name) {
    if (!g_lost_now) return false;
    g_lost_now = false;
    *name = g_lost;
    return true;
}
#endif

/* xsg-gpu ends: the motors stop (a gamepad SDL drives itself, HIDAPI, would keep the last rumble).  Through SDL alone,
   which locks its joysticks: any thread may end. */
void Quit() {
#ifdef XSG_GPU_SDL
    if (!g_sdl || !SDL_WasInit(SDL_INIT_GAMEPAD)) return;
    int n = 0;
    if (SDL_JoystickID* ids = SDL_GetGamepads(&n)) {
        for (int i = 0; i < n; ++i)
            if (SDL_Gamepad* gp = SDL_GetGamepadFromID(ids[i])) SDL_RumbleGamepad(gp, 0, 0, 0);
        SDL_free(ids);
    }
#endif
}

}  // namespace xsginput
