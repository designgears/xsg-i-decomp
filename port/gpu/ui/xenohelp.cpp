/* The card game's help and its tutorial in the modern UI.  The help (helpState, card_disp.c CardHelpProc): its index as
   two lists, the categories and the chosen one's topics (a click on a category chooses it, on a topic opens its page,
   xsg_card_hud.c xsgCardHelpPick); a page as the game's text set anew for the wider column, the game's own picture for it
   in a window at the right.  The tutorial (fase 12): its pages are the game's pictures with their text in them, shown
   whole, with where the player is in them and the keys. */
#include "xenocard.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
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

const HudXcHelp& H() { return g_x->manual; }

/* A word of the game's text: its pieces, each in the run's colour (a colour run is a word the text marks: gold) */
struct Piece { std::string s; bool gold; };
struct Word { std::vector<Piece> p; float w = 0; bool br = false; bool gap = false; };

/* The game's text, cut for a column wider than the PS2's: its line ends were for its narrow box, so lines run on into
   one another; a blank line is a paragraph's end; a line after one ending a sentence that opens on a marked word or a
   button starts anew (the game's lists of keys and terms) */
std::vector<Word> Words(const char* text, pcui::Type t, std::string* mark) {
    std::vector<std::string> lines;
    for (const char* s = text;;) {
        const char* e = std::strchr(s, '\n');
        lines.emplace_back(s, e ? size_t(e - s) : std::strlen(s));
        if (!e) break;
        s = e + 1;
    }
    auto plain = [](const std::string& s) { return Plain(s.c_str()); };
    auto blank = [&](const std::string& s) { return plain(s).find_first_not_of(' ') == std::string::npos; };
    // the page's place among the pages of its topic ("1/3"), the game's last line: shown apart
    while (!lines.empty() && blank(lines.back())) lines.pop_back();
    if (!lines.empty()) {
        std::string l = plain(lines.back());
        l.erase(0, l.find_first_not_of(' '));
        while (!l.empty() && l.back() == ' ') l.pop_back();
        const size_t slash = l.find('/');
        if (slash != std::string::npos && slash > 0 && l.find_first_not_of("0123456789/") == std::string::npos) {
            *mark = l;
            lines.pop_back();
        }
    }
    std::vector<Word> out;
    bool gold = false, gap = false, br = false;
    std::string prev;
    for (const std::string& ln : lines) {
        if (blank(ln)) {
            gap = !out.empty();
            prev.clear();
            continue;
        }
        const std::string pl = plain(ln);
        const size_t first = pl.find_first_not_of(' ');
        if (!prev.empty() && !gap) {
            const char end = prev.back();
            const bool opens = ln.find_first_not_of(' ') != std::string::npos &&
                               (ln[ln.find_first_not_of(' ')] == '\x7f' || GlyphAt(pl.c_str() + first));
            if ((end == '.' || end == ':' || end == '!' || end == '?') && opens) br = true;
        }
        prev = pl;
        while (!prev.empty() && prev.back() == ' ') prev.pop_back();
        Word w;
        auto put = [&]() {
            if (w.p.empty()) return;
            for (const Piece& p : w.p) w.w += TextW(t, p.s.c_str());
            w.gap = gap, w.br = br;
            gap = br = false;
            out.push_back(std::move(w));
            w = Word();
        };
        for (size_t i = 0; i < ln.size();) {
            if (ln[i] == '\x7f' && i + 1 < ln.size()) {
                gold = ln[i + 1] == '1';
                i += 2;
            } else if (ln[i] == ' ') {
                put();
                ++i;
            } else {
                if (w.p.empty() || w.p.back().gold != gold) w.p.push_back({"", gold});
                w.p.back().s += ln[i++];
            }
        }
        put();
    }
    return out;
}

/* The words set in w from y: their height; drawn when asked */
float Set(const std::vector<Word>& words, pcui::Type t, float x, float y, float w, bool draw) {
    const float lh = LineH(t), space = TextW(t, "a b") - TextW(t, "ab");
    float cx = x, cy = y;
    bool started = false;
    for (const Word& wd : words) {
        if (started && (wd.gap || wd.br)) {
            cx = x;
            cy += wd.gap ? lh * 1.55f : lh;
        } else if (started && cx + space + wd.w > x + w) {
            cx = x;
            cy += lh;
        } else if (started) {
            cx += space;
        }
        started = true;
        if (draw)
            for (const Piece& p : wd.p) cx += Text(t, cx, cy + lh * 0.5f, p.gold ? c::kGold : c::kText, p.s.c_str());
        else
            cx += wd.w;
    }
    return started ? cy + lh - y : 0;
}

