/* What the new renderer leaves out ([debug] engine_drops): see eg_drops.h */
#include "eg_drops.h"

#include <cstdio>
#include <map>
#include <mutex>
#include <string>

#include "../menu/cfg.h"

namespace eg::drops {
namespace {

const char* const kNames[kReasons] = {"no-mesh", "layout", "no-image", "prim-texture", "copy-format", "unlaid"};
constexpr uint32_t kGap = 60;           /* vblanks without it: what was left out is no more */

struct Run { uint32_t from = 0, last = 0, count = 0, now = 0; };
std::mutex g_lock;
std::map<std::string, Run> g_runs;      /* by reason and name */

}  // namespace

bool On() {
    static const bool on = xsgcfg::GetBool("debug.engine_drops");
    return on;
}

void Count(Reason r, const char* name, const char* texture) {
    if (!On()) return;
    char key[128];
    std::snprintf(key, sizeof key, "%s %.40s%s%.40s", kNames[r], name && *name ? name : "?", texture ? " / " : "", texture ? texture : "");
    const std::lock_guard<std::mutex> hold(g_lock);
    ++g_runs[key].now;
}

void Step(uint32_t vsync) {
    if (!On()) return;
    const std::lock_guard<std::mutex> hold(g_lock);
    for (auto it = g_runs.begin(); it != g_runs.end();) {
        Run& r = it->second;
        if (r.now) {
            if (!r.count) r.from = vsync, std::fprintf(stderr, "[engine] left out from vsync %u: %s\n", vsync, it->first.c_str());
            r.count += r.now, r.now = 0, r.last = vsync;
        } else if (vsync - r.last > kGap || vsync < r.last) {
            std::fprintf(stderr, "[engine] left out vsync %u to %u: %s, %u draws\n", r.from, r.last, it->first.c_str(), r.count);
            it = g_runs.erase(it);
            continue;
        }
        ++it;
    }
}

}  // namespace eg::drops
