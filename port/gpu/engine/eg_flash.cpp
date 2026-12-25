/*
 * Softer flashes ([display] flashes, eg_flash.h).  The game flashes the screen with one draw over all of it that adds its colour, or
 * mixes it in: a plain colour, a flat picture, or the fights' textured triangles past 4:3.  Of those that lighten, the light is cut:
 * an added colour is scaled, a mixed one is mixed in less.  Fades to black and pictures faded in over the screen stay as they are.
 */
#include "eg_flash.h"
#include <algorithm>
#include "../menu/cfg.h"

namespace eg::flash {

float Strength() { return float(std::clamp(xsgcfg::GetInt("display.flashes"), 20, 100)) / 100.0f; }

void Soften(const Prim& p, PrimVertex* v, float strength) {
    /* The GS blends (A - B) * C + D.  A flash has A the source and D the screen: B the screen mixes the source in, B zero adds it */
    const uint32_t A = Bits(p.s.alpha, 0, 2), B = Bits(p.s.alpha, 2, 2), C = Bits(p.s.alpha, 4, 2), D = Bits(p.s.alpha, 6, 2);
    if (p.copy || !Bits(p.s.prim, 6, 1) || A != 0 || (B != 1 && B != 2) || D != 1) return;
    if (Bits(p.s.prim, 4, 1) && !p.fill && !(p.image && p.image->flat)) return;
    float x0 = 1e9f, x1 = -1e9f, y0 = 1e9f, y1 = -1e9f;
    uint32_t bright = 0;
    for (uint32_t i = 0; i < p.n; ++i) {
        x0 = std::min(x0, v[i].x), x1 = std::max(x1, v[i].x), y0 = std::min(y0, v[i].y), y1 = std::max(y1, v[i].y);
        bright = std::max({bright, v[i].rgba & 0xff, v[i].rgba >> 8 & 0xff, v[i].rgba >> 16 & 0xff});
    }
    /* All of the 512 x 448 the game draws, and light enough to dazzle (0x80 is the texture's own brightness) */
    if (x0 > 1.0f || x1 < 511.0f || y0 > 1.0f || y1 < 447.0f || bright < 0x40) return;
    const bool mix_less = B == 1 && C == 0;     // mixed in by its own alpha: less of it, in its own colour
    for (uint32_t i = 0; i < p.n; ++i) {
        uint32_t& c = v[i].rgba;
        if (mix_less) c = (c & 0xffffffu) | uint32_t(float(c >> 24) * strength) << 24;
        else
            c = (c & 0xff000000u) | uint32_t(float(c >> 16 & 0xff) * strength) << 16 | uint32_t(float(c >> 8 & 0xff) * strength) << 8 |
                uint32_t(float(c & 0xff) * strength);
    }
}

}  // namespace eg::flash
