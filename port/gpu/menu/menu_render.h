/* Dear ImGui draw data on Granite (port/gpu/menu/menu_render.cpp).
 *
 * xsg-gpu's Vulkan device, queue and swapchain are owned by Granite (through
 * paraLLEl-GS), so the menu records into Granite command buffers instead of
 * using imgui_impl_vulkan's own pools, queue submits and render passes: a
 * small renderer with the same vertex layout and shader as the official
 * backend (imgui_impl_vulkan.cpp, MIT). */
#ifndef XSG_MENU_RENDER_H
#define XSG_MENU_RENDER_H

#include <cstdint>
#include <utility>
#include <vector>

#include "image.hpp"

struct ImDrawData;
namespace Vulkan { class Device; class CommandBuffer; }

namespace xsgmenu {

bool RenderInit(Vulkan::Device* dev);
/* Uploads ImGui's font atlas (again after the fonts changed). */
void RenderFonts();
/* A texture for ImGui images: RGBA8, w x h.  Returns the
   ImTextureID to draw it with; updating an existing id replaces its image.
   Ids 2.. (1 is the font).  Call outside a render pass. */
uint64_t RenderTexture(uint64_t id, const uint32_t* rgba, uint32_t w, uint32_t h);
/* Lets one go.  Nothing drawn in this frame may use it any more. */
void RenderTextureFree(uint64_t id);
/* The images draw data uses, held for when it is drawn later, on another thread (menu.h Take). */
struct Held {
    Vulkan::ImageHandle font;
    std::vector<std::pair<uint64_t, Vulkan::ImageHandle>> of;
};
Held RenderHold(const ImDrawData* dd);
uint32_t RenderImages();       // another number once one of them was made anew
/* Inside a render pass on a fbw x fbh colour target.  held: null: with the images as they are now. */
void RenderDraw(Vulkan::CommandBuffer& cmd, const ImDrawData* dd, uint32_t fbw, uint32_t fbh, const Held* held = nullptr);

}  // namespace xsgmenu

#endif
