/* What stands over the game and every menu: the performance figures ([overlay] mode, F10) and the fast-forward
 * badge. */
#pragma once
#include <string>
#include <vector>

struct ImDrawList;

namespace pcui {

struct PerfInfo {
    bool full = false;                         // else only the pictures per second
    float fps = 0, avg_ms = 0, max_ms = 0, low1 = 0, low01 = 0;   // lows: the rate of the slowest 1 % and 0.1 %
    std::vector<float> ms;                     // the last frame times, oldest first
    std::vector<std::pair<const char*, std::string>> rows;
};
/* w, h, fb, now as Draw's (pcui.h); speed: "3x", "" no badge. */
void OverlayDraw(ImDrawList* dl, float w, float h, float fb, double now, const PerfInfo* perf, const std::string& speed);

}  // namespace pcui
