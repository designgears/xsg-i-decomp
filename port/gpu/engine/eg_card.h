#pragma once
/* What the new engine needs of the graphics card, and what it only uses where the card has it (ENGINE.md, "Other cards").
 * Check runs once at the start, before eg::Init: it logs what the card has, and with [debug] card_basic = 1 it hides the optional
 * features from the engine, to try their fallbacks on a card that has them all (card_basic = blend: only blending set while drawing). */
#include "device.hpp"

namespace eg::card {

void Check(Vulkan::Device& dev);
/* nullptr, or why the new engine cannot run on this card (it then is not started, and the PS2 graphics chip draws). */
const char* Why();
/* xsg-gpu was started with GpuShm::engine_off: Why() says so from now on */
void Stopped();
/* [debug] card_basic: no 16 bit targets either (the others go by the device's features, which Check has cleared). */
bool Basic();
/* The largest side of an image the card can make. */
uint32_t Most();
/* The graphics preset a first start takes on this card (page_system.cpp kLooks): "ultra" or "pc". */
const char* Look();
/* The card's name, as its driver gives it. */
const char* Name();

}  // namespace eg::card
