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
    bool turbo = false;        // fast-forward is on (menu.cpp)
};
void HudDraw(const HudFrame& f);
void LogDraw(const HudFrame& f);   // while LogUp: over everything, with the menus' input
/* Hold to skip and a movie's own subtitles: over the game's screen fade, in any UI.  True when there is something. */
bool HudOverPoll();
void HudOverDraw(const HudFrame& f);
/* The battle's results: they are drawn over the blurred picture (pcui's backdrop). */
bool HudBackdrop();
/* A 4:3 picture whose ground the renderer runs on to the screen's sides: 1 the first logo before the title (over its own outer
   columns too), 2 Game Over's (HudTitle.logo 3 while it fades, .over while its menu is up); 0 none. */
int HudLogo();
/* The game's screen fade now: R G B, alpha << 24 (0x80 full).  It covers the HUD too. */
uint32_t HudFade();
/* The same, of the game's own fades only, not of an effect's screen mask (softer flashes leave those fades as they are). */
uint32_t HudOwnFade();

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
    const HudPoker* poker;
    const HudCasino* casino;
    const HudXenocard* xeno;
};
extern HudNow hud;

/* ------------------------------------------------------------- pieces its parts share (hud.cpp) */
using pcui::R;
using pcui::ui;
constexpr float kEdge = 40;    // from the window's top and foot, units; from its sides: ui.side
/* A place in the game's picture (512 x 448, sixteenths) in units. */
ImVec2 InPicture(float x16, float y16);
/* [display] frame_rate: what is on the screen lies between two pictures of the game's, drawn at these vblanks (older 0: the game's last one
   is), t past 1: on the way to the step after the newer one, as far again.  What marks a place in the picture (the target cursor, the damage
   numbers, the A.G.W.S. sight) goes along with it. */
void HudPicture(uint32_t older, uint32_t newer, float t);
/* How far the picture shown is on the way from the step drawn at vblank a to the one at b (past 1: ahead of b, up to 3); false: it does not say. */
bool HudMoment(uint32_t a, uint32_t b, float* u);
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
/* [display] text_size: what people say and subtitles, times the size of pcui::kTalk */
float TextK();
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
/* A minigame's own screen is up (the card game, the casino, poker): it covers the field, whose minimap and goal go at once,
   not fading over it. */
bool HudMinigame();

/* ------------------------------------------------------------- the field's map (minimap.cpp) */
void MinimapInit(void* shm_base);
bool MinimapPoll(uint32_t vsync);   // in HudPoll: true while the minimap has something to draw
void MinimapDraw();                 // in HudDraw
bool MinimapShown(pcui::R* r);      // it is on the screen, there (the radar's warning goes above it)
/* The minimap stands in for the radar in this room, shown or fading: when the game stops sending her place (a scene begins)
   the radar's disc must not come up where the minimap just went. */
bool MinimapHolds();
/* The large map: over everything, with the menus' input, while the game stands still (XSG_GPU_HOLD_MAP).  It can open
   while the player walks in the field (M, the map button, a click on the minimap). */
bool MapReady();
bool MapUp();
void MapOpen(bool open);
void MapDraw(const HudFrame& f);
/* The maps' colours, one meaning each (gold is the menus' focus: on the maps only the room chosen) */
namespace mapc {
constexpr ImU32 kYou = IM_COL32(255, 255, 255, 255);    // where the player is
constexpr ImU32 kFind = IM_COL32(240, 112, 172, 255);   // something still to find: finds left, containers
constexpr ImU32 kGoal = IM_COL32(176, 140, 255, 255);   // the story's goal
}  // namespace mapc
/* The player as the minimap last had them, in their room's own units; the containers it was sent (MAP_MARK_CHEST) */
bool MapWhere(float* x, float* z, float* facing);
int32_t MapMarks();
bool MapChest(int i, ImVec2* at);
/* The area map (areamap.cpp): the rooms of the place, laid out by levels (MapArea).  AreaView draws the chosen level in a
   rectangle, with the d-pad, the zoom and the mouse when `input`; fresh: as it was on coming in (the player's level). */
