/* The art upscaler: the disc's small drawings (64 x 93 portraits) at four times the size, by a small neural
 * network for animation art: Real-ESRGAN's animevideov3 (BSD 3-Clause; port/tools/make_sr_weights.py).
 *
 * It runs once per picture on the player's machine, from the player's disc, and the result is kept in the
 * cache folder (art.cpp), so no redrawn game art is shipped.  A portrait takes ~0.1 s on one core. */
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace pcui {

void SrInit(const std::string& weights);   // the file's path; read when first needed
void SrFree();                             // forget the weights again (2.5 MB as floats)
/* RGBA8 (R in the low byte), alpha kept as a cut-out; 4w x 4h.  Empty when the weights are not there. */
std::vector<uint32_t> SrUpscale4(const std::vector<uint32_t>& src, int w, int h);

}  // namespace pcui
