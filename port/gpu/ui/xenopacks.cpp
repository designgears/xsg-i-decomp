/* Opening card packs (fase 2, card_view_proc.c CardOpenProc) in the modern UI.  Choosing: the packs owned on a shelf
   at the left, the game's own pack turning in a lit window in the middle (its 3D shows through), the game's words and
   the button to open it at the right.  Opened: the pack's cards come out one after another and turn face up, the rare
   one with a gold shine, those new to the collection marked; the card looked at is read in full.  A click on a pack of
   the shelf chooses it, on the chosen one (or the pack itself) opens it; a click on a card looks at it
   (xsg_card_hud.c xsgCardPacksPick). */
#include "xenocard.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "gpu_ipc.h"
#include "pm.h"
#include "../pcui/icons.h"
#include "../pcui/ui.h"

namespace xsgui {
using namespace pcui;

namespace xc {
namespace {

constexpr int kStarter = 17;   // CardConvertNameLst: 0..16 promotion cards, 17 the starter set, 18, 19 the packs
const HudXcPacks& P() { return g_x->packs; }

/* The game's words in its box at the foot (y 0x120 on, 512 x 448): runs of spaces it pads with closed up */
std::string Tidy(const std::string& s) {
    std::string out;
    for (char ch : Plain(s.c_str())) {
        if (ch == ' ' && (out.empty() || out.back() == ' ')) continue;
        out += ch;
    }
    while (!out.empty() && out.back() == ' ') out.pop_back();
    for (size_t i = out.find(" ?"); i != std::string::npos; i = out.find(" ?")) out.erase(i, 1);
    return out;
}

/* What the game prints from y `top` on, a line a row: this screen prints a line in pieces ("Open", the pack's name,
   "?"; a count's digits one by one), each at its own x */
std::vector<PrintLine> Rows(int top) {
    std::vector<PrintLine> out;
    if (!hud.print) return out;
    const HudPrint& pr = *hud.print;
    std::vector<std::pair<int, std::pair<int, std::string>>> pieces;   // y, x, text
    for (int i = 0; i < pr.n && i < HUD_RUNS;) {
        int n = 1;
        while (i + n < pr.n && i + n < HUD_RUNS && pr.run[i + n].more) ++n;
        std::string t;
        for (int j = 0; j < n; ++j) t += pr.pool + pr.run[i + j].at;
        if (pr.run[i].y >= top) pieces.push_back({pr.run[i].y, {pr.run[i].x, t}});
        i += n;
    }
    std::sort(pieces.begin(), pieces.end());
    for (size_t i = 0; i < pieces.size();) {
        size_t j = i;
        std::string t;
        while (j < pieces.size() && pieces[j].first == pieces[i].first) {
            const std::string& next = pieces[j++].second.second;
            // pieces stand apart ("Open" and the name), but a number's digits run on
            if (!t.empty() && !next.empty() && !(std::isdigit((unsigned char)t.back()) && std::isdigit((unsigned char)next[0])))
                t += ' ';
            t += next;
        }
        i = j;
        // the full-width digits come out with a space at their side: "2 6" is 26
        for (size_t k = 1; k + 1 < t.size(); ++k)
            if (t[k] == ' ' && std::isdigit((unsigned char)t[k - 1]) && std::isdigit((unsigned char)t[k + 1])) t.erase(k--, 1);
        PrintLine ln;
        for (const char* s = t.c_str(); *s;) {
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
                ln.text += *s++;
            }
        }
        if (!ln.keys.empty() || Tidy(ln.text).size()) out.push_back(std::move(ln));
    }
    return out;
}

/* The copies sold (step 12): the game's two lines, the money in gold, and its key to go on */
void Sold(const R& page) {
    const std::vector<PrintLine> rows = Rows(0x120);
    if (rows.empty()) return;
    const float keep = ui.a, in = In(Key("xp sold", P().serial), 0.2f);
    ui.a *= in;
    Fill({0, 0, ui.W, ui.H}, IM_COL32(0, 0, 0, 120));
    const float w = std::clamp(page.w * 0.4f, 560.0f, 720.0f), h = 230;
    const R b{page.cx() - w * 0.5f, 540 - h * 0.5f + (1 - Out(in)) * 16, w, h};
    Fill(b, IM_COL32(10, 15, 26, 240));
    Panel(b);
    Edge(b, 12);
    IconAt(ic::kCards, b.x + 48, b.y + 64, 30, c::kGold);
    Para(kBody, b.x + 84, b.y + 46, b.w - 120, c::kText, Tidy(rows[0].text).c_str(), 2);
    if (rows.size() > 1) Text(kHead, b.x + 84, b.y + 130, c::kGold, Tidy(rows[1].text).c_str(), kL, b.w - 120);
    PromptLabel(PM_GLYPH_CIRCLE, b.r() - 40 - PromptW(PM_GLYPH_CIRCLE, _("Continue")), b.b() - 40, _("Continue"), 0x20);
    ui.a = keep;
}

/* Where the game turns its pack (512 x 448: centred at 256, from 16 to about 290 high), with room for it to turn */
R Stage() {
    const ImVec2 a = InPicture(128 * 16, 8 * 16), b = InPicture(384 * 16, 300 * 16);
    return {a.x, a.y, b.x - a.x, b.y - a.y};
}

/* All but the stage covered, the game's own arrows and box with it: the pack in its window, lit from behind */
void Surround(const R& st, float open) {
    Around(st);
    // the window's own dark, a soft vignette in from its edges, the light opening the pack sends out
    GradV({st.x, st.y, st.w, 90}, IM_COL32(9, 12, 20, 200), IM_COL32(9, 12, 20, 0));
    GradV({st.x, st.b() - 120, st.w, 120}, IM_COL32(9, 12, 20, 0), IM_COL32(9, 12, 20, 230));
    GradH({st.x, st.y, 80, st.h}, IM_COL32(9, 12, 20, 200), IM_COL32(9, 12, 20, 0));
    GradH({st.r() - 80, st.y, 80, st.h}, IM_COL32(9, 12, 20, 0), IM_COL32(9, 12, 20, 200));
    if (open > 0) Glow(st.cx(), st.cy(), st.w * (0.4f + open), st.h * (0.4f + open), Fade(c::kGold, 0.5f * open));
    const float pulse = 0.5f + 0.5f * std::sin(float(ui.t) * 1.6f);
    Stroke(st, Mix(IM_COL32(255, 255, 255, 30), Fade(c::kGold, 0.45f), pulse * 0.5f + open), 1.5f, 14);
    Glow(st.cx(), st.b() + 6, st.w * 0.45f, 26, IM_COL32(120, 150, 230, 26));
}

/* The packs owned: one row a kind, the chosen one current; a click chooses, a click on the chosen one opens it */
void Shelf(const R& panel) {
    const HudXcPacks& p = P();
    Panel(panel);
    Fill({panel.x, panel.y, panel.w, 4}, c::kGold);
    Text(kHead, panel.x + 22, panel.y + 40, c::kText, _("Card packs"), kL, panel.w - 44);
    int kinds = 0, total = 0;
    for (int k = 0; k < HUD_XC_PACK_KINDS; ++k) kinds += p.packs[k] > 0, total += p.packs[k];
    char b[32];
    std::snprintf(b, sizeof b, "%d", total);
    Text(kLabel, panel.r() - 22, panel.y + 40, c::kText2, b, kRt);
    const float top = panel.y + 76, rh = std::min(64.0f, std::floor((panel.b() - 14 - top) / float(std::max(kinds, 1))));
    int row = 0;
    float cur_y = -1;
    for (int k = 0; k < HUD_XC_PACK_KINDS; ++k) {
        if (p.packs[k] <= 0) continue;
        const R r{panel.x + 12, top + float(row++) * rh, panel.w - 24, rh - 6};
        const int index = HUD_XC_PACK + k;
        const bool cur = p.kind == k, over = p.step == 5 && Hovered(GPU_MOUSE_UI_XENOCARD, index);
        if (p.step == 5) Hot(r, GPU_MOUSE_UI_XENOCARD, index);
        Slab(r, cur ? kCurrent : over ? kHover : kPlain, 7);
        if (cur) cur_y = r.y;
        IconAt(k >= kStarter ? ic::kCards : ic::kSparkle, r.x + 26, r.cy(), 20, cur ? c::kGold : c::kText3);
        std::snprintf(b, sizeof b, "\xc3\x97%d", p.packs[k]);
        const float nw = TextW(kLabel, b);
        Text(kRow, r.x + 48, r.cy(), cur ? c::kGold : c::kText, Tidy(p.name[k]).c_str(), kL, r.w - 72 - nw);
        Text(kLabel, r.r() - 14, r.cy(), c::kText2, b, kRt);
    }
    if (cur_y >= 0) Frame("xp shelf cursor", {panel.x + 12, cur_y, panel.w - 24, rh - 6}, 7);
}

/* A round arrow beside the stage (HUD_XC_PACK_ARROW + which): the pack before, the pack after */
void Arrow(float cx, float cy, int which) {
    const int index = HUD_XC_PACK_ARROW + which;
    const R r{cx - 34, cy - 34, 68, 68};
    const bool over = Hovered(GPU_MOUSE_UI_XENOCARD, index);
    Hot(r, GPU_MOUSE_UI_XENOCARD, index);
    const float lit = Ease(Key("xp arrow", which), over ? 1.0f : 0.0f, 14);
    Disc(cx, cy, 34, Mix(IM_COL32(10, 15, 26, 230), IM_COL32(40, 52, 80, 240), lit));
    Ring(cx, cy, 34, Mix(IM_COL32(255, 255, 255, 50), c::kGold, lit), 1.5f);
    IconAt(which ? ic::kCaretRight : ic::kCaretLeft, cx + (which ? 2.0f : -2.0f) + (which ? 3 : -3) * lit, cy, 28,
           Mix(c::kText2, c::kText, lit));
}

/* The chosen pack: the game's words for it, and the button that opens it */
void Offer(const R& panel, const std::vector<PrintLine>& said) {
    const HudXcPacks& p = P();
    Panel(panel);
    Fill({panel.x, panel.y, panel.w, 4}, c::kGold);
    const int k = std::clamp(p.kind, 0, HUD_XC_PACK_KINDS - 1);
    const float keep = ui.a;
    ui.a *= In(Key("xp offer", k), 0.2f);
    Text(kMicro, panel.x + 24, panel.y + 36, c::kText3, k >= kStarter ? _("PACK") : _("PROMOTION"), kL, panel.w - 48);
    float y = panel.y + 52;
    y += Para(kHead, panel.x + 24, y, panel.w - 48, c::kGold, Tidy(p.name[k]).c_str(), 2);
    y += 16;
    // the game's lines below its question ("Number of packs: 1"); its question itself is the button
    for (size_t i = 1; i < said.size(); ++i)
        if (said[i].keys.empty()) y += Para(kBody, panel.x + 24, y, panel.w - 48, c::kText2, Tidy(said[i].text).c_str(), 3) + 6;
    ui.a = keep;
    // open: the game's question as the button, its circle the key
    const std::string ask = said.empty() ? std::string() : Tidy(said[0].text);
    const float bw = std::min(panel.w - 40, 360.0f);   // under the stage, a wide panel: the button at its right
    const R btn{panel.r() - 20 - bw, panel.b() - 84, bw, 64};
    const bool over = Hovered(GPU_MOUSE_UI_XENOCARD, HUD_XC_PACK_OPEN);
    Hot(btn, GPU_MOUSE_UI_XENOCARD, HUD_XC_PACK_OPEN);
    const float lit = Ease(Key("xp open"), over ? 1.0f : 0.0f, 14);
    Fill(btn, Mix(Fade(c::kGold, 0.85f), c::kGold, lit), 10);
    Glow(btn.cx(), btn.cy(), btn.w * 0.6f, 40, Fade(c::kGold, 0.10f + 0.12f * lit + 0.05f * std::sin(float(ui.t) * 2.4f)));
    IconAt(ic::kSparkle, btn.x + 34, btn.cy(), 22, c::kGoldDeep);
    Text(kRowB, btn.x + 58, btn.cy(), IM_COL32(20, 16, 8, 255), ask.empty() ? _("Open") : ask.c_str(), kL, btn.w - 70);
}

/* A card coming out of the pack: face down first, turned over after; the rare shines, a new one says so */
void Drawn(const R& r, int i, int id, bool rare, bool fresh, bool cur, bool pick) {
    const HudXcPacks& p = P();
    const int n = std::max(1, p.n);
    const float step = std::min(0.16f, 1.6f / float(n));
    const float t = In(Key("xp card", p.serial, i), 0.42f, 0.15f + step * float(i));
    const float rise = Out(std::min(1.0f, t * 2.2f)), turn = std::clamp(t * 1.6f - 0.35f, 0.0f, 1.0f);
    const float keep = ui.a;
    ui.a *= rise;
    const int index = HUD_XC_DRAWN + i;
    const bool over = pick && Hovered(GPU_MOUSE_UI_XENOCARD, index);
    if (pick) Hot(r, GPU_MOUSE_UI_XENOCARD, index);
    if (over && Card(id)->name[0]) g_hover_card = id;
    const float lift = Ease(Key("xp lift", p.serial, i), cur ? 1.0f : over ? 0.5f : 0.0f, 12);
    R c{r.x, r.y + (1 - rise) * 40 - lift * 8, r.w, r.h};
    if (rare && turn >= 1) Glow(c.cx(), c.cy(), c.w * 0.8f, c.h * 0.7f, Fade(c::kGold, 0.22f + 0.10f * std::sin(float(ui.t) * 2.2f)));
    Fill({c.x + 4, c.y + 8, c.w, c.h}, IM_COL32(0, 0, 0, 110), 6);
    // the turn: the back narrows to nothing, the face widens from it
    const float w = turn < 0.5f ? 1 - turn * 2 : turn * 2 - 1;
    const R f{c.cx() - c.w * 0.5f * w, c.y, c.w * w, c.h};
    const R art{f.x, f.y, f.w, std::min(f.h - 34, f.w / kArt)};
    if (turn < 0.5f) {
        Back(f);
    } else {
        Fill(f, IM_COL32(14, 19, 32, 255), 6);
        Cover(id, {art.x + 4, art.y + 4, art.w - 8, art.h - 8}, IM_COL32_WHITE);
        Fill({f.x, f.y, f.w, 3}, TypeCol(id));
        if (w > 0.9f)
            Text(kMicro, f.cx(), (art.b() + f.b()) * 0.5f, cur ? c::kGold : c::kText, Card(id)->name, kC, f.w - 12);
        Stroke(f, rare ? c::kGold : IM_COL32(255, 255, 255, over ? 90 : 40), rare ? 2.0f : 1.0f, 6);
        if (rare) {   // a band of light crossing the card now and then
            const float s = std::fmod(float(ui.t) * 0.45f + float(i) * 0.3f, 1.6f) - 0.3f;
            if (s > 0 && s < 1) {
                const ImVec2 band[4] = {{f.x + f.w * (s - 0.2f), f.b()}, {f.x + f.w * (s + 0.05f), f.b()},
                                        {f.x + f.w * (s + 0.35f), f.y}, {f.x + f.w * (s + 0.1f), f.y}};
                PushClip(f);
                Poly(band, 4, IM_COL32(255, 236, 180, 46));
                PopClip();
            }
        }
        if (fresh && w > 0.9f) {
            const float bw = TextW(kMicro, _("NEW")) + 18;
            const R tag{f.r() - bw - 6, f.y + 8, bw, 24};
            Fill(tag, c::kGold, 12);
            Text(kMicro, tag.cx(), tag.cy(), IM_COL32(20, 16, 8, 255), _("NEW"), kC);
        }
    }
    ui.a = keep;
}

bool Fresh(int i, int id) {
    const HudXcPacks& p = P();
    if (p.step <= 10) return i < p.drawn_n && p.fresh[i];
    for (int k = 0; k < p.drawn_n; ++k) if (p.drawn[k] == id && p.fresh[k]) return true;
    return false;
}

/* The pack's cards laid out, as many to a row as fit */
void Spread(const R& area) {
    const HudXcPacks& p = P();
    const int n = std::max(1, p.n);
    const int cols = n <= 3 ? n : n <= 10 ? 5 : 8, rows = (n + cols - 1) / cols;
    const float gap = n <= 3 ? 36 : 18;
    float cw = (area.w - gap * float(cols - 1)) / float(cols);
    float ch = cw / kArt + 34;
    if (ch * float(rows) + gap * float(rows - 1) > area.h) {
        ch = (area.h - gap * float(rows - 1)) / float(rows);
        cw = (ch - 34) * kArt;
    }
    cw = std::min(cw, 380.0f), ch = std::min(ch, 380.0f / kArt + 34);
    const float x0 = area.cx() - (cw * float(cols) + gap * float(cols - 1)) * 0.5f;
    const float y0 = area.cy() - (ch * float(rows) + gap * float(rows - 1)) * 0.5f;
    const bool pick = p.step == 9 || p.step == 13;
    const bool rare = p.opened >= kStarter && p.step <= 10;   // the rare is drawn first (CardOpenProc); kept, the list is the game's order
    for (int i = 0; i < p.n; ++i) {
        const R r{x0 + float(i % cols) * (cw + gap), y0 + float(i / cols) * (ch + gap), cw, ch};
        Drawn(r, i, p.cards[i], rare && i == 0, Fresh(i, p.cards[i]), i == p.at && pick, pick);
    }
    if (pick && p.at >= 0 && p.at < p.n)
        Frame("xp card cursor", {x0 + float(p.at % cols) * (cw + gap) - 4, y0 + float(p.at / cols) * (ch + gap) - 12, cw + 8, ch + 8}, 8);
}

}  // namespace
}  // namespace xc

