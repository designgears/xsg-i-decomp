/* A lost graphics card.  See lost.h. */
#include "lost.h"

#include "drawn_by.h"
#include "gpu_ipc.h"
#include "menu/cfg.h"
#include "pcui/ui.h"

#include <cstdio>
#include <cstdlib>
#include <string>

extern "C" volatile int xsg_vulkan_lost;   // Granite's BreadcrumbsTracker::notify_device_hung (the patch in CMakeLists.txt)

namespace xsglost {

/* The game goes on where it was: its menu or notice is shown as it stood, not brought in as if it had just opened (the title's panel
   was an empty grey box for a moment, its rows still to fly in) */
void Started(std::uint32_t life) {
    if (life) pcui::Resumed();
}

void Check(std::uint32_t vblank) {
    static std::uint32_t born = ~0u;
    static unsigned version = ~0u;
    static std::string at;
    static int crash;
    if (born == ~0u) born = vblank;
    if (version != xsgcfg::Version())
        version = xsgcfg::Version(), at = xsgcfg::Get("debug.gpu_lost"), crash = xsgdraw::Engine() ? xsgcfg::GetInt("debug.gpu_crash") : 0;
    if (crash > 0 && vblank - born >= unsigned(crash)) {    // a crash as a driver's would be: the crash report, and the game's answer to it
        std::fprintf(stderr, "[gpu] debug.gpu_crash: xsg-gpu crashes at vblank %u\n", vblank);
        std::fflush(nullptr);
        __builtin_trap();
    }
    bool pretend = false;
    for (const char* p = at.c_str(); *p;) {     // (a vblank this one has seen begin: the next xsg-gpu is not lost at it again)
        char* end;
        const unsigned long v = std::strtoul(p, &end, 10);
        if (end == p) break;
        pretend = pretend || (born < v && vblank >= v);
        p = *end ? end + 1 : end;
    }
    if (!xsg_vulkan_lost && !pretend) return;
    std::fprintf(stderr, "[gpu] the graphics card was lost%s at vblank %u: xsg-gpu ends, and the game starts it again\n",
                 pretend ? " (debug.gpu_lost)" : "", vblank);
    xsgcfg::SaveTick(true);     // a settings change it still holds
    std::fflush(nullptr);
    std::_Exit(XSG_GPU_LOST);
}

}  // namespace xsglost
