/* GS textures as RGBA8, out of a copy of GS memory: for the classic native renderer, the portraits of the menus and the glyph log. */
#ifndef XSG_GPU_GS_TEXTURE_H
#define XSG_GPU_GS_TEXTURE_H

#include <cstdint>
#include <vector>

namespace xsgtex {

/* The colours of an indexed TEX0 texture: from the CLUT buffer as loaded (ClutLoad), CSA for 4-bit. */
void ClutColours(uint64_t tex0, uint64_t texa, const uint16_t* cbuf, uint32_t* clut);
/* A TEX0 texture as RGBA8 (alpha = the GS byte), decoded from local memory (4 MB); its CLUT from the CLUT buffer `cbuf`, or else
   from memory. */
std::vector<uint32_t> DecodeTexture(const uint8_t* vram, uint64_t tex0, uint64_t texa, uint32_t* w, uint32_t* h, const uint16_t* cbuf = nullptr);

}  // namespace xsgtex

#endif
