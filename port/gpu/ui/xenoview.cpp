/* Looking at the cards (fase 3, card_view_proc.c CardViewProc) in the modern UI: every card of the game in the game's
   order at the left, those not found yet face down, the card under the cursor read in full at the right, and how much of
   the collection is found.  A click on a row moves the cursor there, the wheel scrolls (xsg_card_hud.c xsgCardViewPick). */
#include "xenocard.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

#include "gpu_ipc.h"
#include "pm.h"
#include "../pcui/icons.h"
#include "../pcui/ui.h"

namespace xsgui {
using namespace pcui;

namespace xc {
namespace {

const HudXcView& V() { return g_x->view; }
bool Owned(int id) { return id >= 0 && id < HUD_XC_CARDS && V().owned[id] > 0 && Card(id)->name[0]; }

/* How much is found: a count, a bar that fills to it, and the game's badge once every card is owned */
void Found(const R& r) {
    const HudXcView& v = V();
    int found = 0;
    for (int i = 0; i < v.n; ++i) found += Owned(v.list[i]);
    char b[48];
    std::snprintf(b, sizeof b, "%d / %d", found, v.n);
    const float nw = TextW(kNum, b);
    Text(kNum, r.r(), r.y + 18, v.complete ? c::kGold : c::kText, b, kRt);
    Text(kMicro, r.r() - nw - 14, r.y + 20, c::kText3, _("FOUND"), kRt);
    const R bar{r.x, r.y + 46, r.w, 6};
    Round(bar, IM_COL32(255, 255, 255, 20), 3);
    const float k = v.n ? float(found) / float(v.n) : 0, at = Ease(Key("xv found"), k, 6);
    if (at > 0) {
        Round({bar.x, bar.y, std::max(6.0f, bar.w * at), bar.h}, v.complete ? c::kGold : Fade(c::kGold, 0.75f), 3);
        if (v.complete) Glow(bar.x + bar.w * at, bar.cy(), 40, 14, Fade(c::kGold, 0.35f + 0.2f * std::sin(float(ui.t) * 3)));
    }
    if (v.complete) {
        const float w = TextW(kLabel, _("Complete")) + 56, x = r.r() - nw - 14 - TextW(kMicro, _("FOUND")) - 24 - w;
        const R badge{x, r.y, w, 36};
        Fill(badge, Fade(c::kGold, 0.18f), 18);
        Stroke(badge, c::kGold, 1.5f, 18);
        IconAt(ic::kStar, badge.x + 20, badge.cy(), 18, c::kGold);
        Text(kLabel, badge.x + 36, badge.cy(), c::kGold, _("Complete"));
    }
}

/* The list: the game's window of nine rows onto every card; a row clicked takes the cursor */
void List(const R& panel) {
    const HudXcView& v = V();
    Panel(panel);
    Fill({panel.x, panel.y, panel.w, 4}, c::kGold);
    Found({panel.x + 24, panel.y + 22, panel.w - 48, 0});
    const R area{panel.x + 14, panel.y + 92, panel.w - 28 - 16, panel.b() - 14 - (panel.y + 92)};
    const int rows = std::max(1, v.rows);
    const float rh = std::min(96.0f, std::floor(area.h / float(rows)));
    const int sel = v.top + v.cursor;
    char b[24];
    for (int k = 0; k < rows; ++k) {
        const int at = v.top + k;
        if (at >= v.n) break;
        const int id = v.list[at];
        const bool owned = Owned(id), cur = at == sel;
        const R r{area.x, area.y + float(k) * rh, area.w, rh - 6};
        const int index = HUD_XC_VIEW_ROW + at;
        const bool over = Hovered(GPU_MOUSE_UI_XENOCARD, index);
        Hot(r, GPU_MOUSE_UI_XENOCARD, index);
        if (over && owned) g_hover_card = id;
        Slab(r, cur ? kCurrent : over ? kHover : kPlain, 7);
        const float th = r.h - 10, tw = std::round(th * kArt);
        Thumb({r.x + 8, r.y + 5, tw, th}, id, owned);
        // the card's number in the game's list, as the PS2 lists them
        std::snprintf(b, sizeof b, "%03d", at + 1);
        const float x = r.x + 8 + tw + 14, room = r.r() - 80 - x;
        Text(kMicro, x, r.cy() - 14, c::kText3, b);
        const float nx = x + TextW(kMicro, "000") + 12;
        if (!owned) {
            Text(kRowB, nx, r.cy() - 14, c::kText3, "?????", kL, room);
            Text(kMicro, x, r.cy() + 16, c::kText3, _("Not found yet"), kL, room);
            continue;
        }
        const HudXcCard* c = Card(id);
        Text(kRowB, nx, r.cy() - 14, cur ? c::kGold : c::kText, c->name, kL, r.r() - 80 - nx);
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
        std::snprintf(b, sizeof b, "\xc3\x97%d", v.owned[id]);
        Text(kLabel, r.r() - 14, r.cy(), c::kText2, b, kRt);
    }
    if (sel >= v.top && sel < v.top + rows && v.n > 0) Frame("xv cursor", {area.x, area.y + float(sel - v.top) * rh, area.w, rh - 6}, 7);
    // where the window stands in the whole
    if (v.n > rows) {
        const R track{area.r() + 8, area.y, 4, rh * float(rows) - 6};
        Round(track, IM_COL32(255, 255, 255, 18), 2);
        const float h = std::max(24.0f, track.h * float(rows) / float(v.n));
        const float y = Ease(Key("xv thumb"), track.y + (track.h - h) * float(v.top) / float(v.n - rows), 16);
        Round({track.x - 1, y, 6, h}, Fade(c::kGold, 0.7f), 3);
    }
}

/* A card not found yet: its back, and no more, as the game shows */
void Unknown(R r) {
    const float keep = ui.a;
    ui.a *= In(Key("xv unknown", V().top + V().cursor), 0.15f);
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

}  // namespace
}  // namespace xc

using namespace xc;

void XenoViewDraw() {
    const HudXcView& v = g_x->view;
    const R page = ui.page;
    const float keep = ui.a;
    ui.a *= In(Key("xv", 1), 0.3f);
    Fill({0, 0, ui.W, ui.H}, IM_COL32(9, 12, 20, 255));
    GradV({0, 0, ui.W, ui.H}, IM_COL32(16, 24, 44, 255), IM_COL32(7, 9, 16, 255));
    Glow(page.x + page.w * 0.3f, 120, page.w * 0.5f, 260, IM_COL32(90, 120, 200, 22));
    Text(kTitle, page.x + 36, 64, c::kText, _("View Cards"));
    const float gap = 28, top = 112, foot = 1080 - 76;
    const float list_w = std::clamp(page.w * 0.46f, 600.0f, 860.0f);
    const R list{page.x + 28, top, list_w, foot - top};
    List(list);
    const float mid_l = list.r() + gap, mid_w = page.r() - 28 - mid_l, dw = std::min(mid_w, 520.0f);
    const R mid{mid_l + (mid_w - dw) * 0.5f, top, dw, 0};
    const int read = g_hover_card >= 0 ? g_hover_card : g_x->cursor_card;
    if (read >= 0) Detail(mid, read);
    else if (v.n > 0) Unknown(mid);
    float right = page.r() - 28;
    auto key = [&](int glyph, const char* label, int mask) {
        right -= PromptW(glyph, label);
        PromptLabel(glyph, right, 1080 - 38, label, mask);
        right -= 14;
    };
    key(PM_GLYPH_START, _("Exit"), 0x800);
    if (v.asking) Dialog(page.cx(), 540, page.w * 0.6f, 300);
    ui.a = keep;
}

}  // namespace xsgui
