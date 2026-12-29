/* The casino's poker in the modern UI: the game's own table and cards, laid out for the whole window.  See hud_shared.h
 * HudPoker: the game plays as it always does and says what is on the table; this draws it and reports what the pointer
 * is on (GPU_MOUSE_UI_CASINO: a card, the Draw button, a choice), the game acts on a click (mini_g.c).
 *
 * The cards are the disc's drawings, enlarged by the art network (art.h); the felt and its POKER tiles are the game's
 * picture of the table, in the middle as the PS2 shows it, its felt carried on to the window's sides. */
#include "hud.h"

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

const HudPoker& P() { return *hud.poker; }

constexpr uint32_t kCard0 = HUD_PK_PICTURES, kTable = HUD_PK_PICTURES + 64;
constexpr float kGame = 1080.0f / 448;              // a game pixel's height in units
constexpr float kCardAspect = 79.0f * 1440 / 512 / (119.0f * kGame);   // the drawings as the PS2 shows them: its pixels are wider
constexpr float kFoot = 1080 - 40;
constexpr int kSeqSelect = 5, kSeqPayout = 18;      // mini_g.c enum PokerSeq
constexpr int kChoice = 10;                         // GPU_MOUSE_UI_CASINO: 10 + a choice

const char* const kHand[10] = {"", N_("One Pair"), N_("Two Pairs"), N_("Three of a Kind"), N_("Straight"), N_("Flush"), N_("Full House"), N_("Four of a Kind"),
                               N_("Straight Flush"), N_("Royal Flush")};

/* ------------------------------------------------------------- the table */
/* tiles: how much of the POKER tiles shows (the cards take their place, larger than the PS2's) */
void Table(float tiles) {
    Fill({0, 0, ui.W, ui.H}, IM_COL32(2, 9, 6, 255));
    const ImTextureID pic = ArtImage(kTable);
    const float x0 = (ui.W - 1440) * 0.5f;
    if (pic) {
        // the felt without the tiles and their lights, stretched over the window; the picture fades into it at its edges
        Image(pic, {0, 0, ui.W, ui.H}, {0.02f, 0.66f}, {0.98f, 0.97f}, IM_COL32(150, 150, 150, 255));
        constexpr int kSlices = 24;
        constexpr float kSoft = 150;
        const int a = int(255 * tiles);
        for (int i = 0; i < kSlices && a > 0; ++i) {
            const float w = kSoft / kSlices, u0 = float(i) * w / 1440, u1 = float(i + 1) * w / 1440;
            const ImU32 tint = IM_COL32(205, 205, 205, int(float(a) * Smooth((float(i) + 0.5f) / kSlices)));
            Image(pic, {x0 + float(i) * w, 0, w + 0.5f, ui.H}, {u0, 0}, {u1, 1}, tint);
            Image(pic, {x0 + 1440 - float(i + 1) * w - 0.5f, 0, w + 0.5f, ui.H}, {1 - u1, 0}, {1 - u0, 1}, tint);
        }
        if (a > 0) Image(pic, {x0 + kSoft, 0, 1440 - 2 * kSoft, ui.H}, {kSoft / 1440, 0}, {1 - kSoft / 1440, 1}, IM_COL32(205, 205, 205, a));
    }
    // the light falls on the middle of the table
    GradH({0, 0, ui.W * 0.22f, ui.H}, IM_COL32(0, 0, 0, 170), IM_COL32(0, 0, 0, 0));
    GradH({ui.W * 0.78f, 0, ui.W * 0.22f, ui.H}, IM_COL32(0, 0, 0, 0), IM_COL32(0, 0, 0, 170));
    GradV({0, ui.H * 0.55f, ui.W, ui.H * 0.45f}, IM_COL32(0, 0, 0, 0), IM_COL32(0, 0, 0, 150));
}

/* ------------------------------------------------------------- the cards */
/* The card's picture with its corners rounded: the disc's cards are square pictures whose corners (about 3.5 of
   their 79 pixels) are the sheet's dark grey, which the PS2's grey window hid and the felt does not.  The rounded
   outline is drawn opaque, with a ring a pixel and a half wide around it fading out, so the edge is soft. */
