/* The buttons a minigame's own pictures show (Xenocard, the casino): the player's own over them.  See hud_shared.h
 * HudMarks.  The pictures are 4:3, in the middle of a wide window; what each button does now stands beside them, or
 * along their lower edge where there is no room beside them. */
#include "hud.h"

#include "gpu_ipc.h"
#include "pm.h"

#include <algorithm>
#include <cstring>

namespace xsgui {
using namespace pcui;

namespace {

constexpr float kLineH = 34;

float FootW(const HudMark& m) { return TextW(kLabel, m.text) + 24; }
void Foot(const HudMark& m, float x, float mid) {
    const R r{x, mid - kLineH * 0.5f, FootW(m), kLineH};
    const bool over = m.mask && Hovered(GPU_MOUSE_UI_PROMPT, m.mask);
    Fill(r, over ? IM_COL32(36, 50, 78, 245) : IM_COL32(12, 18, 31, 225), 8);
    Text(kLabel, r.x + 12, mid, over ? c::kText : c::kText2, m.text);
    if (m.mask) Hot(r, GPU_MOUSE_UI_PROMPT, m.mask);
}

/* A button in the picture's own recess: its ground is covered, what does it now stands there */
void Key(const HudMark& m, float left) {
    R r{left + float(m.x), float(m.y), float(m.w), float(m.h)};
    float h = std::min(r.h * 0.78f, 34.0f), w = PromptPs2(int(m.glyph), 0, 0, h, 0, false);
    if (w > r.w - 6 && m.grow) {                    // a long name ("Shift"): it takes some of the room beside it
        const float more = std::min(w + 8 - r.w, r.w * 0.8f);
        if (m.grow == HUD_GROW_LEFT) r.x -= more;
        r.w += more;
    }
    if (w > r.w - 6) h *= (r.w - 6) / w, w = r.w - 6;
    const bool over = m.mask && Hovered(GPU_MOUSE_UI_PROMPT, m.mask);
    const int g = m.ground + (over ? 34 : 0);
    Fill(r, m.ground ? IM_COL32(g, g, g, 255) : over ? IM_COL32(58, 76, 74, 255) : IM_COL32(27, 37, 36, 255));
    if (!m.glyph) return;
    PromptPs2(int(m.glyph), r.cx() - w * 0.5f, r.cy(), h, c::kText);
    if (m.mask) Hot(r, GPU_MOUSE_UI_PROMPT, m.mask);
}

}  // namespace

void MarksDraw() {
    const HudMarks& all = *hud.marks;
    const int n = std::clamp(all.n, 0, HUD_MARKS);
    const float left = InPicture(0, 0).x, keep = ui.a;
    ui.a *= std::clamp(float(all.light) / 1000, 0.0f, 1.0f);
    float wide = 0, sum = 0;
    int foot = 0;
    for (int i = 0; i < n; ++i) {
        const HudMark& m = all.m[i];
        const R r{left + float(m.x), float(m.y), float(m.w), float(m.h)};
        switch (m.kind) {
        case HUD_MARK_KEY: Key(m, left); break;
        case HUD_MARK_TEXT:                         // a sentence that names a button
            if (m.ground) Fill(r, IM_COL32(0, 0, 0, m.ground));
            Para(kRow, r.x + 8, r.y + 4, r.w - 16, c::kText, m.text, 3);
            break;
        case HUD_MARK_PANEL:
            Panel(r);
            Text(kHead, r.x + 36, r.y + 52, c::kText, m.text);
            break;
        case HUD_MARK_LINE: {                       // on a panel: the keys, then what they do from `h` on
            const char* tab = std::strchr(m.text, '\t');
            if (!tab) break;
            const std::string keys(m.text, size_t(tab - m.text));
            Text(kRow, r.x, r.y, c::kText, keys.c_str());
            Para(kBody, r.x + float(m.h), r.y - 14, r.w - float(m.h), c::kText2, tab + 1, 2);
            break;
        }
        case HUD_MARK_FOOT:
            wide = std::max(wide, FootW(m));
            sum += FootW(m) + 10;
            ++foot;
            break;
        default: break;
        }
    }
    const bool beside = !all.wide && wide + 24 <= left;     // the black border has room
    float x = all.wide ? (ui.W - sum + 10) * 0.5f : left + 1440 - 16 - (sum - 10), y = 1080 - 40 - kLineH * 0.5f - float(foot - 1) * (kLineH + 8);
    for (int i = 0; i < n; ++i) {
        const HudMark& m = all.m[i];
        if (m.kind != HUD_MARK_FOOT) continue;
        if (beside) Foot(m, left + 1440 + 14, y), y += kLineH + 8;
        else Foot(m, x, 1080 - (all.wide ? 40 : 6) - kLineH * 0.5f), x += FootW(m) + 10;
    }
    ui.a = keep;
}

}  // namespace xsgui