void AreaInit(void* shm_base);
void AreaPoll();
bool AreaReady();
bool AreaGoal(float* x, float* z);      // the first door on the way to the story's goal, in the player's room's units
/* The ways out of the player's room, in its own units (dx, dz: the way through); -1: the area map has not read the room */
struct AreaWay { float x, z, dx, dz; int kind, state, why, trigger; };
int AreaHereWays(AreaWay* out, int max);
const char* AreaWhyIcon(int why);       // a shut door's mark: a lock, a clock (the story), a hexagon (a Segment Address), a key, two arrows (the other side)
void MapLadder(ImVec2 c, float s, ImU32 col);   // pixels
void MapLift(ImVec2 c, float s, ImU32 col);
void AreaView(const pcui::R& r, bool input, bool fresh);
int AreaSheets();
/* The view of where the player is: its level, nothing chosen, all of it in sight (what AreaView does when fresh).  Before
   the tabs of a view's first frame, or their mark showed the level of the last time and slid over. */
void AreaToHere();
int* AreaSheet();                       // the level shown, for a row of tabs; AreaSheetChanged after it changed
void AreaSheetChanged();
int AreaChosen();    // the room chosen on the area map, -1: none
void AreaRoomCard(const pcui::R& r);    // the room chosen: its name, what is left, what stands there, its ways
void AreaLegend(const pcui::R& r);     // what the marks and colours of the level shown are, only those it has
float AreaLegendHeight(const pcui::R& r);   // the height the legend takes in r's width; 0: nothing to say
const char* AreaName();                 // the place's name as the game has it, "" none
const char* AreaHereName();             // the name of the room the leader is in, "" none
bool MapLevels(const pcui::R& r);      // tabs for the levels; false: there is one
void MapChests();                       // the hint and button that show the containers (display.minimap_chests)

/* ------------------------------------------------------------- what was said (log.cpp) */
void LogTake(const HudText& t);                 // this frame's windows
void LogCaption(const std::string& line);       // a movie's subtitle
void LogOpen(bool open);
bool LogUp();

/* ------------------------------------------------------------- the parts */
void TextDraw();               // dialog.cpp: windows, subtitles, choices
void TextLog(uint32_t frame);  // dialog.cpp, [debug] text_log: what the last frame's TextDraw drew, its text from the game's frame
void MessageDraw();            // dialog.cpp: the battle's messages
void BattleDraw();             // battle.cpp
void ResultDraw();             // screens.cpp
void TitleDraw();              // screens.cpp
void TitleScreen(const HudTitle& m);   // title.cpp: the title itself, not the end of a lost game
void PauseDraw();              // screens.cpp
void RadarDraw();              // hud.cpp
void PrintDraw();              // print.cpp
void AgwsDraw();               // agws.cpp: the A.G.W.S. Battle
void MarksDraw();              // marks.cpp: the buttons in the pictures of Xenocard and the casino
void PokerDraw();              // poker.cpp: the casino's poker, over the whole window
bool PokerWants(bool up);      // ... its pictures are to be sent (again)
void CasinoDraw();             // casino.cpp: the casino's menu, exchanges and slot machine, over the whole window
bool CasinoWants(const HudCasino* up);   // ... the pictures of the screen up are to be sent (again)
void XenoDraw();               // xenocard.cpp: the card game's table, over the whole window
void XenoPoll(HudShared* shm, const HudXenocard* up);   // ... the card pictures it wants, the card the pointer reads
bool HudFighting();            // ... whose keys the keyboard and the mouse have now (xsg_input.h SetFight)
int HudPlayers();              // two in a minigame for two
int HudPads();                 // gamepads connected
bool HudLooking();             // the third-person camera turns with the mouse now (freecam.c)

}  // namespace xsgui
