/* The native menus' keys and buttons follow the game's bindings (Controls > Key bindings): confirm is what Confirm
   (CIRCLE) has, back Cancel's (CROSS), the extra actions Shoot's (SQUARE) and Menu's (TRIANGLE), the tabs L1 / R1, the
   sections L2 / R2, and the keys bound to the directions move.  Some do the same whatever is bound, so nobody can lock
   themselves out: Enter, Esc, the arrow keys, Page Up / Down and Tab; the gamepad's d-pad, left stick, Start and View;
   and the mouse.  An action nothing is bound to keeps its default key or button, unless that one has another action. */
#include "menu_keys.h"

#include "pcui.h"
#include "ui.h"

#include "../menu/cfg.h"
#include "../xsg_input.h"

#ifdef XSG_GPU_SDL
#include <SDL3/SDL.h>

#include <utility>
#include <vector>
#endif

namespace pcui {

#ifdef XSG_GPU_SDL
namespace {

constexpr int kLT = SDL_GAMEPAD_BUTTON_COUNT, kRT = SDL_GAMEPAD_BUTTON_COUNT + 1;   // xsg_input's ids of the triggers
constexpr int kFollowed = kRight + 1;     // kOk .. kRight have a button of the game's

uint32_t MaskOf(int btn) {
    static const char* const kName[kFollowed] = {"CIRCLE", "CROSS", "SQUARE", "TRIANGLE", "L1", "R1", "L2", "R2", "UP", "DOWN", "LEFT", "RIGHT"};
    static uint32_t m[kFollowed];
    if (!m[0])
        for (int i = 0; i < kFollowed; ++i) m[i] = xsginput::TargetMask(kName[i]);
    return btn >= 0 && btn < kFollowed ? m[btn] : 0;
}
int BtnOf(uint32_t mask) {
    for (int i = 0; i < kFollowed && mask; ++i)
        if (MaskOf(i) == mask) return i;
    return -1;
}

const struct { SDL_Scancode sc; Btn b; } kFixedKeys[] = {
    {SDL_SCANCODE_UP, kUp}, {SDL_SCANCODE_DOWN, kDown}, {SDL_SCANCODE_LEFT, kLeft}, {SDL_SCANCODE_RIGHT, kRight},
    {SDL_SCANCODE_RETURN, kOk}, {SDL_SCANCODE_KP_ENTER, kOk}, {SDL_SCANCODE_ESCAPE, kBack},
    {SDL_SCANCODE_PAGEUP, kPrev}, {SDL_SCANCODE_PAGEDOWN, kNext}, {SDL_SCANCODE_TAB, kMenu},
};
// the default bindings' keys, for an action nothing is bound to
const struct { SDL_Scancode sc; Btn b; } kDefKeys[] = {
    {SDL_SCANCODE_SPACE, kOk}, {SDL_SCANCODE_BACKSPACE, kBack}, {SDL_SCANCODE_R, kAlt}, {SDL_SCANCODE_F, kAlt2},
    {SDL_SCANCODE_Q, kPrev}, {SDL_SCANCODE_E, kNext}, {SDL_SCANCODE_Z, kPrevSub}, {SDL_SCANCODE_C, kNextSub},
    {SDL_SCANCODE_W, kUp}, {SDL_SCANCODE_S, kDown}, {SDL_SCANCODE_A, kLeft}, {SDL_SCANCODE_D, kRight},
};

int FixedKey(int sc) {
    for (auto& k : kFixedKeys)
        if (k.sc == sc) return k.b;
    return -1;
}
bool FixedPad(int b) {
    return (b >= SDL_GAMEPAD_BUTTON_DPAD_UP && b <= SDL_GAMEPAD_BUTTON_DPAD_RIGHT) || b == SDL_GAMEPAD_BUTTON_START ||
           b == SDL_GAMEPAD_BUTTON_BACK || b == SDL_GAMEPAD_BUTTON_GUIDE;
}
uint32_t Bit(int b) { return b == kLT ? kPadLT : b == kRT ? kPadRT : 1u << b; }

/* The defaults' gamepad buttons (xsg_input.cpp DefaultPad, SouthConfirms; pcui reads the triggers as buttons too) */
int DefaultPad(int btn) {
    const bool south = xsgcfg::Get("gamepad.confirm") != "ps2" && xsginput::Layout() != xsginput::kNintendo;
    switch (btn) {
    case kOk: return south ? SDL_GAMEPAD_BUTTON_SOUTH : SDL_GAMEPAD_BUTTON_EAST;
    case kBack: return south ? SDL_GAMEPAD_BUTTON_EAST : SDL_GAMEPAD_BUTTON_SOUTH;
    case kAlt: return SDL_GAMEPAD_BUTTON_WEST;
    case kAlt2: return SDL_GAMEPAD_BUTTON_NORTH;
    case kPrev: return SDL_GAMEPAD_BUTTON_LEFT_SHOULDER;
    case kNext: return SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER;
    case kPrevSub: return kLT;
    case kNextSub: return kRT;
    default: return -1;
    }
}

}  // namespace

int MenuKey(int sc) {
    if (const int b = FixedKey(sc); b >= 0) return b;
    const auto binds = xsginput::KeyBinds();
    for (auto& [k, m] : binds)
        if (k == sc) return BtnOf(m);     // bound to another of the game's buttons: that, not a default
    for (auto& d : kDefKeys) {
        if (d.sc != sc) continue;
        for (auto& [k, m] : binds)
            if (m == MaskOf(d.b) && FixedKey(k) < 0) return -1;
        return d.b;
    }
    return -1;
}

uint32_t MenuPadBits(int btn) {
    if (btn == kMenu) return Bit(SDL_GAMEPAD_BUTTON_START);
    if (btn < 0 || btn >= kUp) return 0;    // the d-pad and the stick move: PadInput
    const auto binds = xsginput::PadBinds();
    uint32_t bits = 0;
    for (auto& [b, m] : binds)
        if (m == MaskOf(btn) && !FixedPad(b)) bits |= Bit(b);
    if (bits) return bits;
    const int d = DefaultPad(btn);
    for (auto& [b, m] : binds)
        if (b == d && BtnOf(m) >= 0 && BtnOf(m) < kUp) return 0;
    return Bit(d);
}

int MenuKeyShown(int btn) {
    static const SDL_Scancode kOwn[kBtns] = {SDL_SCANCODE_RETURN, SDL_SCANCODE_ESCAPE, {}, {}, {}, {}, {}, {}, SDL_SCANCODE_UP,
                                             SDL_SCANCODE_DOWN, SDL_SCANCODE_LEFT, SDL_SCANCODE_RIGHT, SDL_SCANCODE_TAB};
    if (btn < 0 || btn >= kBtns) return -1;
    if (kOwn[btn]) return kOwn[btn];       // these always work, whatever else does the same
    const uint32_t mask = MaskOf(btn);
    if (const int k = xsginput::KeyFor(mask); k >= 0 && MenuKey(k) == btn) return k;
    for (auto& [k, m] : xsginput::KeyBinds())
        if (m == mask && MenuKey(k) == btn) return k;
    for (auto& d : kDefKeys)
        if (d.b == btn && MenuKey(d.sc) == btn) return d.sc;
    return btn == kPrev ? SDL_SCANCODE_PAGEUP : btn == kNext ? SDL_SCANCODE_PAGEDOWN : -1;
}

int MenuPadShown(int btn) {
    if (btn >= kUp && btn <= kRight) return SDL_GAMEPAD_BUTTON_DPAD_UP + (btn - kUp);
    const uint32_t bits = MenuPadBits(btn);
    for (int i = 0; i < 32; ++i)
        if (bits >> i & 1) return i == 30 ? kLT : i == 31 ? kRT : i;
    return -1;
}

#else
int MenuKey(int) { return -1; }
uint32_t MenuPadBits(int) { return 0; }
int MenuKeyShown(int) { return -1; }
int MenuPadShown(int) { return -1; }
#endif

}  // namespace pcui
