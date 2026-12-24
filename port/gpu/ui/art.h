/* The game's whole pictures (the title's), enlarged once. */
#pragma once
#include <cstdint>

#include "imgui.h"

namespace xsgui {

/* GPU_MSG_UI_IMAGE: a picture (PS2 RGBA) is upscaled 4x (bicubic, then a light unsharp mask) and kept as image `id`. */
void ArtImageSet(uint32_t id, uint32_t w, uint32_t h, const void* rgba, uint32_t len);
/* Its ImGui texture; 0: not there yet. */
ImTextureID ArtImage(uint32_t id);
void ArtImageDrop(uint32_t id);     // not needed for now: 14 MB a picture

}  // namespace xsgui
