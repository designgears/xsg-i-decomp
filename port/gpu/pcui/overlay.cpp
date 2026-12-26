/* The performance figures and the fast-forward badge.  See overlay.h. */
#include "overlay.h"

#include "clear.h"
#include "ui.h"

#include <algorithm>
#include <cstdio>

namespace pcui {
namespace {

constexpr ImU32 kGround = IM_COL32(12, 18, 31, 232);

void Figures(const PerfInfo& p) {
    char b[64];
    std::snprintf(b, sizeof b, "%.0f", p.fps);
    if (!p.full) {
        const R r{ui.W - 20 - 118, 18, 118, 46};
        Fill(r, kGround, 9);
        Text(kNum, r.x + 58, r.cy(), c::kText, b, kRt);
        // TR: fps, frames per second: the number before it is the speed now
        Text(kMicro, r.x + 66, r.cy() + 2, c::kText2, _("fps"));
        return;
    }
    const float line = 30, graph = 74;
    const R r{ui.W - 20 - 460, 18, 460, 36 + line * float(p.rows.size() + 2) + graph + 12};
    Fill(r, kGround, 14);
    R in = r.in(22, 18);
    auto row = [&](const char* name, const std::string& v) {
        const R q = in.top(line);
        Text(kMicro, q.x, q.cy(), c::kText3, name);
        Text(kLabel, q.r(), q.cy(), c::kText, v.c_str(), kRt, q.w - 130);
    };
    // TR: FPS, frames per second; the low figures are the slowest 1% and 0.1% of frames, in frames per second
    TF(b, sizeof b, "%.1f    1%% low %.0f    0.1%% low %.0f", p.fps, p.low1, p.low01);
    row(_("FPS"), b);
    TF(b, sizeof b, "%.1f ms    max %.1f ms", p.avg_ms, p.max_ms);
    row(_("Frame time"), b);
    const R g = in.top(graph, 12);
    Fill(g, c::kWell);
    const float top = std::max(34.0f, p.max_ms), one = g.w / 240;
    for (float ms : {16.7f, 33.3f}) Line(g.x, g.b() - g.h * ms / top, g.r(), g.b() - g.h * ms / top, c::kLine, 1);
    float x = g.r() - one * float(p.ms.size());
    for (float ms : p.ms) {
        const float h = g.h * std::min(1.0f, ms / top);
        Fill({x, g.b() - h, one, h}, ms > 25 ? c::kWarn : c::kEp);
        x += one;
    }
    for (auto& [name, v] : p.rows) row(name, v);
}

void Speed(const std::string& s) {
    const float w = TextW(kNum, s.c_str()) + 74;
    const R r{ui.side - 20, 18, w, 46};      // with the HUD
    const Place p = Clear(Key("clear speed"), &r);
    if (p.show <= 0) return;
    const float keep = ui.a;
    ui.a *= p.show;
    Fill(r, kGround, 9);
    for (int i = 0; i < 2; ++i) {
        const float x = r.x + 16 + float(i) * 13;
        Tri({x, r.cy() - 9}, {x + 13, r.cy()}, {x, r.cy() + 9}, c::kGold);
    }
    Text(kNum, r.r() - 16, r.cy(), c::kText, s.c_str(), kRt);
    ui.a = keep;
}

}  // namespace

void OverlayDraw(ImDrawList* dl, float w, float h, float fb, double now, const PerfInfo* perf, const std::string& speed) {
    Begin(dl, w, h, fb, now, Nav(), kKeyboard);
    if (perf) Figures(*perf);
    if (!speed.empty()) Speed(speed);
}

}  // namespace pcui
