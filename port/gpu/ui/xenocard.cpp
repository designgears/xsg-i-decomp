/* The card game's table in the modern UI.  See hud_shared.h HudXenocard: the game plays every rule and says what lies
 * on the table (src/ov10/xsg_card_hud.c); this lays it out flat over the whole window: the opponent's side above, ours
 * below, each with its standby column, its battlefield of two rows and its situation column, the hands at the top and
 * the foot, the piles at the left, the card under the cursor or the pointer read in full at the right.
 *
 * The cards' pictures are the game's own (224 x 160 each), asked for as they come on the table (HudShared.xeno_want)
 * and let go a while after they left it.  The pointer reports the cursor place under it (GPU_MOUSE_UI_XENOCARD,
 * zone * 16 + index as cgp.c CGPCursor2Area counts); a click there is the game's own CIRCLE on that place. */
#include "xenocard.h"

#include "../pcui/color_safe.h"
#include "../pcui/icons.h"
#include "art.h"
#include "gpu_ipc.h"
#include "pm.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

namespace xsgui {
using namespace pcui;

namespace xc {

const HudXenocard* g_x;
int g_hover_card = -1;
double g_seen[HUD_XC_CARDS];

const HudXcCard* Card(int id) { return id >= 0 && id < HUD_XC_CARDS ? &g_x->card[id] : nullptr; }
int Type(int id) { const HudXcCard* c = Card(id); return c ? c->rec[0] : 0; }
ImU32 TypeCol(int id) {
    switch (Type(id)) {
    case 2: return kEventCol;
    case 4: return kSituationCol;
    default: return kBattleCol;
    }
}
/* card_fread.c CardDisp: a battle card's HP shows unless it has bits past the five attributes (a weapon) */
bool HasHp(int id) { const HudXcCard* c = Card(id); return c && c->rec[0] == 1 && !((c->rec[2] | c->rec[3] << 8) & 0xFFE0); }
/* ... its attack type, + 0x13, in the order of the help's "four types" */
const char* AttackName(int id) {
    static const char* const kName[4] = {N_("Hand"), N_("Ballistic"), N_("Spread"), N_("Homing")};
    const HudXcCard* c = Card(id);
    return c && c->rec[0] == 1 && c->rec[0x13] >= 1 && c->rec[0x13] <= 4 ? _(kName[c->rec[0x13] - 1]) : nullptr;
}
const char* TypeName(int id) {
    switch (Type(id)) {
    case 1: return (Card(id)->rec[2] & 0x60) ? _("Weapon") : _("Battle");
    case 2: return _("Event");
    case 4: return _("Situation");
    default: return "";
    }
}
/* The attribute letters as the cards' texts name them (the order of card_fread.c CardDisp's icons) */
const char* AttrName(int bits) {
    switch (bits) {
    case 0x01: return "H";
    case 0x02: return "R";
    case 0x04: return "G";
    case 0x08: return "M";
    case 0x10: return "U";
    case 0x1f: return _("Any");
    default: return nullptr;
    }
}

ImTextureID Picture(int id) {
    if (id < 0 || id >= HUD_XC_CARDS) return ImTextureID(0);
    g_seen[id] = ui.t;
    return ArtImage(HUD_XC_PICTURES + uint32_t(id));
}

/* ------------------------------------------------------------- cards */
/* A card's picture filling r, cut to r's shape round its middle */
void Cover(int id, const R& r, ImU32 tint) {
    const ImTextureID t = Picture(id);
    if (!t) {
        GradV(r, IM_COL32(40, 52, 78, 255), IM_COL32(16, 22, 36, 255));
        return;
    }
    const float a = r.w / r.h;
    ImVec2 uv0{0, 0}, uv1{1, 1};
    if (a < kArt) {
        const float f = a / kArt;
        uv0.x = 0.5f - f * 0.5f, uv1.x = 0.5f + f * 0.5f;
    } else {
        const float f = kArt / a;
        uv0.y = 0.5f - f * 0.5f, uv1.y = 0.5f + f * 0.5f;
    }
    Image(uint64_t(t), r, uv0, uv1, tint);
}

/* The back of a card: deep blue, the game's diamond in its middle */
void Back(const R& r) {
    GradV(r, IM_COL32(30, 44, 86, 255), IM_COL32(12, 18, 40, 255));
    Stroke(r.in(4), IM_COL32(120, 160, 255, 70), 1.5f, 4);
    const float cx = r.cx(), cy = r.cy(), s = std::min(r.w, r.h) * 0.24f;
    const ImVec2 p[4] = {{cx, cy - s}, {cx + s * 0.7f, cy}, {cx, cy + s}, {cx - s * 0.7f, cy}};
    Poly(p, 4, IM_COL32(70, 120, 230, 120));
    Stroke(r, IM_COL32(0, 0, 0, 160), 1.5f);
}

/* The numbers in a card's corner: a small dark chip */
void Chip(float x, float mid, const char* icon, int v, ImU32 col, bool right) {
    char b[16];
    std::snprintf(b, sizeof b, "%d", v);
    const float w = 22 + TextW(kMicro, b) + 10;
    const R c{right ? x - w : x, mid - 13, w, 26};
    Round(c, IM_COL32(6, 10, 18, 220), 7);
    IconAt(icon, c.x + 13, mid, 16, col);
    Text(kMicro, c.x + 24, mid, c::kText, b);
}

/* A card on the table, its picture filling it, its name and numbers along its foot.  life: what it has left, -1 the
   card's own.  A narrow card (in a hand) has its name only: the panel at the right reads it in full. */
void Face(const R& r, int id, int life, float lit) {
    const HudXcCard* c = Card(id);
    if (!c) return;
    Fill(r.in(-2), IM_COL32(0, 0, 0, 140), 6);
    Cover(id, r, IM_COL32_WHITE);
    const bool wide = r.w > r.h;
    const float band = wide ? 44 : 40;
    GradV({r.x, r.b() - band - 26, r.w, band + 26}, IM_COL32(0, 0, 0, 0), IM_COL32(4, 7, 14, 240));
    const ImU32 col = TypeCol(id);
    Fill({r.x, r.y, r.w, 4}, col);
    Stroke(r, Mix(col, IM_COL32(0, 0, 0, 255), 0.35f), 1.5f);
    float right = r.r() - 6;
    if (wide && Type(id) == 1) {
        const float mid = r.b() - 20;
        Chip(right, mid, ic::kSword, c->rec[0x14], c::kCrit, true);
        right -= 22 + TextW(kMicro, "00") + 16;
        if (HasHp(id)) Chip(right, mid, ic::kHeart, life >= 0 ? life : c->rec[0x12], c::kHp, true);
        right -= 22 + TextW(kMicro, "00") + 16;
    }
    Text(wide ? kLabel : kMicro, r.x + 8, r.b() - (wide ? 20 : 16), c::kText, c->name, kL, right - r.x - 12);
    if (lit > 0.01f) Stroke(r.in(-3), Fade(c::kGold, lit), 3, 6);
}

/* An empty place: a recess with its number */
void Place(const R& r, const char* label) {
    Fill(r, IM_COL32(4, 7, 13, 110), 6);
    Stroke(r, IM_COL32(255, 255, 255, 22), 1.5f, 6);
    if (label) Text(kMicro, r.cx(), r.cy(), IM_COL32(255, 255, 255, 46), label, kC);
}

/* ------------------------------------------------------------- the layout */
struct Lay {
    R msg, piles[2], field, detail, phases;
    R hand[2];
    R standby[2][4], battle[2][4], situation[2][4];
};

/* The table across the window: the piles at the left, the field in the middle, the card read at the right.  The battle
   cards are as wide as their pictures and as tall as two sides of two rows let them be; a narrow window makes them
   smaller. */
Lay Layout() {
    Lay l;
    const R page = ui.page;
    const float gap = 10, side_gap = 16, col_min = 190, col_max = 300;
    const float detail_w = std::clamp(page.w * 0.24f, 300.0f, 450.0f);
    // wide enough for two counts a row with their names (Piles), as far as 270: larger text grows them
    const float chip = 10 + std::max(TextW(kMicro, _("Deck")), TextW(kMicro, _("Hand"))) + 8 + TextW(kNum, "00") + 10 + 6;
    const float piles_w = std::clamp(std::max(page.w * 0.14f, 32 + 2 * chip), 180.0f, 270.0f);
    const float room = page.w - detail_w - piles_w - 2 * 28;
    float ch = 158, cw = std::round(ch * kArt);
    if (room < 2 * col_min + 2 * side_gap + 2 * cw + gap) {
        cw = std::floor((room - 2 * col_min - 2 * side_gap - gap) / 2);
        ch = std::round(cw / kArt);
    }
    const float col_w = std::min(col_max, (room - 2 * cw - gap - 2 * side_gap) / 2);
    const float field_w = 2 * col_w + 2 * side_gap + 2 * cw + gap;
    const float fx = page.x + piles_w + 28 + (room - field_w) * 0.5f;
    const float sh = 2 * ch + gap, top0 = 166, top1 = top0 + sh + 64;   // the two sides' fields, the phases between
    const float row_h = (sh - 3 * 8) / 4;
    l.field = {fx, top0, field_w, top1 + sh - top0};
    l.phases = {fx, top0 + sh + 10, field_w, 44};
    l.msg = {fx, 18, field_w, 52};
    for (int s = 0; s < 2; ++s) {
        const float y0 = s == 0 ? top1 : top0;
        const float bx = fx + col_w + side_gap;
        // our front row (battle 0, 1) is the upper of our two, next to the line; theirs the lower, seen from our side
        for (int i = 0; i < 4; ++i) {
            const int row = s == 0 ? i / 2 : 1 - i / 2, col = s == 0 ? i % 2 : 1 - i % 2;
            l.battle[s][i] = {bx + float(col) * (cw + gap), y0 + float(row) * (ch + gap), cw, ch};
            // standby: ours at the left, theirs at the right; the first of each next to the middle line
            const int k = s == 0 ? i : 3 - i;
            const float sy = y0 + float(k) * (row_h + 8);
            l.standby[s][i] = {s == 0 ? fx : fx + field_w - col_w, sy, col_w, row_h};
            l.situation[s][i] = {s == 0 ? fx + field_w - col_w : fx, sy, col_w, row_h};
        }
    }
    l.hand[0] = {fx, 1080 - 24 - 150, field_w, 150};
    l.hand[1] = {fx, 82, field_w, 72};
    l.piles[1] = {page.x, top0, piles_w, sh};
    l.piles[0] = {page.x, top1, piles_w, sh};
    l.detail = {page.r() - detail_w, top0, detail_w, 0};
    return l;
}

/* ------------------------------------------------------------- the parts */
/* Where the cursor stands, as a place on the table (cgp.c CGPCursor2Pos's areas): side, what, index */
struct Spot { int side = -1, what = -1, i = -1; };   // what: 0 hand, 1 battle, 2 standby, 3 situation, 4 junk
Spot CursorSpot() {
    const HudXenocard& x = *g_x;
    Spot s;
    for (int i = 0; i < 2; ++i)
        if (x.junk_step[i]) return {i, 4, 0};
    switch (x.cursor_area) {
    case 0: s = {1, 0, x.cursor_slot}; break;
    case 2: s = {1, 2, x.cursor_slot}; break;
    case 3: s = {1, 3, x.cursor_slot}; break;
    case 4: s = {1, 1, x.cursor_slot}; break;
    case 5: s = {0, 1, x.cursor_slot}; break;
    case 6: s = {0, 2, x.cursor_slot}; break;
    case 7: s = {0, 3, x.cursor_slot}; break;
    case 9: s = {0, 0, x.cursor_slot}; break;
    default: break;
    }
    return s;
}
/* The cursor place (zone * 16 + index) of a place on the table: the inverse of CGPCursor2Area */
int Target(int side, int what, int i) {
    if (what == 0) return (side == 0 ? 9 : 0) * 16 + i;
    if (side == 0) {
        if (what == 1) return (i < 2 ? 5 : 7) * 16 + 1 + (i & 1);
        return (5 + i) * 16 + (what == 2 ? 0 : 3);
    }
    if (what == 1) return (i < 2 ? 3 : 1) * 16 + 2 - (i & 1);   // CGPCursor2Pos: index 5 - ci - zone
    return (4 - i) * 16 + (what == 2 ? 3 : 0);
}

/* A place's look: the cursor on it, the pointer over it; the pointer's card is the one read at the right */
float Lit(const R& r, int side, int what, int i, int card) {
    const Spot s = CursorSpot();
    bool cur = s.side == side && s.what == what && s.i == i;
    if (g_x->strip_side >= 0) cur = what == 0 && side == g_x->strip_side && i == g_x->strip_at;   // a card of a hand to choose
    const int target = Target(side, what, i);
    const bool over = Hovered(GPU_MOUSE_UI_XENOCARD, target);
    if (over && card >= 0) g_hover_card = card;
    Hot(r, GPU_MOUSE_UI_XENOCARD, target);
    const float lit = Ease(Key("xc lit", side * 64 + what * 16 + i), cur ? 1.0f : over ? 0.45f : 0.0f, 14);
    if (lit > 0.01f) Glow(r.cx(), r.cy(), r.w * 0.62f, r.h * 0.62f, Fade(c::kGold, 0.22f * lit));
    return lit;
}

void Slot(const R& r, const HudXcSlot& s, int side, int what, int i, const char* label) {
    const float lit = Lit(r, side, what, i, s.card);
    if (s.card < 0) {
        Place(r, label);
        if (lit > 0.01f) Stroke(r.in(-3), Fade(c::kGold, lit), 3, 6);
        return;
    }
    Face(r, s.card, s.life, lit);
    if (s.top >= 0 && s.top != s.card) {   // a weapon on it: its picture in a corner
        const R w{r.r() - 44, r.y + 10, 38, 38 / kArt};
        Fill(w.in(-2), IM_COL32(0, 0, 0, 200), 4);
        Cover(s.top, w, IM_COL32_WHITE);
        if (s.stack > 1) {
            char b[16];
            std::snprintf(b, sizeof b, "+%d", s.stack);
            Text(kMicro, w.x - 4, w.cy(), c::kText, b, kRt);
        }
    }
}

/* A row of the standby or situation column: picture, name, and the turns or HP left */
void Row(const R& r, int card, int life, int turns, int side, int what, int i, const char* empty) {
    const float lit = Lit(r, side, what, i, card);
    if (card < 0) {
        Place(r, empty);
    } else {
        Fill(r, IM_COL32(14, 20, 34, 235), 6);
        const R pic{r.x, r.y, r.h * kArt, r.h};
        Cover(card, pic, IM_COL32_WHITE);
        Fill({r.x, r.y, 3, r.h}, TypeCol(card));
        Text(kMicro, pic.r() + 8, r.cy() - 10, c::kText, Card(card)->name, kL, r.r() - pic.r() - 14);
        char b[96];
        if (turns > 0 && turns < 100) TF(b, sizeof b, "%d left", turns);
        // TR: HP is the card's hit points
        else if (life >= 0 && Type(card) == 1) TF(b, sizeof b, "HP %d", life);
        else b[0] = 0;
        Text(kMicro, pic.r() + 8, r.cy() + 12, c::kText3, b);
        Stroke(r, IM_COL32(255, 255, 255, 20), 1.5f, 6);
    }
    if (lit > 0.01f) Stroke(r.in(-3), Fade(c::kGold, lit), 3, 6);
}

void Side(const Lay& l, int s) {
    const HudXcSide& d = g_x->side[s];
    static const char* const kNum[4] = {"1", "2", "3", "4"};
    for (int i = 0; i < 4; ++i) {
        Slot(l.battle[s][i], d.battle[i], s, 1, i, kNum[i]);
        Row(l.standby[s][i], d.standby[i].card, d.standby[i].life, 0, s, 2, i, i == 0 ? _("STANDBY") : nullptr);
        Row(l.situation[s][i], d.situation[i], -1, d.situation_turns[i], s, 3, i, i == 0 ? _("SITUATION") : nullptr);
    }
}

/* Our hand along the foot, face up; theirs along the top, face down (but to 2P in a match of two, when it is theirs) */
void Hand(const Lay& l, int s) {
    const HudXcSide& d = g_x->side[s];
    const int n = std::min<int>(d.hand_n, HUD_XC_HAND);
    const R& box = l.hand[s];
    const float h = box.h, w = std::round(h * 0.72f);
    const float step = n > 1 ? std::min(w + 10, (box.w - w) / float(n - 1)) : 0;
    const float x0 = box.cx() - (step * float(n - 1) + w) * 0.5f;
    for (int i = 0; i < n; ++i) {
        const R r{x0 + step * float(i), box.y, w, h};
        const bool up = d.hand[i] >= 0;   // the game leaves out what the player is not to see
        const float lit = Lit(r, s, 0, i, up ? d.hand[i] : -1);
        if (up) Face(r, d.hand[i], -1, lit);
        else {
            Back(r);
            if (lit > 0.01f) Stroke(r.in(-3), Fade(c::kGold, lit), 3, 6);
        }
    }
}

/* A side's piles: whose side it is, the deck, hand, junk and lost counts, and the junk's top card, which the cursor and
   a click open */
void Piles(const R& r, int s) {
    const HudXcSide& d = g_x->side[s];
    Panel(r);
    const ImU32 col = s == 0 ? k1P : k2P;
    Fill({r.x, r.y, 4, r.h}, col);
    // TR: 1P and 2P are the two players' sides, as the game names them
    Text(kHead, r.x + 22, r.y + 32, col, s == 0 ? _("1P") : _("2P"));
    const int p = g_x->phase;
    if (p >= 0 && p <= 13 && (p >= 7) == (s == 1)) {
        const float w = TextW(kMicro, _("PLAYING")) + 22;
        Round({r.r() - 16 - w, r.y + 19, w, 26}, Fade(col, 0.28f), 6);
        Text(kMicro, r.r() - 16 - w * 0.5f, r.y + 32, c::kText, _("PLAYING"), kC);
    }
    struct { const char* name; const char* icon; int v; } cell[4] = {
        {N_("Deck"), ic::kCards, d.deck_n}, {N_("Hand"), ic::kHandFist, d.hand_n}, {N_("Junk"), ic::kTrash, d.junk_n}, {N_("Lost"), ic::kClockCounterClockwise, d.lost_n}};
    const float cw = (r.w - 32) / 2;
    for (int i = 0; i < 4; ++i) {
        const R c{r.x + 16 + float(i % 2) * cw, r.y + 58 + float(i / 2) * 50, cw - 6, 44};
        Round(c, IM_COL32(4, 7, 13, 120), 6);
        // Larger text ([display] text_size, a small screen) gives up the icon first, then the name shrinks to fit
        const float nw = TextW(kNum, std::to_string(cell[i].v).c_str()), name = TextW(kMicro, _(cell[i].name));
        const bool icon = 34 + name + 8 + nw + 10 <= c.w;
        const float lx = c.x + (icon ? 34 : 10);
        const bool low = i == 0 && cell[i].v <= 5, sign = low && safe::On();   // [display] color_safe: the red, as a sign
        if (sign) Stroke(c, Fade(c::kWarn, 0.7f), 1.5f, 6);
        if (icon) IconAt(sign ? ic::kWarning : cell[i].icon, c.x + 18, c.cy(), 18, sign ? c::kWarn : c::kText3);
        Text(kMicro, lx, c.cy(), c::kText3, _(cell[i].name), kL, c.r() - 10 - nw - 8 - lx);
        Num(kNum, c.r() - 10, c.cy(), low ? c::kWarn : c::kText, cell[i].v);
    }
    // the junk pile: its newest card
    const float top = r.y + 58 + 100 + 8;
    const float h = std::min(r.b() - top - 16, (r.w - 32) / kArt);
    const R pile{r.x + 16, top, h * kArt, h};
    const int n = std::min<int>(d.junk_n, HUD_XC_PILE);
    const int card = n > 0 ? d.junk[n - 1] : -1;
    const bool cur = g_x->junk_step[s] != 0;
    const bool over = Hovered(GPU_MOUSE_UI_XENOCARD, HUD_XC_JUNK + s);
    if (over && card >= 0) g_hover_card = card;
    if (card >= 0) Hot(pile, GPU_MOUSE_UI_XENOCARD, HUD_XC_JUNK + s);
    const float lit = Ease(Key("xc junk", s), cur ? 1.0f : over && card >= 0 ? 0.45f : 0.0f, 14);
    if (card < 0) {
        Place(pile, _("JUNK"));
        return;
    }
    if (n > 1) Fill({pile.x + 5, pile.y - 5, pile.w, pile.h}, IM_COL32(30, 40, 60, 255), 6);   // the cards under it
    Face(pile, card, -1, lit);
}

/* Looking through a junk pile (the cursor's CIRCLE on it): its cards in a row over the middle of the table, oldest
   first, the one looked at lit and read at the right */
void JunkBrowse(const Lay& l) {
    int s = -1;
    for (int i = 0; i < 2; ++i) if (g_x->junk_step[i] == 2) s = i;
    if (s < 0) return;
    const HudXcSide& d = g_x->side[s];
    const int n = std::min<int>(d.junk_n, HUD_XC_PILE), at = std::clamp(g_x->junk_at[s], 0, std::max(n - 1, 0));
    const float keep = ui.a, in = In(Key("xc junk browse", s), 0.18f);
    ui.a *= in;
    Fill({0, 0, ui.W, ui.H}, IM_COL32(0, 0, 0, 90));
    const R band{l.field.x - 20, l.phases.cy() - 140 + (1 - Out(in)) * 14, l.field.w + 40, 280};
    Fill(band, IM_COL32(10, 15, 26, 235));   // the field under it would show through a panel alone
    Panel(band);
    Edge(band, 12);
    Fill({band.x, band.y, band.w, 4}, s == 0 ? k1P : k2P);
    char title[96];
    // TR: %s is 1P or 2P, the player's side as the game names it
    TF(title, sizeof title, "%s's junk", s == 0 ? _("1P") : _("2P"));
    Text(kHead, band.x + 28, band.y + 36, c::kText, title);
    char count[96];
    TF(count, sizeof count, "%d of %d", at + 1, n);
    Text(kLabel, band.x + 28 + TextW(kHead, title) + 16, band.y + 38, c::kText3, count);
    const float back = PromptW(PM_GLYPH_CROSS, _("Back"));
    PromptLabel(PM_GLYPH_CROSS, band.r() - 24 - back, band.y + 36, _("Back"), 0x40);
    const float ch = 168, cw = std::round(ch * kArt), step = cw + 12;
    const R row{band.x + 24, band.y + 76, band.w - 48, ch};
    const int vis = std::max(1, int((row.w + 12) / step));
    const int first = std::clamp(at - vis / 2, 0, std::max(0, n - vis));
    const float scroll = Ease(Key("xc junk scroll", s), float(first), 12);
    PushClip(row.in(-6));
    for (int k = 0; k < n; ++k) {
        const R r{row.x + (float(k) - scroll) * step, row.y, cw, ch};
        if (r.r() < row.x - step || r.x > row.r() + step) continue;
        const bool over = Hovered(GPU_MOUSE_UI_XENOCARD, HUD_XC_JUNK_CARD + s * 64 + k);
        if (over) g_hover_card = d.junk[k];
        Hot(r, GPU_MOUSE_UI_XENOCARD, HUD_XC_JUNK_CARD + s * 64 + k);
        const float lit = Ease(Key("xc junk lit", s * 64 + k), k == at ? 1.0f : over ? 0.45f : 0.0f, 14);
        if (lit > 0.01f) Glow(r.cx(), r.cy(), r.w * 0.6f, r.h * 0.6f, Fade(c::kGold, 0.2f * lit));
        Face(r, d.junk[k], -1, lit);
    }
    PopClip();
    ui.a = keep;
}

/* The seven phases of the turn, the one being played lit in its side's colour */
void Phases(const R& r) {
    static const char* const kName[7] = {N_("DRAW"), N_("MOVE"), N_("EVENT"), N_("SET"), N_("BLOCK"), N_("BATTLE"), N_("ADJUST")};
    const int p = g_x->phase;
    const bool on = p >= 0 && p <= 13;
    const int side = p >= 7 ? 1 : 0, cur = on ? p % 7 : -1;
    const ImU32 col = side ? k2P : k1P;
    char turn[96];
    TF(turn, sizeof turn, "TURN %d", g_x->turn);
    const float tw = TextW(kLabel, turn) + 40;
    const R t{r.x, r.cy() - 20, tw, 40};
    Round(t, IM_COL32(6, 10, 18, 200), 8);
    Text(kLabel, t.cx(), t.cy(), c::kGold, turn, kC);
    const float x0 = t.r() + 16, w = (r.r() - x0 - 6 * 6) / 7;
    for (int i = 0; i < 7; ++i) {
        const R b{x0 + float(i) * (w + 6), r.cy() - 18, w, 36};
        const float lit = Ease(Key("xc phase", i), i == cur ? 1.0f : 0.0f, 10);
        Round(b, Mix(IM_COL32(10, 15, 26, 210), Mix(col, IM_COL32(0, 0, 0, 255), 0.25f), lit), 7);
        if (i < cur) Round({b.x + 8, b.b() - 5, b.w - 16, 2}, Fade(col, 0.6f), 1);
        Text(kMicro, b.cx(), b.cy(), Mix(i < cur ? c::kText2 : c::kText3, c::kText, lit), _(kName[i]), kC);
    }
}

/* The game's line at the top */
void Message(const R& r) {
    const char* m = g_x->mess;
    if (!*m) return;
    const float keep = ui.a;
    ui.a *= In(Key("xc msg", int(std::hash<std::string>{}(m) & 0x7fffffff)), 0.2f);
    Panel(r);
    const int p = g_x->phase;
    Fill({r.x, r.y, 4, r.h}, p >= 7 && p <= 13 ? k2P : k1P);
    Text(kBody, r.cx(), r.cy(), c::kText, m, kC, r.w - 40);
    ui.a = keep;
}

/* The card read in full: its picture, its name, what it is, its numbers and its text */
void Detail(R r, int id) {
    const HudXcCard* c = Card(id);
    if (!c || r.w < 200) return;
    const float keep = ui.a;
    ui.a *= In(Key("xc detail", id), 0.15f);
    const R pic{r.x + 16, r.y + 16, r.w - 32, (r.w - 32) / kArt};
    float y = pic.b() + 16;
    const char* text = g_x->read == id ? g_x->text : "";
    const float th = *text ? Para(kBody, r.x + 20, 0, r.w - 40, 0, text, 99, false) : 0;
    r.h = y - r.y + 44 + 34 + 52 + 40 + th + 20;
    Panel(r);
    Fill({r.x, r.y, r.w, 4}, TypeCol(id));
    Cover(id, pic, IM_COL32_WHITE);
    Stroke(pic, IM_COL32(255, 255, 255, 30), 1.5f);
    Text(kHead, r.x + 20, y + 22, c::kText, c->name, kL, r.w - 40);
    y += 52;
    const int attr = c->rec[2] | c->rec[3] << 8;
    const char *a = AttrName(attr & 0x1f), *at = AttackName(id);
    // TR: "Battle card", then the attribute letters, then the attack type ("Hand attack")
    std::string kind = TS("%s card", TypeName(id));
    if (a) kind += "  \xc2\xb7  " + std::string(a);
    if (at) kind += TS("  \xc2\xb7  %s attack", at);
    Text(kLabel, r.x + 20, y, TypeCol(id), kind.c_str());
    y += 34;
    float x = r.x + 20;
    auto stat = [&](const char* icon, const char* name, int v, ImU32 col) {
        char b[16];
        std::snprintf(b, sizeof b, "%d", v);
        IconAt(icon, x + 12, y + 2, 22, col);
        Text(kLabel, x + 30, y + 2, c::kText3, name);
        x += 30 + TextW(kLabel, name) + 8;
        Text(kNum, x, y + 2, c::kText, b);
        x += TextW(kNum, b) + 26;
    };
    if (Type(id) == 1) {
        // TR: HP is the card's hit points
        if (HasHp(id)) stat(ic::kHeart, _("HP"), c->rec[0x12], c::kHp);
        // TR: ATK is the card's attack
        stat(ic::kSword, _("ATK"), c->rec[0x14], c::kCrit);
    }
    stat(ic::kCards, _("Cost"), c->rec[0x10], c::kText2);
    y += 40;
    // the requirements: the attributes the battlefield must hold to play it
    x = r.x + 20;
    Text(kLabel, x, y, c::kText3, _("Requires"));
    x += TextW(kLabel, _("Requires")) + 14;
    int any = 0;
    for (int i = 0; i < 4; ++i) {
        const char* n = AttrName(c->rec[4 + i]);
        if (!n) continue;
        const float w = TextW(kLabel, n) + 20;
        Round({x, y - 14, w, 28}, IM_COL32(40, 56, 92, 230), 6);
        Text(kLabel, x + w * 0.5f, y, c::kText, n, kC);
        x += w + 6;
        ++any;
    }
    if (!any) Text(kLabel, x, y, c::kText2, _("nothing"));
    y += 30;
    if (*text) Para(kBody, r.x + 20, y, r.w - 40, c::kText2, text);
    ui.a = keep;
}

/* The PS2 button a glyph of the game's font stands for (pm.h PM_GLYPH_*), as the pad's bits: a click on it presses it */
int GlyphMask(int glyph) {
    static const struct { int g, m; } k[] = {{PM_GLYPH_CIRCLE, 0x20}, {PM_GLYPH_CROSS, 0x40}, {PM_GLYPH_SQUARE, 0x80}, {PM_GLYPH_TRIANGLE, 0x10},
                                             {PM_GLYPH_L1, 4}, {PM_GLYPH_R1, 8}, {PM_GLYPH_L2, 1}, {PM_GLYPH_R2, 2},
                                             {PM_GLYPH_START, 0x800}, {PM_GLYPH_SELECT, 0x100}};
    for (auto& e : k) if (e.g == glyph) return e.m;
    return 0;
}
/* A button glyph at s (U+E0xx), 0 none */
int GlyphAt(const char* s) {
    return uint8_t(s[0]) == 0xee && uint8_t(s[1]) == 0x80 && s[2] ? 0xE000 | (uint8_t(s[2]) & 0x3f) : 0;
}

/* The panel for a card of the opponent's hand: its back, and how many they hold */
void Hidden(R r) {
    if (r.w < 200) return;
    const float keep = ui.a;
    ui.a *= In(Key("xc detail", -1), 0.15f);
    const R pic{r.x + 16, r.y + 16, r.w - 32, (r.w - 32) / kArt};
    r.h = pic.h + 32 + 80;
    Panel(r);
    Fill({r.x, r.y, r.w, 4}, k2P);
    const float ch = pic.h - 40, cw = std::round(ch * 0.72f);
    Fill(pic, IM_COL32(4, 7, 13, 150));
    Back({pic.cx() - cw * 0.5f, pic.y + 20, cw, ch});
    char b[96];
    // TR: 2P is the second player's side, the opponent's here
    TFN(b, sizeof b, g_x->side[1].hand_n, "2P's hand  \xc2\xb7  %d card", "2P's hand  \xc2\xb7  %d cards", g_x->side[1].hand_n);
    Text(kHead, r.x + 20, pic.b() + 40, c::kText, _("Face down"));
    Text(kLabel, r.x + 20, pic.b() + 76, c::kText3, b);
    ui.a = keep;
}

/* The game's own boxes (a question, the hand to keep): what it prints below the top line, in a panel of ours over the
   middle of the table.  Its first line in a colour of its own is the box's title; a line of buttons ("<circle> Keep
   <cross> Exchange") becomes buttons a click presses. */
void Dialog(float cx, float cy, float field_w, int top, float bright) {
    // looking through a junk pile, the game only names it ("Junk"): the browser says so itself
    if (!hud.print || g_x->junk_step[0] == 2 || g_x->junk_step[1] == 2) return;
    const HudPrint& p = *hud.print;
    struct Ln { std::string text; uint32_t rgb; std::vector<std::pair<int, std::string>> keys; };
    std::vector<Ln> lines;
    for (int i = 0; i < p.n && i < HUD_RUNS;) {
        int n = 1;
        while (i + n < p.n && i + n < HUD_RUNS && p.run[i + n].more) ++n;
        if (p.run[i].y >= top) {   // above it: the top line, which Message writes (the deck builder's lists)
            Ln ln{"", p.run[i].rgb, {}};
            for (int j = 0; j < n; ++j) ln.text += p.pool + p.run[i + j].at;
            for (const char* s = ln.text.c_str(); *s;) {
                if (const int g = GlyphAt(s)) {
                    s += 3;
                    const char* e = s;
                    while (*e && !GlyphAt(e)) ++e;
                    std::string label(s, e);
                    while (!label.empty() && label.front() == ' ') label.erase(label.begin());
                    while (!label.empty() && label.back() == ' ') label.pop_back();
                    ln.keys.emplace_back(g, label);
                    s = e;
                } else {
                    ++s;
                }
            }
            if (ln.text.find_first_not_of(' ') != std::string::npos) lines.push_back(std::move(ln));
        }
        i += n;
    }
    if (lines.empty()) return;
    const bool titled = lines.size() > 1 && lines[0].keys.empty() && lines[0].rgb != 0xffffff && lines[0].rgb != 0;
    const float w = std::clamp(field_w * 0.62f, 560.0f, 760.0f), tw = w - 80;
    float h = 64;
    for (size_t i = 0; i < lines.size(); ++i) {
        const Ln& ln = lines[i];
        if (!ln.keys.empty()) h += 70;
        else if (i == 0 && titled) h += 56;
        else h += Para(kBody, 0, 0, tw, 0, ln.text.c_str(), 99, false) + 4;
    }
    const R box{cx - w * 0.5f, cy - h * 0.5f, w, h};
    const float keep = ui.a, in = In(Key("xc dialog", int(lines.size())), 0.18f);
    ui.a *= in;
    if (bright < 0) {
        Fill({0, 0, ui.W, ui.H}, IM_COL32(0, 0, 0, 110));
    } else {   // fading out above the hand, no edge across the table
        Fill({0, 0, ui.W, bright - 48}, IM_COL32(0, 0, 0, 60));
        GradV({0, bright - 48, ui.W, 48}, IM_COL32(0, 0, 0, 60), IM_COL32(0, 0, 0, 0));
    }
    const R b{box.x, box.y + (1 - Out(in)) * 16, box.w, box.h};
    Fill(b, IM_COL32(10, 15, 26, 235));
    Panel(b);
    Edge(b, 12);
    float y = b.y + 36;
    for (size_t i = 0; i < lines.size(); ++i) {
        const Ln& ln = lines[i];
        if (!ln.keys.empty()) {
            float kw = -16;
            for (auto& k : ln.keys) kw += PromptW(k.first, k.second.c_str()) + 16;
            float x = b.cx() - kw * 0.5f;
            for (auto& k : ln.keys) x += PromptLabel(k.first, x, y + 34, k.second.c_str(), GlyphMask(k.first)) + 16;
            y += 70;
        } else if (i == 0 && titled) {
            Text(kHead, b.x + 40, y + 10, c::kGold, ln.text.c_str());
            y += 56;
        } else {
            y += Para(kBody, b.x + 40, y, tw, c::kText, ln.text.c_str()) + 4;
        }
    }
    ui.a = keep;
}

/* The keys along the foot, against the right edge */
void Foot() {
    float right = ui.page.r();
    auto key = [&](int glyph, const char* label, int mask) {
        right -= PromptW(glyph, label);
        PromptLabel(glyph, right, 1080 - 40 - 12, label, mask);
        right -= 14;
    };
    key(PM_GLYPH_START, _("Menu"), 0x800);
    key(PM_GLYPH_SELECT, _("Help"), 0x100);
    key(PM_GLYPH_SQUARE, _("End phase"), 0x80);
}

/* The table: dark slate, our half lit faintly blue, theirs red */
void Table(const Lay& l) {
    Fill({0, 0, ui.W, ui.H}, IM_COL32(9, 12, 20, 255));
    const float mid = l.phases.cy();
    GradV({0, mid, ui.W, ui.H - mid}, IM_COL32(18, 30, 58, 255), IM_COL32(8, 12, 24, 255));
    GradV({0, 0, ui.W, mid}, IM_COL32(10, 12, 22, 255), IM_COL32(44, 18, 26, 255));
    Glow(ui.W * 0.5f, mid, ui.W * 0.5f, 220, IM_COL32(120, 140, 200, 26));
    Line(l.field.x - 40, mid, l.field.r() + 40, mid, IM_COL32(255, 255, 255, 20));
    GradH({0, 0, ui.W * 0.18f, ui.H}, IM_COL32(0, 0, 0, 140), IM_COL32(0, 0, 0, 0));
    GradH({ui.W * 0.82f, 0, ui.W * 0.18f, ui.H}, IM_COL32(0, 0, 0, 0), IM_COL32(0, 0, 0, 140));
}

}  // namespace xc

using namespace xc;

void XenoDraw() {
    g_x = hud.xeno;
    g_hover_card = -1;
    if (g_x->screen == HUD_XC_DECK) {
        XenoDeckDraw();
        return;
    }
    if (g_x->screen == HUD_XC_SLOTS) {
        XenoSlotsDraw();
        return;
    }
    if (g_x->screen == HUD_XC_VIEW) {
        XenoViewDraw();
        return;
    }
    if (g_x->screen == HUD_XC_PACKS) {
        XenoPacksDraw();
        return;
    }
    if (g_x->screen == HUD_XC_HELP) {
        XenoHelpDraw();
        return;
    }
    if (g_x->screen == HUD_XC_TUTORIAL) {
        XenoTutorialDraw();
        return;
    }
    if (g_x->screen == HUD_XC_FOES) {
        XenoFoesDraw();
        return;
    }
    if (g_x->screen == HUD_XC_TITLE) {
        XenoTitleDraw();
        return;
    }
    const Lay l = Layout();
    const float keep = ui.a;
    ui.a *= In(Key("xc", 1), 0.3f);
    Table(l);
    Message(l.msg);
    Hand(l, 1);
    Side(l, 1);
    Side(l, 0);
    Phases(l.phases);
    Hand(l, 0);
    Piles(l.piles[1], 1);
    Piles(l.piles[0], 0);
    JunkBrowse(l);
    // the cursor on the opponent's hand: those cards are face down to us, as on the PS2 table
    const Spot at = CursorSpot();
    const bool hidden = at.side == 1 && at.what == 0 && g_x->cursor_card < 0;
    if (g_hover_card >= 0) Detail(l.detail, g_hover_card);
    else if (hidden) Hidden(l.detail);
    else Detail(l.detail, g_x->cursor_card);
    if (g_x->flow == 6) {
        MatchMenu(l.field.cx(), l.phases.cy());
    } else if (g_x->ended) {
        MatchEnd(l.field, l.phases.cy());
    } else {
        Dialog(l.field.cx(), l.phases.cy(), l.field.w, 60, l.hand[0].y - 12);
        Foot();
    }
    ui.a = keep;
}

/* The pictures the table shows, wanted from the game; those not on it for a few seconds let go.  The card under the
   pointer: its text asked for.
   A picture let go is not wanted again for a moment, and not at all until it is drawn again: the game forgets it sent one
   only when it sees its bit clear (hud_xenocard.c xsg_xeno_wants), and a bit cleared and set again within one of its
   frames was never seen so.  It then never sent the picture again: a card with no picture for the rest of the match
   (card 0, Lv 1 Shion, most often: the cursor's card is 0 on the screens before a match, wanted and let go there). */
void XenoPoll(HudShared* shm, const HudXenocard* up) {
    constexpr double kClear = 0.3;      // seconds: several of the game's frames
    static double gone_at = -1;
    static bool held[HUD_XC_CARDS];
    static double let_go[HUD_XC_CARDS];
    __atomic_store_n(&shm->xeno_read, up ? g_hover_card : -1, __ATOMIC_RELEASE);
    if (!up) {
        if (gone_at < 0) gone_at = ui.t;
        if (ui.t - gone_at < 10) return;
    } else {
        gone_at = -1;
    }
    auto want = [&](int id) {
        if (id >= 0 && id < HUD_XC_CARDS && !held[id] && (!let_go[id] || g_seen[id] > let_go[id] + kClear)) held[id] = true, g_seen[id] = ui.t;
    };
    if (up)
        for (const HudXcSide& s : up->side) {
            for (int i = 0; i < s.hand_n && i < HUD_XC_HAND; ++i) want(s.hand[i]);
            for (int i = 0; i < s.junk_n && i < HUD_XC_PILE; ++i) want(s.junk[i]);
            for (int i = 0; i < 4; ++i) {
                want(s.battle[i].card), want(s.battle[i].top), want(s.standby[i].card), want(s.situation[i]);
            }
        }
    if (up) want(up->cursor_card);
    for (int i = 0; i < HUD_XC_CARDS; ++i)   // and what the other screens drew (the deck builder's rows)
        if (up && g_seen[i] > 0 && ui.t - g_seen[i] < 1 && g_seen[i] > let_go[i] + kClear) held[i] = true;
    uint32_t bits[(HUD_XC_CARDS + 31) / 32] = {};
    for (int i = 0; i < HUD_XC_CARDS; ++i) {
        if (held[i] && (!up || ui.t - g_seen[i] > 12)) {
            held[i] = false;
            let_go[i] = ui.t;
            ArtImageDrop(HUD_XC_PICTURES + uint32_t(i));
        }
        if (held[i]) bits[i >> 5] |= 1u << (i & 31);
    }
    for (int i = 0; i < (HUD_XC_CARDS + 31) / 32; ++i) __atomic_store_n(&shm->xeno_want[i], bits[i], __ATOMIC_RELEASE);
}

}  // namespace xsgui
