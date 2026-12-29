/* The casino's own screens in the modern UI: the menu with its stakes, the coin and prize exchanges, the slot machine,
 * its nine reels and the data viewer's list (poker is poker.cpp).  See hud_shared.h HudCasino: the game runs these as it always does and says what is on them;
 * this draws them over the whole window and reports what the pointer is on (GPU_MOUSE_UI_CASINO 20.., mini_g.c
 * xsgCasinoHit), the game acts on a click.
 *
 * The pictures are the game's, enlarged by the art network (art.h): the slot's nine reel pictures and its prize
 * banners whole, the lobby's and the exchanges' paintings in parts, as the tiles' and panels' art. */
#include "hud.h"

#include "../pcui/color_safe.h"
#include "../pcui/icons.h"
#include "art.h"
#include "gpu_ipc.h"
#include "pm.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace xsgui {
using namespace pcui;

namespace {

const HudCasino& C() { return *hud.casino; }

constexpr uint32_t kSym = HUD_CA_PICTURES, kBanner = HUD_CA_BANNERS, kLobby = HUD_CA_LOBBY, kExCoins = HUD_CA_LOBBY + 1,
                   kExPrizes = HUD_CA_LOBBY + 2;
constexpr float kFoot = 1080 - 40;
constexpr float kPx = 1.1667f;                      // a game pixel's width over its height as the PS2 shows it (512 x 448 on 4:3)
constexpr float kSymAspect = 112 * kPx / 64;        // a reel picture (112 x 64)
constexpr float kTop = 196;                         // where the screens' content starts, under the title and the wallet
/* GPU_MOUSE_UI_CASINO: the menu's tiles and the open list's rows, the offers (and Back), the prizes' rows (and Take),
   the slot's lines, its Spin, its reels, its - and + (mini_g.c xsgCasinoHit) */
constexpr int kTile = 20, kListRow = 30, kOffer = 40, kPrize = 50, kTake = 58, kLine = 70, kSpin = 77, kReel = 80, kLess = 85,
              kMore = 90;
/* ... the nine reels' reels, Spin (also Take all) and Gets down; the data viewer's rows in view */
constexpr int kNgReel = 100, kNgSpin = 109, kNgDown = 110, kVwRow = 120;
constexpr uint32_t kNgPic = HUD_CA_PICTURES + 9, kVwPic = HUD_CA_LOBBY + 3;

/* ------------------------------------------------------------- pieces */
/* Part of a picture, its edges fading out over `soft` units: the paintings have their own grounds, which this lets go
   into the panel under them. */
void SoftImage(ImTextureID t, const R& r, ImVec2 uv0, ImVec2 uv1, ImU32 tint, float soft) {
    if (!t) return;
    soft = std::min(soft, std::min(r.w, r.h) * 0.5f);
    const float xs[4] = {r.x, r.x + soft, r.r() - soft, r.r()}, ys[4] = {r.y, r.y + soft, r.b() - soft, r.b()};
    const ImU32 col = Fade(tint, ui.a), clear = col & 0x00ffffffu;
    ui.dl->PushTextureID(t);
    ui.dl->PrimReserve(54, 16);
    const unsigned base = ui.dl->_VtxCurrentIdx;
    for (int j = 0; j < 4; ++j)
        for (int i = 0; i < 4; ++i) {
            const ImVec2 uv{uv0.x + (uv1.x - uv0.x) * (xs[i] - r.x) / r.w, uv0.y + (uv1.y - uv0.y) * (ys[j] - r.y) / r.h};
            const bool inner = (i == 1 || i == 2) && (j == 1 || j == 2);
            ui.dl->PrimWriteVtx({xs[i] * ui.s, ys[j] * ui.s}, uv, inner ? col : clear);
        }
    for (int j = 0; j < 3; ++j)
        for (int i = 0; i < 3; ++i) {
            const unsigned a = base + unsigned(j * 4 + i);
            for (unsigned q : {a, a + 1, a + 5, a, a + 5, a + 4}) ui.dl->PrimWriteIdx(ImDrawIdx(q));
        }
    ui.dl->PopTextureID();
}

/* A part of one of the game's 512 x 448 paintings, as large as fits in `box` and in its middle */
R Fit(const R& box, float x0, float y0, float x1, float y1) {
    const float aspect = (x1 - x0) * kPx / (y1 - y0);
    float w = box.w, h = w / aspect;
    if (h > box.h) h = box.h, w = h * aspect;
    return {box.cx() - w * 0.5f, box.cy() - h * 0.5f, w, h};
}
void Painting(uint32_t id, const R& box, float x0, float y0, float x1, float y1, ImU32 tint, float soft) {
    SoftImage(ArtImage(id), Fit(box, x0, y0, x1, y1), {x0 / 512, y0 / 448}, {x1 / 512, y1 / 448}, tint, soft);
}

/* The room: the lobby's dusky rose, darker at the edges, with its great gold arcs */
void Room() {
    Fill({0, 0, ui.W, ui.H}, IM_COL32(18, 12, 16, 255));
    Glow(ui.W * 0.5f, 380, ui.W * 0.62f, 640, IM_COL32(118, 84, 96, 120));
    Glow(ui.W * 0.5f, 300, ui.W * 0.3f, 300, IM_COL32(150, 112, 120, 60));
    const float turn = ui.motion ? float(ui.t) * 0.02f : 0;
    for (int i = 0; i < 3; ++i) {     // the arcs drift a little, as a lit room's reflections do
        const float cx = ui.W * (0.18f + 0.32f * float(i)) + 60 * std::sin(turn + float(i) * 2.1f), cy = 760 + 90 * float(i % 2);
        Ring(cx, cy, 420 + 70 * float(i), IM_COL32(236, 214, 170, 16), 3);
    }
    GradH({0, 0, ui.W * 0.2f, ui.H}, IM_COL32(0, 0, 0, 150), IM_COL32(0, 0, 0, 0));
    GradH({ui.W * 0.8f, 0, ui.W * 0.2f, ui.H}, IM_COL32(0, 0, 0, 0), IM_COL32(0, 0, 0, 150));
    GradV({0, ui.H * 0.6f, ui.W, ui.H * 0.4f}, IM_COL32(0, 0, 0, 0), IM_COL32(0, 0, 0, 170));
}

void Header(const char* title, const char* sub) {
    Text(kTitle, ui.page.x, 86, c::kText, title);
    if (sub) Text(kBody, ui.page.x, 146, c::kText2, sub, kL, ui.page.w - 440);
}

/* A count that changed shows how much, rising off it for a moment */
struct Change {
    int last = -1, by = 0;
    double at = -9;
    void See(int v, bool show) {
        if (v != last && last >= 0 && show) by = v - last, at = ui.t;
        last = v;
    }
    void Draw(float right, float mid, const char* suffix) const {
        const float f = float(ui.t - at) / 1.3f;
        if (f < 0 || f >= 1 || !by) return;
        const float keep = ui.a;
        ui.a *= 1 - Smooth(f);
        char b[24];
        std::snprintf(b, sizeof b, "%+d%s", by, suffix);
        Text(kNum, right, mid - 34 - (ui.motion ? 26 * Out(f) : 0), by > 0 ? c::kGold : c::kWarn, b, kRt);
        ui.a = keep;
    }
};

/* The player's coins and money, at the top right */
void Wallet(bool trade) {
    const HudCasino& k = C();
    static Change coins, money;
    coins.See(k.coins, trade);
    money.See(k.money, trade);
    // Each half as wide as its figure needs: large sums and [display] text_size would run into each other otherwise.
    const float half = std::max(200.0f, TextW(kHead, Group(k.coins).c_str()) + 46),
                right = std::max(200.0f, TextW(kHead, Group(k.money).c_str()) + TextW(kRow, " G") + 50);
    const R box{ui.page.r() - half - right, 40, half + right, 112};
    Panel(box);
    Icon(kIcoS, ic::kCoins, box.x + 36, box.y + 36, c::kGold);
    Text(kLabel, box.x + 60, box.y + 36, c::kText3, _("COINS"));
    const float flash = coins.by > 0 ? std::max(0.0f, 1 - float(ui.t - coins.at) / 0.6f) : 0;
    if (flash > 0) Glow(box.x + half - 70, box.y + 78, 90, 30, IM_COL32(243, 188, 74, int(90 * flash)));
    Num(kHead, box.x + half - 20, box.y + 78, flash > 0 ? c::kGold : c::kText, k.coins);
    Line(box.x + half, box.y + 18, box.x + half, box.b() - 18, c::kLine);
    Text(kLabel, box.x + half + 22, box.y + 36, c::kText3, _("MONEY"));
    Num(kHead, box.r() - 22, box.y + 78, c::kText, k.money, " G");
    coins.Draw(box.x + half - 20, box.y + 78, "");
    money.Draw(box.r() - 22, box.y + 78, " G");
}

/* The prompts at the foot, against the right edge */
struct Foot {
    float right = ui.page.r();
    void operator()(int glyph, const char* label, int mask) {
        right -= PromptW(glyph, label);
        PromptLabel(glyph, right, kFoot - 12, label, mask);
        right -= 16;
    }
    // two keys for one thing (up and down, left and right)
    void operator()(int g1, int g2, const char* label) {
        if (ui.device == kMouse) return;    // moving the cursor or a bet: the pointer and the buttons on screen do that
        const float k1 = PromptPs2(g1, 0, 0, 25, 0, false), k2 = PromptPs2(g2, 0, 0, 25, 0, false);
        const float w = k1 + 5 + k2 + TextW(kLabel, label) + 30;
        right -= w;
        const float mid = kFoot - 12;
        Fill({right, mid - PillH() * 0.5f, w, PillH()}, c::kPanel, 8);
        PromptPs2(g1, right + 10, mid, 25, c::kText);
        PromptPs2(g2, right + 15 + k1, mid, 25, c::kText);
        Text(kLabel, right + 24 + k1 + k2, mid, c::kText2, label);
        right -= 16;
    }
};

/* A row of a list: its look by the cursor and the pointer, which it reports */
Look RowLook(const R& r, int index, bool cur) {
    const Look l = cur ? kFocus : Hovered(GPU_MOUSE_UI_CASINO, index) ? kHover : kPlain;
    Slab(r, l);
    Hot(r, GPU_MOUSE_UI_CASINO, index);
    return l;
}
/* The confirm button's key against a row's right edge (x is the key's left edge: a key name is wider than a button) */
void RowKey(const R& r, ImU32 col) {
    if (ui.device == kMouse) return;    // the row itself is clicked; a key name there misled
    PromptPs2(PM_GLYPH_CIRCLE, r.r() - 16 - PromptPs2(PM_GLYPH_CIRCLE, 0, 0, 30, 0, false), r.cy(), 30, col);
}
/* ... the room it takes there, which every row keeps free so that nothing moves with the cursor */
float KeyRoom() { return 16 + PromptPs2(PM_GLYPH_CIRCLE, 0, 0, 30, 0, false) + 18; }

/* ------------------------------------------------------------- the menu */
struct MenuLay {
    R tile[4];
};
MenuLay MenuLayout() {
    const float cx = ui.page.cx(), w = std::min(420.0f, (ui.page.w - 60) / 3), h = 250;
    const float gx = std::clamp((ui.page.w - 3 * w) * 0.5f, 30.0f, 150.0f);
    MenuLay l;
    l.tile[0] = {cx - w * 0.5f, kTop, w, h};                 // as the lobby has them, which the pad's directions go to
    l.tile[1] = {cx - w * 1.5f - gx, 362, w, h};
    l.tile[2] = {cx + w * 0.5f + gx, 362, w, h};
    l.tile[3] = {cx - 170, 872, 340, 84};
    return l;
}

/* The lobby's painting of each (512 x 448): the exchange's coins and jewels, the slots, the cards */
constexpr float kTileArt[3][4] = {{180, 108, 312, 230}, {44, 252, 204, 358}, {332, 236, 476, 360}};

void Tile(int i, const R& t, bool cur, bool open, const char* name, const char* sub) {
    const bool over = Hovered(GPU_MOUSE_UI_CASINO, kTile + i);
    const float lit = Ease(Key("ca tile", i), cur ? 1.0f : over ? 0.55f : 0.0f, 12);
    Fill(t, c::kRaised, 12);
    Edge(t, 12);
    if (lit > 0.01f) Glow(t.cx(), t.y + 90, t.w * 0.5f, 110, IM_COL32(243, 188, 74, int(46 * lit)));
    if (i < 3) {
        const R art{t.x + 16, t.y + 12, t.w - 32, t.h - 98};
        const int g = int(150 + 105 * lit);
        Painting(kLobby, art, kTileArt[i][0], kTileArt[i][1], kTileArt[i][2], kTileArt[i][3], IM_COL32(g, g, g, 255), 26);
        Text(kHead, t.x + 24, t.b() - 58, cur ? c::kGold : c::kText, name);
        Text(kLabel, t.x + 24, t.b() - 24, c::kText2, sub, kL, t.w - 48);
    } else {
        Icon(kIcoS, ic::kSignOut, t.x + 40, t.cy(), cur ? c::kGold : c::kText2);
        Text(kHead, t.x + 70, t.cy(), cur ? c::kGold : c::kText, name);
    }
    if (over && !cur) Stroke(t, IM_COL32(255, 255, 255, 60), 2, 12);
    if (cur && !open) Frame("ca menu", t.in(-6), 14);
    Hot(t, GPU_MOUSE_UI_CASINO, kTile + i);
}

/* The chosen one's list under its tile: the exchange's three, or the four stakes */
void MenuList(const R& t) {
    const HudCasino& k = C();
    const bool exchange = k.cur == 0;
    const int n = exchange ? 3 : 4;
    const float row = 62;
    const R box{t.x, t.b() + 14, t.w, 20 + float(n) * row + 14};
    const float keep = ui.a;
    ui.a *= In(Key("ca list", k.cur), 0.18f);
    const float drop = ui.motion ? 14 * (1 - Out(In(Key("ca list drop", k.cur), 0.22f))) : 0;
    const R b{box.x, box.y - drop, box.w, box.h};
    Panel(b);
    Tri({b.cx() - 12, b.y}, {b.cx(), b.y - 12}, {b.cx() + 12, b.y}, c::kPanel);    // it comes from the tile
    static const char* const kEx[3] = {N_("Buy coins"), N_("Prizes"), N_("Data viewer")};
    static const char* const kExIcon[3] = {ic::kCoins, ic::kStorefront, ic::kDatabase};
    const int sel = std::clamp(k.sub, 0, n - 1);
    for (int j = 0; j < n; ++j) {
        const R r{b.x + 14, b.y + 20 + float(j) * row, b.w - 28, row - 8};
        const Look l = RowLook(r, kListRow + j, j == sel);
        char s[96];
        if (exchange) {
            Icon(kIcoS, kExIcon[j], r.x + 30, r.cy(), Ink2Of(l));
            Text(kRow, r.x + 58, r.cy(), InkOf(l), _(kEx[j]));
        } else {
            const int v = k.cur == 1 ? k.slot_bet[j] : k.poker_bet[j];
            if (k.cur == 1) TFN(s, sizeof s, v, "%d coin a bet", "%d coins a bet", v);
            else TFN(s, sizeof s, v, "%d coin a round", "%d coins a round", v);
            for (int d = 0; d <= j; ++d)     // the stake's height, in chips
                Disc(r.x + 22 + float(d) * 6, r.cy() + 8 - float(d) * 5, 9, d == j ? (l == kFocus ? c::kInk : c::kGold) : Ink2Of(l));
            Text(kRow, r.x + 58, r.cy(), InkOf(l), s);
        }
        if (j == sel) RowKey(r, c::kInk);
    }
    if (sel >= 0) Frame("ca row", R{b.x + 14, b.y + 20 + float(sel) * row, b.w - 28, row - 8}.in(-4), 12);
    ui.a = keep;
}

void Menu() {
    const HudCasino& k = C();
    const MenuLay l = MenuLayout();
    if (ArtImage(kLobby)) {     // the lobby's own sign
        const R sign{ui.page.x - 10, 34, 600, 74};
        const R at = Fit(sign, 122, 14, 392, 58);
        Painting(kLobby, {sign.x, at.y, at.w, at.h}, 122, 14, 392, 58, IM_COL32_WHITE, 14);
    } else {
        Text(kTitle, ui.page.x, 76, c::kText, _("Network Casino"));
    }
    Text(kBody, ui.page.x, 146, c::kText2, _("Welcome! Obtain coins at the Exchange before playing."), kL, ui.page.w - 440);
    Wallet(false);
    char slot[96], poker[96];
    TFN(slot, sizeof slot, k.slot_bet[3], "%d to %d coin a bet", "%d to %d coins a bet", k.slot_bet[0], k.slot_bet[3]);
    TFN(poker, sizeof poker, k.poker_bet[3], "%d to %d coin a round", "%d to %d coins a round", k.poker_bet[0], k.poker_bet[3]);
    const char* const names[4] = {N_("Exchange"), N_("Slot Machines"), N_("Poker"), N_("Leave")};
    const char* const subs[4] = {_("Coins, prizes, the data viewer"), slot, poker, ""};
    const int cur = std::clamp(k.cur, 0, 3);
    for (int i = 0; i < 4; ++i) {
        const float keep = ui.a;
        if (k.open && i != cur) ui.a *= 0.55f;      // the list is about the chosen one
        Tile(i, l.tile[i], i == cur, k.open != 0, _(names[i]), subs[i]);
        ui.a = keep;
    }
    if (k.open && cur < 3) MenuList(l.tile[cur]);
    Foot f;
    if (k.open) {
        f(PM_GLYPH_CROSS, _("Back"), 0x40);
        f(PM_GLYPH_CIRCLE, _("Choose"), 0x20);
        f(PM_GLYPH_UP, PM_GLYPH_DOWN, _("Select"));
    } else {
        if (cur != 3) f(PM_GLYPH_CROSS, _("To the way out"), 0x40);
        f(PM_GLYPH_CIRCLE, cur == 3 ? _("Leave") : _("Choose"), 0x20);
    }
}

/* ------------------------------------------------------------- the exchanges */
void Coins() {
    const HudCasino& k = C();
    Header(_("Coin Exchange"), _("Money buys coins for the slot machines and poker."));
    Wallet(true);
    const R pg = ui.page;
    const float aw = std::clamp(pg.w * 0.36f, 400.0f, 600.0f);
    const R art{pg.x, kTop, aw, 560};
    Panel(art);
    Painting(kExCoins, art.in(24), 18, 62, 196, 242, IM_COL32_WHITE, 40);
    const float row = 108;
    const R list{art.r() + 36, kTop, pg.r() - art.r() - 36, 76 + 4 * row + 86};
    Panel(list);
    Icon(kIcoS, ic::kCoins, list.x + 40, list.y + 42, c::kGold);
    Text(kHead, list.x + 66, list.y + 42, c::kText, _("Buy coins"));
    const int cur = std::clamp(k.cur, 0, 4);
    for (int i = 0; i < 4; ++i) {
        const R r{list.x + 18, list.y + 76 + float(i) * row, list.w - 36, row - 12};
        const Look l = RowLook(r, kOffer + i, i == cur);
        const bool can = k.money >= k.offer_cost[i];
        for (int d = 0; d <= i; ++d)     // a pile as large as the offer
            Disc(r.x + 34, r.cy() + 14 - float(d) * 9, 17, d == i ? (l == kFocus ? c::kInk : c::kGold) : Ink2Of(l));
        char s[96];
        TFN(s, sizeof s, k.offer_coins[i], "%d coin", "%d coins", k.offer_coins[i]);
        Text(kHead, r.x + 76, r.cy(), InkOf(l), s);
        const float price_r = r.r() - KeyRoom();
        Num(kHead, price_r, r.cy() - (can ? 0 : 10), can ? (l == kFocus ? c::kInk : c::kGold) : l == kFocus ? c::kInk : c::kWarn,
            k.offer_cost[i], " G");
        if (!can) Text(kMicro, price_r, r.cy() + 22, l == kFocus ? c::kInk : c::kWarn, _("NOT ENOUGH MONEY"), kRt);
        if (i == cur) RowKey(r, c::kInk);
    }
    const R back{list.x + 18, list.y + 76 + 4 * row + 6, list.w - 36, 64};
    const Look l = RowLook(back, kOffer + 4, cur == 4);
    Icon(kIcoS, ic::kSignOut, back.x + 34, back.cy(), Ink2Of(l));
    Text(kRow, back.x + 76, back.cy(), InkOf(l), _("Back"));
    if (cur == 4) RowKey(back, c::kInk);
    const R at = cur == 4 ? back : R{list.x + 18, list.y + 76 + float(cur) * row, list.w - 36, row - 12};
    Frame("ca offer", at.in(-4), 12);
    Foot f;
    f(PM_GLYPH_CROSS, _("Back"), 0x40);
    f(PM_GLYPH_CIRCLE, cur == 4 ? _("Back") : _("Buy"), 0x20);
    f(PM_GLYPH_UP, PM_GLYPH_DOWN, _("Select"));
}

void Prizes() {
    const HudCasino& k = C();
    Header(_("Prize Exchange"), _("Coins buy prizes. Most of them can be had only once."));
    Wallet(true);
    const R pg = ui.page;
    const float row = 66;
    const int n = std::clamp(k.n, 0, HUD_CA_PRIZES_MAX), shown = std::min(8, n - k.top);
    const R list{pg.x, kTop, std::clamp(pg.w * 0.54f, 600.0f, 960.0f), 76 + 8 * row + 20};
    Panel(list);
    Icon(kIcoS, ic::kStorefront, list.x + 40, list.y + 42, c::kGold);
    Text(kHead, list.x + 66, list.y + 42, c::kText, _("Prizes"));
    char s[64];
    std::snprintf(s, sizeof s, "%d", n);
    Text(kLabel, list.r() - 28, list.y + 42, c::kText3, s, kRt);
    const bool bar = n > 8;
    const int cur = std::clamp(k.cur, 0, std::max(shown - 1, 0));
    for (int i = 0; i < shown; ++i) {
        const int p = k.top + i;
        const R r{list.x + 18, list.y + 76 + float(i) * row, list.w - 36 - (bar ? 22 : 0), row - 8};
        const Look l = RowLook(r, kPrize + i, i == cur);
        const bool can = k.coins >= k.cost[p];
        const float cost_r = r.r() - KeyRoom();
        Text(kRow, r.x + 20, r.cy(), can ? InkOf(l) : Ink2Of(l), k.name[p], kL, cost_r - 130 - r.x);
        Num(kNum, cost_r, r.cy(), l == kFocus ? c::kInk : can ? c::kGold : c::kWarn, k.cost[p]);
        if (!can && safe::On()) {   // too dear: the red price, as a sign
            char v[16];
            std::snprintf(v, sizeof v, "%d", k.cost[p]);
            Icon(kIcoS, ic::kLock, cost_r - TextW(kNum, v) - 30, r.cy(), l == kFocus ? c::kInk : c::kWarn);
        }
        if (i == cur) RowKey(r, c::kInk);
    }
    if (shown > 0) Frame("ca prize", R{list.x + 18, list.y + 76 + float(cur) * row, list.w - 36 - (bar ? 22 : 0), row - 8}.in(-4), 12);
    if (bar) {      // where the eight are in the whole list
        const R track{list.r() - 30, list.y + 80, 6, 8 * row - 16};
        Fill(track, c::kWell, 3);
        const float h = track.h * 8 / float(n), y = track.y + (track.h - h) * float(k.top) / float(n - 8);
        Fill({track.x, Ease(Key("ca bar"), y, 18), track.w, h}, c::kText3, 3);
    }
    // what the one under the cursor is
    const R d{list.r() + 36, kTop, pg.r() - list.r() - 36, list.h};
    Panel(d);
    const int p = k.top + cur;
    Painting(kExPrizes, {d.x + 20, d.y + 18, d.w - 40, 230}, 18, 62, 196, 242, IM_COL32_WHITE, 34);
    if (p >= 0 && p < n) {
        const float keep = ui.a;
        ui.a *= In(Key("ca prize info", p), 0.2f);
        Text(kHead, d.x + 28, d.y + 288, c::kText, k.name[p], kL, d.w - 56);
        Icon(kIcoS, ic::kCoins, d.x + 40, d.y + 340, c::kGold);
        TF(s, sizeof s, "%d coins", k.cost[p]);
        Text(kNum, d.x + 66, d.y + 340, c::kGold, s);
        Para(kBody, d.x + 28, d.y + 380, d.w - 56, c::kText2, k.info, 4);
        ui.a = keep;
        const bool can = k.coins >= k.cost[p];
        const R take{d.x + 20, d.b() - 90, d.w - 40, 70};
        const bool over = Hovered(GPU_MOUSE_UI_CASINO, kTake);
        const Look l = !can ? kOff : over ? kHover : kFocus;
        Slab(take, l, 10);
        Text(kRow, take.x + 24, take.cy(), InkOf(l, can), can ? _("Take it") : _("Not enough coins"));
        if (can) RowKey(take, c::kInk);
        Hot(take, GPU_MOUSE_UI_CASINO, kTake);
    }
    Foot f;
    f(PM_GLYPH_CROSS, _("Back"), 0x40);
    f(PM_GLYPH_CIRCLE, _("Take it"), 0x20);
    f(PM_GLYPH_UP, PM_GLYPH_DOWN, _("Select"));
}

/* ------------------------------------------------------------- the slot machine */
/* The five lines through the three reels, (reel, row) as mini_g.c pat_22 has them: the falling diagonal, the rows,
   the rising diagonal */
constexpr int kPat[5][3] = {{0, 1, 2}, {0, 0, 0}, {1, 1, 1}, {2, 2, 2}, {2, 1, 0}};
constexpr ImU32 kLineCol[5] = {IM_COL32(255, 110, 170, 255), IM_COL32(243, 188, 74, 255), IM_COL32(118, 222, 150, 255),
                               IM_COL32(98, 166, 255, 255), IM_COL32(255, 158, 66, 255)};

struct SlotLay {
    R lines, reels, pay, deck;
    float cw, ch, pad = 18, gap = 12;
    R Window(int i) const { return {reels.x + pad + float(i) * (cw + gap), reels.y + pad, cw, 3 * ch}; }
    ImVec2 Cell(int reel, int row) const {
        const R w = Window(reel);
        return {w.cx(), w.y + (float(row) + 0.5f) * ch};
    }
    R LineRow(int i) const {
        const float h = lines.h / 5;
        return {lines.x, lines.y + float(i) * h + 4, lines.w, h - 8};
    }
};
SlotLay SlotLayout() {
    const R pg = ui.page;
    const bool wide = pg.w >= 1560;     // the pay table beside the machine; on 4:3 under the lines
    SlotLay l;
    const float line_w = 260, pay_w = wide ? std::clamp(pg.w * 0.25f, 380.0f, 440.0f) : 0;
    const float room = pg.w - (wide ? pay_w + 36 : 0);
    l.cw = std::min((room - line_w - 24 - 2 * l.gap - 2 * l.pad) / 3, kSymAspect * 160);
    l.ch = l.cw / kSymAspect;
    const float rw = 3 * l.cw + 2 * l.gap + 2 * l.pad, rh = 3 * l.ch + 2 * l.pad;
    const float x = pg.x + (room - (line_w + 24 + rw)) * 0.5f;
    l.lines = {x, kTop, line_w, rh};
    l.reels = {x + line_w + 24, kTop, rw, rh};
    const float y = kTop + rh + 26, h = std::min(240.0f, kFoot - 44 - y);
    if (wide) {
        l.deck = {x, y, line_w + 24 + rw, h};
        l.pay = {pg.r() - pay_w, kTop, pay_w, y + h - kTop};
    } else {
        const float deck_w = 500;
        l.deck = {pg.r() - deck_w, y, deck_w, h};
        l.pay = {pg.x, y, pg.w - deck_w - 24, h};
    }
    return l;
}

/* A small picture of line i: the three reels' rows and the way it takes through them */
void LineShape(int i, const R& r, ImU32 col) {
    for (int a = 0; a < 3; ++a)
        for (int b = 0; b < 3; ++b) Fill({r.x + float(a) * r.w / 3 + 2, r.y + float(b) * r.h / 3 + 2, r.w / 3 - 4, r.h / 3 - 4}, c::kWell, 2);
    for (int a = 0; a < 2; ++a)
        Line(r.x + (float(a) + 0.5f) * r.w / 3, r.y + (float(kPat[i][a]) + 0.5f) * r.h / 3, r.x + (float(a) + 1.5f) * r.w / 3,
             r.y + (float(kPat[i][a + 1]) + 0.5f) * r.h / 3, col, 3);
}

void Lines(const SlotLay& l) {
    const HudCasino& k = C();
    const bool betting = k.state == 0 && !k.event;
    for (int i = 0; i < 5; ++i) {
        const R row = l.LineRow(i);
        const bool cur = betting && k.line == i;
        const R body{row.x, row.y, row.w - 112, row.h};
        const bool over = betting && Hovered(GPU_MOUSE_UI_CASINO, kLine + i);
        Fill(row, cur ? IM_COL32(40, 46, 70, 235) : c::kRaised, 10);
        if (over && !cur) Fill(row, IM_COL32(255, 255, 255, 14), 10);
        const ImU32 col = kLineCol[i];
        LineShape(i, {row.x + 14, row.cy() - 21, 58, 42}, k.bet[i] || cur ? col : c::kText3);
        for (int b = 0; b < 3; ++b) {   // the bets on it, three at most
            const float cx = row.x + 94 + float(b) * 22, cy = row.cy() - 10;
            if (b < k.bet[i]) Disc(cx, cy, 8, col);
            else Ring(cx, cy, 7, c::kText3, 1.5f);
        }
        char s[24];
        const int won = k.state == 2 && k.bet[i] ? k.line_win[i] : 0;
        if (won)    // what the line won, as the PS2's information panel lists it
            std::snprintf(s, sizeof s, k.line_joker[i] ? "+%d \xc2\xbd" : "+%d", won);
        else
            std::snprintf(s, sizeof s, "%d", k.bet[i] * k.unit);
        Text(won ? kLabel : kMicro, row.x + 86, row.cy() + 17, won ? c::kGold : k.bet[i] ? c::kText2 : c::kText3, k.bet[i] ? s : "-");
        for (int b = 0; b < 2; ++b) {   // less and more
            const R btn{row.r() - 104 + float(b) * 52, row.cy() - 22, 44, 44};
            const bool can = betting && (b ? k.bet[i] < 3 : k.bet[i] > 0);
            const int idx = (b ? kMore : kLess) + i;
            const bool on = can && Hovered(GPU_MOUSE_UI_CASINO, idx);
            Fill(btn, on ? c::kGold : can ? IM_COL32(52, 62, 92, 255) : c::kWell, 8);
            Icon(kIcoS, b ? ic::kPlus : ic::kMinus, btn.cx(), btn.cy(), on ? c::kInk : can ? c::kText : c::kText3);
            if (can) Hot(btn, GPU_MOUSE_UI_CASINO, idx);
        }
        if (betting) Hot(body, GPU_MOUSE_UI_CASINO, kLine + i);
        if (cur) Frame("ca line", row.in(-4), 12);
    }
}

void Reels(const SlotLay& l) {
    const HudCasino& k = C();
    Fill(l.reels.in(-6), IM_COL32(60, 44, 30, 255), 16);      // the cabinet: brass about black glass
    GradV(l.reels.in(-6), IM_COL32(236, 200, 130, 70), IM_COL32(0, 0, 0, 0));
    Fill(l.reels, IM_COL32(6, 7, 10, 255), 12);
    const float px = l.ch / 64;      // one of the game's pixels on the reel
    for (int i = 0; i < 3; ++i) {
        const R w = l.Window(i);
        const bool running = k.reel[i] != 0;
        PushClip(w);
        Fill(w, IM_COL32(214, 214, 224, 255));
        for (int m = 0; m < 6; ++m) {
            const int pic = k.pic[i][m];
            const ImTextureID t = pic >= 0 && pic < 9 ? ArtImage(kSym + uint32_t(pic)) : ImTextureID(0);
            if (!t) continue;
            const R c{w.x, w.y + (float(k.reel_y[i]) + float(m - 2) * 64) * px, w.w, l.ch};
            if (running) {      // a spinning reel is a blur: its pictures trail over each other
                Image(t, c, {0, 0}, {1, 1}, IM_COL32(230, 230, 236, 255));
                Image(t, {c.x, c.y - l.ch * 0.22f, c.w, c.h}, {0, 0}, {1, 1}, IM_COL32(255, 255, 255, 110));
            } else {
                Image(t, c);
            }
        }
        // the drum is round: darker towards its top and foot and along its sides
        GradV({w.x, w.y, w.w, w.h * 0.3f}, IM_COL32(0, 0, 0, 190), IM_COL32(0, 0, 0, 0));
        GradV({w.x, w.b() - w.h * 0.3f, w.w, w.h * 0.3f}, IM_COL32(0, 0, 0, 0), IM_COL32(0, 0, 0, 190));
        GradH({w.x, w.y, w.w * 0.08f, w.h}, IM_COL32(0, 0, 0, 110), IM_COL32(0, 0, 0, 0));
        GradH({w.r() - w.w * 0.08f, w.y, w.w * 0.08f, w.h}, IM_COL32(0, 0, 0, 0), IM_COL32(0, 0, 0, 110));
        Fill({w.x, w.y + w.h * 0.4f, w.w, w.h * 0.06f}, IM_COL32(255, 255, 255, 14));   // the glass's sheen
        PopClip();
        // the reel the next press stops
        if (k.state == 1 && k.reel[i] == 1 && i == k.next && !k.event) {
            const float beat = ui.motion ? 0.5f + 0.5f * std::sin(float(ui.t) * 7) : 1;
            const bool over = Hovered(GPU_MOUSE_UI_CASINO, kReel + i);
            Stroke(w.in(-3), Fade(over ? IM_COL32_WHITE : c::kGold, over ? 0.9f : 0.45f + 0.45f * beat), 3, 4);
            Hot(w, GPU_MOUSE_UI_CASINO, kReel + i);
        }
    }
    // the lines over them: while betting the ones bet on, the cursor's brightest; after a spin the ones that won
    const float beat = ui.motion ? 0.5f + 0.5f * std::sin(float(ui.t) * 6) : 1;
    for (int i = 0; i < 5; ++i) {
        const bool won = k.state == 2 && k.bet[i] && k.line_pay[i] > 0;
        const bool cur = k.state == 0 && k.line == i;
        float a = 0;
        if (k.state == 2) a = won ? 0.65f + 0.35f * beat : 0;
        else if (k.state == 0) a = cur ? 0.95f : k.bet[i] ? 0.45f : 0;
        else a = k.bet[i] ? 0.25f : 0;
        if (a <= 0) continue;
        const ImU32 col = Fade(kLineCol[i], a);
        ImVec2 p[5];
        p[0] = {l.reels.x - 18, l.Cell(0, kPat[i][0]).y};
        for (int r = 0; r < 3; ++r) p[r + 1] = l.Cell(r, kPat[i][r]);
        p[4] = {l.reels.r() + 6, p[3].y};
        for (int s = 0; s < 4; ++s) Line(p[s].x, p[s].y, p[s + 1].x, p[s + 1].y, IM_COL32(0, 0, 0, int(110 * a)), 9);
        for (int s = 0; s < 4; ++s) Line(p[s].x, p[s].y, p[s + 1].x, p[s + 1].y, col, 4);
        if (won)    // its pictures framed, while they are there (New Reel turns the reels to other pictures)
            for (int r = 0; r < 3; ++r) {
                if (k.reel_y[r] || k.pic[r][kPat[i][r] + 2] != k.line_pic[i][r]) continue;
                const ImVec2 c = l.Cell(r, kPat[i][r]);
                Stroke({c.x - l.cw * 0.5f + 5, c.y - l.ch * 0.5f + 5, l.cw - 10, l.ch - 10}, col, 3, 6);
            }
        // and from its row in the list to where it enters the reels
        const R row = l.LineRow(i);
        Line(row.r() + 2, row.cy(), p[0].x, p[0].y, Fade(kLineCol[i], a * 0.6f), 2);
    }
}

/* What a prize brings: the game's banner over the reels */
void Banner(const SlotLay& l) {
    const HudCasino& k = C();
    static const int kWhich[5] = {-1, 1, 3, 2, 0};     // event: 1 New Reel, 2 Double Score, 3 Nine Reel, 4 Time Bonus
    static const char* const kName[4] = {N_("Time Bonus"), N_("New Reel"), N_("Nine Reel"), N_("Double Score")};
    if (k.event < 1 || k.event > 4) return;
    const int b = kWhich[k.event];
    const float in = In(Key("ca banner", k.event), 0.35f), keep = ui.a;
    ui.a *= in;
    const float w = std::min(l.reels.w * 0.86f, 820.0f) * (0.86f + 0.14f * Out(in)), h = w / (256 * kPx / 64);
    const R r{l.reels.cx() - w * 0.5f, l.reels.cy() - h * 0.5f, w, h};
    Fill({l.reels.x, r.y - 30, l.reels.w, r.h + 60}, IM_COL32(0, 0, 0, 150));
    const float beat = ui.motion ? 0.5f + 0.5f * std::sin(float(ui.t) * 5) : 1;
    Glow(r.cx(), r.cy(), w * 0.6f, h * 1.1f, IM_COL32(243, 188, 74, int(60 + 50 * beat)));
    if (const ImTextureID t = ArtImage(kBanner + uint32_t(b))) Image(t, r);
    else TextAt(kTitle, 1, r.cx(), r.cy(), c::kGold, _(kName[b]), kC);
    ui.a = keep;
}

/* The pay for three of a picture, as the game pays it (mini_g.c SlPrizeCheck): its rate, and what it starts */
void PayTable(const R& box) {
    const HudCasino& k = C();
    Panel(box);
    Icon(kIcoS, ic::kCoins, box.x + 40, box.y + 40, c::kGold);
    Text(kHead, box.x + 66, box.y + 40, c::kText, _("Pays"));
    if (k.double_score) {
        const char* s = _("DOUBLE SCORE");
        const float w = TextW(kMicro, s) + 24;
        const R tag{box.r() - 24 - w, box.y + 24, w, 32};
        Round(tag, c::kGold, 16);
        Text(kMicro, tag.cx(), tag.cy(), c::kInk, s, kC);
    }
    struct Pay {
        int pic, rate;
        const char* starts;
    };
    // the reel pictures: 0 the Vector sign, 1 curry, 2 grapes, 3 peach, 4 the rabbit, 5 the seven, 6 the Joker, 7 the Super 7
    static const Pay kPays[7] = {{7, 0, N_("NINE REEL")}, {5, 0, nullptr}, {3, 1, N_("NEW REEL")}, {2, 2, N_("NEW REEL")},
                                 {1, 3, N_("NEW REEL")},  {0, 4, nullptr}, {4, 5, N_("DOUBLE SCORE")}};
    const int cols = box.w > 700 ? 2 : 1, per = cols == 2 ? 4 : 8;
    const float top = box.y + 74, cw = (box.w - 36 - float(cols - 1) * 24) / float(cols);
    const float rh = std::min(62.0f, (box.b() - 14 - top) / float(per));
    const float ph = std::min(rh * 0.7f, 36.0f), pw = ph * kSymAspect;
    auto rate = [&](const Pay& p, char (&m)[16]) {
        std::snprintf(m, sizeof m, "\xc3\x97%d", k.double_score ? k.double_rates[p.rate] : k.rates[p.rate]);
    };
    // one size for the whole table ([display] text_size), the largest at which every rate and its name keep off the pictures
    auto fits = [&] {
        for (const Pay& p : kPays) {
            char m[16];
            rate(p, m);
            if (TextW(kNum, m) + (p.starts ? 14 + TextW(kMicro, _(p.starts)) : 0) > cw - 4 - 3 * (pw + 3) - 18) return false;
        }
        return true;
    };
    float most = ReadK();
    for (; most > 1; most -= 0.05f) {
        const TextRoom at(most);
        if (fits()) break;
    }
    const TextRoom size(most);
    for (int n = 0; n < 8; ++n) {
        const R r{box.x + 18 + float(n / per) * (cw + 24), top + float(n % per) * rh, cw, rh - 4};
        if (n % per) Line(r.x, r.y - 2, r.r(), r.y - 2, c::kLine);
        if (n == 7) {   // the Joker stands in for any picture, at half the pay
            if (const ImTextureID t = ArtImage(kSym + 6)) Image(t, {r.x + 4, r.cy() - ph * 0.5f, pw, ph});
            Text(kLabel, r.x + pw + 18, r.cy(), c::kText2, _("Any picture, half the pay"), kL, r.w - pw - 22);
            continue;
        }
        const Pay& p = kPays[n];
        for (int j = 0; j < 3; ++j)
            if (const ImTextureID t = ArtImage(kSym + uint32_t(p.pic))) Image(t, {r.x + 4 + float(j) * (pw + 3), r.cy() - ph * 0.5f, pw, ph});
        char m[16];
        rate(p, m);
        const float right = r.r() - 6, tw = p.starts ? TextW(kMicro, _(p.starts)) : 0;
        if (p.starts) Text(kMicro, right, r.cy(), c::kText3, _(p.starts), kRt);
        Text(kNum, p.starts ? right - tw - 14 : right, r.cy(), c::kGold, m, kRt);
    }
}

/* What the spin costs, what it won, the machine's mode; and the button that spins, stops and takes */
void Deck(const SlotLay& l) {
    const HudCasino& k = C();
    const float spin_w = 230;
    const R stats{l.deck.x, l.deck.y, l.deck.w - spin_w - 20, l.deck.h};
    Panel(stats);
    int won = 0;
    for (int i = 0; i < 5; ++i) won += k.state == 2 && k.bet[i] ? k.line_win[i] : 0;
    const bool bonus = k.double_score || k.new_reel;
    const char* mode = k.double_score ? _("Double Score") : k.new_reel ? _("New Reel") : _("Normal");
    const float left = k.bonus_time > 0 ? std::clamp(float(k.bonus_left) / float(k.bonus_time), 0.0f, 1.0f) : 0;
    if (stats.w >= 620) {   // three across
        const float w = (stats.w - 40) / 3;
        for (int c = 0; c < 3; ++c) {
            const float x = stats.x + 20 + float(c) * w;
            if (c) Line(x, stats.y + 24, x, stats.b() - 24, c::kLine);
            Text(kLabel, x + 24, stats.y + 44, c::kText3, c == 0 ? _("BET") : c == 1 ? (k.state == 2 ? _("WON") : _("WIN")) : _("MODE"));
        }
        Num(kTitle, stats.x + 20 + w - 24, stats.y + 120, k.total ? c::kText : c::kText3, k.total);
        Num(kTitle, stats.x + 20 + 2 * w - 24, stats.y + 120, won ? c::kGold : c::kText3, won);
        Text(kHead, stats.x + 20 + 2 * w + 24, stats.y + 116, bonus ? c::kGold : c::kText, mode, kL, w - 40);
        if (bonus) {
            const R bar{stats.x + 20 + 2 * w + 24, stats.y + 160, w - 48, 8};
            Fill(bar, c::kWell, 4);
            Fill({bar.x, bar.y, bar.w * left, bar.h}, c::kGold, 4);
        }
        if (k.state == 2 && k.payout > 0) {
            char s[96];
            TFN(s, sizeof s, k.payout, "%d still to come", "%d still to come", k.payout);
            Text(kLabel, stats.x + 20 + 2 * w - 24, stats.y + 170, c::kText2, s, kRt);
        }
    } else {        // one under the other
        const float h = (stats.h - 24) / 3;
        for (int c = 0; c < 3; ++c) {
            const float mid = stats.y + 12 + (float(c) + 0.5f) * h;
            if (c) Line(stats.x + 20, mid - h * 0.5f, stats.r() - 20, mid - h * 0.5f, c::kLine);
            Text(kLabel, stats.x + 24, mid, c::kText3, c == 0 ? _("BET") : c == 1 ? (k.state == 2 ? _("WON") : _("WIN")) : _("MODE"));
            if (c == 0) Num(kHead, stats.r() - 24, mid, k.total ? c::kText : c::kText3, k.total);
            if (c == 1) Num(kHead, stats.r() - 24, mid, won ? c::kGold : c::kText3, won);
            if (c == 2) {
                Text(kRow, stats.r() - 24, mid - (bonus ? 8 : 0), bonus ? c::kGold : c::kText, mode, kRt);
                if (bonus) {
                    const R bar{stats.r() - 24 - 140, mid + 16, 140, 6};
                    Fill(bar, c::kWell, 3);
                    Fill({bar.x, bar.y, bar.w * left, bar.h}, c::kGold, 3);
                }
            }
        }
    }
    // the button
    const R b{l.deck.r() - spin_w, l.deck.y, spin_w, l.deck.h};
    const bool can = !k.event && (k.state != 0 || k.total > 0);
    const bool over = can && Hovered(GPU_MOUSE_UI_CASINO, kSpin);
    const Look look = can ? kFocus : kOff;     // it is what the confirm button does: always lit while it can be pressed
    if (can) {
        const float beat = ui.motion ? 0.5f + 0.5f * std::sin(float(ui.t) * 4) : 1;
        Glow(b.cx(), b.cy(), b.w * 0.62f, b.h * 0.6f, IM_COL32(243, 188, 74, int(over ? 110 : 40 + 40 * beat)));
    }
    Slab(b, look, 16);
    if (over) Stroke(b.in(-3), IM_COL32(255, 255, 255, 170), 2, 16);
    const char* say = k.state == 1 ? _("Stop") : k.state == 2 ? (k.payout > 0 ? _("Take all") : _("Go on")) : _("Spin");
    TextAt(kTitle, 1, b.cx(), b.cy() - (can && ui.device == kMouse ? 0 : 18), InkOf(look, can), say, kC);   // alone: centred
    if (can && ui.device != kMouse) PromptPs2(PM_GLYPH_CIRCLE, b.cx() - PromptPs2(PM_GLYPH_CIRCLE, 0, 0, 32, 0, false) * 0.5f, b.cy() + 46, 32, InkOf(look));
    else if (!can) Text(kLabel, b.cx(), b.cy() + 46, InkOf(look, false), k.event ? "" : _("Bet on a line"), kC);
    if (can) Hot(b, GPU_MOUSE_UI_CASINO, kSpin);
}

void Help(const SlotLay& l) {
    const float keep = ui.a;
    ui.a *= In(Key("ca help"), 0.2f);
    const float w = std::min(l.reels.w + l.lines.w, 860.0f);
    static const char* const kSay[4] = {
        N_("Choose one of the five lines and bet on it: up to three times this machine's coins. You can bet on several lines."),
        N_("Spin the reels. Then each press stops the next one, from the left."),
        N_("Three of a picture on a line you bet on pay its rate times the coins on that line. A Joker takes the place of any "
           "picture, for half the pay."),
        N_("Some wins start a bonus for a while: New Reel brings other reels, Double Score doubles every pay. Three Super 7s "
           "open the Nine Reel."),
    };
    float h = 96;
    for (const char* s : kSay) h += Para(kBody, 0, 0, w - 100, 0, _(s), 4, false) + 22;
    const R box{l.reels.r() - w, l.reels.cy() - h * 0.5f, w, h};
    Fill({0, 0, ui.W, ui.H}, IM_COL32(0, 0, 0, 120));
    Panel(box);
    Icon(kIcoS, ic::kInfo, box.x + 40, box.y + 44, c::kGold);
    Text(kHead, box.x + 66, box.y + 44, c::kText, _("How to play"));
    float y = box.y + 92;
    for (int i = 0; i < 4; ++i) {
        Disc(box.x + 44, y + 14, 14, c::kRaised);
        char n[4];
        std::snprintf(n, sizeof n, "%d", i + 1);
        Text(kMicro, box.x + 44, y + 14, c::kGold, n, kC);
        y += Para(kBody, box.x + 76, y, box.w - 100, c::kText2, _(kSay[i]), 4) + 22;
    }
    ui.a = keep;
}

void Slot() {
    const HudCasino& k = C();
    char sub[64];
    TFN(sub, sizeof sub, k.unit, "%d coin a bet", "%d coins a bet", k.unit);
    Header(_("Slot Machine"), sub);
    Wallet(false);
    const SlotLay l = SlotLayout();
    Lines(l);
    Reels(l);
    PayTable(l.pay);
    Deck(l);
    Banner(l);
    if (k.help) Help(l);
    Foot f;
    if (k.event) return;
    if (k.state == 0 && k.help) {
        f(PM_GLYPH_TRIANGLE, _("Close"), 0x10);
    } else if (k.state == 0) {
        f(PM_GLYPH_CROSS, _("Leave"), 0x40);
        f(PM_GLYPH_TRIANGLE, _("Help"), 0x10);
        if (k.total > 0) f(PM_GLYPH_CIRCLE, _("Spin"), 0x20);
        f(PM_GLYPH_LEFT, PM_GLYPH_RIGHT, _("Bet"));
        f(PM_GLYPH_UP, PM_GLYPH_DOWN, C_("slot machine", "Line"));   // TR: Line: the lines a bet is placed on (1, 3 or 5)
    } else if (k.state == 1) {
        f(PM_GLYPH_CIRCLE, _("Stop"), 0x20);
    } else {
        f(PM_GLYPH_CIRCLE, k.payout > 0 ? _("Take all") : _("Go on"), 0x20);
    }
}


/* ------------------------------------------------------------- the nine reels */
/* Nine reels of O and X, three by three; each one stopped on an O doubles the pay, an X ends the round (mini_g.c
   NineGameMain). The multiplier at the left as the PS2's lamps, the pay, the time and the two buttons at the right. */
struct NineLay {
    R ladder, grid, side;
    float cw, ch, gap = 20;
    R Window(int i) const { return {grid.x + float(i % 3) * (cw + gap), grid.y + float(i / 3) * (ch + gap), cw, ch}; }
};
NineLay NineLayout() {
    const R pg = ui.page;
    NineLay l;
    const float ladder_w = 150, side_w = std::clamp(pg.w * 0.24f, 360.0f, 440.0f);
    const float room_w = pg.w - ladder_w - side_w - 2 * 36, room_h = kFoot - 50 - kTop;
    const float aspect = 96 * kPx / 64;     // a window: two pictures wide (DrawNgPanel)
    l.cw = std::min((room_w - 2 * l.gap) / 3, (room_h - 2 * l.gap) / 3 * aspect);
    l.ch = l.cw / aspect;
    const float gw = 3 * l.cw + 2 * l.gap, gh = 3 * l.ch + 2 * l.gap;
    const float x = pg.x + (pg.w - (ladder_w + 36 + gw + 36 + side_w)) * 0.5f;
    l.ladder = {x, kTop, ladder_w, gh};
    l.grid = {x + ladder_w + 36, kTop, gw, gh};
    l.side = {l.grid.r() + 36, kTop, side_w, gh};
    return l;
}

void NineReel(const NineLay& l, int i) {
    const HudCasino& k = C();
    const R w = l.Window(i);
    const int st = k.ng_state[i];
    const bool turning = st == 0 && k.ng_mode == 1, out = st == 3;
    // the reel's result, once it stands in a round: its middle picture
    const bool stood = k.ng_mode >= 1 && (st == 1 || st == 2) && k.ng_shift[i] == 0;
    const bool hit = stood && st == 1 && k.ng_pic[i][1] == 1, miss = stood && st == 1 && k.ng_pic[i][1] == 0;
    Fill(w.in(-5), IM_COL32(60, 44, 30, 255), 12);      // the slot's brass about black glass
    Fill(w, IM_COL32(6, 7, 10, 255), 8);
    if (!out) {
        PushClip(w);
        Fill(w, IM_COL32(214, 214, 224, 255));
        const float px = w.w / 96;
        for (int j = 0; j < 3; ++j) {
            const ImTextureID t = ArtImage(kNgPic + uint32_t(k.ng_pic[i][j] ? 1 : 0));
            if (!t) continue;
            const R c{w.x + float(k.ng_shift[i] - 24 + 48 * j) * px, w.y, 48 * px, w.h};
            if (turning) {      // a turning reel is a blur: its pictures trail over each other
                Image(t, c, {0, 0}, {1, 1}, IM_COL32(230, 230, 236, 255));
                Image(t, {c.x - c.w * 0.22f, c.y, c.w, c.h}, {0, 0}, {1, 1}, IM_COL32(255, 255, 255, 110));
            } else {
                Image(t, c);
            }
        }
        // the drum turns sideways: darker towards its ends
        GradH({w.x, w.y, w.w * 0.22f, w.h}, IM_COL32(0, 0, 0, 170), IM_COL32(0, 0, 0, 0));
        GradH({w.r() - w.w * 0.22f, w.y, w.w * 0.22f, w.h}, IM_COL32(0, 0, 0, 0), IM_COL32(0, 0, 0, 170));
        Fill({w.x, w.y + w.h * 0.38f, w.w, w.h * 0.06f}, IM_COL32(255, 255, 255, 14));
        PopClip();
    }
    if (hit) {
        const float in = Out(In(Key("ng hit", i), 0.3f));
        Glow(w.cx(), w.cy(), w.w * 0.55f, w.h * 0.6f, IM_COL32(243, 188, 74, int(70 * in)));
        Stroke(w.in(-3), Fade(c::kGold, in), 3, 8);
    } else if (miss) {
        Stroke(w.in(-3), c::kWarn, 3, 8);
    }
    // the lamp under it: lit while it turns and can be stopped
    const ImVec2 lamp{w.cx(), w.b() + 11};
    Disc(lamp.x, lamp.y, 6, turning ? c::kGold : hit ? IM_COL32(243, 188, 74, 120) : c::kWell);
    if (turning) {
        const bool over = Hovered(GPU_MOUSE_UI_CASINO, kNgReel + i);
        if (over && k.ng_cur != i) Stroke(w.in(-3), IM_COL32(255, 255, 255, 140), 2, 8);
        Hot(w.in(-5), GPU_MOUSE_UI_CASINO, kNgReel + i);
    }
}

void NineLadder(const R& box) {
    const HudCasino& k = C();
    Panel(box);
    Text(kLabel, box.x + 24, box.y + 36, c::kText3, _("MULTIPLIER"), kL, box.w - 40);
    const float top = box.y + 66, h = (box.b() - 18 - top) / 9;
    const float beat = ui.motion ? 0.5f + 0.5f * std::sin(float(ui.t) * 6) : 1;
    for (int n = 0; n < 9; ++n) {      // from x2 at the foot to x512 at the top, as the PS2's lamps
        const R r{box.x + 16, top + float(8 - n) * h + 3, box.w - 32, h - 6};
        const bool lit = n < k.ng_streak, next = k.ng_mode == 1 && n == k.ng_streak;
        Fill(r, lit ? c::kGold : next ? IM_COL32(243, 188, 74, int(30 + 50 * beat)) : c::kWell, 6);
        char s[16];
        std::snprintf(s, sizeof s, "\xc3\x97%d", 2 << n);
        Text(kNum, r.cx(), r.cy(), lit ? c::kInk : next ? c::kGold : c::kText3, s, kC);
    }
}

void NineSide(const NineLay& l) {
    const HudCasino& k = C();
    const R box = l.side;
    Panel(box);
    static Change pay;
    pay.See(k.ng_pay, true);
    Text(kLabel, box.x + 28, box.y + 40, c::kText3, _("PAYOUT"));
    Num(kTitle, box.r() - 28, box.y + 110, k.ng_pay ? c::kGold : c::kText3, k.ng_pay);
    pay.Draw(box.r() - 28, box.y + 110, "");
    if (k.ng_streak > 0) {
        char s[32];
        std::snprintf(s, sizeof s, "\xc3\x97%d", 1 << k.ng_streak);
        Text(kLabel, box.r() - 28, box.y + 158, c::kText2, s, kRt);
    }
    // the time: it runs while the reels turn
    Line(box.x + 24, box.y + 196, box.r() - 24, box.y + 196, c::kLine);
    Icon(kIcoS, ic::kClock, box.x + 40, box.y + 236, c::kText2);
    Text(kLabel, box.x + 64, box.y + 236, c::kText3, _("TIME LIMIT"));
    const R bar{box.x + 28, box.y + 268, box.w - 56, 10};
    const float left = std::clamp(float(k.ng_time) / 900, 0.0f, 1.0f);
    Fill(bar, c::kWell, 5);
    Fill({bar.x, bar.y, bar.w * left, bar.h}, left < 0.2f ? c::kWarn : c::kGold, 5);
    if (left < 0.2f && safe::On()) Icon(kIcoS, ic::kWarning, box.r() - 40, box.y + 236, c::kWarn);   // the bar's red, as a sign
    // the two buttons: Spin (Take all while paying out) and Gets down
    const float bh = std::min(96.0f, (box.b() - 24 - (box.y + 310)) / 2 - 10);
    for (int b = 0; b < 2; ++b) {
        const R r{box.x + 20, box.b() - 20 - float(2 - b) * (bh + 14) + 14, box.w - 40, bh};
        const int id = b ? kNgDown : kNgSpin;
        const bool can = k.ng_mode == 0 || (b ? k.ng_mode == 1 : k.ng_mode == 2);
        const bool cur = (k.ng_mode == 0 && k.ng_cur == 9 + b) || (k.ng_mode == 1 && b && k.ng_cur == 10) || (k.ng_mode == 2 && !b);
        const bool over = can && Hovered(GPU_MOUSE_UI_CASINO, id);
        const Look look = !can ? kOff : cur ? kFocus : over ? kHover : kPlain;
        Slab(r, look, 12);
        const char* say = b ? _("Gets down") : k.ng_mode == 2 ? _("Take all") : _("Spin");
        Icon(kIcoS, b ? ic::kSignOut : ic::kPlay, r.x + 36, r.cy(), InkOf(look, can));
        Text(kHead, r.x + 66, r.cy(), InkOf(look, can), say);
        if (cur && can) RowKey(r, c::kInk);
        if (can) Hot(r, GPU_MOUSE_UI_CASINO, id);
    }
}

void NineHelp(const NineLay& l) {
    const float keep = ui.a;
    ui.a *= In(Key("ng help"), 0.2f);
    struct Say {
        int g1, g2;
        const char* text;
    };
    // the PS2's help page for the nine reels, line by line
    static const Say kSay[4] = {{PM_GLYPH_DPAD, PM_GLYPH_CIRCLE, N_("Use these to select a reel, and use this to stop it.")},
                                {0, 0, N_("Stop on the O to multiply your winnings.")},
                                {0, 0, N_("Stop on the X and the game will end.")},
                                {PM_GLYPH_CROSS, 0, N_("Use this to cash out: Gets down.")}};
    const float w = std::min(l.grid.w + 60, 860.0f);
    float lead[4], tall[4], h = 96 + 20;
    for (int i = 0; i < 4; ++i) {   // where each row's text starts, and the row as tall as that text ([display] text_size) or a picture
        float x = 36;
        if (i == 1 || i == 2) x += 70;
        else {
            if (kSay[i].g1) x += PromptPs2(kSay[i].g1, 0, 0, 30, 0, false) + 8;
            if (kSay[i].g2) x += PromptPs2(kSay[i].g2, 0, 0, 30, 0, false) + 8;
            x = std::max(x, 106.0f);
        }
        lead[i] = x + 10;
        tall[i] = std::max(74.0f, Para(kBody, 0, 0, w - 36 - lead[i], 0, _(kSay[i].text), 2, false) + 30);
        h += tall[i];
    }
    const R box{l.grid.cx() - w * 0.5f, l.grid.cy() - h * 0.5f, w, h};
    Fill({0, 0, ui.W, ui.H}, IM_COL32(0, 0, 0, 120));
    Panel(box);
    Icon(kIcoS, ic::kInfo, box.x + 40, box.y + 44, c::kGold);
    Text(kHead, box.x + 66, box.y + 44, c::kText, _("How to play"));
    float top = box.y + 112 - 37;
    for (int i = 0; i < 4; ++i) {
        const float mid = top + tall[i] * 0.5f;
        top += tall[i];
        float x = box.x + 36;
        if (i == 1 || i == 2) {     // the reels' own pictures
            if (const ImTextureID t = ArtImage(kNgPic + (i == 1 ? 1u : 0u))) Image(t, {x, mid - 26, 52 * 0.6f * kPx, 52});
        } else {
            if (kSay[i].g1) x += PromptPs2(kSay[i].g1, x, mid, 30, c::kText) + 8;
            if (kSay[i].g2) PromptPs2(kSay[i].g2, x, mid, 30, c::kText);
        }
        const float tw = w - 36 - lead[i], th = Para(kBody, 0, 0, tw, 0, _(kSay[i].text), 2, false);
        Para(kBody, box.x + lead[i], mid - th * 0.5f, tw, c::kText2, _(kSay[i].text), 2);
    }
    ui.a = keep;
}

void Nine() {
    const HudCasino& k = C();
    Header(_("Nine Reel"), _("Stop on the O to multiply your winnings. Stop on the X and the game will end."));
    Wallet(k.ng_mode == 2);
    const NineLay l = NineLayout();
    NineLadder(l.ladder);
    for (int i = 0; i < 9; ++i) NineReel(l, i);
    if (k.ng_mode == 1 && k.ng_cur >= 0 && k.ng_cur < 9) Frame("ng cursor", l.Window(k.ng_cur).in(-8), 12);
    NineSide(l);
    if (k.help) NineHelp(l);
    Foot f;
    if (k.help) {
        f(PM_GLYPH_TRIANGLE, _("Close"), 0x10);
    } else if (k.ng_mode == 0) {
        f(PM_GLYPH_TRIANGLE, _("Help"), 0x10);
        f(PM_GLYPH_CIRCLE, k.ng_cur == 10 ? _("Gets down") : _("Spin"), 0x20);
        f(PM_GLYPH_UP, PM_GLYPH_DOWN, _("Select"));
    } else if (k.ng_mode == 1) {
        if (k.ng_cur != 10) f(PM_GLYPH_CROSS, _("Go to Gets down"), 0x40);
        f(PM_GLYPH_CIRCLE, k.ng_cur == 10 ? _("Gets down") : _("Stop it"), 0x20);
        f(PM_GLYPH_DPAD, _("Reel"), 0);
    } else {
        f(PM_GLYPH_CIRCLE, _("Take all"), 0x20);
    }
}

/* ------------------------------------------------------------- the data viewer */
/* The illustrations the player has (VW_SamMode): their titles, and the one under the cursor with its picture and what
   it is. Viewing one is the game's own picture, whole. */
void Viewer() {
    const HudCasino& k = C();
    Header(_("Data Viewer"), _("Choose an illustration to view it."));
    Wallet(false);
    const R pg = ui.page;
    const float row = 66;
    const int n = std::clamp(k.vw_n, 0, 30), shown = std::clamp(n - k.vw_top, 0, 8);
    const R list{pg.x, kTop, std::clamp(pg.w * 0.4f, 520.0f, 700.0f), 76 + 8 * row + 20};
    Panel(list);
    Icon(kIcoS, ic::kImage, list.x + 40, list.y + 42, c::kGold);
    Text(kHead, list.x + 66, list.y + 42, c::kText, _("Illustrations"));
    char s[32];
    std::snprintf(s, sizeof s, "%d", n);
    Text(kLabel, list.r() - 28, list.y + 42, c::kText3, s, kRt);
    const bool bar = n > 8;
    const int cur = std::clamp(k.vw_cur, 0, std::max(shown - 1, 0));
    for (int i = 0; i < shown; ++i) {
        const R r{list.x + 18, list.y + 76 + float(i) * row, list.w - 36 - (bar ? 22 : 0), row - 8};
        const Look l = RowLook(r, kVwRow + i, i == cur);
        Text(kRow, r.x + 20, r.cy(), InkOf(l), k.vw_title[k.vw_top + i], kL, r.w - KeyRoom() - 20);
        if (i == cur) PromptPs2(PM_GLYPH_TRIANGLE, r.r() - 16 - PromptPs2(PM_GLYPH_TRIANGLE, 0, 0, 30, 0, false), r.cy(), 30, c::kInk);
    }
    if (shown > 0) Frame("vw row", R{list.x + 18, list.y + 76 + float(cur) * row, list.w - 36 - (bar ? 22 : 0), row - 8}.in(-4), 12);
    else Text(kBody, list.x + 40, list.y + 110, c::kText3, _("None yet."));
    if (bar) {      // where the eight are in the whole list
        const R track{list.r() - 30, list.y + 80, 6, 8 * row - 16};
        Fill(track, c::kWell, 3);
        const float h = track.h * 8 / float(n), y = track.y + (track.h - h) * float(k.vw_top) / float(n - 8);
        Fill({track.x, Ease(Key("vw bar"), y, 18), track.w, h}, c::kText3, 3);
    }
    // the one under the cursor
    const R d{list.r() + 36, kTop, pg.r() - list.r() - 36, list.h};
    Panel(d);
    const int at = k.vw_top + cur;
    if (shown > 0 && at < n) {
        const float keep = ui.a;
        ui.a *= In(Key("vw info", at), 0.2f);
        const float aspect = 256 * kPx / 168;       // the picture as VW_SamMode shows it (sam_rect)
        const float pw = std::min(d.w - 56, 300 * aspect), ph = pw / aspect;
        const R pic{d.x + 28, d.y + 28, pw, ph};
        Fill(pic, c::kWell, 6);
        if (const ImTextureID t = ArtImage(kVwPic)) Image(t, pic);
        Text(kHead, d.x + 28, pic.b() + 44, c::kText, k.vw_title[at], kL, d.w - 56);
        Para(kBody, d.x + 28, pic.b() + 80, d.w - 56, c::kText2, k.vw_info, 5);
        ui.a = keep;
    }
    Foot f;
    f(PM_GLYPH_CROSS, _("Back"), 0x40);
    if (shown > 0) f(PM_GLYPH_TRIANGLE, _("View"), 0x10);
    f(PM_GLYPH_UP, PM_GLYPH_DOWN, _("Select"));
}

}  // namespace