/* A side's arrow, a key the click presses (L1, R1): the page before, the page after */
void Turn(float cx, float cy, bool next, int mask) {
    const R r{cx - 30, cy - 30, 60, 60};
    const bool over = Hovered(GPU_MOUSE_UI_PROMPT, mask);
    Hot(r, GPU_MOUSE_UI_PROMPT, mask);
    const float lit = Ease(Key("xh turn", mask), over ? 1.0f : 0.0f, 14);
    Disc(cx, cy, 30, Mix(IM_COL32(10, 15, 26, 230), IM_COL32(40, 52, 80, 240), lit));
    Ring(cx, cy, 30, Mix(IM_COL32(255, 255, 255, 50), c::kGold, lit), 1.5f);
    IconAt(next ? ic::kCaretRight : ic::kCaretLeft, cx + (next ? 2.0f : -2.0f) * (1 + lit), cy, 24, Mix(c::kText2, c::kText, lit));
}

}  // namespace

void Around(const R& win) {
    const R part[4] = {{0, 0, ui.W, win.y}, {0, win.b(), ui.W, ui.H - win.b()}, {0, win.y, win.x, win.h},
                       {win.r(), win.y, ui.W - win.r(), win.h}};
    for (const R& r : part) {
        if (r.w <= 0 || r.h <= 0) continue;
        PushClip(r);
        Fill({0, 0, ui.W, ui.H}, IM_COL32(9, 12, 20, 255));
        GradV({0, 0, ui.W, ui.H}, IM_COL32(16, 24, 44, 255), IM_COL32(7, 9, 16, 255));
        PopClip();
    }
}

