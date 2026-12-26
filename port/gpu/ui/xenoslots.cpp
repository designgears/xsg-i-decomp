/* Choosing a deck for the card game in the modern UI: the deck to play with before a match, the deck to load into the
   deck builder, the slot to keep the deck built in (card_deck_chk.c CardLoadDeckProc, CardSaveDeckProc).  The five
   slots at the left, each with what it holds; the card read in the middle; the slot's cards at the right.  The game's
   own words lead the screen and its keys stand at the foot; its question ("Is this deck okay?") is a box of ours.  A
   click on a slot moves the cursor there, a click on the slot under it chooses it (xsg_card_hud.c xsgCardSlotsPick). */
#include "xenocard.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <utility>
#include <vector>

#include "gpu_ipc.h"
#include "pm.h"
#include "../pcui/icons.h"
#include "../pcui/ui.h"

namespace xsgui {
using namespace pcui;

namespace xc {
namespace {

const HudXcSlots& S() { return g_x->slots; }
bool Known(int id) { return id >= 0 && id < HUD_XC_CARDS && Card(id)->name[0]; }

}  // namespace

std::vector<PrintLine> Printed(int top) {
    std::vector<PrintLine> lines;
    if (!hud.print) return lines;
    const HudPrint& p = *hud.print;
    for (int i = 0; i < p.n && i < HUD_RUNS;) {
        int n = 1;
        while (i + n < p.n && i + n < HUD_RUNS && p.run[i + n].more) ++n;
        if (p.run[i].y >= top) {
            PrintLine ln;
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
    return lines;
}

namespace {

/* A slot: its name, how many cards and of what kind, a few of its battle cards fanned at the right */
void Slot(const R& r, int k) {
    const HudXcSlots& s = S();
    const int index = HUD_XC_SLOT + k;
    const bool cur = s.slot == k, over = Hovered(GPU_MOUSE_UI_XENOCARD, index);
    Hot(r, GPU_MOUSE_UI_XENOCARD, index);
    Slab(r, cur ? kCurrent : over ? kHover : kPlain, 9);   // the cursor's is the gliding frame, drawn after all
    int n = 0, types[3] = {}, shown[4], fan = 0;
    for (int i = 0; i < HUD_XC_PILE; ++i) {
        const int id = s.deck[k][i];
        if (id < 0) continue;
        ++n;
        const int t = Type(id);
        types[t == 1 ? 0 : t == 2 ? 1 : t == 4 ? 2 : 0] += Known(id);
        bool again = false;
        for (int f = 0; f < fan; ++f) again |= shown[f] == id;
        if (fan < 4 && t == 1 && Known(id) && !again) shown[fan++] = id;
    }
    // the fan: each card a little higher and further in than the one before, lifted for the slot under the cursor
    const float th = r.h - 34, tw = std::round(th * kArt * 0.62f), lift = Ease(Key("xs lift", k), cur ? 1.0f : 0.0f, 12);
    for (int f = fan - 1; f >= 0; --f) {
        const float x = r.r() - 20 - tw - float(f) * (tw * 0.42f), y = r.y + 17 - lift * float(fan - f) * 2.5f;
        Fill({x - 2, y - 2, tw + 4, th + 4}, IM_COL32(0, 0, 0, 120));
        Thumb({x, y, tw, th}, shown[f], true);
    }
    const float tx = r.x + 22, room = r.w - 44 - (fan ? tw + float(fan - 1) * tw * 0.42f + 20 : 0);
    Text(kHead, tx, r.y + 36, cur ? c::kGold : c::kText, s.name[k], kL, room);
    char b[96];
    TFN(b, sizeof b, n, "%d card", "%d cards", n);
    Text(kLabel, tx, r.y + 72, c::kText2, b, kL, room);
    static const char* const kType[3] = {N_("Battle"), N_("Event"), N_("Situation")};
    const ImU32 kCol[3] = {kBattleCol, kEventCol, kSituationCol};
    float x = tx;
    for (int t = 0; t < 3 && x < tx + room - 40; ++t) {
        Disc(x + 5, r.y + 104, 5, kCol[t]);
        TF(b, sizeof b, "%s %d", _(kType[t]), types[t]);
        x += 16 + Text(kMicro, x + 16, r.y + 104, c::kText3, b, kL, std::max(1.0f, tx + room - x - 16)) + 18;   // (not under the cards)
    }
}

/* The slot's cards as the game lists them: a click takes the cursor there, to read one */
void Cards(const R& panel) {
    const HudXcSlots& s = S();
    Panel(panel);
    Fill({panel.x, panel.y, panel.w, 4}, c::kGold);
    const int slot = std::clamp(s.slot, 0, HUD_XC_SLOTS_N - 1);
    Text(kHead, panel.x + 22, panel.y + 44, c::kText, s.name[slot], kL, panel.w - 160);
    int n = 0;
    for (int i = 0; i < s.rows_n; ++i) n += s.row_copies[i];
    char b[96];
    TFN(b, sizeof b, n, "%d card", "%d cards", n);
    Text(kLabel, panel.r() - 22, panel.y + 44, c::kText2, b, kRt);
    const R area{panel.x + 14, panel.y + 80, panel.w - 28, panel.b() - 14 - (panel.y + 80)};
    const int rows = std::max(1, s.rows_rows);
    const float rh = std::min(62.0f, std::floor(area.h / float(rows)));
    const int sel = s.rows_top + s.rows_cursor;
    for (int k = 0; k < rows; ++k) {
        const int at = s.rows_top + k;
        if (at >= s.rows_n) break;
        const int id = s.row[at];
        const R r{area.x, area.y + float(k) * rh, area.w, rh - 5};
        const int index = HUD_XC_SLOT_ROW + at;
        const bool over = Hovered(GPU_MOUSE_UI_XENOCARD, index);
        Hot(r, GPU_MOUSE_UI_XENOCARD, index);
        if (over && Known(id)) g_hover_card = id;
        Slab(r, at == sel && s.pane == 1 ? kCurrent : over ? kHover : kPlain, 7);
        const float th = r.h - 10;
        Thumb({r.x + 8, r.y + 5, std::round(th * kArt), th}, id, Known(id));
        std::snprintf(b, sizeof b, "\xc3\x97%d", s.row_copies[at]);
        Text(kLabel, r.r() - 14, r.cy(), c::kText2, b, kRt);
        const float x = r.x + 8 + std::round(th * kArt) + 12;
        Text(kRow, x, r.cy(), c::kText, Known(id) ? Card(id)->name : "?????", kL, r.r() - 70 - x);
    }
    if (s.pane == 1 && sel >= s.rows_top && sel < s.rows_top + rows && s.rows_n > 0)
        Frame("xs cards cursor", {area.x, area.y + float(sel - s.rows_top) * rh, area.w, rh - 5}, 7);
    // more than the window holds: where it stands (the wheel scrolls it)
    if (s.rows_n > rows) {
        const R track{panel.r() - 8, area.y, 3, rh * float(rows)};
        Round(track, IM_COL32(255, 255, 255, 18), 1.5f);
        const float h = std::max(24.0f, track.h * float(rows) / float(s.rows_n));
        Round({track.x, track.y + (track.h - h) * float(s.rows_top) / float(s.rows_n - rows), 3, h}, Fade(c::kGold, 0.7f), 1.5f);
    }
}

}  // namespace
}  // namespace xc

using namespace xc;

void XenoSlotsDraw() {
    const HudXcSlots& s = g_x->slots;
    const R page = ui.page;
    const float keep = ui.a;
    ui.a *= In(Key("xs", s.saving), 0.3f);
    Fill({0, 0, ui.W, ui.H}, IM_COL32(9, 12, 20, 255));
    GradV({0, 0, ui.W, ui.H}, IM_COL32(16, 24, 44, 255), IM_COL32(7, 9, 16, 255));
    Glow(page.x + page.w * 0.3f, 120, page.w * 0.5f, 260, IM_COL32(90, 120, 200, 22));
    // the game's words: its first line leads the screen (it says which side's deck, or that the deck is saved), the
    // keys it names stand at the foot; held while the game shows other words (a question, or the card text it prints
    // while the cursor is in the cards)
    static std::string head, line;
    static std::vector<std::pair<int, std::string>> keys;
    const bool asked = s.step != 0 || s.asking;
    if (!asked && !s.pane) {
        std::vector<PrintLine> said = Printed(0x130);
        std::string h, l;
        std::vector<std::pair<int, std::string>> k;
        for (PrintLine& ln : said) {
            if (!ln.keys.empty()) k = ln.keys;
            else if (h.empty()) h = ln.text;
            else if (l.empty()) l = ln.text;
        }
        if (!h.empty()) head = h, line = l;
        if (!k.empty()) keys = k;
    }
    Text(kTitle, page.x + 36, 64, c::kText, head.c_str(), kL, page.w - 72);
    if (!line.empty()) Text(kBody, page.x + 38, 104, c::kText2, line.c_str(), kL, page.w - 76);
    const float gap = 20, top = 136, foot = 1080 - 76;
    const float slots_w = std::clamp(page.w * 0.30f, 440.0f, 560.0f), cards_w = std::clamp(page.w * 0.27f, 400.0f, 500.0f);
    const float sh = std::min(150.0f, std::floor((foot - top) / HUD_XC_SLOTS_N));
    for (int k = 0; k < HUD_XC_SLOTS_N; ++k) Slot({page.x + 28, top + float(k) * sh, slots_w, sh - 12}, k);
    if (s.slot >= 0 && s.slot < HUD_XC_SLOTS_N && s.pane == 0)
        Frame("xs slot cursor", {page.x + 28, top + float(s.slot) * sh, slots_w, sh - 12}, 9);
    const R cards{page.r() - 28 - cards_w, top, cards_w, foot - top};
    Cards(cards);
    const float mid_l = page.x + 28 + slots_w + gap, mid_w = cards.x - gap - mid_l, dw = std::min(mid_w, 470.0f);
    const int read = g_hover_card >= 0 ? g_hover_card : g_x->cursor_card;
    if (read >= 0) Detail({mid_l + (mid_w - dw) * 0.5f, top, dw, 0}, read);
    // the keys the game names (Accept, Cancel), and the help
    float right = page.r() - 28;
    auto key = [&](int glyph, const char* label, int mask) {
        right -= PromptW(glyph, label);
        PromptLabel(glyph, right, 1080 - 38, label, mask);
        right -= 14;
    };
    key(PM_GLYPH_SELECT, _("Help"), 0x100);
    for (auto it = keys.rbegin(); it != keys.rend(); ++it) key(it->first, it->second.c_str(), GlyphMask(it->first));
    if (asked) Dialog(page.cx(), 540, page.w * 0.6f, 0x130);
    ui.a = keep;
}

/* Choosing the match (fase 10, 11 step 4): the exhibition's opponent, or the tournament's five with the rounds won and
   the next lit, and the game's question under them; its keys are buttons a click presses.  Held while the game fades
   to the table (step 5), when it prints nothing. */
void XenoFoesDraw() {
    const HudXcFoes& f = g_x->foes;
    const R page = ui.page;
    const bool tour = f.n > 1;
    const float keep = ui.a;
    ui.a *= In(Key("xf", f.n), 0.3f);
    Fill({0, 0, ui.W, ui.H}, IM_COL32(9, 12, 20, 255));
    GradV({0, 0, ui.W, ui.H}, IM_COL32(16, 24, 44, 255), IM_COL32(7, 9, 16, 255));
    Glow(page.cx(), 380, page.w * 0.42f, 320, IM_COL32(90, 120, 200, 24));
    Text(kTitle, page.x + 36, 64, c::kText, tour ? _("Tournament") : _("Exhibition"));
    const float t = float(ui.t), w = std::min(page.w - 120, 760.0f), x = page.cx() - w * 0.5f;
    float y;
    if (tour) {
        const float rh = 92;
        y = 150;
        for (int k = 0; k < f.n && k < HUD_XC_FOES_N; ++k) {
            const float in = Out(In(Key("xf round", k), 0.35f, 0.05f * float(k)));
            const R r{x + (1 - in) * 40, y + float(k) * rh, w, rh - 12};
            const bool won = k < f.at, next = k == f.at;
            const float keep2 = ui.a;
            ui.a *= in;
            Panel(r);
            if (next) Glow(r.cx(), r.cy(), r.w * 0.6f, r.h, IM_COL32(230, 190, 90, int(26 + 12 * std::sin(t * 2.4f))));
            char tag[96];
            TF(tag, sizeof tag, "BATTLE %d", k + 1);
            Text(kMicro, r.x + 28, r.y + 26, next ? c::kGold : c::kText3, tag);
            Text(kHead, r.x + 28, r.y + 56, won ? c::kText3 : next ? c::kText : c::kText2, f.name[k], kL, r.w - 110);
            if (won) IconAt(ic::kCheckCircle, r.r() - 44, r.cy(), 30, c::kGold);
            ui.a = keep2;
        }
        if (f.at >= 0 && f.at < f.n) Frame("xf round cursor", {x, y + float(f.at) * rh, w, rh - 12}, 12);
        y += float(f.n) * rh + 16;
    } else {
        // the opponent's plate: its deck face down, a stack that breathes
        const float in = Out(In(Key("xf plate"), 0.4f));
        const R r{x, 170 + (1 - in) * 30, w, 300};
        const float keep2 = ui.a;
        ui.a *= in;
        Panel(r);
        Glow(r.x + 130, r.cy(), 180, 180, IM_COL32(90, 130, 230, 40));
        const float cw = 150, ch = cw / kArt * 1.4f, lift = 3 * std::sin(t * 1.6f);
        for (int k = 2; k >= 0; --k)
            Back({r.x + 52 + float(k) * 10, r.cy() - ch * 0.5f - float(k) * 8 + lift * float(2 - k) * 0.5f, cw, ch});
        const float tx = r.x + 52 + cw + 20 + 48, nw = r.r() - 32 - tx;
        Text(kMicro, tx, r.cy() - 40, c::kText3, _("OPPONENT"));
        // the longer deck names ("13) Attack of the Gnosis") are a head's size, whole
        Text(TextW(kTitle, f.name[0]) <= nw ? kTitle : kHead, tx, r.cy() + 4, c::kText, f.name[0], kL, nw);
        Line(tx, r.cy() + 40, tx + std::min(nw, 220.0f) * in, r.cy() + 40, Fade(c::kGold, 0.7f));
        ui.a = keep2;
        y = r.b() + 28;
    }
    // the game's question, and its keys
    static std::vector<PrintLine> said;
    std::vector<PrintLine> now = Printed(300);
    if (!now.empty()) said = std::move(now);
    if (!said.empty()) {
        float h = 40;
        for (const PrintLine& ln : said) h += ln.keys.empty() ? Para(kBody, 0, 0, w - 80, 0, ln.text.c_str(), 99, false) + 6 : 64;
        const R q{x, y, w, h};
        Fill(q, IM_COL32(10, 15, 26, 235));
        Panel(q);
        Edge(q, 12);
        if (f.quitting) Line(q.x, q.y, q.r(), q.y, Fade(c::kGold, 0.8f));
        float ly = q.y + 22;
        for (const PrintLine& ln : said) {
            if (ln.keys.empty()) {
                ly += Para(kBody, q.x + 40, ly, w - 80, c::kText, ln.text.c_str()) + 6;
                continue;
            }
            float kw = -16;
            for (auto& k : ln.keys) kw += PromptW(k.first, k.second.c_str()) + 16;
            float kx = q.r() - 40 - kw;
            for (auto& k : ln.keys) kx += PromptLabel(k.first, kx, ly + 32, k.second.c_str(), GlyphMask(k.first)) + 16;
            ly += 64;
        }
    }
    if (!f.quitting) PromptLabel(PM_GLYPH_START, page.r() - 28 - PromptW(PM_GLYPH_START, _("Exit")), 1080 - 38, _("Exit"), 0x800);
    ui.a = keep;
}

}  // namespace xsgui