void CardImage(ImTextureID t, const R& r, ImU32 tint) {
    constexpr int kSeg = 6, kN = 4 * (kSeg + 1);
    const float rad = std::min(r.w * 3.6f / 79, r.w * 0.5f), soft = 1.5f / ui.s;   // soft: in units, 1.5 pixels
    ImVec2 in[kN], out[kN], uv[kN];
    static const float kCx[4] = {1, 0, 0, 1}, kCy[4] = {1, 1, 0, 0};    // the corners: bottom right, bottom left, top left, top right
    for (int c = 0, k = 0; c < 4; ++c)
        for (int j = 0; j <= kSeg; ++j, ++k) {
            const float a = (float(c) + float(j) / kSeg) * 1.5707963f;
            const float ox = r.x + (kCx[c] ? r.w - rad : rad), oy = r.y + (kCy[c] ? r.h - rad : rad);
            const float dx = std::cos(a), dy = std::sin(a);
            const float x = ox + dx * rad, y = oy + dy * rad;
            in[k] = {(x - dx * soft * 0.5f) * ui.s, (y - dy * soft * 0.5f) * ui.s};
            out[k] = {(x + dx * soft * 0.5f) * ui.s, (y + dy * soft * 0.5f) * ui.s};
            uv[k] = {(x - r.x) / r.w, (y - r.y) / r.h};
        }
    const ImU32 col = Fade(tint, ui.a), edge = col & 0x00ffffffu;
    ui.dl->PushTextureID(t);
    ui.dl->PrimReserve((kN - 2) * 3 + kN * 6, 2 * kN);
    const unsigned base = ui.dl->_VtxCurrentIdx;
    for (int i = 0; i < kN; ++i) ui.dl->PrimWriteVtx(in[i], uv[i], col);
    for (int i = 0; i < kN; ++i) ui.dl->PrimWriteVtx(out[i], uv[i], edge);
    for (int i = 1; i < kN - 1; ++i) {
        ui.dl->PrimWriteIdx(ImDrawIdx(base));
        ui.dl->PrimWriteIdx(ImDrawIdx(base + unsigned(i)));
        ui.dl->PrimWriteIdx(ImDrawIdx(base + unsigned(i) + 1));
    }
    for (int i = 0; i < kN; ++i) {
        const unsigned a = base + unsigned(i), b = base + unsigned((i + 1) % kN);
        for (unsigned q : {a, b, b + kN, a, b + kN, a + kN}) ui.dl->PrimWriteIdx(ImDrawIdx(q));
    }
    ui.dl->PopTextureID();
}

void CardFace(int v, const R& r, ImU32 tint) {
    const ImTextureID t = v >= 0 && v <= HUD_PK_CARD_BACK ? ArtImage(kCard0 + uint32_t(v)) : ImTextureID(0);
    Round({r.x + 4, r.y + 10, r.w, r.h}, IM_COL32(0, 0, 0, 110), std::min(9.0f, r.w * 0.5f));   // its shadow on the felt
    if (t) CardImage(t, r, tint);
    else Round(r, IM_COL32(232, 228, 220, 255), 8);                           // the drawing is on its way
}

/* Where the five places are: as large as the window allows */
R Place(int i) {
    float h = 392, w = h * kCardAspect, gap = 28;
    const float need = 5 * w + 4 * gap;
    if (need > ui.page.w) {
        const float k = ui.page.w / need;
        h *= k, w *= k, gap *= k;
    }
    const float x = ui.W * 0.5f - need * (h / 392) * 0.5f + float(i) * (w + gap);
    return {x, 84, w, h};
}

