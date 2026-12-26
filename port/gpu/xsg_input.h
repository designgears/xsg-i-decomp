/* Stage 10: keyboard/gamepad input in xsg-gpu, published to the game as a
   DualShock 2 state (GpuPad in port/runtime/gpu_ipc.h).  See
   port/docs/STAGE10_INPUT.md. */
#ifndef XSG_INPUT_H
#define XSG_INPUT_H

#include "gpu_ipc.h"
#include "hud_shared.h"

#include <string>
#include <utility>
#include <vector>

#ifdef XSG_GPU_SDL
union SDL_Event;
#endif

namespace xsginput {

/* Loads the config; `sdl` = SDL events are available (window, or the
   [debug] input_test hook).  Without it the pad stays neutral. */
void Init(GpuPad* pad, HudBack* back, bool sdl);
#ifdef XSG_GPU_SDL
/* Every SDL event; returns true when it was consumed as pad input. */
bool Event(const SDL_Event& e);
#endif
/* Once per vsync (counted from the start), before the event pump: runs [debug] input_test. */
void BeginFrame(uint32_t frame);
/* The test link's "input=SPEC" (pcui.cpp PreviewPress): entries as [debug] input_test's, FRAME counted from the next vsync. */
void TestInput(const char* spec);
/* After the event pump: publishes the DS2 state to the shared block. */
void Publish();
/* When the walking input (the left stick, the d-pad, the keys for them) last changed by much: let go, pushed, turned, or pushed
   much more or less (xsgrate::Ns).  The new renderer stops her forecast there (engine/eg_time.h Way::Hold). */
int64_t Steered();

/* The A.G.W.S. Battle (port/docs/MINIGAMES.md): while a fight is on, the keys of [keyboard_agws] and the mouse do what
   HUD_DO_* names, and of the other keys only those that walk and pause reach the game.  In the bindings a HUD_DO_* is a
   target like the pad's buttons, with this bit; a gamepad does it with a button of its own (FightPad). */
constexpr uint32_t kFight = 1u << 31;
/* The port's own actions are targets too, with this bit (TargetMask "FAST_FORWARD"): [keyboard_actions], [gamepad_actions];
   menu.cpp does them.  The bits' order is the order in which one button does them. */
constexpr uint32_t kAct = 1u << 30;
enum : uint32_t {
    kFastForward = 1, kGoal = 2, kQuickHeal = 4, kLargeMap = 8, kPhotoMode = 16, kPauseMenu = 32, kScreenshot = 64, kNextProfile = 128,
    kMinimap = 256, kInspector = 512, kQuickSave = 1024,
};
void SetFight(bool on);
bool Fighting();
void TestKey(const char* name, bool down);  // the agent's: a key by its SDL name
void FightMouse(int button, bool down);     // SDL_BUTTON_*
void FightTurn(float dx);                   // the mouse moved, window units
bool FightByMouse();                        // the mouse was used last, not the keys that do the same
// The third-person camera is on (freecam.c): the arrow keys turn it, W A S D walk; and it has the mouse: that turns it,
// the wheel is its distance, the buttons act.
void SetLook(bool on, bool mouse);
bool Looking();
void Look(float dx, float dy, float wheel); // window units; notches
void LookMouse(int button, bool down);      // SDL_BUTTON_*
void LookSums(double* x, double* y);        // what it was moved in all, as HudBack look_x, look_y say it to the game
uint32_t FightPad(uint32_t mask);           // the pad's button for a kFight target
/* What the game was given last: its buttons (SCE_PAD mask) and sticks rx, ry, lx, ly (0x80 the middle).  The first-time
   hints (pcui/hud_hint.cpp) see by it what the player has done. */
uint32_t Given(uint8_t stick[4]);
/* How many play: with two, one gamepad is the second player's and the rest is the first one's. */
void SetPlayers(int n);

/* In-game menu (port/docs/MENU.md). While open the game gets a neutral pad. */
void SetMenuOpen(bool open);
/* "CROSS+UP" <-> SCE_PAD mask (plus the LS_ / RS_ stick targets). */
uint32_t TargetMask(const char* names);
std::string TargetNames(uint32_t mask);
/* [gamepad] changed: dead zones, and the default buttons (layout, confirm). */
void SettingsChanged();
/* Everything read anew: another control profile (pcui/controls.cpp) is in the sections now. */
void Reload();
/* The gamepad's make, for names and pictures: [gamepad] layout, or what the gamepad says it is. */
enum { kXbox = 0, kPlayStation, kNintendo };
int Layout();
/* What was used last: prompts follow it.  The gamepad says so itself (Event); keys and clicks by KeyboardUsed. */
bool UsingPad();
void KeyboardUsed();
#ifdef XSG_GPU_SDL
/* Raw SDL gamepad state for menu navigation: bit i = SDL_GamepadButton i, bits 30 / 31 the
   triggers, left stick axes.  False when no gamepad is open. */
bool MenuPad(uint32_t* buttons, int* lx, int* ly);
/* All six axes, the strongest of the gamepads': left x, y, right x, y, left and right trigger (photo mode, ui/photo.cpp; the enemy
   book's model, pcui/page_book.cpp). */
void PadAxes(int axes[6]);
/* Every key event, before anything takes it: which keys are held, for combinations. */
void Watch(const SDL_Event& e);
/* The port's actions (kFastForward..) of a key just pressed; with others held, of the combination it completes. */
uint32_t KeyActs(int scancode);
bool KeyHas(int scancode, uint32_t act);   // one of the act's bindings has the key (its release ends a hold)
/* The same for the gamepad, by MenuPad's bits: the actions pressed now (hit: the bits pressed now), and those held. */
uint32_t PadActs(uint32_t buttons, uint32_t hit, uint32_t* held);
int ActPad(uint32_t act);   // the gamepad button to show for an action (one this controller has), -1 none
bool ViewShortcuts();      // View held with the d-pad does the goal, the heal, the quicksave and fast-forward (the defaults are there)
bool PadCombined(int button);   // the button is part of a combination: View then opens the system screen when let go
bool PadHas(int button);   // the controller played with has this button (or none plays): a Switch pad has no Touchpad
/* Remapping: (scancode | SDL_GamepadButton, mask) pairs of the single keys and buttons.  Gamepad ids
   SDL_GAMEPAD_BUTTON_COUNT / +1 are the left / right trigger axes. */
std::vector<std::pair<int, uint32_t>> KeyBinds(bool fight = false);
std::vector<std::pair<int, uint32_t>> PadBinds();
/* A binding is one key or button, or several held together (codes: scancodes, or buttons as above).  Sources: those that
   do a target, the one to show first first.  Bind: the source does the target too, or (only) nothing else of the game's
   and the port's (of the fight's, for a fight's target); second: not the one to show first. */
std::vector<std::vector<int>> Sources(uint32_t target, bool pad);
std::vector<uint32_t> Targets(bool pad, const std::vector<int>& codes, bool fight);   // what it does, one target each
void Bind(bool pad, const std::vector<int>& codes, uint32_t target, bool only, bool second);
void Unbind(bool pad, const std::vector<int>& codes, uint32_t target);
void ResetOne(uint32_t target);      // its default bindings and mode back (saved)
bool IsDefault(uint32_t target);
std::string SrcLabel(bool pad, const std::vector<int>& codes);   // "Ctrl + W", "LB + Pad up"
/* A game button's mode: 0 normal, 1 toggle (a press holds it, the next lets go), else turbo at that many presses a second
   while held ([modes]; saved). */
int Mode(uint32_t target);
void SetMode(uint32_t target, int mode);
/* The sticks for a picture of them: the raw axes (left x, y, right x, y, triggers) of the gamepads that play, and the
   stick bytes the game would get (rx, ry, lx, ly); false: no gamepad. */
bool StickView(int raw[6], uint8_t given[4]);
std::vector<std::pair<std::string, std::string>> PadList();   // the gamepads connected: GUID, name
const char* PadButtonName(int button);
/* For showing a binding: the prompt icon (xsgui::PromptButton) of a pad button, -1 none; and the name of
   the key bound to a pad mask, "" none. */
int PromptOfPadButton(int button);
std::string KeyNameFor(uint32_t mask);
int KeyFor(uint32_t mask, bool second = false);     // that key's scancode, or the next one's, -1 none
int PadButtonFor(uint32_t mask);     // the gamepad button bound to it, -1 none
std::string KeyLabel(int scancode);  // what the key is called: "Enter", "Shift", "Num 8", the letter printed on it
std::string PadLabel(int button, int make = -1);    // "A", "RB", "L-stick", by the gamepad's make (or another's: kXbox..)
void SaveBinds();    // into settings.ini [keyboard], [gamepad], ... (diff to the defaults)
void ResetBinds(bool keyboard, bool gamepad);

/* For the page that sets up a gamepad (pcui/pad_setup.cpp).  The controllers connected: gamepads SDL has a layout for
   (mapped), and joysticks it has none for; mine: the player's own layout is in use ([gamepad_mappings]); pad: it is or may
   be a gamepad (not a wheel or a flight stick). */
struct Controller {
    int id;
    std::string name, guid;
    bool mapped, mine, pad;
};
std::vector<Controller> Controllers();
/* Listen to one (0: none): each button, hat direction and axis pushed comes once, in SDL's mapping words: "b3", "h0.1",
   "+a2" / "-a2" (an axis from its middle), "a5" / "a5~" (an axis that rests at one end, as a trigger) */
void ListenTo(int id);
bool TakeHeard(std::string* what);
/* The player's layout for it (SDL's mapping elements, "a:b0,b:b1,..."), from now on and saved; or back to SDL's own
   (false: SDL has none, the pad is as it was until the game starts again) */
bool SaveLayout(int id, const std::string& elements);
bool ForgetLayout(int id);
void NotAsked(int id);             // the player turned the page down: TakeUnknown says no more of this one
int TakeUnknown();                 // a joystick without a layout pressed something: its id (once), else 0
bool TakeLost(std::string* name);  // the gamepad played with was disconnected (once)
#endif
void Quit();   // xsg-gpu ends: the motors stop

}  // namespace xsginput

#endif