using namespace xc;

void XenoPacksDraw() {
    const HudXcPacks& p = g_x->packs;
    const R page = ui.page;
    const float keep = ui.a;
    float right = page.r() - 28;
    auto key = [&](int glyph, const char* label, int mask) {
        right -= PromptW(glyph, label);
        PromptLabel(glyph, right, 1080 - 38, label, mask);
        right -= 14;
    };
    if (p.step <= 6) {
        // choosing: the game's pack in its window, the shelf, the pack's words; opening: the window's light swells
        const R st = Stage();
        const float open = p.step == 6 ? Out(In(Key("xp opening", p.serial), 0.9f)) : 0.0f;
        Surround(st, open);
        // beside a 4:3 picture the sides are narrow: the shelf's own header names the screen, the pack's words go under
        // the stage
        const float side = std::min(st.x - page.x - 56, 420.0f);
        const bool narrow = side < 380;
        if (!narrow || p.step == 4) Text(kTitle, page.x + 36, 64, c::kText, _("Open card packs"), kL, page.w - 72);
        std::vector<PrintLine> said = Rows(0x120);
        if (p.step == 4) {   // none to open: the game's line under the empty window
            const std::string line = said.empty() ? std::string() : Tidy(said[0].text);
            IconAt(ic::kCards, st.cx(), st.cy() - 30, 56, c::kText3);
            Text(kBody, st.cx(), st.b() + 60, c::kText2, line.c_str(), kC, st.w + 200);
        } else {
            const float top = narrow ? 36 : 112, foot = 1080 - 76;
            Shelf({page.x + 28, top, side, foot - top});
            const R off = narrow ? R{st.x, st.b() + 24, st.w, foot - st.b() - 24}
                                 : R{page.r() - 28 - side, top, side, std::min(foot - top, 420.0f)};
            if (p.step == 5 && !p.asking) Offer(off, said);
            if (p.step == 5) {
                Hot(st, GPU_MOUSE_UI_XENOCARD, HUD_XC_PACK_OPEN);   // the pack itself opens it (the arrows over it win)
                int kinds = 0;
                for (int k = 0; k < HUD_XC_PACK_KINDS; ++k) kinds += p.packs[k] > 0;
                if (kinds > 1) Arrow(st.x + 44, st.cy(), 0), Arrow(st.r() - 44, st.cy(), 1);
            }
        }
        if (p.step == 5) key(PM_GLYPH_CIRCLE, _("Open"), 0x20);
        key(PM_GLYPH_START, _("Exit"), 0x800);
        if (p.asking) Dialog(page.cx(), 540, page.w * 0.6f, 300);
        return;
    }
    // opened: the cards on a stage of ours (the game's own reveal is flat), the one looked at read at the right
    ui.a *= In(Key("xp cards", p.serial), 0.25f);
    Fill({0, 0, ui.W, ui.H}, IM_COL32(9, 12, 20, 255));
    GradV({0, 0, ui.W, ui.H}, IM_COL32(16, 24, 44, 255), IM_COL32(7, 9, 16, 255));
    Glow(page.x + page.w * 0.35f, 420, page.w * 0.45f, 380, Fade(c::kGold, 0.06f));
    const int k = std::clamp(p.opened, 0, HUD_XC_PACK_KINDS - 1);
    const float detail_w = std::clamp(page.w * 0.26f, 380.0f, 470.0f);
    const float title_w = page.w - detail_w - 100;
    Text(kTitle, page.x + 36, 64, c::kGold, Tidy(p.name[k]).c_str(), kL, title_w);
    char b[96];
    TFN(b, sizeof b, p.n, "%d card", "%d cards", p.n);
    std::string sub = b;
    if (p.step >= 11 && p.sold > 0) {
        TFN(b, sizeof b, p.sold, "  \xc2\xb7  %d sold", "  \xc2\xb7  %d sold", p.sold);
        sub += b;
    }
    Text(kLabel, page.x + 38, 104, c::kText2, sub.c_str());
    const float top = 136, foot = 1080 - 76;
    const R area{page.x + 36, top, page.w - detail_w - 100, foot - top - 10};
    Spread(area);
    const int read = g_hover_card >= 0 ? g_hover_card : g_x->cursor_card;
    if (read >= 0) Detail({page.r() - 28 - detail_w, top, detail_w, 0}, read);
    if (p.step == 9 || p.step == 13) key(PM_GLYPH_CIRCLE, _("Done"), 0x20);
    if (p.step >= 13) key(PM_GLYPH_START, _("Exit"), 0x800);
    if (p.step == 12 && !p.asking) Sold(page);
    if (p.asking) Dialog(page.cx(), 540, page.w * 0.6f, 300);
    ui.a = keep;
}

}  // namespace xsgui