void Cards() {
    const HudPoker& p = P();
    static int shown[5] = {HUD_PK_CARD_NONE, HUD_PK_CARD_NONE, HUD_PK_CARD_NONE, HUD_PK_CARD_NONE, HUD_PK_CARD_NONE};
    static int before[5];
    static double turned[5] = {-9, -9, -9, -9, -9};
    const bool select = p.seq == kSeqSelect;
    for (int i = 0; i < 5; ++i) {       // a light over each place, as the tiles have theirs
        const R r = Place(i);
        Glow(r.cx(), r.y + r.h * 0.3f, r.w * 0.95f, r.h * 0.75f, IM_COL32(150, 255, 190, int(26 * ui.a)));
        if (p.bonus_on && p.card[i] == HUD_PK_CARD_NONE) {     // double or nothing: where the next guesses' cards will fall
            const float rad = r.w * 3.6f / 79;
            Round(r, IM_COL32(0, 0, 0, 70), rad);
            ui.dl->AddRect({r.x * ui.s, r.y * ui.s}, {r.r() * ui.s, r.b() * ui.s}, Fade(IM_COL32(190, 230, 200, 255), 0.22f * ui.a),
                           rad * ui.s, 0, 2 * ui.s);
        }
    }
    for (int i = 0; i < 5; ++i) {
        const int v = p.card[i];
        if (v != shown[i]) {    // turned over, unless it came or went
            if (v != HUD_PK_CARD_NONE && shown[i] != HUD_PK_CARD_NONE) turned[i] = ui.t, before[i] = shown[i];
            shown[i] = v;
        }
        const float f = ui.motion ? std::clamp(float(ui.t - turned[i]) / 0.24f, 0.0f, 1.0f) : 1;
        const int side = f < 0.5f ? before[i] : v;   // the old side narrows to its edge, the new one opens from it
        if (side == HUD_PK_CARD_NONE) continue;
        R r = Place(i);
        // dealt: it falls in as the game moves it, eased between the game's steps
        r.y -= Ease(Key("pk drop", i), float(p.drop[i]) * kGame, 30);
        const bool held = select && !p.draw[i];
        r.y += Ease(Key("pk lift", i), held ? -18.0f : 0.0f, 18);
        R c = r;
        c.w = std::max(r.w * std::fabs(1 - 2 * f), 2.0f);
        c.x = r.cx() - c.w * 0.5f;
        const bool over = select && Hovered(GPU_MOUSE_UI_CASINO, i);
        const int lit = over ? 255 : select && p.draw[i] ? 214 : 240;      // the cards to be replaced stand back a little
        CardFace(side, c, IM_COL32(lit, lit, lit, 255));
        if (over) Stroke(r.in(-3), IM_COL32(255, 255, 255, 150), 2, 0);
        if (!select) continue;
        Hot(r, GPU_MOUSE_UI_CASINO, i);
        const R tag{r.cx() - 66, Place(i).b() + 18, 132, 38};      // what happens to it at the draw
        Round(tag, held ? c::kGold : IM_COL32(4, 10, 8, 200), 19);
        Text(kLabel, tag.cx(), tag.cy(), held ? c::kInk : c::kText3, held ? _("HELD") : _("DRAW"), kC);
    }
    if (select && !p.on_draw) {
        const int i = std::clamp(p.cur, 0, 4);
        R f = Place(i);
        f.y += !p.draw[i] ? -18.0f : 0.0f;
        Frame("pk card", f.in(-7), 12);
    }
}

/* ------------------------------------------------------------- the panels */
struct Layout {
    R pay, side, mid;      // the payouts on the left, the coins on the right, what to do between them
};
Layout Lay() {
    const R page = ui.page;
    const float y = 620, h = 350;
    const float pay_w = std::clamp(page.w * 0.34f, 560.0f, 660.0f), side_w = std::clamp(page.w * 0.22f, 300.0f, 420.0f);
    Layout l;
    l.pay = {page.x, y, pay_w, h};
    l.side = {page.r() - side_w, y, side_w, h};
    l.mid = {l.pay.r() + 30, y, l.side.x - 30 - (l.pay.r() + 30), h};
    return l;
}

