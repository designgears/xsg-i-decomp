/* The card game's match menu (START, flowRequest 6) and a match's end in the modern UI, over the table.  The game keeps
   both: the menu's rows and options are its own (card_play_sound1.c NewCMPGameModeExit), in its words; the end is its
   banner ("You Won!", "You Lost", then "GAME OVER") and what it prints of the prize.  A click on a row or an option is
   the cursor on it and CIRCLE (xsg_card_hud.c xsgCardMenuPick); the pointer over one only lights it. */
#include "xenocard.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <initializer_list>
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

std::string Plain(const char* s) {
    std::string out;
    for (; *s; ++s) {
        if (*s == '\x7f') {   // a colour run's mark and its digit
            if (s[1]) ++s;
            continue;
        }
        out += *s;
    }
    return out;
}

namespace {

/* An option's two words, "1P: Manual" and "1P: Auto": what they share up to a space or colon is its name, the rest its
   two values */
void Split(const char* a, const char* b, std::string* name, std::string* va, std::string* vb) {
    size_t n = 0, cut = 0;
    while (a[n] && a[n] == b[n]) {
        if (a[n] == ' ' || a[n] == ':') cut = n + 1;
        ++n;
    }
    *name = std::string(a, cut);
    while (!name->empty() && (name->back() == ' ' || name->back() == ':')) name->pop_back();
    *va = a + cut;
    *vb = b + cut;
    for (std::string* v : {va, vb})
        if (!v->empty() && (*v)[0] >= 'a' && (*v)[0] <= 'z') (*v)[0] = char((*v)[0] - 'a' + 'A');
}

const char* RowIcon(int i) {
    static const char* const k[4] = {ic::kBookOpen, ic::kSlidersHorizontal, ic::kArrowRight, ic::kSignOut};
    return k[i & 3];
}

/* The keys along the foot, against the right edge */
void Keys(std::initializer_list<std::pair<int, std::pair<const char*, int>>> keys) {
    float right = ui.page.r();
    for (auto& k : keys) {
        right -= PromptW(k.first, k.second.first);
        PromptLabel(k.first, right, 1080 - 40 - 12, k.second.first, k.second.second);
        right -= 14;
    }
}

}  // namespace

