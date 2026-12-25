/*
 * xsg-gpu: [debug] gpu_prof, the timers of its "[prof]" lines (slow vsyncs, the memory
 * start-up takes, paraLLEl-GS's own GPU timestamps).
 */
#ifndef XSG_GPU_PROF_H
#define XSG_GPU_PROF_H

#include <chrono>
#include <cstdint>
#ifdef _MSC_VER
#include <intrin.h>
#else
#include <x86intrin.h>
#endif

namespace xsgprof {

/* [debug] gpu_prof, on Windows: the process's memory now, logged with what changed since the last call (which part of
   start-up, or which feature, commits it).  Elsewhere nothing. */
void Mem(const char* what);

extern bool g_on;

/* Nanoseconds from the CPU's time-stamp counter (a few cycles; steady_clock
   was ~8% of xsg-gpu with timers per message).  g_ns_per_tick is calibrated
   against steady_clock by Init. */
extern double g_ns_per_tick;
inline uint64_t SteadyNs() {
    return uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(
                        std::chrono::steady_clock::now().time_since_epoch()).count());
}
inline uint64_t Now() { return uint64_t(double(__rdtsc()) * g_ns_per_tick); }

void Init();

}  // namespace xsgprof

#endif