void Payouts(const R& box) {
    const HudPoker& p = P();
    Panel(box);
    Icon(kIcoS, ic::kPokerChip, box.x + 40, box.y + 42, c::kGold);
    Text(kHead, box.x + 66, box.y + 42, c::kText, _("Payouts"));
    char b[96];
    TF(b, sizeof b, "%d coins a round", p.bet);
    Text(kLabel, box.r() - 28, box.y + 42, c::kText2, b, kRt);
    static const int kCol[2][5] = {{9, 8, 7, 6, 5}, {4, 3, 2, 1, 0}};      // as the game's table has them
    const float top = box.y + 84, row = (box.b() - 18 - top) / 5, cw = (box.w - 48 - 24) * 0.5f;
    // one size for the whole table, the largest its longest name fits ([display] text_size), not each name its own
    float fit = 1;
    for (int rank = 1; rank < 10; ++rank) {
        char m[16];
        std::snprintf(m, sizeof m, "\xc3\x97%d", p.rates[rank]);
        fit = std::min(fit, (cw - 40 - TextW(kNum, m)) / TextW(kRow, _(kHand[rank])));
    }
    const TextRoom room(ReadK() * fit);
    for (int c = 0; c < 2; ++c)
        for (int j = 0; j < 5; ++j) {
            const int rank = kCol[c][j];
            if (!rank) continue;
            const R r{box.x + 24 + float(c) * (cw + 24), top + float(j) * row, cw, row - 6};
            const bool won = rank == p.rank;
            if (won) {
                const float beat = ui.motion ? 0.5f + 0.5f * std::sin(float(ui.t) * 5) : 1;
                Glow(r.cx(), r.cy(), r.w * 0.7f, r.h * 1.4f, IM_COL32(243, 188, 74, int(60 + 50 * beat)));
                Slab(r, kFocus, 7);
            } else {
                Line(r.x, r.b() + 3, r.r(), r.b() + 3, c::kLine);
            }
            char m[16];
            std::snprintf(m, sizeof m, "\xc3\x97%d", p.rates[rank]);
            // the name gets all the row but the multiplier, so a 4:3 window still shows whole names
            Text(kRow, r.x + 14, r.cy(), won ? c::kInk : c::kText, _(kHand[rank]), kL, r.w - 40 - TextW(kNum, m));
            Text(kNum, r.r() - 14, r.cy(), won ? c::kInk : c::kGold, m, kRt);
        }
}

/* Double or nothing: each right guess doubles the prize, four of them at most */
void Ladder(const R& box) {
    const HudPoker& p = P();
    Panel(box);
    Icon(kIcoS, ic::kCards, box.x + 40, box.y + 42, c::kGold);
    Text(kHead, box.x + 66, box.y + 42, c::kText, _("Double or nothing"));
    Para(kBody, box.x + 28, box.y + 82, box.w - 56, c::kText2, _("Will the next card be higher or lower? Aces are low, and a tie wins."), 3);
    const float y = box.y + 236, w = (box.w - 56 - 3 * 26) / 4;
    for (int i = 0; i < 4; ++i) {
        const R r{box.x + 28 + float(i) * (w + 26), y, w, 72};
        const bool got = p.bonus > i + 1, next = !p.bonus_lost && p.bonus == i + 1;
        if (got) Slab(r, kFocus, 8);
        else if (next) {
            const float beat = ui.motion ? 0.5f + 0.5f * std::sin(float(ui.t) * 5) : 1;
            Fill(r, c::kRaised, 8);
            Stroke(r, Fade(c::kGold, 0.4f + 0.5f * beat), 2, 8);
        } else Fill(r, c::kWell, 8);
        char m[8];
        std::snprintf(m, sizeof m, "\xc3\x97%d", 2 << i);
        Text(kHead, r.cx(), r.cy(), got ? c::kInk : next ? c::kGold : c::kText3, m, kC);
        if (i < 3) {    // a small arrow to the next step (the type has no chevron)
            const float ax = r.r() + 9;
            Tri({ax, r.cy() - 7}, {ax + 8, r.cy()}, {ax, r.cy() + 7}, c::kText3);
        }
    }
}

void Coins(const R& box) {
    const HudPoker& p = P();
    Panel(box);
    Icon(kIcoS, ic::kCoins, box.x + 40, box.y + 42, c::kGold);
    Text(kHead, box.x + 66, box.y + 42, c::kText, _("Coins"));
    Num(kTitle, box.r() - 30, box.y + 120, c::kText, p.coins);
    if (!p.in_round) return;
    const bool won = p.seq > 8 || p.bonus_on;           // the pot is the winnings from the win on (mini_g.c POKER_SEQ_WIN)
    const R r{box.x + 18, box.y + 186, box.w - 36, 150};
    Fill(r, c::kWell, 10);
    Text(kLabel, r.x + 22, r.y + 34, won ? c::kGold : c::kText2, won ? _("PRIZE") : _("BET"));
    Num(kTitle, r.r() - 12, r.y + 96, won ? c::kGold : c::kText, p.pot);
}

