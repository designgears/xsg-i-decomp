/* The game's whole pictures (the title's), enlarged once. */
#pragma once
#include <cstdint>

#include "imgui.h"

namespace xsgui {

/* GPU_MSG_UI_IMAGE: a picture (PS2 RGBA) is upscaled 4x (bicubic, then a light unsharp mask) and kept as image `id`; from id
   0x100 on (the minigames' drawings) by the art network instead, shown as the disc has it until that is done.  The title's (1) goes to TitleTake instead. */
void ArtImageSet(uint32_t id, uint32_t w, uint32_t h, const void* rgba, uint32_t len);
/* Its ImGui texture; 0: not there yet. */
ImTextureID ArtImage(uint32_t id);
void ArtImageDrop(uint32_t id);     // not needed for now: 14 MB a picture
bool ArtImageHas(uint32_t id);      // it was sent and not let go (it may still be on its way)
/* The title's picture (id 1), which title.cpp makes its ground of. */
void TitleTake(uint32_t w, uint32_t h, const void* rgba);

}  // namespace xsgui
