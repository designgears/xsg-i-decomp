/* Where the buffers go that the CPU fills each frame and the engine (engine/) reads. */
#ifndef XSG_GPU_STREAM_DOMAIN_H
#define XSG_GPU_STREAM_DOMAIN_H

#include "buffer.hpp"

namespace Vulkan { class Device; }

namespace xsgmem {

/* The domain for buffers the CPU fills each frame and the GPU reads (uniforms, vertices, the
   lights, picking): VRAM mapped over PCIe where the BAR window is large
   (Resizable BAR), plain host memory where it is the 256 MiB window -- those buffers alone
   filled it, Granite fell back to unmappable VRAM, and the first write crashed (#4).  [debug] rebar decides instead. */
Vulkan::BufferDomain StreamDomain(const Vulkan::Device& dev, bool prefer_device = false);

}  // namespace xsgmem

#endif
