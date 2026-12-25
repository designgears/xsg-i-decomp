/* xsg-gpu on macOS (port/docs/MACOS.md): what Linux does with prctl and the system's Vulkan. */
#ifndef XSG_GPU_MAC_H
#define XSG_GPU_MAC_H
#ifdef __APPLE__
#include <sys/types.h>

namespace xsgmac {
/* PR_SET_PDEATHSIG's stand-in: SIGTERM to this process when `parent` exits. */
void EndWithParent(pid_t parent);
/* The Vulkan loader and drivers that come with the program (next to the executable, or in the app's
   Frameworks), unless the player's environment names others (GRANITE_VULKAN_LIBRARY, VK_DRIVER_FILES). */
void UseBundledVulkan();
}  // namespace xsgmac

#endif
#endif