namespace {

/* The background, the page's: dark, lit faintly blue from the top left */
void Ground() {
    const R page = ui.page;
    Fill({0, 0, ui.W, ui.H}, IM_COL32(9, 12, 20, 255));
    GradV({0, 0, ui.W, ui.H}, IM_COL32(16, 24, 44, 255), IM_COL32(7, 9, 16, 255));
    Glow(page.x + page.w * 0.3f, 120, page.w * 0.5f, 260, IM_COL32(90, 120, 200, 22));
}

/* The index: the categories, and the topics of the one under the cursor */
void Index() {
    const HudXcHelp& h = H();
    const R page = ui.page;
    Text(kTitle, page.x + 36, 64, c::kText, _("Help"));
    const float top = 112, foot = 1080 - 76, gap = 24;
    const float cw = std::clamp(page.w * 0.28f, 400.0f, 520.0f), tw = std::clamp(page.w * 0.40f, 560.0f, 760.0f);
    const float x0 = page.cx() - (cw + gap + tw) * 0.5f;
    const R cats{x0, top, cw, foot - top}, tops{x0 + cw + gap, top, tw, foot - top};
    Panel(cats);
    Fill({cats.x, cats.y, cats.w, 4}, c::kGold);
    Text(kMicro, cats.x + 24, cats.y + 34, c::kText3, _("CATEGORIES"));
    const float rh = 64;
    for (int k = 0; k < HUD_XC_HELP_CATS; ++k) {
        const R r{cats.x + 12, cats.y + 60 + float(k) * rh, cats.w - 24, rh - 6};
        const int index = HUD_XC_HELP_CAT + k;
        const bool cur = h.category == k, over = Hovered(GPU_MOUSE_UI_XENOCARD, index);
        Hot(r, GPU_MOUSE_UI_XENOCARD, index);
        Slab(r, cur ? (h.state == 0x10 ? kCurrent : kFocus) : over ? kHover : kPlain, 7);
        const ImU32 ink = cur && h.state != 0x10 ? InkOf(kFocus) : cur ? c::kGold : c::kText;
        Text(kMicro, r.x + 22, r.cy(), cur && h.state != 0x10 ? ink : c::kText3, std::to_string(k + 1).c_str());
        Text(kRow, r.x + 52, r.cy(), ink, Plain(h.cats[k]).c_str(), kL, r.w - 70);
    }
    if (h.state == 0x10 && h.category >= 0 && h.category < HUD_XC_HELP_CATS)
        Frame("xh cat cursor", {cats.x + 12, cats.y + 60 + float(h.category) * rh, cats.w - 24, rh - 6}, 7);
    Panel(tops);
    Fill({tops.x, tops.y, tops.w, 4}, IM_COL32(150, 160, 190, 255));
    const int cat = std::clamp(h.category, 0, HUD_XC_HELP_CATS - 1);
    const float keep = ui.a;
    ui.a *= In(Key("xh topics", cat), 0.18f);
    Text(kMicro, tops.x + 24, tops.y + 34, c::kText3, _("TOPICS"));
    Text(kHead, tops.x + 24, tops.y + 72, c::kGold, Plain(h.cats[cat]).c_str(), kL, tops.w - 48);
    const float th = std::min(58.0f, std::floor((tops.b() - 12 - (tops.y + 104)) / float(std::max(1, h.topics))));
    for (int k = 0; k < h.topics && k < HUD_XC_HELP_TOPICS; ++k) {
        const R r{tops.x + 12, tops.y + 104 + float(k) * th, tops.w - 24, th - 6};
        const int index = HUD_XC_HELP_TOPIC + k;
        const bool cur = h.state == 0x20 && h.topic == k, over = Hovered(GPU_MOUSE_UI_XENOCARD, index);
        Hot(r, GPU_MOUSE_UI_XENOCARD, index);
        Slab(r, cur ? kCurrent : over ? kHover : kPlain, 7);
        IconAt(ic::kBookOpen, r.x + 26, r.cy(), 18, cur ? c::kGold : c::kText3);
        Text(kRow, r.x + 52, r.cy(), cur ? c::kGold : c::kText, Plain(h.topic_name[k]).c_str(), kL, r.w - 70);
    }
    if (h.state == 0x20 && h.topic >= 0 && h.topic < h.topics)
        Frame("xh topic cursor", {tops.x + 12, tops.y + 104 + float(h.topic) * th, tops.w - 24, th - 6}, 7);
    ui.a = keep;
}

/* A page: its category and place, its title, the game's text at the left and its picture at the right */
void Page() {
    const HudXcHelp& h = H();
    const R page = ui.page;
    const float top = 136, foot = 1080 - 76;
    // the game's picture for the page (its 3D cards, over the help's own backdrop): a window onto it
    const ImVec2 a = InPicture(206 * 16, 52 * 16), b = InPicture(500 * 16, 292 * 16);
    const R pic{a.x, a.y, b.x - a.x, b.y - a.y};
    const float text_w = std::clamp(page.w * 0.46f, 620.0f, 900.0f);
    std::string mark;
    const std::vector<Word> words = Words(h.body, kBody, &mark);
    // as high as its text, but no shorter than the picture's column beside it (the window, its counter and bar)
    const float text_h = Set(words, kBody, 0, 0, text_w - 64, false) + 64 + (mark.empty() ? 0 : 36);
    const float column = InPicture(0, 292 * 16).y + 94 - top;
    const R panel{page.x + 28, top, text_w, std::min(foot - top, std::max(text_h, column))};
    // cover all but the window, then frame it beside the text, where the game drew it
    const R win{std::max(pic.x, panel.r() + 40), pic.y, pic.r() - std::max(pic.x, panel.r() + 40), pic.h};
    Around(win);
    GradV({win.x, win.b() - 80, win.w, 80}, IM_COL32(9, 12, 20, 0), IM_COL32(9, 12, 20, 200));
    Stroke(win, IM_COL32(255, 255, 255, 40), 1.5f, 12);
    const int cat = std::clamp(h.page_cat, 0, HUD_XC_HELP_CATS - 1);
    char b2[48];
    std::snprintf(b2, sizeof b2, "%d / %d", h.page_at, h.page_n);
    const float keep = ui.a;
    ui.a *= In(Key("xh page", h.page), 0.2f);
    Text(kMicro, page.x + 38, 52, c::kGold, Plain(h.cats[cat]).c_str(), kL, text_w);
    Text(kTitle, page.x + 36, 92, c::kText, Plain(h.title).c_str(), kL, page.w - 300);
    Panel(panel);
    Fill({panel.x, panel.y, panel.w, 4}, c::kGold);
    Set(words, kBody, panel.x + 32, panel.y + 32, panel.w - 64, true);
    if (!mark.empty()) Text(kLabel, panel.r() - 28, panel.b() - 30, c::kText3, mark.c_str(), kRt);
    ui.a = keep;
    // where the page stands in its category, and the turns to the pages beside it
    const float mid = win.b() + 56;
    Turn(win.x + 30, mid, false, 0x4);
    Turn(win.r() - 30, mid, true, 0x8);
    Text(kNum, win.cx(), mid, c::kText, b2, kC);
    const R bar{win.x + 80, mid + 34, win.w - 160, 4};
    Round(bar, IM_COL32(255, 255, 255, 20), 2);
    const float k = h.page_n ? float(h.page_at) / float(h.page_n) : 0;
    Round({bar.x, bar.y, std::max(4.0f, bar.w * Ease(Key("xh at"), k, 10)), bar.h}, Fade(c::kGold, 0.8f), 2);
}

}  // namespace
}  // namespace xc