/* ------------------------------------------------------------- what to do now */
void Ask(const R& mid) {
    const HudPoker& p = P();
    static const char* const kYesNo[] = {N_("Yes"), N_("No")};
    static const char* const kGuess[] = {N_("High"), N_("Low"), N_("Stop")};
    const char* const* names = p.ask == HUD_PK_ASK_GUESS ? kGuess : kYesNo;
    const int n = p.ask == HUD_PK_ASK_NO_COINS ? 0 : p.ask == HUD_PK_ASK_GUESS ? 3 : 2;
    const char* q = p.ask == HUD_PK_ASK_GUESS ? _("Higher or lower?") : p.ask_text;
    const float w = std::min(mid.w, 520.0f), row = 60;
    const float h = 96 + float(n ? n : 1) * row + 18;
    const R box{mid.cx() - w * 0.5f, mid.y + (p.rank ? 70 : 0), w, h};
    const float keep = ui.a;
    ui.a *= In(Key("pk ask", p.ask), 0.2f);
    Panel(box);
    Para(kRow, box.x + 28, box.y + 30, box.w - 56, c::kText, q, 2);
    const int sel = std::clamp(p.ask_sel, 0, std::max(n - 1, 0));
    for (int i = 0; i < n; ++i) {
        const R r{box.x + 18, box.y + 96 + float(i) * row, box.w - 36, row - 8};
        const Look l = i == sel ? kFocus : Hovered(GPU_MOUSE_UI_CASINO, kChoice + i) ? kHover : kPlain;
        Slab(r, l);
        Text(kRow, r.x + 22, r.cy(), InkOf(l), _(names[i]));
        if (i == sel)   // x is the key's left edge, and a key name (Space, Enter) is wider than a pad button
            PromptPs2(PM_GLYPH_CIRCLE, r.r() - 16 - PromptPs2(PM_GLYPH_CIRCLE, 0, 0, 30, 0, false), r.cy(), 30, c::kInk);
        Hot(r, GPU_MOUSE_UI_CASINO, kChoice + i);
    }
    if (!n) {   // there are no coins: any button goes back
        const R r{box.x + 18, box.y + 96, box.w - 36, row - 8};
        const bool over = Hovered(GPU_MOUSE_UI_PROMPT, 0x20);
        Slab(r, over ? kHover : kFocus);
        Text(kRow, r.x + 22, r.cy(), InkOf(over ? kHover : kFocus), _("Back to the casino"));
        Hot(r, GPU_MOUSE_UI_PROMPT, 0x20);
    }
    ui.a = keep;
}

/* The hand that won, over the table */
void Won(const R& mid) {
    const HudPoker& p = P();
    if (p.rank <= 0 || p.rank > 9) return;
    const float in = In(Key("pk won", p.rank), 0.35f), keep = ui.a;
    ui.a *= in;
    const float y = mid.y + 26;
    Glow(mid.cx(), y, 340, 70, IM_COL32(243, 188, 74, 70));
    TextAt(kTitle, 0.9f + 0.1f * in, mid.cx(), y, c::kGold, kHand[p.rank], kC);
    ui.a = keep;
}

void DrawButton(const R& mid) {
    const HudPoker& p = P();
    const R r{mid.cx() - 170, mid.y + 20, 340, 70};
    const bool over = Hovered(GPU_MOUSE_UI_CASINO, 5);
    const Look l = p.on_draw ? kFocus : over ? kHover : kPlain;
    if (l == kPlain) Fill(r, c::kRaised, 10), Edge(r, 10);
    Slab(r, l, 10);
    Icon(kIcoS, ic::kCards, r.x + 40, r.cy(), Ink2Of(l));
    Text(kHead, r.x + 70, r.cy(), InkOf(l), _("Draw"));
    if (p.on_draw) PromptPs2(PM_GLYPH_CIRCLE, r.r() - 52, r.cy(), 32, c::kInk);
    Hot(r, GPU_MOUSE_UI_CASINO, 5);
    int n = 0;
    for (int i = 0; i < 5; ++i) n += p.draw[i] != 0;
    char b[96];
    if (n == 0) TF(b, sizeof b, "Keep all five cards");
    else TFN(b, sizeof b, n, "Replace %d card", "Replace %d cards", n);
    Text(kLabel, r.cx(), r.b() + 30, c::kText2, b, kC);
}

