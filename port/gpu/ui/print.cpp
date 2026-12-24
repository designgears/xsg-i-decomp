/* Text the game prints by itself, over pictures of its own: the card game, the casino, the disc change.  See hud.h.
 * It stays where the game's font had it, in the picture's own proportions. */
#include "hud.h"

#include "imgui.h"

#include <algorithm>
#include <cmath>

namespace xsgui {
using namespace pcui;

namespace {
/* Dark letters are for a light ground, which their own picture gives them: no dark edge around those. */
/* A piece that is a button and nothing else: the font's colours were the PS2 pad's (a dark green for the triangle) */
bool Button(const char* s) {
    bool any = false;
    for (; *s; ++s) {
        if (*s == ' ') continue;
        if (uint8_t(s[0]) != 0xee || uint8_t(s[1]) != 0x80 || !s[2]) return false;   // U+E0xx, PM_GLYPH_*
        s += 2;
        any = true;
    }
    return any;
}
float Put(float x, float mid, float k, uint32_t rgb, const char* s) {
    if (Button(s)) rgb = 0xf0ece6;
    const ImU32 col = rgb | 0xff000000u;
    const uint32_t light = (rgb & 255) * 3 + (rgb >> 8 & 255) * 6 + (rgb >> 16 & 255);   // of 2550
    return light < 1000 ? TextAt(kTalk, k, x, mid, col, s) : Lit(kTalk, x, mid, col, s, kL, k);
}
}  // namespace

void PrintDraw() {
    const HudPrint& p = *hud.print;
    const ImVec2 o = InPicture(0, 0), e = InPicture(512 * 16, 448 * 16);
    const float kx = (e.x - o.x) / 512, ky = (e.y - o.y) / 448, full = 20.5f * ky / LineH(kTalk);   // its lines are 24 apart
    for (int i = 0; i < p.n && i < HUD_RUNS;) {
        // one line: a run and those that go on from it, about as wide as the game set it
        int n = 1;
        while (i + n < p.n && i + n < HUD_RUNS && p.run[i + n].more) ++n;
        float w = 0, k = full;
        for (int j = 0; j < n; ++j) w += TextW(kTalk, p.pool + p.run[i + j].at);
        if (const float room = float(p.run[i].w) * kx * 1.04f; room > 0 && w > 0) k = std::clamp(room / w, full * 0.72f, full * 1.15f);
        float x = o.x + float(p.run[i].x) * kx;
        const float mid = o.y + (float(p.run[i].y) + 12) * ky;
        if (p.run[i].wrap > 0 && n == 1 && w * k > float(p.run[i].wrap) * kx) {   // the font engine breaks this one itself
            const auto lines = Wrap(kTalk, p.pool + p.run[i].at, float(p.run[i].wrap) * kx / k);
            for (size_t j = 0; j < lines.size(); ++j)
                Put(x, mid + float(j) * float(p.run[i].line) * ky, k, p.run[i].rgb, lines[j].c_str());
            ++i;
            continue;
        }
        for (int j = 0; j < n; ++j) {
            const HudRun& r = p.run[i + j];
            x += Put(x, mid, k, r.rgb, p.pool + r.at);
        }
        i += n;
    }
}

}  // namespace xsgui