using namespace xc;

void XenoHelpDraw() {
    const HudXcHelp& h = g_x->manual;
    const R page = ui.page;
    const float keep = ui.a;
    ui.a *= In(Key("xh", h.state == 1 ? 1 : 0), 0.25f);
    float right = page.r() - 28;
    auto key = [&](int glyph, const char* label, int mask) {
        right -= PromptW(glyph, label);
        PromptLabel(glyph, right, 1080 - 38, label, mask);
        right -= 14;
    };
    if (h.state == 0x10 || h.state == 0x20) {
        Ground();
        Index();
        key(PM_GLYPH_SELECT, _("Close"), 0x100);
        key(PM_GLYPH_CROSS, _("Back"), 0x40);
        key(PM_GLYPH_CIRCLE, _("Open"), 0x20);
    } else {
        Page();
        key(PM_GLYPH_SELECT, _("Close"), 0x100);
        key(PM_GLYPH_CROSS, _("Back"), 0x40);
        key(PM_GLYPH_SQUARE, _("Index"), 0x80);
        key(PM_GLYPH_R1, _("Next"), 0x8);
        key(PM_GLYPH_L1, _("Previous"), 0x4);
    }
    ui.a = keep;
}

void XenoTutorialDraw() {
    const HudXcTutorial& t = g_x->tutorial;
    const R page = ui.page;
    // the page: the game's picture, its title and text in it, down to the PS2's bar of keys (ours are below)
    const ImVec2 a = InPicture(0, 0), b = InPicture(512 * 16, 326 * 16);
    const R pic{a.x, a.y, b.x - a.x, b.y - a.y};
    Around(pic);
    // where the player is: the page's number, a bar of all of them, the turns either side
    const int n = std::max(1, t.pages), at = std::clamp(t.page, 0, n - 1);
    const float mid = pic.b() + 70;
    const float w = std::min(page.w - 240, 900.0f), x = page.cx() - w * 0.5f;
    if (at > 0) Turn(x - 50, mid, false, 0x4);
    Turn(x + w + 50, mid, true, 0x8);
    char b2[32];
    std::snprintf(b2, sizeof b2, "%d / %d", at + 1, n);
    Text(kMicro, x, mid - 22, c::kText3, _("TUTORIAL"));
    Text(kNum, x + w, mid - 22, c::kText, b2, kRt);
    const R bar{x, mid + 6, w, 6};
    Round(bar, IM_COL32(255, 255, 255, 20), 3);
    Round({bar.x, bar.y, std::max(6.0f, bar.w * Ease(Key("xt at"), float(at + 1) / float(n), 10)), bar.h}, c::kGold, 3);
    float right = page.r() - 28;
    auto key = [&](int glyph, const char* label, int mask) {
        right -= PromptW(glyph, label);
        PromptLabel(glyph, right, 1080 - 38, label, mask);
        right -= 14;
    };
    key(PM_GLYPH_START, _("End"), 0x800);
    key(PM_GLYPH_R1, _("Next"), 0x8);
    if (at > 0) key(PM_GLYPH_L1, _("Back"), 0x4);
}

}  // namespace xsgui
