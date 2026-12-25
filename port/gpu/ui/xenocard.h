/* The card game's screens in the modern UI (xenocard.cpp the table, xenodeck.cpp the deck builder): what they share. */
#pragma once
#include <string>
#include <utility>
#include <vector>

#include "hud.h"

namespace xsgui {

void XenoDeckDraw();    // xenodeck.cpp: hud.xeno->screen == HUD_XC_DECK
void XenoSlotsDraw();   // xenoslots.cpp: HUD_XC_SLOTS
void XenoViewDraw();    // xenoview.cpp: HUD_XC_VIEW
void XenoPacksDraw();   // xenopacks.cpp: HUD_XC_PACKS
void XenoHelpDraw();    // xenohelp.cpp: HUD_XC_HELP
void XenoTutorialDraw();   // xenohelp.cpp: HUD_XC_TUTORIAL
void XenoFoesDraw();    // xenoslots.cpp: HUD_XC_FOES
void XenoTitleDraw();   // xenomenu.cpp: HUD_XC_TITLE

namespace xc {

extern const HudXenocard* g_x;   // this frame's
extern int g_hover_card;         // the card under the pointer this frame, whose text the game is asked for (-1 none)
extern double g_seen[HUD_XC_CARDS];   // when each card's picture was last drawn: the pictures wanted from the game

constexpr float kArt = 224.0f / 160.0f;   // a card's picture, wide over high
constexpr ImU32 k1P = IM_COL32(96, 150, 255, 255), k2P = IM_COL32(255, 104, 104, 255);
constexpr ImU32 kBattleCol = IM_COL32(110, 150, 214, 255), kEventCol = IM_COL32(104, 200, 150, 255),
                kSituationCol = IM_COL32(226, 172, 84, 255);

const HudXcCard* Card(int id);
int Type(int id);              // its record's: 1 battle, 2 event, 4 situation
ImU32 TypeCol(int id);
const char* TypeName(int id);
const char* AttrName(int bits);
bool HasHp(int id);            // a battle card but a weapon
const char* AttackName(int id);   // a battle card's attack type, null for others   // H R G M U, Any; null for others
void Cover(int id, const pcui::R& r, ImU32 tint);   // its picture, filling r
void Back(const pcui::R& r);   // a card face down
void Chip(float x, float mid, const char* icon, int v, ImU32 col, bool right);
void Face(const pcui::R& r, int id, int life, float lit);   // a card with its name (and HP, ATK when wide)
void Place(const pcui::R& r, const char* label);           // an empty place
void Detail(pcui::R r, int id);   // the card read in full, r.h grown to it
void Thumb(const pcui::R& r, int id, bool owned);   // xenodeck.cpp: a row's picture, its back while not found yet
int GlyphMask(int glyph);      // the PS2 button a glyph of the game's font stands for, as the pad's bits
int GlyphAt(const char* s);    // a button glyph at s (U+E0xx), 0 none
/* The game's own question (what it prints from top down, in 512 x 448, as buttons where it names pad buttons), over cx, cy;
   what is above y `bright` dimmed behind it (the table's hand below stays bright: the question is often about it) */
void Dialog(float cx, float cy, float field_w, int top = 60, float bright = -1);
/* xenoslots.cpp: what the game prints from y `top` on (512 x 448), line by line: a line's text, and the buttons it names
   with what each does */
struct PrintLine {
    std::string text;
    std::vector<std::pair<int, std::string>> keys;
};
std::vector<PrintLine> Printed(int top);
/* xenohelp.cpp: all but `win` covered with the card game's background: the game's own 3D shows through win */
void Around(const pcui::R& win);
/* xenomenu.cpp: a text of the game's screens without its colour runs' marks (0x7F and a digit, xsg_card_hud.c) */
std::string Plain(const char* s);
void MatchMenu(float cx, float cy);              // flow 6: the match's menu, over the table
void MatchEnd(const pcui::R& field, float mid);  // the match is over: the game's banner, the prize it prints

}  // namespace xc
}  // namespace xsgui
