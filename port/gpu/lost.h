/* A lost graphics card (a driver reset, a card that went away): xsg-gpu ends with XSG_GPU_LOST, and the game starts another on
 * the same shared memory and sends it again what it needs (gpu_client.cpp Relaunch).  [debug] gpu_lost pretends it. */
#pragma once

#include <cstdint>

namespace xsglost {

/* Once, from the shared memory's header: how many xsg-gpus the game has started again before this one */
void Started(std::uint32_t life);
/* At each vsync, with the game's vblank: does not come back when the card was lost, nor at [debug] gpu_crash. */
void Check(std::uint32_t vblank);

}  // namespace xsglost
