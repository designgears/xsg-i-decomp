/*
 * What an image of the new renderer looks like close by and far away ([renderer] texture_filter, textures; port/docs/spec/RENDER2_SURFACE.md):
 * mipmaps with anisotropic filtering, and the game's textures at four times their size.
 *
 * eg_image.cpp decodes a texture once and gives its texels to Take; a draw asks Get what to bind in place of the plain image.  The better
 * pictures are made, or read from the cache, on a thread of their own; until one is there the original is drawn.
 */
#ifndef XSG_EG_SURFACE_H
#define XSG_EG_SURFACE_H

#include <cstdint>
#include <memory>
#include <vector>

#include "image.hpp"

namespace Vulkan { class Device; class Sampler; }

namespace eg {

struct Image;
struct State;

namespace surface {

struct Picture;

/* px: the image's texels as they are (RGBA8, alpha 0x80 = 1.0); model: out of a model's texture set, not an effect's or a sheet for 2D. */
std::shared_ptr<Picture> Take(Vulkan::Device& dev, const std::vector<uint32_t>& px, const Image& image, const State& s, bool model);

struct Look { Vulkan::ImageHandle img; const Vulkan::Sampler* sampler = nullptr; };
/* What to bind for a draw, and what eg_surface.glsl has to know: bit 11 of mode, and pic.  Empty, and nothing is set: the image as it is. */
Look Get(const std::shared_ptr<Picture>& p, const State& s, int32_t* mode, float pic[4]);

/* Before a picture is drawn: what has become ready is taken over, a little at a time. */
void Tick();

/* eg_surface_net.cpp: the network, on the card if it can.  NetTick: its slice of a picture.  Upscale: RGBA8 without alpha, four times as large;
   waits for it, so never from the thread that draws. */
bool NetStart(Vulkan::Device& dev, const char* weights);
void NetTick();
/* Many textures are on their way at once, but only a few threads work: each holds a place while it does, and Upscale gives it up while it waits. */
void Enter();
void Leave();
std::vector<uint32_t> Upscale(const std::vector<uint32_t>& px, int w, int h);

/* eg_surface_make.cpp */
struct Rect { int x, y, w, h; };
struct Source {
    int w = 0, h = 0;
    std::vector<uint32_t> px;
    bool wrap_s = false, wrap_t = false;        /* it goes on at the other side */
    bool palette = false;                       /* its colours were rounded to those of one */
    bool alpha = false;                         /* its alpha is seen */
};
/* Four times as large, the original inside `keep`.  Empty: the network's weights are not there. */
std::vector<uint32_t> Enlarge(const Source& s, const std::vector<Rect>& keep);
/* All sizes down to one texel, the first as it is.  Averaged in linear light, by alpha where that is seen; cut > 0: as much of each as of the
   first stays at or above that alpha. */
std::vector<std::vector<uint32_t>> Levels(std::vector<uint32_t> px, int w, int h, bool alpha, int cut);
/* BC7 of an RGBA8 picture; *error: the sum of the squared errors of its colours */
std::vector<uint8_t> Pack(const std::vector<uint32_t>& px, int w, int h, double* error);

}  // namespace surface
}  // namespace eg

#endif
