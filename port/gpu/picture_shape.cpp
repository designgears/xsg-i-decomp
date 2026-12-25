/* The picture's shape and size (picture_shape.h). */
#include "picture_shape.h"

#include <algorithm>
#include <cmath>
#include <string>

#include "engine/eg.h"
#include "menu/cfg.h"
#include "native.h"

namespace xsgshape {
namespace {
uint32_t g_mx;              // Margin
int g_auto = 3;             // the scale of native_scale = auto
}  // namespace

bool SetWindow(int w, int h) {
    static unsigned ver = ~0u;
    static int limit;   // side bands at most this wide, 1x pixels: 86 is 16:9, 256 24:9 (the scenes were staged for 4:3)
    if (ver != xsgcfg::Version()) {
        ver = xsgcfg::Version();
        const std::string v = xsgcfg::Get("display.widescreen");
        limit = !xsgcfg::GetBool("display.widescreen") ? 0 : v == "auto" ? 256 : 86;
    }
    if (w <= 0 || h <= 0) return false;
    const int mx = int(std::ceil((double(w) / h * 384.0 - 512.0) * 0.5 - 0.01));   // 384: 512 at 4:3
    g_mx = uint32_t(std::clamp(mx, 0, limit));
    const int s = std::clamp(int(std::ceil(h / 448.0 - 0.15)), 1, 8);
    const bool changed = s != g_auto;
    g_auto = s;
    return changed;
}
uint32_t Margin() { return g_mx; }
int WideW() { return xsgnative::On() || eg::On() ? 512 + 2 * int(g_mx) : 512; }
int ScaleWanted() {
    const int s = xsgcfg::GetInt("renderer.native_scale");
    return s > 0 ? std::min(8, s) : g_auto;   // auto: 0
}

}  // namespace xsgshape
