/* Which moment of the game a picture of ours shows.  See frame_rate.h. */
#include "frame_rate.h"

#include <algorithm>
#include <cerrno>
#include <cmath>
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

void Timeline::Came(uint32_t vblank, int64_t ns, bool between, const GameClock& c) {
    if (!pictures_.empty() && vblank <= pictures_.back()) pictures_.clear();   // (the game began anew)
    last_.push_back({c.period ? c.Vblank(ns) - vblank : 0, pictures_.empty() ? 0 : vblank - pictures_.back(), between});
    if (last_.size() > 40) last_.pop_front();
    pictures_.push_back(vblank);
    if (pictures_.size() > 8) pictures_.pop_front();
}

Moment Timeline::At(int64_t ns, const GameClock& c) {
    Moment m;
    if (pictures_.empty()) return m;
    const double went = at_ && c.period ? double(ns - at_) / c.period : 0;   // vblanks since the last one
    at_ = ns;

    // Pictures nothing can be drawn between (movies, the 2D screens, the console's own renderer), or a game that runs faster than
    // time: the newest, as soon as it is there.  A few of them inside a scene change nothing.
    int with = 0, n = 0;
    double late = -4;
    uint32_t apart = 1;
    for (auto it = last_.rbegin(); it != last_.rend(); ++it) {
        if (n++ < 8) with += it->between;
        late = std::max(late, std::min(it->late, 1.5));
        if (it->apart <= 4) apart = std::max(apart, it->apart);              // (more: it was loading, or stood still)
    }
    if (c.period < 12000000 || !with) {
        direct_ = true;
        shown_ = pictures_.back();
        m.older = m.newer = pictures_.back();
        return m;
    }
    const double want = apart + late + 0.1;
    if (direct_ || delay_ < 0) delay_ = want;
    // (nobody sees time go a tenth slower for a moment, or a fiftieth faster)
    else delay_ += std::clamp(want - delay_, -0.02 * went, 0.1 * went);
    direct_ = false;
    shown_ = std::min(std::max(c.Vblank(ns) - delay_, shown_), double(pictures_.back()));

    while (pictures_.size() > 1 && pictures_[1] <= shown_) pictures_.pop_front();
    m.older = m.newer = pictures_.front();
    if (pictures_.size() < 2 || shown_ <= pictures_[0]) return m;
    // after a pause the older one stays up until as long before the newer one as they usually are apart
    const double from = std::max<double>(pictures_[0], double(pictures_[1]) - apart);
    if (shown_ <= from) return m;
    m.newer = pictures_[1];
    m.t = (shown_ - from) / (pictures_[1] - from);
    return m;
}

}  // namespace xsgrate