void CasinoDraw() {
    const HudCasino& k = C();
    const float keep = ui.a;
    Room();
    ui.a *= In(Key("ca", k.screen), 0.25f);
    switch (k.screen) {
    case HUD_CA_MENU: Menu(); break;
    case HUD_CA_COINS: Coins(); break;
    case HUD_CA_PRIZES: Prizes(); break;
    case HUD_CA_SLOT: Slot(); break;
    case HUD_CA_NINE: Nine(); break;
    case HUD_CA_VIEWER: Viewer(); break;
    default: break;
    }
    ui.a = keep;
}

/* The pictures of the screen up: asked for while some are missing (the game sends what it has loaded); let go a
   while after the casino has gone */
bool CasinoWants(const HudCasino* k) {
    static double gone_at = -1, asked_at = -10;
    if (!k) {
        if (gone_at < 0) gone_at = ui.t;
        else if (gone_at > 0 && ui.t - gone_at > 5) {
            for (uint32_t i = 0; i < 11; ++i) ArtImageDrop(kSym + i);
            for (uint32_t i = 0; i < 4; ++i) ArtImageDrop(kBanner + i);
            for (uint32_t i = 0; i < 4; ++i) ArtImageDrop(kLobby + i);
            gone_at = 0;
        }
        return false;
    }
    gone_at = -1;
    bool all = true;
    switch (k->screen) {
    case HUD_CA_MENU: all = ArtImageHas(kLobby); break;
    case HUD_CA_COINS: all = ArtImageHas(kExCoins); break;
    case HUD_CA_PRIZES: all = ArtImageHas(kExPrizes); break;
    case HUD_CA_SLOT:
        for (uint32_t i = 0; i < 9; ++i) all = all && ArtImageHas(kSym + i);
        for (uint32_t i = 0; i < 4; ++i) all = all && ArtImageHas(kBanner + i);
        break;
    case HUD_CA_NINE: all = ArtImageHas(kNgPic) && ArtImageHas(kNgPic + 1); break;
    case HUD_CA_VIEWER: all = k->vw_n == 0 || ArtImageHas(kVwPic); break;
    default: break;
    }
    if (all || ui.t - asked_at < 1) return false;
    asked_at = ui.t;
    return true;
}

}  // namespace xsgui
