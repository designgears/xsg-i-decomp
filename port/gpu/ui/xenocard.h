/* The card game's screens in the modern UI (xenocard.cpp the table, xenodeck.cpp the deck builder): what they share. */
#pragma once
#include "hud.h"

namespace xsgui {

void XenoDeckDraw();   // xenodeck.cpp: hud.xeno->screen == HUD_XC_DECK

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
/* The game's own question (what it prints from top down, in 512 x 448, as buttons where it names pad buttons), over cx, cy */
void Dialog(float cx, float cy, float field_w, int top = 60);

}  // namespace xc
}  // namespace xsgui