void MatchMenu(float cx, float cy) {
    const HudXcMenu& m = g_x->menu;
    const float in = In(Key("xc menu"), 0.2f), keep = ui.a;
    ui.a *= in;
    Fill({0, 0, ui.W, ui.H}, IM_COL32(0, 0, 0, 150));
    constexpr float kRowsW = 330, kOptW = 470, kPad = 28, kRowH = 66, kOptH = 66;
    const float w = kPad * 3 + kRowsW + kOptW;
    const std::string guide = Plain(m.guide);
    const float gh = std::max(78.0f, Para(kBody, 0, 0, w - kPad * 2, 0, guide.c_str(), 6, false) + 34);
    const float h = 84 + 4 * kRowH + gh + kPad;
    const R box{cx - w * 0.5f, cy - h * 0.5f + (1 - Out(in)) * 18, w, h};
    Fill(box, IM_COL32(10, 15, 26, 240));
    Panel(box);
    Edge(box, 12);
    Glow(box.cx(), box.y, box.w * 0.5f, 90, IM_COL32(120, 150, 220, 22));
    Text(kHead, box.x + kPad, box.y + 44, c::kText, _("Menu"));
    Line(box.x + kPad, box.y + 74, box.r() - kPad, box.y + 74, IM_COL32(255, 255, 255, 22));

    // the rows: the cursor on one is gold; while it is in the options, the options' row keeps a quiet mark
    const float top = box.y + 90;
    for (int i = 0; i < 4; ++i) {
        const R r{box.x + kPad, top + i * kRowH, kRowsW, kRowH - 10};
        const int index = HUD_XC_MENU + i;
        const bool cur = m.item == i, over = Hovered(GPU_MOUSE_UI_XENOCARD, index);
        Hot(r, GPU_MOUSE_UI_XENOCARD, index);
        Slab(r, cur && m.option < 0 ? kFocus : cur ? kCurrent : over ? kHover : kPlain, 9);
        const Look look = cur && m.option < 0 ? kFocus : kPlain;
        IconAt(RowIcon(i), r.x + 32, r.cy(), 28, look == kFocus ? InkOf(look) : cur ? c::kGold : c::kText3);
        Text(kRow, r.x + 60, r.cy(), InkOf(look), m.row[i], kL, r.w - 72);
    }
    if (m.option < 0 && m.item >= 0 && m.item < 4) Frame("xc menu cursor", {box.x + kPad, top + m.item * kRowH, kRowsW, kRowH - 10}, 9);

    // the options, each with its two words: the one in force lit, a click on the other changes it
    const R opt{box.x + kPad * 2 + kRowsW, top, kOptW, 4 * kOptH - 10};
    Fill(opt, IM_COL32(4, 7, 13, 120), 9);
    for (int i = 0; i < 4; ++i) {
        std::string name, va, vb;
        Split(m.word[i][0], m.word[i][1], &name, &va, &vb);
        const R r{opt.x + 16, top + i * kOptH, opt.w - 32, kOptH - 10};
        const bool cur = m.option == i;
        Text(kLabel, r.x, r.cy(), cur ? c::kText : c::kText2, name.c_str(), kL, 170);
        const float segw = 130, segx = r.r() - segw * 2 - 6;
        for (int k = 0; k < 2; ++k) {
            const R s{segx + k * (segw + 6), r.y + 9, segw, r.h - 18};
            const int index = HUD_XC_OPTION + i * 2 + k;
            const bool on = (m.second[i] != 0) == (k == 1), over = !on && Hovered(GPU_MOUSE_UI_XENOCARD, index);
            if (!on) Hot(s, GPU_MOUSE_UI_XENOCARD, index);
            const float lit = Ease(Key("xc menu seg", i, k), on ? 1.0f : 0.0f, 14);
            Round(s, Mix(over ? c::kRaised : IM_COL32(20, 26, 40, 255), IM_COL32(70, 58, 26, 255), lit), 8);
            if (lit > 0.01f) Stroke(s, Fade(c::kGold, lit), 1.5f);
            Text(kLabel, s.cx(), s.cy(), Mix(c::kText3, c::kText, std::max(lit, over ? 0.6f : 0.0f)), (k ? vb : va).c_str(), kC,
                 s.w - 12);
        }
    }
    if (m.option >= 0 && m.option < 4) Frame("xc menu cursor", {opt.x + 6, top + m.option * kOptH - 2, opt.w - 12, kOptH - 6}, 9);

    // what the cursor's row does, in the game's words
    const R g{box.x + kPad, top + 4 * kRowH + 6, w - kPad * 2, gh - 10};
    Fill(g, IM_COL32(4, 7, 13, 110), 9);
    Para(kBody, g.x + 18, g.y + 16, g.w - 36, c::kText2, guide.c_str(), 6);
    ui.a = keep;
    Keys({{PM_GLYPH_START, {_("Close"), 0x800}}, {PM_GLYPH_CROSS, {_("Back"), 0x40}}, {PM_GLYPH_CIRCLE, {_("Choose"), 0x20}}});
}

