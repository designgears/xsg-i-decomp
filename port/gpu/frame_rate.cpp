/* The clocks of [display] frame_rate.  See frame_rate.h. */
#include "frame_rate.h"

#include <cerrno>
#include <ctime>
#ifdef _WIN32
#include <windows.h>
#ifndef CREATE_WAITABLE_TIMER_HIGH_RESOLUTION
#define CREATE_WAITABLE_TIMER_HIGH_RESOLUTION 0x00000002
#endif
#endif

namespace xsgrate {

int64_t Ns() {
    timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return int64_t(t.tv_sec) * 1000000000 + t.tv_nsec;
}

void SleepFor(int64_t ns) {
    if (ns <= 0) return;
#ifdef _WIN32
    static thread_local HANDLE timer = [] {
        HANDLE t = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
        return t ? t : CreateWaitableTimerExW(nullptr, nullptr, 0, TIMER_ALL_ACCESS);
    }();
    LARGE_INTEGER due;
    due.QuadPart = -(ns / 100);
    if (timer && SetWaitableTimer(timer, &due, 0, nullptr, nullptr, FALSE)) WaitForSingleObject(timer, INFINITE);
    else Sleep(DWORD(ns / 1000000));
#else
    const timespec t = {time_t(ns / 1000000000), long(ns % 1000000000)};
    nanosleep(&t, nullptr);
#endif
}
void SleepUntil(int64_t ns) {
#ifdef _WIN32
    SleepFor(ns - Ns() - 200000);   // the timer is within half a millisecond; the rest of the way awake
    while (Ns() < ns) YieldProcessor();
#elif defined(__APPLE__)
    for (int64_t left; (left = ns - Ns()) > 0;) SleepFor(left);   // (no clock_nanosleep)
#else
    const timespec t = {time_t(ns / 1000000000), long(ns % 1000000000)};
    while (clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &t, nullptr) == EINTR) {}
#endif
}

GameClock ReadGameClock(const GpuShm& s) {
    GameClock c;
    for (int tries = 0; tries < 100; ++tries) {
        const uint32_t seq = __atomic_load_n(&s.clock_seq, __ATOMIC_ACQUIRE);
        if (seq & 1) continue;
        c.period = s.period_ns;
        c.vblank0 = int64_t(uint64_t(s.vblank0_hi) << 32 | s.vblank0_lo);
        __atomic_thread_fence(__ATOMIC_ACQUIRE);
        if (__atomic_load_n(&s.clock_seq, __ATOMIC_RELAXED) == seq) return c;
    }
    return {};
}

}  // namespace xsgrate
