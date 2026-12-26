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
#include "ui/prompts.h"
#include "xsg_input.h"
#include "menu/cfg.h"
#include "pcui/pcui.h"
#include "frame_rate.h"

#ifdef XSG_GPU_SDL
#include <SDL3/SDL.h>
#endif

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
};
/* DS2 pressure byte order. */
const uint32_t kPressBit[12] = {RIGHT, LEFT, UP, DOWN, TRI, CIR, CRO, SQU, L1, R1, L2, R2};

std::string Upper(std::string s) {
    for (auto& c : s) c = char(std::toupper((unsigned char)c));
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
int g_deadzone = 8000;
int g_trigger = 8000;
bool g_using_pad;           // the gamepad was used last, not the keyboard or the mouse

#ifdef XSG_GPU_SDL
std::map<SDL_Scancode, uint32_t> g_keymap;
std::map<int, uint32_t> g_padmap;          // SDL_GamepadButton -> mask
uint32_t g_lt = L2, g_rt = R2;             // trigger axes -> mask
constexpr int kLT = SDL_GAMEPAD_BUTTON_COUNT, kRT = SDL_GAMEPAD_BUTTON_COUNT + 1;   // pseudo buttons (binds API)
bool g_keys[SDL_SCANCODE_COUNT];
// Presses since the last Publish, to be counted for the game (GpuPad downs): a tap can begin and end between two publishes
uint8_t g_key_downs[SDL_SCANCODE_COUNT];
uint8_t g_mouse_downs[16], g_mouse_do[12];  // LookMouse's per SCE_PAD bit, FightMouse's per HUD_DO_* bit
struct PadState {
    SDL_Gamepad* gp = nullptr;
    bool btn[SDL_GAMEPAD_BUTTON_COUNT] = {};
    int axis[SDL_GAMEPAD_AXIS_COUNT] = {};
    uint8_t downs[SDL_GAMEPAD_BUTTON_COUNT + 2] = {};   // ... per button, the triggers last (kLT, kRT)
    uint32_t menu_taps = 0;    // pressed since the last MenuPad, as its bits
    bool stale[SDL_GAMEPAD_BUTTON_COUNT + 2] = {};   // held as a menu closed (the press was the menu's): not the game's until let go
};
std::map<SDL_JoystickID, PadState> g_pads;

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
   follow these bindings (pcui/menu_keys.cpp).  Esc is the system screen's, Tab fast-forward's. */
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
std::map<SDL_Scancode, uint32_t> g_fightmap, g_def_fightmap;   // -> kFight | HUD_DO_*

/* The PS2 game confirms with CIRCLE, on the right.  On a PC the bottom button confirms (Nintendo's A is the right
   one again); [gamepad] confirm = ps2 leaves every button where the PS2 pad had it. */
bool SouthConfirms() { return xsgcfg::Get("gamepad.confirm") != "ps2" && Layout() != kNintendo; }

void DefaultPad() {
    auto P = [](SDL_GamepadButton b, uint32_t m) { g_padmap[b] = m; };
    const bool south = SouthConfirms();
    P(SDL_GAMEPAD_BUTTON_SOUTH, south ? CIR : CRO); P(SDL_GAMEPAD_BUTTON_EAST, south ? CRO : CIR);
    P(SDL_GAMEPAD_BUTTON_WEST, SQU); P(SDL_GAMEPAD_BUTTON_NORTH, TRI);
    P(SDL_GAMEPAD_BUTTON_BACK, SEL); P(SDL_GAMEPAD_BUTTON_START, STA);
    P(SDL_GAMEPAD_BUTTON_LEFT_STICK, L3); P(SDL_GAMEPAD_BUTTON_RIGHT_STICK, R3);
    P(SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, L1); P(SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, R1);
    P(SDL_GAMEPAD_BUTTON_DPAD_UP, UP); P(SDL_GAMEPAD_BUTTON_DPAD_DOWN, DOWN);
    P(SDL_GAMEPAD_BUTTON_DPAD_LEFT, LEFT); P(SDL_GAMEPAD_BUTTON_DPAD_RIGHT, RIGHT);
}

std::set<SDL_Scancode> g_second, g_fightsecond;     // keys the player gave as a button's second
std::map<SDL_Scancode, uint32_t> g_def_keymap;
std::map<int, uint32_t> g_def_padmap;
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

/* The defaults, then what [keyboard] and [gamepad] say. */
void MakeMaps() {
    g_second.clear();
    g_fightsecond.clear();
    g_keymap.clear();
    g_padmap.clear();
    for (auto& k : kDefKeys) g_keymap[k.sc] = k.mask;
    DefaultPad();
    g_lt = L2;
    g_rt = R2;
    g_south = SouthConfirms();
    g_def_keymap = g_keymap;
    g_def_padmap = g_padmap;
    g_def_padmap[kLT] = L2;
    g_def_padmap[kRT] = R2;
    for (auto [k, v] : xsgcfg::Raw("keyboard")) {
        SDL_Scancode sc = SDL_GetScancodeFromName(k.c_str());
        const bool second = TakeSecond(&v);
        uint32_t m;
        if (sc == SDL_SCANCODE_UNKNOWN) { Log("[keyboard] unknown key \"%s\"", k.c_str()); continue; }
        if (!ParseTargets(v, &m)) { Log("[keyboard] %s: unknown button \"%s\"", k.c_str(), v.c_str()); continue; }
        g_keymap[sc] = m;
        if (second) g_second.insert(sc);
    }
    g_fightmap.clear();
    for (auto& k : kDefFight) g_fightmap[k.sc] = kFight | k.act;
    g_def_fightmap = g_fightmap;
    for (auto [k, v] : xsgcfg::Raw("keyboard_agws")) {
        const SDL_Scancode sc = SDL_GetScancodeFromName(k.c_str());
        const bool second = TakeSecond(&v);
        uint32_t m;
        if (sc == SDL_SCANCODE_UNKNOWN || !ParseTargets(v, &m)) { Log("[keyboard_agws] %s = %s: not understood", k.c_str(), v.c_str()); continue; }
        if (m) g_fightmap[sc] = m;
        else g_fightmap.erase(sc);
        if (m && second) g_fightsecond.insert(sc);
    }
    for (auto& [k, v] : xsgcfg::Raw("gamepad")) {
        if (TableKey(k)) continue;
        std::string lk = k;
        for (auto& c : lk) c = char(std::tolower((unsigned char)c));
        uint32_t m;
        if (!ParseTargets(v, &m)) { Log("[gamepad] %s: unknown button \"%s\"", k.c_str(), v.c_str()); continue; }
        if (lk == "lefttrigger") { g_lt = m; continue; }
        if (lk == "righttrigger") { g_rt = m; continue; }
        SDL_GamepadButton b = ButtonFromName(lk);
        if (b == SDL_GAMEPAD_BUTTON_INVALID) { Log("[gamepad] unknown button \"%s\"", k.c_str()); continue; }
        g_padmap[b] = m;
    }
}

SDL_Joystick* g_vpad;           // the test link's gamepad of SDL's own (ParseTest "pad")

void Open(SDL_JoystickID id) {
    if (g_pads.count(id) && g_pads[id].gp) return;
    if (g_vpad && !SDL_IsJoystickVirtual(id)) return;   // a test run never takes the machine's own pads
    SDL_Gamepad* gp = SDL_OpenGamepad(id);
    if (!gp) { Log("cannot open gamepad %u: %s", unsigned(id), SDL_GetError()); return; }
    g_pads[id] = PadState{};
    g_pads[id].gp = gp;
    g_using_pad = true;
    Log("gamepad %u connected: %s", unsigned(id), SDL_GetGamepadName(gp));
    if (SouthConfirms() != g_south) MakeMaps();   // [gamepad] layout = auto, and this one is a Nintendo pad
}

/* The motors as the game drives them (GpuPad.rumble), on the gamepad in use.  SDL stops a rumble by itself after
   its time, so a held one is given again before that. */
void Rumble() {
    static uint32_t last;
    static int age;
    const uint32_t want = g_using_pad && !g_menu_open ? __atomic_load_n(&g_pad->rumble, __ATOMIC_RELAXED) : 0;
    if (want == last && (!want || ++age < 6)) return;
    last = want;
    age = 0;
    const auto pct = [](const char* key) { return std::max(0, std::min(100, xsgcfg::GetInt(key))); };
    const int k = pct("gamepad.rumble");   // the large motor jolts, the small one buzzes: each has its own strength too
    const Uint16 low = Uint16((want & 0xff) * 257 * k / 100 * pct("gamepad.rumble_heavy") / 100),
                 high = Uint16(want & 0x100 ? 0x9fff * k / 100 * pct("gamepad.rumble_light") / 100 : 0);
    for (auto& [id, p] : g_pads)
        if (p.gp) SDL_RumbleGamepad(p.gp, low, high, want ? 200 : 0);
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
   gamepad of SDL's own, a virtual one, which comes in as a real pad does and logs the rumble it is given). */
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

uint8_t AxisByte(int v) {
    if (v > -g_deadzone && v < g_deadzone) return 0x80;
    int b = (v + 32768) >> 8;
    return uint8_t(b < 0 ? 0 : b > 255 ? 255 : b);
}

/* What the pad's block has no room for: the A.G.W.S. Battle's keys, and the second player's gamepad */
void Second(const PadState* p, uint32_t doing, const uint8_t taps_do[12], const uint8_t taps2[16]) {
    HudBack* b = g_back;
    uint32_t m = 0;
    if (p) {
        for (auto& [btn, mask] : g_padmap)
            if (p->btn[btn]) m |= mask;
        if (p->axis[SDL_GAMEPAD_AXIS_LEFT_TRIGGER] > g_trigger) m |= g_lt;
        if (p->axis[SDL_GAMEPAD_AXIS_RIGHT_TRIGGER] > g_trigger) m |= g_rt;
        b->stick2[0] = AxisByte(p->axis[SDL_GAMEPAD_AXIS_RIGHTX]);
        b->stick2[1] = AxisByte(p->axis[SDL_GAMEPAD_AXIS_RIGHTY]);
        b->stick2[2] = AxisByte(p->axis[SDL_GAMEPAD_AXIS_LEFTX]);
        b->stick2[3] = AxisByte(p->axis[SDL_GAMEPAD_AXIS_LEFTY]);
    }
    b->buttons2 = m & 0xffff;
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
void SetPlayers(int n) { g_players = n; }

#ifdef XSG_GPU_SDL
int TurboButton() {
    const std::string t = xsgcfg::Get("game.turbo_button");
    if (t == "extra") {   // every usual button is the game's somewhere: one it has no use for, where the controller has one
        static const SDL_GamepadButton kExtra[] = {SDL_GAMEPAD_BUTTON_TOUCHPAD, SDL_GAMEPAD_BUTTON_RIGHT_PADDLE1, SDL_GAMEPAD_BUTTON_LEFT_PADDLE1,
#ifndef _WIN32   // Windows' Game Bar has Share: held, it records a clip
                                                   SDL_GAMEPAD_BUTTON_MISC1,
#endif
        };
        for (const SDL_GamepadButton b : kExtra)
            for (auto& [id, p] : g_pads)
                if (p.gp && SDL_GamepadHasButton(p.gp, b)) return int(b);
        return -1;
    }
    return t == "l3" ? int(SDL_GAMEPAD_BUTTON_LEFT_STICK) : t == "r3" ? int(SDL_GAMEPAD_BUTTON_RIGHT_STICK) : -1;
}
int GoalButton() {
    const std::string t = xsgcfg::Get("game.log_button");
    const int b = t == "l3" ? int(SDL_GAMEPAD_BUTTON_LEFT_STICK) : t == "r3" ? int(SDL_GAMEPAD_BUTTON_RIGHT_STICK) : -1;
    return b == TurboButton() ? -1 : b;
}
int HealButton() {
    const std::string t = xsgcfg::Get("game.heal_button");
    const int b = t == "l3" ? int(SDL_GAMEPAD_BUTTON_LEFT_STICK) : t == "r3" ? int(SDL_GAMEPAD_BUTTON_RIGHT_STICK) : -1;
    return !xsgcfg::ModernUi() || xsgcfg::Get("game.quick_heal") == "off" || b == TurboButton() || b == GoalButton() ? -1 : b;
}
int MapButton() {
    const std::string t = xsgcfg::Get("display.map_button");
    const int b = t == "l3" ? int(SDL_GAMEPAD_BUTTON_LEFT_STICK) : t == "r3" ? int(SDL_GAMEPAD_BUTTON_RIGHT_STICK) : -1;
    // one press does one thing: fast-forward, then the goal and the heal (chosen by hand, the map's is a default) keep a shared button
    return b == TurboButton() || b == GoalButton() || b == HealButton() ? -1 : b;
}
int CenterButton() {   // the third-person camera's (freecam.c centre): the game has to see it, so photo mode leaves it alone
    if (xsgcfg::Get("game.camera") != "free") return -1;
    const std::string t = xsgcfg::Get("game.camera_center_button");
    return t == "l3" ? int(SDL_GAMEPAD_BUTTON_LEFT_STICK) : t == "r3" ? int(SDL_GAMEPAD_BUTTON_RIGHT_STICK) : -1;
}
int PhotoKey() {
    const std::string t = xsgcfg::Get("display.photo_key");
    return t == "none" ? 0 : int(SDL_GetScancodeFromName(t == "f2" ? "F2" : t == "f3" ? "F3" : t == "f4" ? "F4" : t == "f6" ? "F6" : t == "f7" ? "F7" :
                                                         t == "f8" ? "F8" : t == "p" ? "P" : t == "home" ? "Home" : "Insert"));
}
uint32_t PhotoButtons() {
    const std::string t = xsgcfg::Get("display.photo_button");
    const int l3 = SDL_GAMEPAD_BUTTON_LEFT_STICK, r3 = SDL_GAMEPAD_BUTTON_RIGHT_STICK;
    if (t == "l3+r3") return 1u << l3 | 1u << r3;
    const int b = t == "l3" ? l3 : t == "r3" ? r3 : -1;
    return b < 0 || b == TurboButton() || b == GoalButton() || b == HealButton() || b == MapButton() || b == CenterButton() ? 0 : 1u << b;
}
#endif

void Init(GpuPad* pad, HudBack* back, bool sdl) {
    g_pad = pad;
    g_back = back;
    std::memset((void*)pad, 0, sizeof *pad);
    std::memset((void*)back, 0, sizeof *back);
#ifdef XSG_GPU_SDL
    g_sdl = sdl;
    g_deadzone = xsgcfg::GetInt("gamepad.deadzone");
    g_trigger = xsgcfg::GetInt("gamepad.trigger_threshold");
    MakeMaps();   // also without SDL events: the menu shows and edits the bindings
    if (!sdl) return;
    if (const char* t = xsgcfg::CStr("debug.input_test"); t && *t) ParseTest(t);
    int n = 0;
    if (SDL_JoystickID* ids = SDL_GetGamepads(&n)) {
        for (int i = 0; i < n; ++i) Open(ids[i]);
        SDL_free(ids);
    }
    Log("ready: keyboard (%zu keys), %d gamepad(s), hotplug on", g_keymap.size(), n);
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
            if (e.type == SDL_EVENT_KEY_DOWN && !g_keys[e.key.scancode]) ++g_key_downs[e.key.scancode];
            g_keys[e.key.scancode] = e.type == SDL_EVENT_KEY_DOWN;
        }
        if (g_fight && e.type == SDL_EVENT_KEY_DOWN)   // a key for what the mouse does as well
            if (auto f = g_fightmap.find(e.key.scancode); f != g_fightmap.end() &&
                f->second & (HUD_DO_LEFT | HUD_DO_RIGHT | HUD_DO_BOTH | HUD_DO_TURN_LEFT | HUD_DO_TURN_RIGHT)) g_fight_by_mouse = false;
        return true;
    case SDL_EVENT_WINDOW_FOCUS_LOST:
        std::memset(g_keys, 0, sizeof g_keys);  // no stuck keys after alt-tab
        return false;
    case SDL_EVENT_GAMEPAD_ADDED: Open(e.gdevice.which); return true;
    case SDL_EVENT_GAMEPAD_REMOVED: {
        auto it = g_pads.find(e.gdevice.which);
        if (it != g_pads.end()) {
            Log("gamepad %u disconnected", unsigned(e.gdevice.which));
            if (it->second.gp) SDL_CloseGamepad(it->second.gp);
            g_pads.erase(it);
        }
        return true;
    }
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
    case SDL_EVENT_GAMEPAD_BUTTON_UP: {
        auto it = g_pads.find(e.gbutton.which);
        if (it != g_pads.end() && e.gbutton.button < SDL_GAMEPAD_BUTTON_COUNT) {
            PadState& p = it->second;
            if (e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN && !p.btn[e.gbutton.button]) {
                ++p.downs[e.gbutton.button];
                if (e.gbutton.button < 30) p.menu_taps |= 1u << e.gbutton.button;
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
            if (t >= 0 && p.axis[e.gaxis.axis] <= g_trigger && e.gaxis.value > g_trigger) {   // a trigger pulled is a press too
                ++p.downs[SDL_GAMEPAD_BUTTON_COUNT + t];
                p.menu_taps |= 1u << (30 + t);
            }
            p.axis[e.gaxis.axis] = e.gaxis.value;
        }
        if (std::abs(int(e.gaxis.value)) > 16000) g_using_pad = true;   // not a stick that rests off its centre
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
        if (!p.gp) continue;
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

void SettingsChanged() {
    g_deadzone = xsgcfg::GetInt("gamepad.deadzone");
    g_trigger = xsgcfg::GetInt("gamepad.trigger_threshold");
    if (SouthConfirms() != g_south) MakeMaps();
}
#else
void KeyboardUsed() {}
bool UsingPad() { return false; }
int Layout() { return kXbox; }
void SettingsChanged() {}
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
    for (int s = 0; s < SDL_SCANCODE_COUNT; ++s)
        if (g_keys[s] || g_key_downs[s]) {
            const bool held = g_keys[s];
            const int n = g_key_downs[s];
            g_key_downs[s] = 0;
            if (g_fight)
                if (auto f = g_fightmap.find(SDL_Scancode(s)); f != g_fightmap.end()) {
                    if (held) doing |= f->second & ~kFight;
                    tap(taps_do, f->second & ~kFight, n);
                    continue;
                }
            if (g_look_keys && s >= SDL_SCANCODE_RIGHT && s <= SDL_SCANCODE_UP) {
                if (held) m |= s == SDL_SCANCODE_RIGHT ? RS_RIGHT : s == SDL_SCANCODE_LEFT ? RS_LEFT : s == SDL_SCANCODE_DOWN ? RS_DOWN : RS_UP;
                continue;
            }
            auto it = g_keymap.find(SDL_Scancode(s));
            if (it == g_keymap.end()) continue;
            const uint32_t k = g_fight ? it->second & (0x00ff0000u | UP | DOWN | LEFT | RIGHT | STA | SEL) : it->second;
            if (held) m |= k;
            tap(taps, k, n);
        }
    int ax[SDL_GAMEPAD_AXIS_COUNT] = {};
    const int turbo = TurboButton(), goal = GoalButton();   // fast-forward's and the goal's buttons (menu.cpp) are not the game's
    const int map = xsgui::MapReady() ? MapButton() : -1;   // nor the large map's, while it can open
    const int heal = pcui::Exploring() ? HealButton() : -1; // nor the quick heal's, while the player explores
    const uint32_t pb = PhotoButtons(), photo = pb && !(pb & (pb - 1)) && xsgui::PhotoReady() ? pb : 0;   // nor photo mode's one button
    const PadState* second = g_players > 1 && !g_pads.empty() ? &g_pads.rbegin()->second : nullptr;   // the one connected last
    for (auto& [id, p] : g_pads) {
        uint8_t* t = &p == second ? taps2 : taps;
        for (int b = 0; b < kRT + 1; ++b)   // let go of, or pressed again
            if (p.stale[b] && (p.downs[b] || !(b < kLT ? p.btn[b] : p.axis[b == kLT ? SDL_GAMEPAD_AXIS_LEFT_TRIGGER : SDL_GAMEPAD_AXIS_RIGHT_TRIGGER] > g_trigger)))
                p.stale[b] = false;
        for (auto& [b, mask] : g_padmap)
            if (&p == second || (b != turbo && b != goal && b != map && b != heal && !(photo >> b & 1))) {
                if (p.btn[b] && !p.stale[b] && &p != second) m |= mask;
                tap(t, mask, p.downs[b]);
            }
        tap(t, g_lt, p.downs[kLT]);
        tap(t, g_rt, p.downs[kRT]);
        std::memset(p.downs, 0, sizeof p.downs);
        if (&p == second) continue;
        for (int a = 0; a < SDL_GAMEPAD_AXIS_COUNT; ++a)
            if (std::abs(p.axis[a]) > std::abs(ax[a]) && !(a == SDL_GAMEPAD_AXIS_LEFT_TRIGGER && p.stale[kLT]) &&
                !(a == SDL_GAMEPAD_AXIS_RIGHT_TRIGGER && p.stale[kRT])) ax[a] = p.axis[a];
    }
    Second(second, doing, taps_do, taps2);
    if (ax[SDL_GAMEPAD_AXIS_LEFT_TRIGGER] > g_trigger) m |= g_lt;
    if (ax[SDL_GAMEPAD_AXIS_RIGHT_TRIGGER] > g_trigger) m |= g_rt;
    uint8_t st[4] = {AxisByte(ax[SDL_GAMEPAD_AXIS_RIGHTX]), AxisByte(ax[SDL_GAMEPAD_AXIS_RIGHTY]),
                     AxisByte(ax[SDL_GAMEPAD_AXIS_LEFTX]), AxisByte(ax[SDL_GAMEPAD_AXIS_LEFTY])};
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
    if (g_lt == L2 && ax[SDL_GAMEPAD_AXIS_LEFT_TRIGGER] > g_trigger) pr[10] = trig(ax[SDL_GAMEPAD_AXIS_LEFT_TRIGGER]);
    if (g_rt == R2 && ax[SDL_GAMEPAD_AXIS_RIGHT_TRIGGER] > g_trigger) pr[11] = trig(ax[SDL_GAMEPAD_AXIS_RIGHT_TRIGGER]);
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
            p.stale[kLT] = p.axis[SDL_GAMEPAD_AXIS_LEFT_TRIGGER] > g_trigger;
            p.stale[kRT] = p.axis[SDL_GAMEPAD_AXIS_RIGHT_TRIGGER] > g_trigger;
        }
#endif
    g_menu_open = open;
#ifdef XSG_GPU_SDL
    std::memset(g_keys, 0, sizeof g_keys);   // no key held across the menu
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
    const uint32_t fight = m & kFight;              // its actions have the bits of the pad's buttons
    for (auto& k : kTargets) {
        if (!k.mask || (k.mask & kFight) != fight || !std::strcmp(k.name, "X") || !std::strcmp(k.name, "O")) continue;
        const uint32_t bits = k.mask & ~kFight;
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
        for (int i = 0; i < SDL_GAMEPAD_BUTTON_COUNT && i < 32; ++i)
            if (p.btn[i]) b |= 1u << i;
        if (p.axis[SDL_GAMEPAD_AXIS_LEFT_TRIGGER] > g_trigger) b |= 1u << 30;
        if (p.axis[SDL_GAMEPAD_AXIS_RIGHT_TRIGGER] > g_trigger) b |= 1u << 31;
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
    const auto& m = fight ? g_fightmap : g_keymap;
    return {m.begin(), m.end()};
}
std::vector<std::pair<int, uint32_t>> PadBinds() {
    std::vector<std::pair<int, uint32_t>> v(g_padmap.begin(), g_padmap.end());
    v.push_back({kLT, g_lt});
    v.push_back({kRT, g_rt});
    return v;
}
void SetKeyBind(int scancode, uint32_t mask, bool fight, bool second) {
    fight = fight || mask & kFight;
    auto& m = fight ? g_fightmap : g_keymap;
    auto& s = fight ? g_fightsecond : g_second;
    if (mask) m[SDL_Scancode(scancode)] = mask;
    else m.erase(SDL_Scancode(scancode));
    if (mask && second) s.insert(SDL_Scancode(scancode));
    else s.erase(SDL_Scancode(scancode));
}
void SetPadBind(int button, uint32_t mask) {
    if (button == kLT) g_lt = mask;
    else if (button == kRT) g_rt = mask;
    else if (mask) g_padmap[button] = mask;
    else g_padmap.erase(button);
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
/* The key to show for a button: one the player chose before the defaults, those in their order; what he gave as its
   second comes second, if there is another. */
int KeyFor(uint32_t mask, bool second) {
    const bool fight = mask & kFight;
    const auto &map = fight ? g_fightmap : g_keymap, &def = fight ? g_def_fightmap : g_def_keymap;
    const auto& other = fight ? g_fightsecond : g_second;
    std::vector<int> first, then;
    for (auto& [sc, m] : map)
        if (auto d = def.find(sc); m == mask && (other.count(sc) || d == def.end() || d->second != m)) (other.count(sc) ? then : first).push_back(sc);
    const auto plain = [&](SDL_Scancode sc) {
        if (auto it = map.find(sc), d = def.find(sc); it != map.end() && it->second == mask && d->second == mask && !other.count(sc)) first.push_back(sc);
    };
    if (fight) for (auto& k : kDefFight) plain(k.sc);
    else for (auto& k : kDefKeys) plain(k.sc);
    if (first.empty()) first.swap(then);
    then.insert(then.end(), first.begin() + (first.empty() ? 0 : 1), first.end());
    return !second ? (first.empty() ? -1 : first[0]) : then.empty() ? -1 : then[0];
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
    for (auto& n : kNames) if (n.b == b) return n.s[l];
    return PadButtonName(b);
}
std::string KeyNameFor(uint32_t mask) {
    const int sc = KeyFor(mask);
    return sc < 0 ? "" : KeyLabel(sc);
}
int PadButtonFor(uint32_t mask) {
    if (mask & kFight) {
        mask = FightPad(mask);
        if (!mask) return -1;
    }
    for (auto& [b, m] : g_padmap)
        if (m == mask) return b;
    return g_lt == mask ? kLT : g_rt == mask ? kRT : -1;
}

/* The remapping as settings.ini entries: only what differs from the defaults
   (NONE for an unbound default), so the defaults can change later. */
void SaveBinds() {
    auto& kb = xsgcfg::Raw("keyboard");
    kb.clear();
    for (auto& [sc, m] : g_def_keymap)
        if (!g_keymap.count(sc)) kb[SDL_GetScancodeName(sc)] = "NONE";
    for (auto& [sc, m] : g_keymap) {
        auto d = g_def_keymap.find(sc);
        const bool second = m && g_second.count(sc);
        if (second || d == g_def_keymap.end() || d->second != m) kb[SDL_GetScancodeName(sc)] = TargetNames(m) + (second ? ", second" : "");
    }
    auto& fk = xsgcfg::Raw("keyboard_agws");
    fk.clear();
    for (auto& [sc, m] : g_def_fightmap)
        if (!g_fightmap.count(sc)) fk[SDL_GetScancodeName(sc)] = "NONE";
    for (auto& [sc, m] : g_fightmap) {
        auto d = g_def_fightmap.find(sc);
        const bool second = g_fightsecond.count(sc);
        if (second || d == g_def_fightmap.end() || d->second != m) fk[SDL_GetScancodeName(sc)] = TargetNames(m) + (second ? ", second" : "");
    }
    auto& gp = xsgcfg::Raw("gamepad");
    for (auto it = gp.begin(); it != gp.end();) it = TableKey(it->first) ? std::next(it) : gp.erase(it);
    auto cur = g_padmap;
    cur[kLT] = g_lt;
    cur[kRT] = g_rt;
    for (auto& [b, m] : g_def_padmap)
        if (!cur.count(b) || (cur[b] == 0 && m)) gp[PadButtonName(b)] = "NONE";
    for (auto& [b, m] : cur) {
        auto d = g_def_padmap.find(b);
        if (m && (d == g_def_padmap.end() || d->second != m)) gp[PadButtonName(b)] = TargetNames(m);
    }
    xsgcfg::RawChanged();
}

void ResetBinds(bool keyboard, bool gamepad) {
    if (keyboard) g_keymap = g_def_keymap, g_fightmap = g_def_fightmap, g_second.clear(), g_fightsecond.clear();
    if (gamepad) {
        g_padmap = g_def_padmap;
        g_padmap.erase(kLT);
        g_padmap.erase(kRT);
        g_lt = L2;
        g_rt = R2;
    }
    SaveBinds();
}
#endif

}  // namespace xsginput
