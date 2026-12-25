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

/* Video options from the [video] section of input.ini (env vars win). */
std::string Option(const char* key, const char* env, const char* def);

/* Loads the config; `sdl` = SDL events are available (window, or the
   XSG_GPU_INPUT_TEST hook).  Without it the pad stays neutral. */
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
/* SDL_PollEvent loop for runs without a window (test hook only). */
void PumpHeadless();

/* The A.G.W.S. Battle (port/docs/MINIGAMES.md): while a fight is on, the keys of [keyboard_agws] and the mouse do what
   HUD_DO_* names, and of the other keys only those that walk and pause reach the game.  In the bindings a HUD_DO_* is a
   target like the pad's buttons, with this bit; a gamepad does it with a button of its own (FightPad). */
constexpr uint32_t kFight = 1u << 31;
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
bool MenuOpen();
/* "CROSS+UP" <-> SCE_PAD mask (plus the LS_ / RS_ stick targets). */
uint32_t TargetMask(const char* names);
std::string TargetNames(uint32_t mask);
/* [gamepad] changed: dead zones, and the default buttons (layout, confirm). */
void SettingsChanged();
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
/* [game] turbo_button as an SDL_GamepadButton (-1: none): fast-forward's, kept from the game. */
int TurboButton();
/* [game] log_button the same way: it shows the story's current goal (menu.cpp); -1 when fast-forward has it. */
int GoalButton();
int MapButton();   // the large map's gamepad button (ui/minimap.cpp), -1: none or fast-forward's or the goal's
int CenterButton();   // [game] camera_center_button while the third-person camera is on, -1: none; the game sees it
/* Photo mode's ([display] photo_key, photo_button; ui/photo.cpp): the key's SDL_Scancode (0: none), the buttons pressed together as
   MenuPad's bits (0: none; one that fast-forward, the goal, the map or the camera's centring has stays theirs). */
int PhotoKey();
uint32_t PhotoButtons();
/* Remapping: (scancode | SDL_GamepadButton, mask) pairs.  Gamepad ids
   SDL_GAMEPAD_BUTTON_COUNT / +1 are the left / right trigger axes. */
std::vector<std::pair<int, uint32_t>> KeyBinds(bool fight = false);
std::vector<std::pair<int, uint32_t>> PadBinds();
void SetKeyBind(int scancode, uint32_t mask, bool fight = false, bool second = false);   // 0 unbinds; second: not the key to show
void SetPadBind(int button, uint32_t mask);
const char* PadButtonName(int button);
/* For showing a binding: the prompt icon (xsgui::PromptButton) of a pad button, -1 none; and the name of
   the key bound to a pad mask, "" none. */
int PromptOfPadButton(int button);
std::string KeyNameFor(uint32_t mask);
int KeyFor(uint32_t mask, bool second = false);     // that key's scancode, or the next one's, -1 none
int PadButtonFor(uint32_t mask);     // the gamepad button bound to it, -1 none
std::string KeyLabel(int scancode);  // what the key is called: "Enter", "Shift", "Num 8", the letter printed on it
std::string PadLabel(int button, int make = -1);    // "A", "RB", "L-stick", by the gamepad's make (or another's: kXbox..)
/* The native menus confirm and go back with the game's own buttons: south and east, or (Nintendo, [gamepad]
   confirm = ps2, a player's binding) the other way round. */
bool EastConfirms();
void SaveBinds();    // into settings.ini [keyboard] / [gamepad] (diff to the defaults)
void ResetBinds(bool keyboard, bool gamepad);
#endif

}  // namespace xsginput

#endif
