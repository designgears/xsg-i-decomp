/*
 * The large mouse pointers (pointer_art.h).  Each shape is a distance field, in the units of a pointer at 100%: below 0 inside, the
 * edge is the outermost unit.  Sampled 4 x 4 per pixel, so it stays smooth at any size.
 */
#include "pointer_art.h"
#include <algorithm>
#include <cmath>
#include <iterator>
#include <string>
#include "../menu/cfg.h"

namespace pcui {
namespace {

struct P { float x, y; };

float Seg(P p, P a, P b) {                    // distance to a line from a to b
    const float dx = b.x - a.x, dy = b.y - a.y;
    const float t = std::clamp(((p.x - a.x) * dx + (p.y - a.y) * dy) / (dx * dx + dy * dy), 0.0f, 1.0f);
    return std::hypot(p.x - a.x - dx * t, p.y - a.y - dy * t);
}

/* The classic arrow, its tip at 1, 1 */
const P kArrow[] = {{1, 1}, {1, 17.5f}, {5, 13.8f}, {7.8f, 19.8f}, {10.6f, 18.6f}, {7.9f, 12.8f}, {12.8f, 12.8f}};

float Arrow(P p) {
    float d = 1e9f;
    bool in = false;
    const int n = int(std::size(kArrow));
    for (int i = 0, j = n - 1; i < n; j = i++) {
        const P a = kArrow[j], b = kArrow[i];
        d = std::min(d, Seg(p, a, b));
        if ((b.y > p.y) != (a.y > p.y) && p.x < (a.x - b.x) * (p.y - b.y) / (a.y - b.y) + b.x) in = !in;
    }
    return in ? -d : d;
}

/* A hand that points up with its first finger, the fingertip at 6.5, 0.5; the folded fingers are parted by lines */
float Hand(P p, bool& line) {
    const float finger = Seg(p, {6.5f, 2.5f}, {6.5f, 11}) - 2.0f;
    const float folded = std::min({Seg(p, {9.5f, 10}, {9.5f, 13}) - 2.0f, Seg(p, {12.5f, 11}, {12.5f, 14}) - 2.0f, Seg(p, {15, 12}, {15, 15}) - 1.8f});
    const float qx = std::fabs(p.x - 10.6f) - 4.6f, qy = std::fabs(p.y - 16.8f) - 3.6f;
    const float palm = std::hypot(std::max(qx, 0.0f), std::max(qy, 0.0f)) + std::min(std::max(qx, qy), 0.0f) - 1.4f;
    const float thumb = Seg(p, {5, 16.5f}, {2.2f, 12.5f}) - 1.8f;
    line = Seg(p, {8, 10}, {8, 14}) < 0.45f || Seg(p, {11, 11}, {11, 15}) < 0.45f || Seg(p, {14, 12.5f}, {14, 15.5f}) < 0.45f;
    return std::min({finger, folded, palm, thumb});
}

}  // namespace

PointerArt DrawPointer(bool hand, float scale) {
    PointerArt a;
    a.w = int(std::ceil((hand ? 19.0f : 14.0f) * scale)), a.h = int(std::ceil(22.0f * scale));
    a.hot_x = int((hand ? 6.5f : 1.0f) * scale), a.hot_y = int((hand ? 0.5f : 1.0f) * scale);
    a.argb.resize(size_t(a.w) * size_t(a.h));
    for (int y = 0; y < a.h; ++y)
        for (int x = 0; x < a.w; ++x) {
            int inside = 0, white = 0;
            for (int sy = 0; sy < 4; ++sy)
                for (int sx = 0; sx < 4; ++sx) {
                    const P p = {(float(x) + (float(sx) + 0.5f) / 4) / scale, (float(y) + (float(sy) + 0.5f) / 4) / scale};
                    bool line = false;
                    const float d = hand ? Hand(p, line) : Arrow(p);
                    if (d >= 0) continue;
                    ++inside;
                    if (d < -1.0f && !line) ++white;   // the outermost unit is the black edge
                }
            const uint32_t v = inside ? uint32_t(255 * white / inside) : 0;
            a.argb[size_t(y) * size_t(a.w) + size_t(x)] = uint32_t(255 * inside / 16) << 24 | v << 16 | v << 8 | v;
        }
    return a;
}

float PointerScale() {
    const std::string s = xsgcfg::Get("mouse.pointer_size");
    return s == "large" ? 2.0f : s == "larger" ? 3.0f : 0.0f;
}

}  // namespace pcui
