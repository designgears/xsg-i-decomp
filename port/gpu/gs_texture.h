/* GS textures as RGBA8, out of a copy of GS memory: the portraits of the menus (pcui/art.cpp) and the glyph log (glyphs.cpp). */
#ifndef XSG_GPU_GS_TEXTURE_H
#define XSG_GPU_GS_TEXTURE_H

#include <cstdint>
#include <vector>

namespace xsgtex {

/* A TEX0 texture as RGBA8 (alpha = the GS byte), decoded from local memory (4 MB), its CLUT too. */
std::vector<uint32_t> DecodeTexture(const uint8_t* vram, uint64_t tex0, uint64_t texa, uint32_t* w, uint32_t* h);

}  // namespace xsgtex

#endif
