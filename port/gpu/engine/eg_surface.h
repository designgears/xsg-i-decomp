/*
 * What an image of the new renderer looks like close by and far away ([renderer] texture_filter, textures; port/docs/spec/RENDER2_SURFACE.md):
 * mipmaps with anisotropic filtering, and the game's textures at four times their size.
 *
 * eg_image.cpp decodes a texture once and gives its texels to Texels; a draw asks Get what to bind in place of the plain image.  The better
 * pictures are made, or read from the cache or a mod's file, on threads of their own; until one is there the original is drawn.
 */
#ifndef XSG_EG_SURFACE_H
#define XSG_EG_SURFACE_H

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "image.hpp"
#include "eg_surface_trim.h"

namespace Vulkan { class Device; class Sampler; }

namespace eg {

struct Image;
struct State;

namespace surface {

struct Picture;

/* px: the image's texels as they are (RGBA8, alpha 0x80 = 1.0); model: out of a model's texture set, not an effect's or a sheet for 2D.
   In two: what the texels and the image's TEX0 and CLAMP say, on any thread (eg_ahead.h); then, on the thread that draws, what the first
   draw with it says of its alpha (TCC, the test). */
std::shared_ptr<Picture> Texels(const std::vector<uint32_t>& px, const Image& image, uint64_t tex0, uint64_t clamp, bool model);
void Fit(Vulkan::Device& dev, Picture& p, const State& s);

/* What a mod says a surface is, beyond its maps (MODS_TEXTURES.md "What kind of surface"; eg_kind.h) */
enum Kind : uint8_t { kNoKind, kHair, kSkin, kCloth, kEye };
constexpr int kHairCore = 64;                       /* alpha (0x80 = 1.0) from which a hair card covers, has depth and casts shadows */
struct Surface {
    Kind kind = kNoKind;
    bool occlusion = false;                         /* the red of the metal and roughness map is occlusion */
    float sheen[4] = {}, roughness = -1;            /* a cloth's, linear, and its roughness; roughness without a map, < 0: the kind's own */
};
struct Look {
    Surface surface;
    Vulkan::ImageHandle img;
    const Vulkan::Sampler* sampler = nullptr;
    Vulkan::ImageHandle normals, metal_rough;       /* a mod's maps for the light, or none (eg_part.frag MAPS) */
    const Vulkan::Sampler* map_sampler = nullptr;
};
/* What to bind for a draw, and what eg_surface.glsl has to know: bit 11 of mode, and pic.  Empty, and nothing is set: the image as it is.
   With maps: bits 15 (normals) and 16 (metal and roughness) of mode, and pic.xy.
   name: the artist's name of the texture (the block's header at 0x150), for the files written out. */
Look Get(const std::shared_ptr<Picture>& p, const State& s, int32_t* mode, float pic[4], const char* name);

/* What a mod says the image is; asked before Get, as hair is drawn with a state of its own */
Surface Of(const std::shared_ptr<Picture>& p, const char* name);

/* Before a picture is drawn: what has become ready is taken over, a little at a time. */
void Tick(Vulkan::Device& dev);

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
   first stays at or above that alpha.  data: the texels are numbers, not colours (normals, roughness): averaged as they are. */
std::vector<std::vector<uint32_t>> Levels(std::vector<uint32_t> px, int w, int h, bool alpha, int cut, bool data = false);
/* BC7 of an RGBA8 picture; *error: the sum of the squared errors of its colours */
std::vector<uint8_t> Pack(const std::vector<uint32_t>& px, int w, int h, double* error);

/* eg_surface_pack.cpp: textures from files, in the mods' folders textures/ (port/docs/MODS_TEXTURES.md).  A file stands for the texture
   whose key its name begins with.  A thread of its own watches the mods and the files in use. */
struct File { std::string path; uint64_t stamp = 0; };     /* stamp: its time and size, so that a file saved again is read again */
void PackStart();
uint32_t PackGen();                                 /* rises whenever a file may stand for another texture than before */
enum { kPicture, kNormals, kMetalRough, kSurface };           /* the files of a texture: its picture, and maps for the light (MODS_TEXTURES.md) */
File PackFind(uint64_t key, int map = kPicture);    /* path "": none */
Surface PackSurface(uint64_t key);
bool PackSurfaces();                                /* a mod in use has said of any texture what it is */
struct Read {
    uint32_t w = 0, h = 0;
    VkFormat format = VK_FORMAT_R8G8B8A8_UNORM;
    std::vector<std::vector<uint8_t>> levels;
    std::string problem;
};
/* PNG or DDS, as large as it likes but of the shape w x h; all mipmaps, from the largest that fits in `max` bytes.  bc: the card reads BC;
   alpha, cut, data: as Levels, cut on the file's scale. */
Read PackRead(const std::string& path, int w, int h, bool bc, bool alpha, int cut, size_t max, bool data = false);
/* Writes the texture out once, under its key and name, for people who paint (renderer.texture_dump).  alpha: it is seen; over: it goes above 1.0. */
void Dump(uint64_t key, const char* name, const std::vector<uint32_t>& px, int w, int h, bool alpha, bool over);

}  // namespace surface
}  // namespace eg

#endif