void MatchEnd(const R& field, float mid) {
    const int e = g_x->ended;
    const bool won = e == 1 || e == 3, two = e >= 4;
    const double age = Since(Key("xc end", e));
    const float in = In(Key("xc end", e), 0.45f), keep = ui.a;
    ui.a *= std::min(1.0f, in * 2);
    Fill({0, 0, ui.W, ui.H}, IM_COL32(0, 0, 0, 120));
    // a band of light across the table, and the game's words on it
    const ImU32 tone = two ? (e == 4 ? k1P : k2P) : won ? c::kGold : IM_COL32(230, 80, 70, 255);
    const float bh = 170, bw = field.w * (0.55f + 0.45f * Out(in));
    GradH({field.cx() - bw * 0.5f, mid - bh * 0.5f, bw * 0.5f, bh}, IM_COL32(0, 0, 0, 0), IM_COL32(6, 9, 16, 225));
    GradH({field.cx(), mid - bh * 0.5f, bw * 0.5f, bh}, IM_COL32(6, 9, 16, 225), IM_COL32(0, 0, 0, 0));
    for (float y : {mid - bh * 0.5f, mid + bh * 0.5f}) {
        GradH({field.cx() - bw * 0.5f, y - 1, bw * 0.5f, 2}, Fade(tone, 0), tone);
        GradH({field.cx(), y - 1, bw * 0.5f, 2}, tone, Fade(tone, 0));
    }
    Glow(field.cx(), mid, bw * 0.4f, bh * 0.8f, Fade(tone, 0.16f));
    // a gleam crosses the words once
    const float sweep = float(std::fmod(age, 3.5) / 0.9);
    if (sweep < 1) Glow(field.cx() - bw * 0.4f + bw * 0.8f * sweep, mid, 90, bh * 0.45f, Fade(IM_COL32_WHITE, 0.10f * (1 - sweep)));
    const float grow = 1.25f - 0.25f * Out(in);
    if (two) {
        TextAt(kTitle, 1.3f * grow, field.cx(), mid, tone, Plain(g_x->winner).c_str(), kC);
    } else if (won) {
        TextAt(kTitle, 1.5f * grow, field.cx(), mid, c::kGold, _("You Won!"), kC);
    } else {   // as the game's banner: "You Lost", then "GAME OVER", by the game's frames (resultWait counts down from 90)
        const float over = std::clamp(float(50 - g_x->wait) / 12.0f, 0.0f, 1.0f);
        if (over < 1) TextAt(kTitle, 1.5f * grow, field.cx(), mid, Fade(tone, 1 - over), _("You Lost"), kC);
        if (over > 0) TextAt(kTitle, 1.5f + 0.2f * (1 - Out(over)), field.cx(), mid, Fade(tone, over), _("GAME OVER"), kC);
    }

    // what the game prints after it (the prize), lines by their height on its screen; a figure to the right of a line
    struct Row { int y; std::string left, right; };
    std::vector<Row> rows;
    if (hud.print) {
        const HudPrint& p = *hud.print;
        for (int i = 0; i < p.n && i < HUD_RUNS; ++i) {
            const HudRun& r = p.run[i];
            if (r.y < 0x130) continue;
            std::string t = p.pool + r.at;
            if (t.find_first_not_of(' ') == std::string::npos) continue;
            auto it = std::find_if(rows.begin(), rows.end(), [&](const Row& w) { return w.y == r.y; });
            if (it == rows.end()) rows.push_back({r.y, t, ""});
            else if (r.more) it->left += t;
            else it->right += t;
        }
        std::sort(rows.begin(), rows.end(), [](const Row& a, const Row& b) { return a.y < b.y; });
    }
    float y = mid + bh * 0.5f + 34;
    if (!rows.empty()) {
        const float pw = std::clamp(field.w * 0.5f, 520.0f, 720.0f), ph = 40 + 56 + (rows.size() - 1) * 46.0f + 20;
        const float pin = In(Key("xc prize", int(rows.size())), 0.3f);
        const R box{field.cx() - pw * 0.5f, y + (1 - Out(pin)) * 14, pw, ph};
        const float k = ui.a;
        ui.a *= pin;
        Fill(box, IM_COL32(10, 15, 26, 238));
        Panel(box);
        Edge(box, 12);
        Text(kHead, box.x + 30, box.y + 46, c::kGold, rows[0].left.c_str(), kL, box.w - 60);
        for (size_t i = 1; i < rows.size(); ++i) {
            const float ry = box.y + 102 + (i - 1) * 46.0f;
            IconAt(ic::kPackage, box.x + 44, ry, 26, c::kText3);
            Text(kRow, box.x + 72, ry, c::kText, rows[i].left.c_str(), kL, box.w - 200);
            if (!rows[i].right.empty()) Text(kNum, box.r() - 30, ry, c::kGold, rows[i].right.c_str(), kRt);
        }
        ui.a = k;
        y = box.b() + 24;
    }
    ui.a = keep;
    if (g_x->wait <= 0) {   // the game goes on at any face button now
        const float a = ui.a;
        ui.a *= In(Key("xc end go", e), 0.3f);
        const float pw = PromptW(PM_GLYPH_CIRCLE, _("Continue"));
        PromptLabel(PM_GLYPH_CIRCLE, field.cx() - pw * 0.5f, y + 24, _("Continue"), 0x20);
        ui.a = a;
    }
}

}  // namespace xc
using namespace xc;

