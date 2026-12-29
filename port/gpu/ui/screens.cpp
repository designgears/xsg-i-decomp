/* The title, pause, and what a battle brought in.  See hud.h. */
#include "hud.h"

#include "../pcui/aloud.h"
#include "../pcui/app.h"
#include "../pcui/clear.h"
#include "../pcui/icons.h"
#include "gpu_ipc.h"
#include "pm.h"
#include "prompts.h"
#include "../xsg_input.h"

#ifdef XSG_GPU_SDL
#include <SDL3/SDL_gamepad.h>
#endif

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace xsgui {
using namespace pcui;

/* ------------------------------------------------------------- the title, and the end of a lost game */
namespace {
struct TitleRow { const char *name, *icon; bool can; };

/* The rows, from the top `y`; `sel` is the game's */
void Rows(const TitleRow* row, int n, int sel, float y) {
    constexpr float w = 360, h = 54;
    const R box{(ui.W - w) * 0.5f, y, w, h * float(n) + 16};
    Panel(box);
    for (int i = 0; i < n; ++i) {
        const float in = In(Key("title row", i), 0.22f, 0.12f + 0.05f * float(i)), keep = ui.a;
        ui.a *= in;
        const R r{box.x + 10 - (1 - in) * 30, box.y + 10 + float(i) * h, w - 20, h - 4};
        const Look l = i == sel ? kFocus : Hovered(GPU_MOUSE_UI_TITLE, i) ? kHover : kPlain;
        Slab(r, l);
        Icon(kIcoS, row[i].icon, r.x + 32, r.cy(), Ink2Of(l, row[i].can));
        Text(kRow, r.x + 62, r.cy(), InkOf(l, row[i].can), _(row[i].name));
        Hot(r, GPU_MOUSE_UI_TITLE, i);
        ui.a = keep;
    }
}
}  // namespace

void TitleDraw() {
    const HudTitle& m = *hud.title;
    if (m.over) {   // over the game's own picture
        const TitleRow over[HUD_OVER_ROWS] = {{N_("Try again"), ic::kArrowsClockwise, true}, {N_("Change equipment first"), ic::kSword, true},
                                              {N_("Load game"), ic::kFolderOpen, m.have_save != 0}, {N_("Quit to title"), ic::kSignOut, true}};
        const int first = m.over == 2 ? HUD_OVER_RETRY : HUD_OVER_LOAD, n = HUD_OVER_ROWS - first;
        const float keep = ui.a;
        ui.a *= Smooth(float(Age(Key("over")) / 0.4));
        Rows(over + first, n, m.sel - first, 944 - (54 * float(n) + 16));
        ui.a = keep;
        static double seen = -10;   // the game's own picture says it: in words, as the rows come up
        if (ui.t - seen > 0.3) AloudPage(_("Game over"));
        seen = ui.t;
        return;
    }
    TitleScreen(m);   // title.cpp
}

/* ------------------------------------------------------------- pause */
void PauseDraw() {
    const float keep = ui.a, in = Smooth(float(Age(Key("pause")) / 0.12));
    ui.a *= in;
    const R r{(ui.W - 480) * 0.5f, 400 + (1 - in) * 12, 480, 262};
    Panel(r);
    Solid(r);
    Text(kTitle, r.cx(), r.y + 66, c::kText, _("Paused"), kC);
    struct Row { int glyph, mask; const char* label; const char* icon; };
    const Row field[2] = {{PM_GLYPH_START, 0x0800, N_("Resume"), ic::kPlay}, {0, 0, N_("Settings"), ic::kGearSix}};
    const Row scene[2] = {{PM_GLYPH_START, 0x0800, N_("Resume"), ic::kPlay}, {PM_GLYPH_TRIANGLE, 0x0010, N_("Skip cutscene"), ic::kArrowRight}};
    for (int i = 0; i < 2; ++i) {
        const Row& p = hud.pause->scene ? scene[i] : field[i];
        const R q{r.x + 20, r.y + 124 + float(i) * 60, r.w - 40, 54};
        const int kind = p.mask ? GPU_MOUSE_UI_PROMPT : GPU_MOUSE_UI_SETTINGS;
        if (Hovered(kind, p.mask)) Slab(q, kHover);
        const float at = q.x + 92;
        if (ui.device == kMouse) {   // the rows are the mouse's buttons: no key to name
            Icon(kIcoS, p.icon, at, q.cy(), c::kText);
        } else if (p.glyph) {
            const float w = PromptPs2(p.glyph, 0, 0, 30, 0, false);
            PromptPs2(p.glyph, at - w * 0.5f, q.cy(), 30, c::kText);
        } else if (const float w = ui.device == kPad ? PadButton(xsgui::kBack, 0, 0, 30, false) : 0) {   // the system screen is the window's own: View, or Esc
            PadButton(xsgui::kBack, at - w * 0.5f, q.cy(), 30);
        } else {
#ifdef XSG_GPU_SDL
            const std::string word = ui.device == kPad ? xsginput::PadLabel(SDL_GAMEPAD_BUTTON_BACK) : "Esc";   // Share, Create, Minus
            const char* key = word.c_str();
#else
            const char* key = "Esc";
#endif
            KeyCap(key, at - KeyCap(key, 0, 0, 30, 0, false) * 0.5f, q.cy(), 30, c::kText);
        }
        Text(kRow, q.x + 150, q.cy(), c::kText, _(p.label));
        Hot(q, kind, p.mask);
    }
    ui.a = keep;
    static double seen = -10;  // as it opens: what it is, and its keys, which have no focus to be read by
    if (AloudOn() && ui.t - seen > 0.3) {
        std::vector<std::string> say{_("Paused")};
        for (const Row& p : hud.pause->scene ? scene : field) {
#ifdef XSG_GPU_SDL
            const std::string back = ui.device == kPad ? xsginput::PadLabel(SDL_GAMEPAD_BUTTON_BACK) : "Esc";
#else
            const std::string back = "Esc";
#endif
            say.push_back((p.glyph ? PromptWord(p.glyph) : back) + ": " + _(p.label));
        }
        AloudPage(AloudJoin(say));
    }
    seen = ui.t;
}

/* ------------------------------------------------------------- what the battle brought in */
namespace {

/* "+12" beside what it came to */
void Gain(float right, float mid, int v, bool big = false) {
    if (v > 0) Text(big ? kNum : kLabel, right, mid, c::kUp, ("+" + Group(v)).c_str(), kRt);
}

constexpr float kFaceH = 164;
// The rows' pitch follows their text, which [display] text_size and a small screen's least size grow
float GainRow() { return Step(kLabel, kNum, 37); }
float TechRow() { return Step(kRow, kRow, 36); }

float MemberH(const HudGain& g) {
    return kFaceH + 5 * GainRow() + 26 + (g.nlearned ? 18 + Step(kLabel, kRow, 34) + TechRow() * float((g.nlearned + 1) / 2) : 0);
}

void Member(const HudGain& g, R r) {
    Panel(r);
    const R face{r.x, r.y, r.w < 500 ? 150.0f : 190.0f, kFaceH};
    Face(g.id, face);
    if (g.level_up > 0) {
        const float in = In(Key("level up", g.id), 0.3f, 0.35f), run = ui.motion ? float(std::fmod(Since(Key("level up", g.id)) * 0.55, 1.0)) : 0;
        const R tag{face.x, face.b() - 38, face.w * in, 38};
        Fill(tag, c::kGold);
        PushClip(tag);
        Text(kRowB, face.cx(), tag.cy(), c::kInk, _("Level up!"), kC);
        GradH({face.x - 80 + run * (face.w + 260), tag.y, 40, tag.h}, IM_COL32(255, 255, 255, 0), IM_COL32(255, 255, 255, 150));    // a light runs over it
        GradH({face.x - 40 + run * (face.w + 260), tag.y, 40, tag.h}, IM_COL32(255, 255, 255, 150), IM_COL32(255, 255, 255, 0));
        PopClip();
    }
    const float x = face.r() + 22, right = r.r() - 22, w = right - x;
    char b[96];
    Text(kHead, x, r.y + 34, c::kText, g.name, kL, w);
    TF(b, sizeof b, "Level %d", g.level);
    Text(kRow, x, r.y + 76, g.level_up > 0 ? c::kGold : c::kText2, b);
    if (g.exp_gain > 0) {      // experience, and how far into the level it brings
        // TR: EXP is experience points; the %s is the amount won
        TF(b, sizeof b, "+%s EXP", Group(g.exp_gain).c_str());
        Text(kLabel, right, r.y + 76, c::kUp, b, kRt);
    }
    Fill({x, r.y + 99, w, 9}, c::kWell);
    const float done = g.next_of > 0 ? std::clamp(1 - float(g.next) / float(g.next_of), 0.0f, 1.0f) : 1;
    Fill({x, r.y + 99, w * done, 9}, Mix(Tint(g.id), IM_COL32_WHITE, 0.28f));
    Fill({x, r.y + 99, w * done, 3}, IM_COL32(255, 255, 255, 70));
    if (g.exp_gain > 0 && done > 0 && done < 1) Glow(x + w * done, r.y + 103.5f, 26, 14, IM_COL32(255, 255, 255, 120));     // it is running
    (g.next_of > 0 ? TF(b, sizeof b, "Next level: %s", Group(g.next).c_str()) : TF(b, sizeof b, "Max level"));
    Text(kMicro, right, r.y + 128, c::kText3, b, kRt);

    // TR: the rows' short names: HP and EP as on a card; T.Pts, E.Pts and S.Pts are the three point kinds, short for their names
    const struct { const char* name; int now, up; } row[5] = {{N_("HP"), g.hp, g.hp_up}, {N_("EP"), g.ep, g.ep_up}, {N_("T.Pts"), g.pts[0], g.pts_gain[0]},
                                                              {N_("E.Pts"), g.pts[1], g.pts_gain[1]}, {N_("S.Pts"), g.pts[2], g.pts_gain[2]}};
    const float x0 = r.x + 24;
    float y = face.b() + 14 + GainRow() * 0.5f;
    for (auto& v : row) {
        Text(kLabel, x0, y, c::kText3, _(v.name));
        Num(kNum, right - 90, y, c::kText, v.now);
        Gain(right, y, v.up);
        y += GainRow();
    }
    if (g.nlearned) {
        Line(x0, y - 6, right, y - 6, c::kLine);
        Text(kLabel, x0, y + 16, c::kGold, TNS(g.nlearned, "New Tech Attack", "New Tech Attacks").c_str());
        for (int i = 0; i < g.nlearned && i < 6; ++i)
            Text(kRow, x0 + float(i % 2) * (right - x0) * 0.5f, y + 16 + Step(kLabel, kRow, 34) + float(i / 2) * TechRow(), c::kText, g.learned[i], kL, (right - x0) * 0.5f - 12);
    }
}

}  // namespace

void ResultDraw() {
    const HudResult& m = *hud.result;
    const float keep = ui.a, in = Smooth(float(Age(Key("result", m.shown)) / 0.2));
    // over the blurred picture (xsg_gpu.cpp), as the menus
    Fill({0, 0, ui.W, ui.H}, IM_COL32(6, 10, 18, 138));
    Ambient();
    ui.a *= in * Ease(Key("result out"), m.closing ? 0.0f : 1.0f, 14);
    int n = 0;
    for (const HudGain& g : m.gain) n += g.id != 0;
    const float w = std::min((ui.page.w - 40) / 3, 580.0f), wide = float(std::max(n, 1)) * (w + 20) - 20, x0 = (ui.W - std::max(wide, 760.0f)) * 0.5f;
    const float right = ui.W - x0;
    const float head = In(Key("victory", m.shown), 0.35f);
    Text(kTitle, x0 - (1 - head) * 40, 104, c::kText, m.escaped ? _("Escaped") : _("Victory"));
    Fill({x0, 140, 150 * head, 4}, c::kGold);
    GradH({x0 + 150 * head, 141, (right - x0 - 150) * head, 2}, Fade(c::kGold, 0.5f), Fade(c::kGold, 0));
    {   // the money, and what of it is new
        const std::string money = Group(m.money);
        Text(kMicro, right, 113, c::kText3, "G", kRt);
        const float mw = Text(kHead, right - 22, 108, c::kText, money.c_str(), kRt);
        Gain(right - 44 - mw, 109, m.money_gain, true);
        Stands({x0, 60, 150, 90});
        Stands({right - 330, 80, 330, 70});
    }
    float x = (ui.W - wide) * 0.5f, tall = 0;
    for (const HudGain& g : m.gain) tall = std::max(tall, MemberH(g));
    Stands({x, 170, wide, tall});
    for (const HudGain& g : m.gain) {
        if (!g.id) continue;
        const float in = In(Key("gain", m.shown, g.id), 0.3f, 0.08f + 0.07f * (x - (ui.W - wide) * 0.5f) / w), a = ui.a;
        ui.a *= in;
        Member(g, {x, 170 + (1 - in) * 36, w, tall});
        ui.a = a;
        x += w + 20;
    }
    const float y = 170 + tall + 20;
    if (m.nitem) {
        const int cols = right - x0 > 1100 ? 3 : 2, rows = (m.nitem + cols - 1) / cols;
        const R box{x0, y, right - x0, 66 + float(rows) * 46};
        Panel(box);
        Heading(box.x + 24, box.y + 30, _("Items obtained"), box.w - 48);
        const float cw = (box.w - 48) / float(cols);
        for (int i = 0; i < m.nitem; ++i) {
            const float ix = box.x + 24 + float(i % cols) * cw, iy = box.y + 74 + float(i / cols) * 46;
            const float in = In(Key("found", m.shown, i), 0.2f, 0.3f + 0.05f * float(i));
            struct Dim { float a = ui.a; ~Dim() { ui.a = a; } } dim;
            ui.a *= in;
            Icon(kIcoS, CatIcon(m.item[i].packed), ix + 13, iy, c::kText2);
            const float tw = Text(kRow, ix + 40, iy, c::kText, m.item[i].name, kL, cw - 110);
            char b[16];
            std::snprintf(b, sizeof b, "x%d", m.item[i].n);
            if (m.item[i].n > 1) Text(kLabel, ix + 52 + tw, iy, c::kText2, b);
        }
    }
    const char* go = m.counting ? _("Show all") : _("Continue");
    PromptLabel(PM_GLYPH_CIRCLE, right - PromptW(PM_GLYPH_CIRCLE, go), 1030, go, 0x0020);
    ui.a = keep;
}

}  // namespace xsgui
