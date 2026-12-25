/* What the player sees outside the menus: text windows, choices, subtitles, the battle HUD, the results, the field
 * radar, the title, pause.  The game says what there is (port/runtime/hud_shared.h); this draws it, in the native
 * menus' language (../pcui/ui.h): the same units (1080 to the window's height), type, panels and gold slab.
 *
 * What belongs to a place in the scene (numbers, the target's marker) is placed on the picture; everything else is
 * placed on the window, against its edges, however wide it is. */
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "../pcui/ui.h"
#include "hud_shared.h"

namespace xsgui {

/* ------------------------------------------------------------- for the window (menu.cpp) */
void HudInit(void* shm_base);
/* Takes this frame's state; true: there is something to draw.  on: the modern UI, and no native menu open. */
bool HudPoll(uint32_t vsync, bool on);
struct HudFrame {
    ImDrawList* dl;
    float w, h, fb;            // the window, ImGui pixels; framebuffer pixels per one of them
    double now;
    float gx, gy, gw, gh;      // the game's picture on it (its 4:3 part)
};
void HudDraw(const HudFrame& f);
void LogDraw(const HudFrame& f);   // while LogUp: over everything, with the menus' input
/* Hold to skip and a movie's own subtitles: over the game's screen fade, in any UI.  True when there is something. */
bool HudOverPoll();
void HudOverDraw(const HudFrame& f);
/* The battle's results: they are drawn over the blurred picture (pcui's backdrop). */
bool HudBackdrop();
/* The game's screen fade now: R G B, alpha << 24 (0x80 full).  It covers the HUD too. */
uint32_t HudFade();

/* ------------------------------------------------------------- the state, null: not on the screen */
struct HudNow {
    const HudText* text;
    const HudBattle* battle;
    const HudMessage* message;
    const HudResult* result;
    const HudRadar* radar;
    const HudTitle* title;
    const HudPause* pause;
    const HudPrint* print;
    const HudRg* rg;
    const HudMarks* marks;
};
extern HudNow hud;

/* ------------------------------------------------------------- pieces its parts share (hud.cpp) */
using pcui::R;
using pcui::ui;
constexpr float kEdge = 40;    // from the window's edges, units
/* A place in the game's picture (512 x 448, sixteenths) in units. */
ImVec2 InPicture(float x16, float y16);
/* [display] frame_rate: what is on the screen lies between two pictures of the game's, drawn at these vblanks (older 0: the game's last one
   is), t past 1: on the way to the step after the newer one, as far again.  What marks a place in the picture (the target cursor, the damage
   numbers, the A.G.W.S. sight) goes along with it. */
void HudPicture(uint32_t older, uint32_t newer, float t);
/* Text on the scene itself, at k times its size: a dark edge around it. */
float Lit(pcui::Type t, float x, float mid, ImU32 col, const char* s, pcui::Align al = pcui::kL, float k = 1);
/* Seconds since something came up (it is gone when not asked for a quarter of a second). */
double Age(uint64_t key);
/* The mouse on something the game acts on (pointer.h): hit area, and whether it was there last frame. */
void Hot(const R& r, int kind, int index);
bool Hovered(int kind, int index, bool* pressed = nullptr);
/* The scene under it is not pickable. */
void Solid(const R& r);
/* Whole lines for a width; the text's own breaks stay. */
std::vector<std::string> Wrap(pcui::Type t, const char* s, float w);
/* The same in as few lines, but these about as long as each other: no word alone in the last one. */
std::vector<std::string> WrapEven(pcui::Type t, const char* s, float w);
/* The confirm button at the bottom right of a box that waits for it.  turn: how far it is on its way to turning by
   itself, in thousandths (hud_shared.h): a line along its foot. */
void Advance(const R& box, int turn = 0);
void TurnLine(const R& box, int turn);
/* A prompt and what it does, on a small ground of its own; both return the width.  `mask`: the PS2 button a click on it
   presses, 0 none. */
float PromptW(int glyph, const char* label);
float PromptLabel(int glyph, float x, float mid, const char* label, int mask, bool on = false);
/* The party member of that name (1..), 0 somebody else. */
int MemberNamed(const char* name);
/* Somebody talks, and there is nothing to choose: the wheel opens the log. */
bool HudTalking();

/* ------------------------------------------------------------- what was said (log.cpp) */
void LogTake(const HudText& t);                 // this frame's windows
void LogCaption(const std::string& line);       // a movie's subtitle
void LogOpen(bool open);
bool LogUp();

/* ------------------------------------------------------------- the parts */
void TextDraw();               // dialog.cpp: windows, subtitles, choices
void MessageDraw();            // dialog.cpp: the battle's messages
void BattleDraw();             // battle.cpp
void ResultDraw();             // screens.cpp
void TitleDraw();              // screens.cpp
void PauseDraw();              // screens.cpp
void RadarDraw();              // hud.cpp
void PrintDraw();              // print.cpp
void AgwsDraw();               // agws.cpp: the A.G.W.S. Battle
void MarksDraw();              // marks.cpp: the buttons in the pictures of Xenocard and the casino
bool HudFighting();            // ... whose keys the keyboard and the mouse have now (xsg_input.h SetFight)
int HudPlayers();              // two in a minigame for two
int HudPads();                 // gamepads connected
bool HudLooking();             // the third-person camera turns with the mouse now (freecam.c)

}  // namespace xsgui