/* Xenocard's main menu (fase 1): the game's background (Change BG's) and its title show; the rows, the open submenu's
   and what the cursor's row does are ours, in the game's words.  A click on a row is the cursor on it and CIRCLE
   (xsg_card_hud.c xsgCardTitlePick); the pointer over one only lights it. */
void XenoTitleDraw() {
    const HudXcTitle& t = g_x->title;
    const R page = ui.page;
    const ImVec2 a = InPicture(0, 0), b = InPicture(512 * 16, 448 * 16);
    const R art{a.x, a.y, b.x - a.x, b.y - a.y};
    const float keep = ui.a;
    ui.a *= In(Key("xt"), 0.35f);
    Around(art);
    // the art's sides melt into the ground around it: strips in that ground's colour at their height
    if (art.x > 1) {
        constexpr int kStrips = 24;
        const float fw = std::min(180.0f, art.w * 0.12f);
        for (int k = 0; k < kStrips; ++k) {
            const float y0 = art.y + art.h * float(k) / kStrips, f = (y0 + art.h * 0.5f / kStrips) / ui.H;
            const ImU32 g = Mix(IM_COL32(16, 24, 44, 255), IM_COL32(7, 9, 16, 255), f);
            const R l{art.x, y0, fw, art.h / kStrips + 1}, r{art.r() - fw, y0, fw, art.h / kStrips + 1};
            GradH(l, g, Fade(g, 0));
            GradH(r, Fade(g, 0), g);
        }
    }
    // the rows' side and the foot darkened into the art, so the rows read on any background; from the screen's edges,
    // so the ground beside a 4:3 picture darkens with it and shows no step at the picture's edge
    GradH({0, 0, art.x + art.w * 0.55f, ui.H}, IM_COL32(6, 9, 16, 215), IM_COL32(6, 9, 16, 0));
    GradV({0, art.b() - 320, ui.W, 320}, IM_COL32(6, 9, 16, 0), IM_COL32(6, 9, 16, 225));
    static const char* const kMain[4] = {N_("Game"), N_("Card"), N_("Help"), N_("Exit")};
    static const char* const kMainIcon[4] = {ic::kSword, ic::kCards, ic::kBookOpen, ic::kSignOut};
    static const char* const kSub[3][4] = {{N_("Exhibition"), N_("Tournament"), N_("2P Battle"), N_("Change BG")},
                                           {N_("Create deck"), N_("Open card"), N_("View cards"), ""},
                                           {N_("Tutorial"), N_("Help"), "", ""}};
    static const char* const kSubIcon[3][4] = {{ic::kTarget, ic::kCrown, ic::kUsers, ic::kImage},
                                               {ic::kPencilSimple, ic::kPackage, ic::kEye, ""},
                                               {ic::kPlay, ic::kInfo, "", ""}};
    static const int kSubs[3] = {4, 3, 2};
    constexpr float kW = 340, kH = 66, kTop = 360;
    const float x = page.x + std::max(64.0f, page.w * 0.06f);
    const bool open = t.sub >= 0 && t.main >= 0 && t.main < 3;
    for (int i = 0; i < 4; ++i) {
        const float in = Out(In(Key("xt row", i), 0.3f, 0.05f * float(i)));
        const R r{x - (1 - in) * 30, kTop + float(i) * kH, kW, kH - 10};
        const int index = HUD_XC_TITLE_ROW + i;
        const bool cur = t.main == i, over = Hovered(GPU_MOUSE_UI_XENOCARD, index);
        Hot(r, GPU_MOUSE_UI_XENOCARD, index);
        const Look look = cur && !open ? kFocus : cur ? kCurrent : over ? kHover : kPlain;
        const float k = ui.a;
        ui.a *= in;
        Slab(r, look, 9);
        IconAt(kMainIcon[i], r.x + 32, r.cy(), 28, look == kFocus ? InkOf(look) : cur ? c::kGold : c::kText3);
        Text(kRow, r.x + 60, r.cy(), InkOf(look), _(kMain[i]), kL, r.w - 100);
        if (i < 3) IconAt(ic::kCaretRight, r.r() - 26, r.cy(), 18, look == kFocus ? InkOf(look) : c::kText3);
        ui.a = k;
    }
    if (!open && t.main >= 0 && t.main < 4) Frame("xt cursor", {x, kTop + float(t.main) * kH, kW, kH - 10}, 9);
    if (open) {
        const float sx = x + kW + 22, sy = kTop + float(t.main) * kH, mid = sy + (kH - 10) * 0.5f;
        Line(x + kW, mid, sx, mid, Fade(c::kGold, 0.6f));
        for (int j = 0; j < kSubs[t.main]; ++j) {
            const float in = Out(In(Key("xt sub", t.main, j), 0.25f, 0.04f * float(j)));
            const R r{sx - (1 - in) * 24, sy + float(j) * kH, kW, kH - 10};
            const int index = HUD_XC_TITLE_SUB + j;
            const bool cur = t.sub == j, over = Hovered(GPU_MOUSE_UI_XENOCARD, index);
            Hot(r, GPU_MOUSE_UI_XENOCARD, index);
            const Look look = cur ? kFocus : over ? kHover : kPlain;
            const float k = ui.a;
            ui.a *= in;
            Slab(r, look, 9);
            IconAt(kSubIcon[t.main][j], r.x + 32, r.cy(), 26, look == kFocus ? InkOf(look) : c::kText3);
            Text(kRow, r.x + 60, r.cy(), InkOf(look), _(kSub[t.main][j]), kL, r.w - 130);
            if (t.main == 0 && j == 3 && t.bg_n > 0) {   // which of the backgrounds is up
                char n[16];
                std::snprintf(n, sizeof n, "%d / %d", t.bg + 1, t.bg_n);
                Text(kLabel, r.r() - 22, r.cy(), look == kFocus ? InkOf(look) : c::kText3, n, kRt);
            }
            ui.a = k;
        }
        if (t.sub < kSubs[t.main]) Frame("xt cursor", {sx, sy + float(t.sub) * kH, kW, kH - 10}, 9);
    }
    // what the cursor's row does, in the game's words
    const std::string guide = Plain(t.guide);
    if (!guide.empty()) {
        const float gw = std::min(page.r() - 64 - x, 1100.0f);
        const float gh = Para(kBody, 0, 0, gw - 56, 0, guide.c_str(), 6, false) + 44;
        const R g{x, 1080 - 104 - gh, gw, gh};
        Fill(g, IM_COL32(10, 15, 26, 225));
        Panel(g);
        Edge(g, 12);
        Para(kBody, g.x + 28, g.y + 22, g.w - 56, c::kText, guide.c_str(), 6);
    }
    ui.a = keep;
    Keys({{PM_GLYPH_SELECT, {_("Help"), 0x100}}, {PM_GLYPH_CROSS, {_("Back"), 0x40}}, {PM_GLYPH_CIRCLE, {_("Choose"), 0x20}}});
}

}  // namespace xsgui
