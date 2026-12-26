/* xsg-gpu on macOS (port/docs/MACOS.md): what Linux does with prctl and the system's Vulkan. */
#ifndef XSG_GPU_MAC_H
#define XSG_GPU_MAC_H
#ifdef __APPLE__
#include <sys/types.h>

struct SDL_Window;

namespace xsgmac {
/* PR_SET_PDEATHSIG's stand-in: SIGTERM to this process when `parent` exits. */
void EndWithParent(pid_t parent);
/* The Vulkan loader and drivers that come with the program (next to the executable, or in the app's
   Frameworks), unless the player's environment names others (GRANITE_VULKAN_LIBRARY, VK_DRIVER_FILES). */
void UseBundledVulkan();
/* The game's icon in the Dock (the app's Resources/xsg.png, make_mac_app.sh): xsg-gpu is a helper without a bundle of
   its own, which the Dock would show with the plain program icon.  Nothing in a build folder, which has no icon. */
void ShowIcon(SDL_Window* win);
}  // namespace xsgmac

#endif
#endif
