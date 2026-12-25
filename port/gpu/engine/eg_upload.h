#pragma once
/* Images made on the ahead threads go to the card in batches (port/docs/ENGINE.md, "Textures ahead"): each one made alone took a command
 * buffer of its own out of that thread's pool, and the driver kept what each had held, so the pools grew with every room. */
#include "device.hpp"

namespace eg::upload {

/* create_image with its data: on an ahead thread the copy waits in the batch, to be sent by Flush before anyone draws with the image */
Vulkan::ImageHandle Image(Vulkan::Device& dev, const Vulkan::ImageCreateInfo& info, const Vulkan::ImageInitialData* data);
/* The batch to the card, on any thread with a Granite thread index; nothing to do when it is empty */
void Flush();
/* The batch is big or old enough to go even while more work waits */
bool Due();

}  // namespace eg::upload
