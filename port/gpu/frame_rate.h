/*
 * [display] frame_rate: the clocks of the thread that shows pictures at a rate of its own (xsg_gpu.cpp Output), and the game's,
 * which goes on by vblanks and says when each is over (GpuShm vblank0, period).  What lies between two of the game's pictures is the
 * new engine's to draw (engine/eg_time.h).
 */
#ifndef XSG_FRAME_RATE_H
#define XSG_FRAME_RATE_H

#include <cstdint>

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

}  // namespace xsgrate

#endif
