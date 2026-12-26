/* Building a deck for the card game (fase 7, card_deck_chk.c CardMakeDeckProc) in the modern UI: the cards' list with
   its filters at the left, the card read in full in the middle, the deck at the right with what it holds and whether it
   can be saved.  The game keeps every rule (40 cards, three of a card, the cards owned); this shows its two lists as they
   stand and sends the mouse to them (xsg_card_hud.c xsgCardEditPick). */
#include "xenocard.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>

#include "gpu_ipc.h"
#include "pm.h"
#include "../pcui/icons.h"
#include "../pcui/ui.h"

namespace xsgui {
using namespace pcui;

namespace xc {
namespace {

constexpr int kDeckSize = 40, kCopies = 3;   // card_deck_chk.c: a deck to save, a card's copies in it

const HudXcEdit& E() { return g_x->edit; }
bool Owned(int id) { return id >= 0 && id < HUD_XC_CARDS && E().owned[id] > 0 && Card(id)->name[0]; }
int InDeck(int id) {
    for (int i = 0; i < E().deck_n && i < HUD_XC_PILE; ++i) if (E().deck[i] == id) return E().deck_copies[i];
    return 0;
}

/* A filter's name: the type mask's (1 battle, 2 event, 4 situation), the attribute mask's (a battle card's bits) */
const char* TypeTab(int mask) {
    switch (mask & 7) {
    case 1: return _("Battle");
    case 2: return _("Event");
    case 4: return _("Situation");
    default: return _("All");
    }
}
void AttrTab(int mask, char* out, size_t n) {
    static const char* const kName[5] = {"H", "R", "G", "M", "U"};
    int bits = 0;
    for (int b = 0; b < 5; ++b) bits += (mask >> b) & 1;
    if (bits >= 5 || mask == 0) {
        TF(out, n, "All");
        return;
    }
    if (!(mask & 0x1f) && (mask & 0x60)) {
        TF(out, n, "Weapon");
        return;
    }
    out[0] = 0;
    for (int b = 0; b < 5; ++b)
        if (mask >> b & 1) std::snprintf(out + std::strlen(out), n - std::strlen(out), "%s%s", out[0] ? "+" : "", kName[b]);
}

}  // namespace

/* A row's thumbnail: the card's picture, or its back while it is not found yet */
void Thumb(const R& r, int id, bool owned) {
    if (owned) Cover(id, r, IM_COL32_WHITE);
    else Back(r);
    Fill({r.x, r.y, r.w, 3}, owned ? TypeCol(id) : IM_COL32(80, 96, 130, 255));
    Stroke(r, IM_COL32(0, 0, 0, 150), 1.5f);
}

namespace {

/* Up to three pips: the copies of a card in the deck */
void Pips(float right, float mid, int in, int owned) {
    const int most = std::min(kCopies, std::max(owned, in));
    for (int k = most - 1; k >= 0; --k) {
        const float x = right - float(most - 1 - k) * 16 - 6;
        if (k < in) Disc(x, mid, 5.5f, c::kGold);
        else Ring(x, mid, 5.5f, IM_COL32(255, 255, 255, 60), 1.5f);
    }
}

/* A page arrow over a list (HUD_XC_PAGE + which): lit by the pointer, dim when there is no more that way */
void Arrow(const R& r, int which, bool more) {
    const bool over = more && Hovered(GPU_MOUSE_UI_XENOCARD, HUD_XC_PAGE + which);
    if (more) Hot(r, GPU_MOUSE_UI_XENOCARD, HUD_XC_PAGE + which);
    const float lit = Ease(Key("xd arrow", which), over ? 1.0f : 0.0f, 14);
    Round(r, Mix(IM_COL32(4, 7, 13, 150), IM_COL32(255, 255, 255, 34), lit), 6);
    IconAt(which & 1 ? ic::kCaretDown : ic::kCaretUp, r.cx(), r.cy(), 18, more ? Mix(c::kText2, c::kText, lit) : IM_COL32(255, 255, 255, 30));
}

/* The window of a list: where it stands in the whole, and the arrows to turn its pages */
void Scroller(const R& r, int top, int rows, int n, int which) {
    const R up{r.x, r.y, r.w, 30}, down{r.x, r.b() - 30, r.w, 30};
    Arrow(up, which, top > 0);
    Arrow(down, which + 1, top + rows < n);
    const R track{r.cx() - 2, up.b() + 8, 4, down.y - up.b() - 16};
    Round(track, IM_COL32(255, 255, 255, 18), 2);
    if (n > rows) {
        const float h = std::max(24.0f, track.h * float(rows) / float(n));
        const float y = Ease(Key("xd thumb", which), track.y + (track.h - h) * float(top) / float(n - rows), 16);
        Round({track.x - 1, y, 6, h}, Fade(c::kGold, 0.7f), 3);
    }
}

/* The type and attribute filters, as tabs: a click chooses one, as L1 / R1 and L2 / R2 step through them */
float Filters(const R& r) {
    const HudXcEdit& e = E();
    float y = r.y;
    auto tab = [&](const R& t, const char* label, bool on, int index, ImU32 col) {
        const bool over = !on && Hovered(GPU_MOUSE_UI_XENOCARD, index);
        Hot(t, GPU_MOUSE_UI_XENOCARD, index);
        const float lit = Ease(Key("xd tab", index), on ? 1.0f : 0.0f, 14), hov = Ease(Key("xd tab hover", index), over ? 1.0f : 0.0f, 14);
        Round(t, Mix(Mix(IM_COL32(4, 7, 13, 150), IM_COL32(255, 255, 255, 26), hov), Mix(col, IM_COL32(0, 0, 0, 255), 0.3f), lit), 7);
        if (lit > 0.01f) Round({t.x + 10, t.b() - 4, t.w - 20, 2}, Fade(c::kText, lit * 0.8f), 1);
        Text(kLabel, t.cx(), t.cy(), Mix(c::kText2, c::kText, std::max(lit, hov)), label, kC, t.w - 8);
    };
    // the types, with the shoulder buttons that step through them at the ends
    const float l1 = PromptPs2(PM_GLYPH_L1, 0, 0, 26, 0, false), r1 = PromptPs2(PM_GLYPH_R1, 0, 0, 26, 0, false);
    const float tw = (r.w - l1 - r1 - 24 - 3 * 6) / 4;
    PromptPs2(PM_GLYPH_L1, r.x, y + 20, 26, c::kText3);
    for (int i = 0; i < 4; ++i) {
        const int m = e.type_mask[i];
        const ImU32 col = m == 1 ? kBattleCol : m == 2 ? kEventCol : m == 4 ? kSituationCol : IM_COL32(150, 160, 190, 255);
        tab({r.x + l1 + 12 + float(i) * (tw + 6), y, tw, 40}, TypeTab(m), i == e.type_filter, HUD_XC_TYPE + i, col);
    }
    PromptPs2(PM_GLYPH_R1, r.r() - r1, y + 20, 26, c::kText3);
    y += 48;
    // the attributes: a battle card's (the others pass every one)
    const float l2 = PromptPs2(PM_GLYPH_L2, 0, 0, 26, 0, false), r2 = PromptPs2(PM_GLYPH_R2, 0, 0, 26, 0, false);
    // each as wide as its name needs, the room left shared out evenly ("Weapon" beside "H")
    char name[7][24];
    float need[7], sum = 0;
    for (int i = 0; i < 7; ++i) {
        AttrTab(e.attr_mask[i], name[i], sizeof name[i]);
        need[i] = TextW(kLabel, name[i]) + 16;
        sum += need[i];
    }
    const float spare = std::max(0.0f, (r.w - l2 - r2 - 24 - 6 * 5 - sum) / 7);
    PromptPs2(PM_GLYPH_L2, r.x, y + 17, 26, c::kText3);
    float ax = r.x + l2 + 12;
    for (int i = 0; i < 7; ++i) {
        tab({ax, y, need[i] + spare, 34}, name[i], i == e.attr_filter, HUD_XC_ATTR + i, kBattleCol);
        ax += need[i] + spare + 5;
    }
    PromptPs2(PM_GLYPH_R2, r.r() - r2, y + 17, 26, c::kText3);
    return y + 34 - r.y;
}

/* The cards' list: as many rows as the game's window, each the card, what it is, how many are owned and in the deck */
void List(const R& panel) {
    const HudXcEdit& e = E();
    Panel(panel);
    Fill({panel.x, panel.y, panel.w, 4}, IM_COL32(150, 160, 190, 255));
    char b[96];
    Text(kHead, panel.x + 24, panel.y + 34, c::kText, _("Cards"));
    TFN(b, sizeof b, e.list_n, "%d shown", "%d shown", e.list_n);
    Text(kLabel, panel.r() - 24, panel.y + 36, c::kText3, b, kRt);
    const float fh = Filters({panel.x + 20, panel.y + 62, panel.w - 40, 0});
    const R area{panel.x + 14, panel.y + 62 + fh + 14, panel.w - 28 - 40, panel.b() - (panel.y + 62 + fh + 14) - 14};
    const int rows = std::max(1, e.list_rows);
    const float rh = std::min(86.0f, std::floor(area.h / float(rows)));
    const int sel = e.list_top + e.list_cursor;
    Scroller({area.r() + 8, area.y, 30, rh * float(rows)}, e.list_top, rows, e.list_n, 0);
    if (e.list_n == 0) {
        Text(kBody, area.cx(), area.y + 60, c::kText3, _("No cards pass these filters"), kC);
        return;
    }
    for (int k = 0; k < rows; ++k) {
        const int at = e.list_top + k;
        if (at >= e.list_n) break;
        const int id = e.list[at];
        const bool owned = Owned(id);
        const R r{area.x, area.y + float(k) * rh, area.w, rh - 6};
        const int index = HUD_XC_LIST + at;
        const bool cur = at == sel;
        const bool over = Hovered(GPU_MOUSE_UI_XENOCARD, index);
        Hot(r, GPU_MOUSE_UI_XENOCARD, index);
        if (over && owned) g_hover_card = id;
        Slab(r, cur ? kCurrent : over ? kHover : kPlain, 7);
        const float th = r.h - 10;
        Thumb({r.x + 8, r.y + 5, std::round(th * kArt), th}, id, owned);
        const float x = r.x + 8 + std::round(th * kArt) + 14;
        const int have = owned ? e.owned[id] : 0, in = InDeck(id);
        const float room = r.r() - 70 - x;
        if (!owned) {
            Text(kRowB, x, r.cy() - 12, c::kText3, "?????");
            Text(kMicro, x, r.cy() + 16, c::kText3, _("Not found yet"));
            continue;
        }
        const HudXcCard* c = Card(id);
        Text(kRowB, x, r.cy() - 12, cur ? c::kGold : c::kText, c->name, kL, room);
        std::string line = TypeName(id);
        if (Type(id) == 1) {
            const char* a = AttrName((c->rec[2] | c->rec[3] << 8) & 0x1f);
            if (a) line += std::string("  \xc2\xb7  ") + a;
            // TR: HP is the card's hit points
            if (HasHp(id)) line += "  \xc2\xb7  " + TS("HP %d", c->rec[0x12]);
            // TR: ATK is the card's attack
            line += "  \xc2\xb7  " + TS("ATK %d", c->rec[0x14]);
        }
        Text(kMicro, x, r.cy() + 16, TypeCol(id), line.c_str(), kL, room);
        // owned, and the copies in the deck
        std::snprintf(b, sizeof b, "\xc3\x97%d", have);
        Text(kLabel, r.r() - 14, r.cy() - 12, c::kText2, b, kRt);
        Pips(r.r() - 14, r.cy() + 16, in, have);
    }
    if (sel >= e.list_top && sel < e.list_top + rows && e.pane == 0)
        Frame("xd list cursor", {area.x, area.y + float(sel - e.list_top) * rh, area.w, rh - 6}, 7);
}

/* What the deck holds: 40 or not yet, its types and a battle card's attributes, and the deck's rows */
void Deck(const R& panel) {
    const HudXcEdit& e = E();
    Panel(panel);
    const bool full = e.deck_total == kDeckSize;
    Fill({panel.x, panel.y, panel.w, 4}, full ? c::kGold : k1P);
    char b[64];
    Text(kHead, panel.x + 24, panel.y + 34, c::kText, _("Deck"));
    std::snprintf(b, sizeof b, "%d", e.deck_total);
    const float nw = TextW(kNum, "40") + TextW(kLabel, " / 40");
    Text(kNum, panel.r() - 24 - nw, panel.y + 34, full ? c::kGold : c::kText, b);
    Text(kLabel, panel.r() - 24, panel.y + 36, c::kText3, " / 40", kRt);
    // how far it is, and what it needs, in words
    const R bar{panel.x + 24, panel.y + 60, panel.w - 48, 8};
    Round(bar, c::kWell, 4);
    const float f = Ease(Key("xd count", 0), std::min(1.0f, float(e.deck_total) / kDeckSize), 10);
    if (f > 0.005f) Round({bar.x, bar.y, bar.w * f, bar.h}, full ? c::kGold : k1P, 4);
    if (full) TF(b, sizeof b, "40 cards: ready to save");
    else if (e.deck_total < kDeckSize) TF(b, sizeof b, "Add %d more to save it: a deck is 40 cards", kDeckSize - e.deck_total);
    else TF(b, sizeof b, "Take out %d: a deck is 40 cards", e.deck_total - kDeckSize);
    if (full) IconAt(ic::kCheckCircle, panel.x + 34, panel.y + 94, 20, c::kGold);
    Text(kLabel, panel.x + (full ? 52 : 24), panel.y + 94, full ? c::kGold : c::kText2, b, kL, panel.w - 70);
    Text(kMicro, panel.x + 24, panel.y + 124, c::kText3, _("At most 3 of a card"));
    // its make-up: the three types, and the battle cards' attributes
    int types[3] = {}, attrs[5] = {};
    for (int i = 0; i < e.deck_n && i < HUD_XC_PILE; ++i) {
        const int id = e.deck[i], n = e.deck_copies[i], t = Type(id);
        types[t == 2 ? 1 : t == 4 ? 2 : 0] += n;
        if (t == 1)
            for (int a = 0; a < 5; ++a) if (Card(id)->rec[2] >> a & 1) attrs[a] += n;
    }
    static const char* const kTypes[3] = {N_("Battle"), N_("Event"), N_("Situation")};
    const ImU32 tcol[3] = {kBattleCol, kEventCol, kSituationCol};
    const float cw = (panel.w - 48 - 2 * 8) / 3;
    for (int i = 0; i < 3; ++i) {
        const R cell{panel.x + 24 + float(i) * (cw + 8), panel.y + 146, cw, 52};
        Round(cell, c::kWell, 7);
        Fill({cell.x, cell.y + 8, 3, cell.h - 16}, tcol[i]);
        Text(kMicro, cell.x + 14, cell.cy(), c::kText3, _(kTypes[i]));
        Num(kNum, cell.r() - 12, cell.cy(), types[i] ? c::kText : c::kText3, types[i]);
    }
    static const char* const kAttr[5] = {"H", "R", "G", "M", "U"};
    const float aw = (panel.w - 48 - 4 * 6) / 5;
    for (int a = 0; a < 5; ++a) {
        const R cell{panel.x + 24 + float(a) * (aw + 6), panel.y + 206, aw, 34};
        Round(cell, IM_COL32(4, 7, 13, 110), 6);
        Text(kLabel, cell.x + 12, cell.cy(), c::kText2, kAttr[a]);
        Num(kLabel, cell.r() - 10, cell.cy(), attrs[a] ? c::kText : c::kText3, attrs[a]);
    }
    // the rows
    const R area{panel.x + 14, panel.y + 254, panel.w - 28 - 40, panel.b() - 14 - 64 - (panel.y + 254)};
    const int rows = std::max(1, e.deck_rows);
    const float rh = std::min(66.0f, std::floor(area.h / float(rows)));
    const int sel = e.deck_top + e.deck_cursor;
    Scroller({area.r() + 8, area.y, 30, rh * float(rows)}, e.deck_top, rows, e.deck_n, 2);
    if (e.deck_n == 0) Text(kBody, area.cx(), area.y + 50, c::kText3, _("Empty: add cards from the list"), kC);
    for (int k = 0; k < rows; ++k) {
        const int at = e.deck_top + k;
        if (at >= e.deck_n) break;
        const int id = e.deck[at], n = e.deck_copies[at];
        const R r{area.x, area.y + float(k) * rh, area.w, rh - 5};
        const int index = HUD_XC_DECK_ROW + at;
        const R plus{r.r() - 40, r.y + (r.h - 32) * 0.5f, 32, 32};
        const bool over = Hovered(GPU_MOUSE_UI_XENOCARD, index), over_plus = Hovered(GPU_MOUSE_UI_XENOCARD, HUD_XC_DECK_ADD + at);
        Hot(r, GPU_MOUSE_UI_XENOCARD, index);
        if ((over || over_plus) && Owned(id)) g_hover_card = id;
        Slab(r, at == sel ? kCurrent : over || over_plus ? kHover : kPlain, 7);
        const float th = r.h - 10;
        Thumb({r.x + 8, r.y + 5, std::round(th * kArt), th}, id, Owned(id));
        const float x = r.x + 8 + std::round(th * kArt) + 12;
        std::snprintf(b, sizeof b, "\xc3\x97%d", n);
        const float nx = plus.x - 12;
        Text(kLabel, nx, r.cy(), c::kText2, b, kRt);
        Text(kRow, x, r.cy(), at == sel ? c::kGold : c::kText, Owned(id) ? Card(id)->name : "?????", kL, nx - TextW(kLabel, b) - 12 - x);
        // one more of it: while the deck and the copies allow (the game says why not, if not)
        const bool can = n < kCopies && n < E().owned[id] && e.deck_total < kDeckSize;
        Hot(plus, GPU_MOUSE_UI_XENOCARD, HUD_XC_DECK_ADD + at);
        const float lit = Ease(Key("xd plus", at), over_plus ? 1.0f : 0.0f, 14);
        Round(plus, Mix(IM_COL32(4, 7, 13, 150), Fade(c::kGold, 0.5f), lit * (can ? 1.0f : 0.3f)), 6);
        IconAt(ic::kPlus, plus.cx(), plus.cy(), 16, can ? Mix(c::kText2, c::kText, lit) : c::kText3);
    }
    if (sel >= e.deck_top && sel < e.deck_top + rows && e.pane == 1 && e.deck_n > 0)
        Frame("xd deck cursor", {area.x, area.y + float(sel - e.deck_top) * rh, area.w, rh - 5}, 7);
    // save: SQUARE, which the game takes only at 40
    const float sw = PromptW(PM_GLYPH_SQUARE, _("Save deck"));
    const float glow = full ? 0.5f + 0.5f * float(std::sin(ui.t * 2.4)) : 0.0f;
    if (full) Glow(panel.r() - 24 - sw * 0.5f, panel.b() - 38, sw * 0.7f, 30, Fade(c::kGold, 0.16f + 0.1f * glow));
    PromptLabel(PM_GLYPH_SQUARE, panel.r() - 24 - sw, panel.b() - 38, _("Save deck"), 0x80, full);
}

/* The panel for a card not found yet: its back, as the game shows nothing more of it */
void Unknown(R r) {
    const float keep = ui.a;
    ui.a *= In(Key("xc detail", -2), 0.15f);
    const R pic{r.x + 16, r.y + 16, r.w - 32, (r.w - 32) / kArt};
    r.h = pic.h + 32 + 80;
    Panel(r);
    Fill({r.x, r.y, r.w, 4}, IM_COL32(80, 96, 130, 255));
    const float ch = pic.h - 40, cw = std::round(ch * 0.72f);
    Fill(pic, IM_COL32(4, 7, 13, 150));
    Back({pic.cx() - cw * 0.5f, pic.y + 20, cw, ch});
    Text(kHead, r.x + 20, pic.b() + 40, c::kText3, "?????");
    Text(kLabel, r.x + 20, pic.b() + 76, c::kText3, _("Not found yet"));
    ui.a = keep;
}

/* Why the last press did nothing (CardErrorList), for the moment the game shows it */
void Said(const R& over) {
    const HudXcEdit& e = E();
    if (!e.said || !e.message[0]) return;
    const float keep = ui.a, in = In(Key("xd said", e.said), 0.15f);
    ui.a *= in;
    const float w = std::min(over.w, TextW(kBody, e.message) + 90);
    const R r{over.cx() - w * 0.5f, over.y + (1 - Out(in)) * 10, w, 56};
    Fill(r, IM_COL32(40, 14, 16, 240), 9);
    Stroke(r, Fade(c::kWarn, 0.7f), 1.5f, 9);
    IconAt(ic::kWarning, r.x + 30, r.cy(), 22, c::kWarn);
    Text(kBody, r.x + 52, r.cy(), c::kText, e.message, kL, r.w - 70);
    ui.a = keep;
}

}  // namespace
}  // namespace xc

using namespace xc;

void XenoDeckDraw() {
    const HudXcEdit& e = g_x->edit;
    const R page = ui.page;
    const float keep = ui.a;
    ui.a *= In(Key("xd", 1), 0.3f);
    Fill({0, 0, ui.W, ui.H}, IM_COL32(9, 12, 20, 255));
    GradV({0, 0, ui.W, ui.H}, IM_COL32(16, 24, 44, 255), IM_COL32(7, 9, 16, 255));
    Glow(page.x + page.w * 0.3f, 120, page.w * 0.5f, 260, IM_COL32(90, 120, 200, 22));
    Text(kTitle, page.x + 36, 64, c::kText, _("Deck building"));
    if (g_x->step == 4) {   // before building, the game asks whether to start from a saved deck: only its question
        Dialog(page.cx(), 540, page.w * 0.6f, e.asking ? 300 : 0x130);
        ui.a = keep;
        return;
    }
    const float gap = 20, top = 112, foot = 1080 - 76;
    const float list_w = std::clamp(page.w * 0.40f, 530.0f, 760.0f), deck_w = std::clamp(page.w * 0.27f, 420.0f, 520.0f);
    const R list{page.x + 28, top, list_w, foot - top};
    const R deck{page.r() - 28 - deck_w, top, deck_w, foot - top};
    const float mid_w = deck.x - gap - (list.r() + gap);
    List(list);
    Deck(deck);
    // the card read in full: the one under the pointer, else the cursor's (nothing of a card not found yet)
    const int read = g_hover_card >= 0 ? g_hover_card : g_x->cursor_card;
    const float dw = std::min(mid_w, 470.0f);
    const R mid{list.r() + gap + (mid_w - dw) * 0.5f, top, dw, 0};
    if (read >= 0) Detail(mid, read);
    else if (e.pane == 0 && e.list_n > 0) Unknown(mid);   // the cursor on a "?????" of the list
    Said({list.r() + gap, foot - 70, mid_w, 0});
    // the keys along the foot
    float right = page.r() - 28;
    auto key = [&](int glyph, const char* label, int mask) {
        right -= PromptW(glyph, label);
        PromptLabel(glyph, right, 1080 - 38, label, mask);
        right -= 14;
    };
    key(PM_GLYPH_START, _("Exit"), 0x800);
    key(PM_GLYPH_SELECT, _("Help"), 0x100);
    key(PM_GLYPH_CROSS, _("Take out"), 0x40);
    key(PM_GLYPH_CIRCLE, _("Add"), 0x20);
    // "Exit deck building mode?": the game's own words and keys
    if (e.asking) Dialog(page.cx(), 540, page.w * 0.6f, 300);
    ui.a = keep;
}

}  // namespace xsgui
