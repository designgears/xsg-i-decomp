/*
 * [display] frame_rate (port/docs/NATIVE_RENDERER.md §11): which moment of the game a picture of ours shows.
 *
 * The game goes on by vblanks and says when each is over (GpuShm vblank0, period); its pictures come at every second one,
 * mostly.  Ours are for times of their own.  Between two of the game's there is something to show only once the newer one
 * is there, so all of it is shown later than the game draws it: by the way from one of its pictures to the next, and by
 * what the slowest of them take to come.  That distance is held as still as the game's own pace allows; the game, its
 * scripts and its sound know nothing of it.
 */
#ifndef XSG_FRAME_RATE_H
#define XSG_FRAME_RATE_H

#include <cstdint>
#include <deque>

#include "gpu_ipc.h"

namespace xsgrate {

int64_t Ns();                        // CLOCK_MONOTONIC, the game's as well
void SleepUntil(int64_t ns);         // to a few microseconds
void SleepFor(int64_t ns);           // about

struct GameClock {
    int64_t vblank0 = 0;
    uint32_t period = 0;             // 0: it keeps no time
    double Vblank(int64_t ns) const { return double(ns - vblank0) / period; }
};
GameClock ReadGameClock(const GpuShm& shm);

/* What to show: a picture of the game's by its vblank, or what lies between it and the next. */
struct Moment {
    uint32_t older = 0, newer = 0;   // newer == older: that one as it is
    double t = 0;
};

class Timeline {
public:
    /* A picture came up at `vblank`, and was there to be shown at `ns`.  between: others can be drawn beside it. */
    void Came(uint32_t vblank, int64_t ns, bool between, const GameClock& c);
    /* For the time `ns`, asked in order. */
    Moment At(int64_t ns, const GameClock& c);
    double Delay() const { return direct_ ? 0 : delay_; }     // vblanks, from the end of a picture's vblank
    bool Direct() const { return direct_; }                   // the newest at once: nothing can be drawn between them
private:
    std::deque<uint32_t> pictures_;
    struct Came_ { double late; uint32_t apart; bool between; };
    std::deque<Came_> last_;
    double delay_ = -1, shown_ = 0;
    int64_t at_ = 0;
    bool direct_ = true;
};

}  // namespace xsgrate

#endif
