/* xsg-gpu: [debug] gpu_prof (gpu_prof.h). */
#include "gpu_prof.h"
#include "menu/cfg.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace xsgprof {
bool g_on;
double g_ns_per_tick = 1.0;

void Init() {
    const char* e = xsgcfg::CStr("debug.gpu_prof");
    g_on = e && *e && std::strcmp(e, "0") != 0;
    if (g_on) {
        /* TSC rate over 20 ms of steady_clock (an invariant TSC on any CPU this runs on) */
        const uint64_t n0 = SteadyNs(), t0 = __rdtsc();
        while (SteadyNs() - n0 < 20000000ull) {}
        const uint64_t n1 = SteadyNs(), t1 = __rdtsc();
        if (t1 > t0) g_ns_per_tick = double(n1 - n0) / double(t1 - t0);
    }
}

}  // namespace xsgprof

#ifdef _WIN32
#include <windows.h>
#include <psapi.h>
#endif
namespace xsgprof {
void Mem(const char* what) {
#ifdef _WIN32
    if (!g_on) return;
    PROCESS_MEMORY_COUNTERS_EX m = {};
    m.cb = sizeof m;
    if (!K32GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&m), sizeof m)) return;
    static double last_ws, last_priv;
    const double ws = double(m.WorkingSetSize) / 1e6, priv = double(m.PrivateUsage) / 1e6;
    std::fprintf(stderr, "[prof] memory after %s: working set %.0f MB (%+.0f), private %.0f MB (%+.0f)\n", what, ws, ws - last_ws,
                 priv, priv - last_priv);
    last_ws = ws;
    last_priv = priv;
#else
    (void)what;
#endif
}
}  // namespace xsgprof
