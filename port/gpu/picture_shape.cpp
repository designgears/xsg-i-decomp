/* The picture's shape and size (picture_shape.h). */
#include "picture_shape.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <string>

#include "engine/eg.h"
#include "menu/cfg.h"

namespace xsgshape {
namespace {
// the margin that widens a 512-wide frame to the window's shape, 1x pixels on each side (the game's culling is widened by as much,
// runtime/settings.c xsg_widescreen_cull)
uint32_t g_mx;
int g_auto = 3;             // the scale of native_scale = auto
}  // namespace

void SetWindow(int w, int h) {
    static unsigned ver = ~0u;
    static int limit;   // side bands at most this wide, 1x pixels: 86 is 16:9, 256 24:9 (the scenes were staged for 4:3)
    if (ver != xsgcfg::Version()) {
        ver = xsgcfg::Version();
        const std::string v = xsgcfg::Get("display.widescreen");
        limit = !xsgcfg::GetBool("display.widescreen") ? 0 : v == "auto" ? 256 : 86;
    }
    if (w <= 0 || h <= 0) return;
    const int mx = int(std::ceil((double(w) / h * 384.0 - 512.0) * 0.5 - 0.01));   // 384: 512 at 4:3
    g_mx = uint32_t(std::clamp(mx, 0, limit));
    g_auto = std::clamp(int(std::ceil(h / 448.0 - 0.15)), 1, 8);
}
int WideW() { return eg::On() ? 512 + 2 * int(g_mx) : 512; }
namespace {
std::atomic<int> g_shown;   // (set by the thread that shows pictures, read by the HUD's)
}  // namespace
void Shown(int w) { g_shown.store(w, std::memory_order_relaxed); }
int ShownW() {
    const int s = g_shown.load(std::memory_order_relaxed), w = WideW();
    return s > 0 && s < w ? s : w;
}
int ScaleWanted() {
    const int s = xsgcfg::GetInt("renderer.native_scale");
    return s > 0 ? std::min(8, s) : g_auto;   // auto: 0
}

}  // namespace xsgshape