void Lost(const R& mid) {
    const float keep = ui.a;
    ui.a *= In(Key("pk lost"), 0.3f);
    TextAt(kTitle, 1, mid.cx(), mid.y + 60, c::kWarn, _("Wrong guess"), kC);
    Text(kRow, mid.cx(), mid.y + 124, c::kText2, _("The prize is lost."), kC);
    ui.a = keep;
}

/* The prompts at the foot, against the right edge */
struct Foot {
    float right = ui.page.r();
    void operator()(int glyph, const char* label, int mask) {
        right -= PromptW(glyph, label);
        PromptLabel(glyph, right, kFoot - 12, label, mask);
        right -= 16;
    }
    // two keys for one thing: left and right go from card to card (up and down are the Draw button's)
    void operator()(int g1, int g2, const char* label) {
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

}  // namespace

void PokerDraw() {
    const HudPoker& p = P();
    const float keep = ui.a;
    bool cards = false;
    for (int v : p.card) cards = cards || v != HUD_PK_CARD_NONE;
    Table(Ease(Key("pk tiles"), cards ? 0.0f : 1.0f, 6));
    ui.a *= In(Key("pk"), 0.3f);
    Cards();
    const Layout l = Lay();
    if (p.bonus_on) Ladder(l.pay);
    else Payouts(l.pay);
    Coins(l.side);
    Won(l.mid);
    if (p.ask) Ask(l.mid);
    else if (p.seq == kSeqSelect) DrawButton(l.mid);
    else if (p.bonus_lost) Lost(l.mid);
    Foot f;
    if (p.ask == HUD_PK_ASK_NO_COINS) f(PM_GLYPH_CIRCLE, _("Back"), 0x20);
    else if (p.ask) {
        f(PM_GLYPH_CROSS, p.ask == HUD_PK_ASK_PLAY ? _("Leave") : p.ask == HUD_PK_ASK_MORE ? _("Stop") : _("Take the prize"), 0x40);
        f(PM_GLYPH_CIRCLE, _("Choose"), 0x20);
    } else if (p.seq == kSeqSelect) {
        f(PM_GLYPH_CIRCLE, p.on_draw ? _("Draw") : p.draw[std::clamp(p.cur, 0, 4)] ? _("Hold") : _("Let go"), 0x20);
        if (p.on_draw) f(PM_GLYPH_UP, _("To the cards"), 0x1000);
        else f(PM_GLYPH_DOWN, _("To Draw"), 0x4000);
        f(PM_GLYPH_LEFT, PM_GLYPH_RIGHT, _("Card"));
    } else if (p.seq == kSeqPayout) {
        f(PM_GLYPH_CIRCLE, _("Take it all now"), 0x20);
    } else if (p.bonus_lost) {
        f(PM_GLYPH_CIRCLE, _("Go on"), 0x20);
    }
    ui.a = keep;
}

/* The pictures: asked for while the table is up and some are missing; let go a while after it has gone */
bool PokerWants(bool up) {
    static double gone_at = -1, asked_at = -10;
    if (!up) {
        if (gone_at < 0) gone_at = ui.t;
        else if (gone_at > 0 && ui.t - gone_at > 5) {
            for (uint32_t i = 0; i <= 64; ++i) ArtImageDrop(kCard0 + i);
            gone_at = 0;        // let go: nothing more to do until it is up again
        }
        return false;
    }
    gone_at = -1;
    bool all = ArtImageHas(kTable);
    for (uint32_t v = 0; v <= HUD_PK_CARD_BACK; ++v) all = all && ArtImageHas(kCard0 + v);
    if (all || ui.t - asked_at < 1) return false;
    asked_at = ui.t;
    return true;
}

}  // namespace xsgui
