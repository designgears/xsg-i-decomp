# xsg-gpu: the 64-bit hardware GS renderer process (Stage 9, see port/docs/STAGE9_GPU.md).
#
# A separate CMake project because the game is built -m32 and this is a native
# 64-bit executable.  port/CMakeLists.txt builds it with ExternalProject; it can
# also be built on its own:
#
#   cmake -S port/gpu -B port/build/gpu && cmake --build port/build/gpu -j
#
# paraLLEl-GS (LGPLv3+, https://github.com/Arntzen-Software/parallel-gs) and its
# Granite submodule are fetched at configure time, pinned to one commit, and are
# linked ONLY into this executable.  Nothing from them enters the game binary,
# which talks to this process through shared memory (port/runtime/gpu_ipc.h).
# Set FETCHCONTENT_SOURCE_DIR_PARALLEL_GS=/path/to/checkout to use a local tree.
cmake_minimum_required(VERSION 3.20)
project(xsg_gpu C CXX)

set(CMAKE_CXX_STANDARD 17)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

include(FetchContent)
set(XSG_PGS_COMMIT cc6184af7e0c03da603045ca371ffa5dae9b0655 CACHE STRING "paraLLEl-GS commit")
FetchContent_Declare(parallel_gs
  GIT_REPOSITORY https://github.com/Arntzen-Software/parallel-gs
  GIT_TAG ${XSG_PGS_COMMIT}
  GIT_SUBMODULES_RECURSE TRUE
  GIT_PROGRESS FALSE)
FetchContent_GetProperties(parallel_gs)
if(NOT parallel_gs_POPULATED)
  FetchContent_Populate(parallel_gs)
endif()

# Fix at the pinned commit: gif_transfer's batched-vertex path sizes its run from
# the whole buffer (size / nreg) instead of what is left after i, so a transfer
# that ends mid-packet runs past its end and the next transfer draws those
# vertices again: the battle help page's frame-feedback blend was drawn twice
# (washed-out, flickering frames) when a transfer ended mid-packet.
set(_pgs_if ${parallel_gs_SOURCE_DIR}/gs/gs_interface.cpp)
file(READ ${_pgs_if} _pgs_src)
string(REPLACE "std::min<uint32_t>(size / nreg, path.tag.NLOOP - path.loop)"
               "std::min<uint32_t>((size - i) / nreg, path.tag.NLOOP - path.loop)" _pgs_fixed "${_pgs_src}")
# ...and with less than one whole loop left, take the per-register path (0 loops would not advance).
string(REPLACE "if (path.reg == 0 && optimized_draw_handler[path_index])"
               "if (path.reg == 0 && optimized_draw_handler[path_index] && size - i >= nreg)" _pgs_fixed "${_pgs_fixed}")
if(NOT _pgs_fixed STREQUAL _pgs_src)
  file(WRITE ${_pgs_if} "${_pgs_fixed}")
endif()

# Granite's WSI acquires a swapchain image with no timeout.  On Windows a windowed
# mailbox swapchain can hold every image for several refreshes (the compositor), and the
# renderer thread, which also drains the game's ring, then stalled 30-70 ms in present:
# the game waited on the full ring and the voices ran ahead (#3).  The acquire waits at
# most xsg_wsi_acquire_timeout_ns (xsg_gpu.cpp sets it: bounded except with FIFO), and
# begin_frame fails when no image came, so that present is skipped and the frame shown later.
set(_wsi_cpp ${parallel_gs_SOURCE_DIR}/Granite/vulkan/wsi.cpp)
file(READ ${_wsi_cpp} _wsi_src)
if(NOT _wsi_src MATCHES "xsg_wsi_acquire_timeout_ns")
  string(REPLACE "#include \"wsi.hpp\""
                 "#include \"wsi.hpp\"\nextern \"C\" unsigned long long xsg_wsi_acquire_timeout_ns;" _wsi_src "${_wsi_src}")
  string(REPLACE "table->vkAcquireNextImageKHR(context->get_device(), swapchain, UINT64_MAX, acquire->get_semaphore(),"
                 "table->vkAcquireNextImageKHR(context->get_device(), swapchain, fence ? UINT64_MAX : xsg_wsi_acquire_timeout_ns, acquire->get_semaphore()," _wsi_src "${_wsi_src}")
  string(REPLACE "device->register_time_interval(\"WSI\", std::move(acquire_ts), device->write_calibrated_timestamp(), \"acquire\");"
                 "device->register_time_interval(\"WSI\", std::move(acquire_ts), device->write_calibrated_timestamp(), \"acquire\");\n\t\tif (result == VK_TIMEOUT || result == VK_NOT_READY)\n\t\t\treturn false;" _wsi_src "${_wsi_src}")
  if(NOT _wsi_src MATCHES "result == VK_TIMEOUT" OR NOT _wsi_src MATCHES "fence \\? UINT64_MAX : xsg_wsi_acquire_timeout_ns")
    message(FATAL_ERROR "Granite wsi.cpp: the acquire-timeout patch no longer applies")
  endif()
  file(WRITE ${_wsi_cpp} "${_wsi_src}")
endif()

# One source patch: `old` must be there (or `new` already), so an update of the pinned commit that
# moves it stops the configure instead of silently dropping the change.  Every `old` is replaced.
function(xsg_patch file old new)
  file(READ ${file} src)
  string(FIND "${src}" "${new}" done)
  if(NOT done EQUAL -1)
    return()
  endif()
  string(FIND "${src}" "${old}" at)
  if(at EQUAL -1)
    message(FATAL_ERROR "${file}: the patch no longer applies: ${old}")
  endif()
  string(REPLACE "${old}" "${new}" src "${src}")
  file(WRITE ${file} "${src}")
endfunction()

# Memory (a PS2 GS needs little; upstream sizes itself for 16x super-sampling on a big GPU):
# - Every shader variant for every super-sampling rate and SCANMSK mode was compiled at start,
#   ~1,400 pipelines per GS: about 1 GB of driver memory each on NVIDIA.  Only the ones this
#   run's settings can use (xsg_pgs_precompile, xsg_gpu.cpp); any other is compiled if it is ever met.
# - The CPU's copy of GS memory only ever holds the 4 MB itself, not the super-sampling planes.
# - Attribute and scratch buffers of 32 MB each, several in flight, for at most ~6 MB per flush.
# - The texture pool may keep a third of the GPU's memory (10 GB on a 32 GB card).
set(_pgs_r ${parallel_gs_SOURCE_DIR}/gs/gs_renderer.cpp)
xsg_patch(${_pgs_r} "static constexpr VkDeviceSize MaximumAllocatedScratchMemory"
  "extern \"C\" int xsg_pgs_precompile(unsigned sample_x_log2, unsigned sample_y_log2, int scanmsk);
static constexpr VkDeviceSize MaximumAllocatedScratchMemory")
xsg_patch(${_pgs_r} "					for (auto &rates : sampling_rates)
					{
						for"
  "					for (auto &rates : sampling_rates)
					{
						if (!xsg_pgs_precompile(rates.sample_x, rates.sample_y, (flags & VARIANT_FLAG_HAS_SCANMSK_BIT) != 0))
							continue;
						for")
xsg_patch(${_pgs_r} "		info.domain = Vulkan::BufferDomain::CachedHost;
		buffers.cpu = device->create_buffer(info);"
  "		info.domain = Vulkan::BufferDomain::CachedHost;
		info.size = vram_size;
		buffers.cpu = device->create_buffer(info);")
xsg_patch(${_pgs_r} "DefaultScratchBufferSize = 32 * 1024 * 1024" "DefaultScratchBufferSize = 8 * 1024 * 1024")
xsg_patch(${_pgs_r} "max_image_slab_size, budgets[i].budget_size / 3)"
  "max_image_slab_size, std::min<VkDeviceSize>(budgets[i].budget_size / 3, 256ull << 20))")
xsg_patch(${_pgs_r} "max_allocated_image_memory_per_flush, budgets[i].budget_size / 20)"
  "max_allocated_image_memory_per_flush, std::min<VkDeviceSize>(budgets[i].budget_size / 20, 128ull << 20))")

# The GS shares its Vulkan device with the new engine's threads.  Granite recycles a frame's objects in
# next_frame_context, which waits until no command buffer is open anywhere on the device; paraLLEl-GS
# calls it at every flush, so it waited for the others' (two GS instances would wait for each other forever).  With xsg_pgs_manual_frames the renderer advances the frame itself, once a vsync.
xsg_patch(${_pgs_r} "static constexpr uint32_t MaxPendingPaletteUploads"
  "extern \"C\" int xsg_pgs_manual_frames;
static constexpr uint32_t MaxPendingPaletteUploads")
xsg_patch(${_pgs_r} "	if (!device->get_system_handles().timeline_trace_file)
		device->next_frame_context();"
  "	if (!device->get_system_handles().timeline_trace_file && !xsg_pgs_manual_frames)
		device->next_frame_context();")

# With other threads on the device: the staging buffer of a large upload (over a pool block) belongs to Granite,
# which frees it without taking the device's lock because it only ever lets go of it while holding it.  A pending
# copy held one more reference and dropped it outside, so another thread and this one wrote the frame's
# free lists at once: heap corruption, or two buffers in one piece of memory, now and then at a scene's start.  The
# copy needs no more than the address: the buffer lives until the frame's work is done.
xsg_patch(${parallel_gs_SOURCE_DIR}/gs/gs_renderer.hpp "		Vulkan::BufferBlockAllocation alloc;
" "		VkDeviceAddress source;
")
xsg_patch(${_pgs_r} "	Vulkan::BufferBlockAllocation alloc = {};
	stats.num_copy_threads +=" "	VkDeviceAddress source = 0;
	stats.num_copy_threads +=")
xsg_patch(${_pgs_r} "		alloc = direct_cmd->request_scratch_buffer_memory(desc.host_data_size);
		memcpy(alloc.host, desc.host_data, desc.host_data_size);
	}
	pending_copies.push_back({ desc, std::move(alloc) });"
  "		auto alloc = direct_cmd->request_scratch_buffer_memory(desc.host_data_size);
		memcpy(alloc.host, desc.host_data, desc.host_data_size);
		source = alloc.buffer->get_device_address() + alloc.offset;
	}
	pending_copies.push_back({ desc, source });")
xsg_patch(${_pgs_r} "ubo->source_bda = copy.alloc.buffer->get_device_address() + copy.alloc.offset;"
  "ubo->source_bda = copy.source;")

# At every submit the GS copied each page written since back to the CPU, in case somebody would read it: the frame
# and its Z and all that was uploaded, 3-5 times a frame and over PCIe.  Hardly anybody does: the pages wait, and go when they are asked for (map_vram_read, a local -> host transfer).  Until
# then the CPU's copy of a page is old: an upload must not be written into it instead of the GPU's.
set(_pgs_pt ${parallel_gs_SOURCE_DIR}/gs/page_tracker.cpp)
xsg_patch(${_pgs_pt} "		if (page.need_host_read_timeline_mask != 0)
		{
			page.host_read_timeline = timeline;
			cb.sync_vram_host_page(page_index);
		}
" "		if (page.need_host_read_timeline_mask != 0 && reason == FlushReason::HostAccess)
		{
			page.host_read_timeline = timeline;
			cb.sync_vram_host_page(page_index);
			page.need_host_read_timeline_mask = 0;
		}
")
xsg_patch(${_pgs_pt} "		page.need_host_read_timeline_mask = 0;
		page.need_host_write_timeline_mask = 0;
		page.punchthrough_host_write_mask = 0;
	}

	accessed_readback_pages.clear();
" "		page.need_host_write_timeline_mask = 0;
		page.punchthrough_host_write_mask = 0;
	}

	accessed_readback_pages.erase(std::remove_if(accessed_readback_pages.begin(), accessed_readback_pages.end(),
	                                             [this](uint32_t i) { return page_state[i].need_host_read_timeline_mask == 0; }),
	                              accessed_readback_pages.end());
")
xsg_patch(${_pgs_pt} "	if (page_has_host_write_timeline_update(rect))
	{
		// We have not committed to a host write timeline yet, because there are unflushed reads or writes.
		return false;" "	if (page_has_host_write_timeline_update(rect) || page_has_host_read_timeline_update(rect))
	{
		// We have not committed to a host write timeline yet, because there are unflushed reads or writes.
		return false;")
xsg_patch(${_pgs_if} "bool heuristic_force_cpu_wait = state_tracker"
  "bool heuristic_force_cpu_wait = tracker.get_host_read_timeline(dst_rect) != UINT64_MAX && state_tracker")

# Granite's stb_image is 2.26, whose JPEG reader takes a Huffman table of more than 256 codes (written past its
# table), a DC difference of 16 bits (read past stbi__jbias), a code outside its table (read before it) and a DC that
# grows past an int.  It reads the U.M.N.'s pictures, which a mod's files/umn/*.uml or a changed disc can bring:
# the checks stb_image 2.27 added, found by fuzzing (port/tests/fuzz/README.md).
set(_stb_image ${parallel_gs_SOURCE_DIR}/Granite/third_party/stb/stb/stb_image.h)
xsg_patch(${_stb_image} "               n += sizes[i];
            }
            L -= 17;" "               n += sizes[i];
            }
            if (n > 256) return stbi__err(\"bad DHT header\",\"Corrupt JPEG\");
            L -= 17;")
xsg_patch(${_stb_image} "   if (t < 0) return stbi__err(\"bad huffman code\",\"Corrupt JPEG\");"
  "   if (t < 0 || t > 15) return stbi__err(\"bad huffman code\",\"Corrupt JPEG\");")
xsg_patch(${_stb_image} "      if (t == -1) return stbi__err(\"can't merge dc and ac\", \"Corrupt JPEG\");"
  "      if (t < 0 || t > 15) return stbi__err(\"can't merge dc and ac\", \"Corrupt JPEG\");")
xsg_patch(${_stb_image} "   c = ((j->code_buffer >> (32 - k)) & stbi__bmask[k]) + h->delta[k];
" "   c = ((j->code_buffer >> (32 - k)) & stbi__bmask[k]) + h->delta[k];
   if (c < 0 || c >= 256) return -1;
")
xsg_patch(${_stb_image} "   j->img_comp[b].dc_pred = dc;
   data[0] = (short) (dc * dequant[0]);" "   j->img_comp[b].dc_pred = dc;
   if (dc < -32768 || dc > 32767 || dc * dequant[0] < -32768 || dc * dequant[0] > 32767) return stbi__err(\"bad delta\",\"Corrupt JPEG\");
   data[0] = (short) (dc * dequant[0]);")
xsg_patch(${_stb_image} "      data[0] = (short) (dc << j->succ_low);"
  "      if (dc < -32768 || dc > 32767 || dc * (1 << j->succ_low) < -32768 || dc * (1 << j->succ_low) > 32767) return stbi__err(\"bad delta\",\"Corrupt JPEG\");
      data[0] = (short) (dc << j->succ_low);")

# The shaders compiled ahead were for subgroup sizes the drawing never asks for (it takes 64 where there is such a
# size, else whatever holds a pixel's samples), three sets of them on NVIDIA, none of use, and
# the right one compiled in the middle of the first frame that needed it.
xsg_patch(${_pgs_r} "			{ 4, 6 },
			{ 3, 6 },
			{ 2, 6 },
" "			{ 0, 6 },
")
xsg_patch(${_pgs_r} "							cmd->set_specialization_constant(2, format.color_psm);
" "							cmd->set_specialization_constant(2, format.color_psm);
							cmd->set_subgroup_size_log2(true, subgroup_config.lo ? 6 : rates.sample_x + rates.sample_y, 6);
")

# Granite takes memory from the driver 64 MB at a time for each kind and use of it, and never gives a piece back that it
# once needed: a dozen of them, mostly empty.  16 MB pieces, and at most four spares of a size on the card (one of the
# computer's own memory, as each is in the process's), eight and 64 MB in all, the oldest given back first.  One spare of a
# size was too few: a step's picture and the frame rate's, alike in size and each a piece of its own, were allocated and
# freed anew at every step, 90 trips into the driver a second (ENGINE.md, Measured).
# Its table of a million descriptors is 32 MB, all of it touched; a quarter is plenty.
set(_granite ${parallel_gs_SOURCE_DIR}/Granite/vulkan)
xsg_patch(${_granite}/memory_allocator.cpp "			64 * Util::LegionAllocator::NumSubBlocks * Util::LegionAllocator::NumSubBlocks *"
  "			16 * Util::LegionAllocator::NumSubBlocks * Util::LegionAllocator::NumSubBlocks *")
set(_mem_cpp ${_granite}/memory_allocator.cpp)
file(READ ${_mem_cpp} _mem_src)
if(NOT _mem_src MATCHES "card \\? 4u : 1u")
  string(REPLACE "	for (auto &block : heap.blocks)
	{
		if (block.size == size && block.type == memory_type && block.mode == mode)
		{
			internal_free_no_recycle(size, memory_type, memory);
			return;
		}
	}
	heap.blocks.push_back({ memory, size, memory_type, mode });
" "	heap.blocks.push_back({ memory, size, memory_type, mode });
" _mem_src "${_mem_src}")   # (as an older build patched it)
  string(REPLACE "	heap.blocks.push_back({ memory, size, memory_type, mode });
" "	const bool card = (mem_props.memoryTypes[memory_type].propertyFlags & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT) != 0;
	size_t same = 0;
	for (auto &block : heap.blocks)
		same += block.size == size && block.type == memory_type && block.mode == mode;
	if (same >= (card ? 4u : 1u))
	{
		internal_free_no_recycle(size, memory_type, memory);
		return;
	}
	heap.blocks.push_back({memory, size, memory_type, mode});
	VkDeviceSize spare = 0;
	for (auto &block : heap.blocks)
		spare += block.size;
	while (!heap.blocks.empty() && (heap.blocks.size() > 8 || spare > (64u << 20)))
	{
		spare -= heap.blocks.front().size;
		internal_free_no_recycle(heap.blocks.front().size, heap.blocks.front().type, heap.blocks.front().memory);
		heap.blocks.erase(heap.blocks.begin());
	}
" _mem_src "${_mem_src}")
  if(NOT _mem_src MATCHES "card \\? 4u : 1u")
    message(FATAL_ERROR "Granite memory_allocator.cpp: the spare-blocks patch no longer applies")
  endif()
  file(WRITE ${_mem_cpp} "${_mem_src}")
endif()
# A piece over 16 MB (not one made for a single image) goes to the spares as well; upstream gave it back at once.  The menu's
# copy of a buffer, 1920x1152 and 17.7 MB, lasts a step, so it was made anew 60 times a second.
xsg_patch(${_granite}/memory_allocator.hpp "	uint8_t memory_type = 0;
" "	uint8_t memory_type = 0;
	bool recycle = false;
")
xsg_patch(${_mem_cpp} "		VK_OBJECT_TYPE_DEVICE, 0, nullptr))
	{
		return false;
	}

	alloc->mode = mode;
" "		VK_OBJECT_TYPE_DEVICE, 0, nullptr))
	{
		return false;
	}

	alloc->recycle = true;
	alloc->mode = mode;
")
xsg_patch(${_mem_cpp} "		allocator.internal_free_no_recycle(size, memory_type, base);
" "		if (recycle)
			allocator.internal_free(size, memory_type, mode, base, host_base != nullptr);
		else
			allocator.internal_free_no_recycle(size, memory_type, base);
")
xsg_patch(${_granite}/memory_allocator.cpp "1024ull * 1024ull * max_descriptor_size" "256ull * 1024ull * max_descriptor_size")
# A card that is full: after the driver said no, Granite meant to give back its spare blocks and ask again, but its loop
# tested the wrong iterator and never ran.  XSG_CARD_MB (xsg-gpu sets it from [debug] card_mb, tests): the card's own memory
# is taken as that small, and what would go over it fails as on a small card that is full.
xsg_patch(${_mem_cpp} "#include <algorithm>
" "#include <algorithm>
#include <atomic>
#include <cstdlib>
")
xsg_patch(${_mem_cpp} "while (res != VK_SUCCESS && itr != end(heap.blocks))" "while (res != VK_SUCCESS && block_itr != end(heap.blocks))")
xsg_patch(${_mem_cpp} "void DeviceAllocator::get_memory_budget_nolock(HeapBudget *heap_budgets)
{
" "std::atomic<unsigned> xsg_card_failures{0};      // what found no room on the card (eg_room.cpp reads it)

static VkDeviceSize xsg_card_cap()
{
	static const VkDeviceSize mb = [] { const char *v = getenv(\"XSG_CARD_MB\"); return v ? VkDeviceSize(strtoull(v, nullptr, 10)) : VkDeviceSize(0); }();
	return mb << 20;
}

void DeviceAllocator::get_memory_budget_nolock(HeapBudget *heap_budgets)
{
	struct Cap
	{
		const VkPhysicalDeviceMemoryProperties &props;
		HeapBudget *budgets;
		~Cap()
		{
			if (const VkDeviceSize cap = xsg_card_cap())
				for (uint32_t i = 0; i < props.memoryHeapCount; i++)
					if (props.memoryHeaps[i].flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT)
						budgets[i].budget_size = (std::min)(budgets[i].budget_size, cap);
		}
	} cap_after = { mem_props, heap_budgets };
")
# XSG_MEM_LOG (tests): each piece taken from the driver and given back, on stderr ("[mem] + KB heap mode dedicated").
xsg_patch(${_mem_cpp} "	if (res == VK_SUCCESS)
	{
		heap.size += size;
		*memory = device_memory;

		if (host_visible)
		{
			if (table->vkMapMemory(device->get_device(), device_memory, 0, VK_WHOLE_SIZE," "	if (res == VK_SUCCESS)
	{
		heap.size += size;
		*memory = device_memory;
		static const bool xsg_mem_log = getenv(\"XSG_MEM_LOG\") != nullptr;
		if (xsg_mem_log)
			fprintf(stderr, \"[mem] + %u KB heap %u mode %u dedicated %d object %d\\n\", unsigned(size >> 10), heap_index, unsigned(mode), dedicated_object != 0, int(object_type));

		if (host_visible)
		{
			if (table->vkMapMemory(device->get_device(), device_memory, 0, VK_WHOLE_SIZE,")
xsg_patch(${_mem_cpp} "	auto &heap = heaps[mem_props.memoryTypes[memory_type].heapIndex];
	table->vkFreeMemory(device->get_device(), memory, nullptr);
	heap.size -= size;" "	auto &heap = heaps[mem_props.memoryTypes[memory_type].heapIndex];
	table->vkFreeMemory(device->get_device(), memory, nullptr);
	heap.size -= size;
	static const bool xsg_mem_log = getenv(\"XSG_MEM_LOG\") != nullptr;
	if (xsg_mem_log)
		fprintf(stderr, \"[mem] - %u KB heap %u\\n\", unsigned(size >> 10), mem_props.memoryTypes[memory_type].heapIndex);")
xsg_patch(${_mem_cpp} "			if (memory_heap_is_budget_critical[heap_index])
				return false;" "			if (memory_heap_is_budget_critical[heap_index] || xsg_card_cap())
				return ++xsg_card_failures, false;")
xsg_patch(${_mem_cpp} "			return true;
		}
		else
			return false;
	}
}" "			return true;
		}
		else
			return ++xsg_card_failures, false;
	}
}")
xsg_patch(${_pgs_r} "BindlessResourceType::Image, 4096, 64 * 1024)" "BindlessResourceType::Image, 4096, 16 * 1024)")

# A new image's move to its first layout waited for nothing, and on one queue nothing waits on it either: the first clear
# or copy into it may run before or during it (synchronization validation's WRITE_AFTER_WRITE).  Everything after waits.
xsg_patch(${_granite}/device.cpp "		cmd->image_barrier(*handle, info.initialLayout, create_info.initial_layout,
		                   VK_PIPELINE_STAGE_NONE, 0,
		                   VK_PIPELINE_STAGE_NONE, 0);"
  "		cmd->image_barrier(*handle, info.initialLayout, create_info.initial_layout,
		                   VK_PIPELINE_STAGE_NONE, 0,
		                   VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT);")

# Where the driver copies textures in from the CPU itself (VK_EXT_host_image_copy: RADV and lavapipe here), such a texture stays in
# the GENERAL layout, but its mipmaps were made in the transfer layouts while the blits named GENERAL: a texture's small levels
# undefined on those cards.  The layouts the image asks for, everywhere.
xsg_patch(${_granite}/command_buffer.cpp "barriers[i].oldLayout = base_level_layout;
			barriers[i].newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;"
  "barriers[i].oldLayout = base_level_layout;
			barriers[i].newLayout = image.get_layout(VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);")
xsg_patch(${_granite}/command_buffer.cpp "barriers[i].oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
			barriers[i].newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;"
  "barriers[i].oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
			barriers[i].newLayout = image.get_layout(VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);")
xsg_patch(${_granite}/command_buffer.cpp "b.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
	b.newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;"
  "b.oldLayout = image.get_layout(VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
	b.newLayout = image.get_layout(VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);")
# Swapchain compression control needs the swapchain extension, which a run without a window (tests) does not enable.
xsg_patch(${_granite}/context.cpp "if (has_extension(VK_EXT_IMAGE_COMPRESSION_CONTROL_SWAPCHAIN_EXTENSION_NAME))"
  "if (requires_swapchain && has_extension(VK_EXT_IMAGE_COMPRESSION_CONTROL_SWAPCHAIN_EXTENSION_NAME))")
# Every lost device (a failed submit, fence or present) comes here: xsg-gpu ends with XSG_GPU_LOST, and the game starts another (lost.cpp).
xsg_patch(${_granite}/breadcrumbs.cpp "void BreadcrumbsTracker::notify_device_hung()
{
"
  "extern \"C\" { volatile int xsg_vulkan_lost; }
void BreadcrumbsTracker::notify_device_hung()
{
	xsg_vulkan_lost = 1;
")

# A flush's vertices are written into buffers with room for the largest one there may be (64K primitives, 10 MB), so
# an 8 MB buffer was full after a flush or two and the next one begun, in host memory and again on the GPU.
xsg_patch(${parallel_gs_SOURCE_DIR}/gs/gs_renderer.hpp "MaxPrimitivesPerFlush = 64 * 1024" "MaxPrimitivesPerFlush = 16 * 1024")
xsg_patch(${_pgs_r} "		scratch.gpu_buffer = device->create_buffer(info);
		scratch.offset = 0;" "		info.size = std::max<VkDeviceSize>(size, DefaultScratchBufferSize / 4);
		scratch.gpu_buffer = device->create_buffer(info);
		scratch.offset = 0;")

# ... and of those only the formats the game draws in (8 instead of 128 more; five are ever used): any other is compiled
# when it is met.
xsg_patch(${_pgs_r} "							cmd->set_specialization_constant(0, rates.sample_x);
" "							// xsg: what the game draws with
							if (format.color_psm != PSMCT32 || (format.depth_psm != PSMZ24 && format.depth_psm != UINT32_MAX) ||
							    feedback.feedback_psm > PSMCT24 ||
							    (flags == (VARIANT_FLAG_FEEDBACK_BIT | VARIANT_FLAG_HAS_AA1_BIT) &&
							     (feedback.feedback_psm != PSMCT32 || format.depth_psm != PSMZ24)))
								continue;
							cmd->set_specialization_constant(0, rates.sample_x);
")

# A texture upload was collected in a vector and copied from there into the buffer the GPU reads.  It nearly always
# comes in one piece (gpu_client.cpp keeps it whole): straight from the message.
xsg_patch(${parallel_gs_SOURCE_DIR}/gs/gs_interface.hpp "		std::vector<uint64_t> host_to_local_payload;
" "		std::vector<uint64_t> host_to_local_payload;
		const uint64_t *whole = nullptr; // xsg: all of it, not in the vector
		size_t received() const { return whole ? required_qwords : host_to_local_payload.size(); }
		const uint64_t *source() const { return whole ? whole : host_to_local_payload.data(); }
")
xsg_patch(${_pgs_if} "transfer_state.host_to_local_payload.size()" "transfer_state.received()")
xsg_patch(${_pgs_if} "transfer_state.host_to_local_payload.data()" "transfer_state.source()")
xsg_patch(${_pgs_if} "		transfer_state.host_to_local_payload.insert(transfer_state.host_to_local_payload.end(),"
  "		if (transfer_state.host_to_local_payload.empty() && count >= transfer_state.required_qwords)
		{
			transfer_state.whole = payload;
			flush_pending_transfer(false);
			transfer_state.whole = nullptr;
			return;
		}
		transfer_state.host_to_local_payload.insert(transfer_state.host_to_local_payload.end(),")

# A thread per GS did nothing but wait for the GPU, so that others could ask how far it is without asking the driver;
# NVIDIA's waits by spinning, 8 % of a core.  Asked once a submit instead, and by whoever has to wait.
xsg_patch(${_pgs_r} "			std::lock_guard<std::mutex> holder{timeline_lock};
			last_submitted_timeline = value;
			timeline_cond.notify_all();
" "			timeline_value.store(query_timeline(*timeline), std::memory_order_release);
")
xsg_patch(${_pgs_r} "	std::unique_lock<std::mutex> holder{timeline_lock};
	timeline_cond.wait(holder, [this, value]() {
		return timeline_value.load(std::memory_order_relaxed) >= value;
	});
" "	if (timeline_value.load(std::memory_order_relaxed) < value)
	{
		timeline->wait_timeline(value);
		timeline_value.store(value, std::memory_order_release);
	}
")

# Every batch of the game's is a short triangle strip, and the GS asked the whole list of questions about each triangle of it
# (a tenth of the thread that feeds it).
xsg_patch(${parallel_gs_SOURCE_DIR}/gs/gs_interface.hpp "	void drawing_kick_invalid(bool);
" "	void drawing_kick_invalid(bool);
	uint32_t packed_strip_fast(const uint8_t *words, uint32_t num_vertices); // xsg: pgs_strip.inl
")
xsg_patch(${_pgs_if} "	for (uint32_t i = 0; i < num_vertices; i++, words += 48)
	{
		packed_ST(words + 0);
		packed_RGBAQ(words + 16);
		packed_XYZ<false, FOG, PRIM>(words + 32);
" "	for (uint32_t i = 0; i < num_vertices; i++, words += 48)
	{
		if (FOG && PRIM == PRIMType::TriangleStrip && state_tracker.dirty_flags == 0)
		{
			const uint32_t n = packed_strip_fast(words, num_vertices - i);
			i += n;
			words += 48 * n;
			if (i == num_vertices)
				break;
		}
		packed_ST(words + 0);
		packed_RGBAQ(words + 16);
		packed_XYZ<false, FOG, PRIM>(words + 32);
")
xsg_patch(${_pgs_if} "void GSInterface::drawing_kick_invalid(bool)
" "// xsg
}
#include \"${CMAKE_CURRENT_SOURCE_DIR}/pgs_strip.inl\"
namespace ParallelGS
{
void GSInterface::drawing_kick_invalid(bool)
")

# A flush with nothing to submit told the GPU twice that nothing had been submitted; one with something, a second time for
# the descriptors alone, and the vertices went by a queue of their own that the rest then waited for.  The GS flushes
# several times a frame, and each submission is a trip into the kernel: 30 a vsync were half of what the driver cost.
xsg_patch(${parallel_gs_SOURCE_DIR}/gs/gs_renderer.hpp "	uint64_t next_descriptor_timeline_signal = 1;
" "	uint64_t next_descriptor_timeline_signal = 1;
	// xsg: which submission has each, and the last the GPU is done with
	std::queue<std::pair<uint64_t, uint64_t>> descriptor_signals;
	uint64_t descriptors_done = 0;
	uint64_t descriptor_progress()
	{
		while (!descriptor_signals.empty() && descriptor_signals.front().second <= timeline_value.load(std::memory_order_acquire))
		{
			descriptors_done = descriptor_signals.front().first;
			descriptor_signals.pop();
		}
		return descriptors_done;
	}
	uint64_t last_signalled = 0;
")
xsg_patch(${_pgs_r} "	uint64_t progress = query_timeline(*descriptor_timeline);
" "	uint64_t progress = descriptor_progress();
")
xsg_patch(${_pgs_r} "		binary = device->request_timeline_semaphore_as_binary(*descriptor_timeline, next_descriptor_timeline_signal++);
		device->submit_empty(Vulkan::CommandBuffer::Type::Generic, nullptr, binary.get());
" "		last_signalled = value;
		descriptor_signals.push({ next_descriptor_timeline_signal++, value });
		descriptor_progress();
")
xsg_patch(${_pgs_r} "	if (!qword_clears.empty())
		flush_qword_clears();

	if (async_transfer_cmd)
	{
		Vulkan::Semaphore sem;
		async_transfer_cmd->end_region();
		device->submit(async_transfer_cmd, nullptr, 1, &sem);
		device->add_wait_semaphore(Vulkan::CommandBuffer::Type::Generic, std::move(sem),
		                           VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, true);
	}
" "	if (!qword_clears.empty())
		flush_qword_clears();

	// (who waits for this one after all has it signalled then: wait_timeline)
	if (!async_transfer_cmd && !clear_cmd && !triangle_setup_cmd && !heuristic_cmd && !binning_cmd && !direct_cmd)
		return;

	if (async_transfer_cmd)
	{
		async_transfer_cmd->barrier(VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_TRANSFER_WRITE_BIT,
		                            VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
		                            VK_ACCESS_2_SHADER_STORAGE_READ_BIT);
		async_transfer_cmd->end_region();
		device->submit(async_transfer_cmd);
	}
")
xsg_patch(${_pgs_r} "ensure_command_buffer(async_transfer_cmd, Vulkan::CommandBuffer::Type::AsyncTransfer)"
  "ensure_command_buffer(async_transfer_cmd, Vulkan::CommandBuffer::Type::Generic)")
xsg_patch(${_pgs_r} "void GSRenderer::wait_timeline(uint64_t value)
{
" "void GSRenderer::wait_timeline(uint64_t value)
{
	if (device && value > last_signalled && timeline_value.load(std::memory_order_relaxed) < value)
	{
		auto binary = device->request_timeline_semaphore_as_binary(*timeline, value);
		device->submit_empty(Vulkan::CommandBuffer::Type::Generic, nullptr, binary.get());
		last_signalled = value;
	}
")
# (4096 primitives: five times a vsync in battle)
xsg_patch(${_pgs_r} "MinimumPrimitivesForFlush = 4096" "MinimumPrimitivesForFlush = 12 * 1024")
# The pipelines it builds at start were not the ones it draws this game with, which each took 15 to 100 ms at first use:
# the game leaves BITBLTBUF.SPSM at 0 in its uploads, the textures' have a fourth constant by now, and some programs were
# not among them.  (What 17 recorded scenes needed.)  Of the textures', only those for the whole of memory: the
# others are for pages in a scratch buffer.
xsg_patch(${_pgs_r} "			cmd->set_specialization_constant(1, format.psm);
			cmd->set_specialization_constant(2, format.psm);
" "			cmd->set_specialization_constant(1, 0);
			cmd->set_specialization_constant(2, format.psm);
")
xsg_patch(${_pgs_r} "		cmd->set_specialization_constant_mask(0x7);

		static const struct { uint32_t psm; uint32_t cpsm; } formats[] = {
" "		cmd->set_specialization_constant_mask(0xf);

		static const struct { uint32_t psm; uint32_t cpsm; } formats[] = {
")
xsg_patch(${_pgs_r} "				for (auto *prog : shaders.upload)
				{
					cmd->set_program(prog);
					cmd->extract_pipeline_state(deferred);
					tasks.push_back(deferred);
				}
" "				for (uint32_t indirect = 0; indirect < 2 && mask == vram_size - 1; indirect++)
				{
					cmd->set_specialization_constant(3, indirect);
					cmd->set_program(shaders.upload[0]);
					cmd->extract_pipeline_state(deferred);
					tasks.push_back(deferred);
				}
")
xsg_patch(${_pgs_r} "	size_t num_tasks = tasks.size();
" "	{
		Vulkan::DeferredPipelineCompile deferred = {};
		auto cmd = device->request_command_buffer();
		const auto add = [&](Vulkan::Program *program, uint32_t mask, std::initializer_list<uint32_t> constants) {
			uint32_t index = 0;
			cmd->set_program(program);
			cmd->set_specialization_constant_mask(mask);
			for (uint32_t c : constants)
				cmd->set_specialization_constant(index++, c);
			cmd->extract_pipeline_state(deferred);
			tasks.push_back(deferred);
		};
		for (uint32_t prepare_only = 0; prepare_only < 2; prepare_only++)
			add(shaders.vram_copy, 0x7f, { 64, PSMCT32, PSMCT32, vram_size - 1, LOCAL_TO_LOCAL,
			                               uint32_t(can_potentially_super_sample()), prepare_only });
		add(shaders.triangle_setup, 0xf, { 0, 0, 0, 0 });
		add(shaders.clut_write, 0x1, { vram_size - 1 });
		add(shaders.qword_clear, 0, {});
		add(shaders.extwrite, 0x3, { vram_size - 1, uint32_t(can_potentially_super_sample()) });
		add(shaders.sampler_feedback, 0, {});
		device->submit_discard(cmd);
	}

	size_t num_tasks = tasks.size();
")
# They are shared out to threads, and what the division left over (up to one per thread, less one) was left out.
xsg_patch(${_pgs_r} "	size_t tasks_per_thread = num_tasks / target_threads;
" "	size_t tasks_per_thread = (num_tasks + target_threads - 1) / target_threads;
")
xsg_patch(${_pgs_r} "			tasks.data() + thread_index * tasks_per_thread,
" "			tasks.data() + std::min<size_t>(thread_index * tasks_per_thread, tasks.size()),
")

# A present can take as long as a refresh of the display (a compositor that throttles windows, FIFO on a slow display), and
# the thread that waited in it is the one that reads the game's ring: the game waited too (#3, #4).  vkQueuePresentKHR is
# called on a thread of its own, on a second queue of the graphics family, which needs nobody's lock.  Until it is back
# begin_frame says there is no image, and the renderer shows the frame a vsync later.  With one queue (AMD on Linux) as before.
xsg_patch(${_granite}/context.hpp "	VkQueue queues[QUEUE_INDEX_COUNT] = {};
	uint32_t family_indices[QUEUE_INDEX_COUNT];
" "	VkQueue queues[QUEUE_INDEX_COUNT] = {};
	VkQueue xsg_present = VK_NULL_HANDLE; // xsg: for presents alone, of the graphics family
	uint32_t family_indices[QUEUE_INDEX_COUNT];
")
xsg_patch(${_granite}/context.cpp "#include \"context.hpp\"
#include \"limits.hpp\"
" "#include \"context.hpp\"
#include \"limits.hpp\"
extern int xsg_wsi_async_present; // xsg: wsi.cpp
")
xsg_patch(${_granite}/context.cpp "	VkDeviceCreateInfo device_info = { VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO };

	Util::SmallVector<VkDeviceQueueCreateInfo> queue_infos;
" "	uint32_t xsg_present_index = UINT32_MAX;
	const uint32_t xsg_family = queue_info.family_indices[QUEUE_INDEX_GRAPHICS];
	if (xsg_wsi_async_present && surface != VK_NULL_HANDLE && !inherit_info &&
	    queue_props[xsg_family].queueFamilyProperties.queueCount)
	{
		xsg_present_index = queue_offsets[xsg_family]++;
		queue_priorities[xsg_family].push_back(0.5f);
	}

	VkDeviceCreateInfo device_info = { VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO };

	Util::SmallVector<VkDeviceQueueCreateInfo> queue_infos;
")
xsg_patch(${_granite}/context.cpp "#ifdef VULKAN_DEBUG
	static const char *family_names[QUEUE_INDEX_COUNT] =" "	if (xsg_present_index != UINT32_MAX)
		device_table.vkGetDeviceQueue(device, xsg_family, xsg_present_index, &queue_info.xsg_present);

#ifdef VULKAN_DEBUG
	static const char *family_names[QUEUE_INDEX_COUNT] =")
xsg_patch(${_granite}/wsi.hpp "	void tear_down_swapchain();
	void drain_swapchain(bool in_tear_down);
" "	// xsg: the present on its own thread
	struct XsgPresenter;
	XsgPresenter *xsg_presenter = nullptr;
	Semaphore xsg_release;
	bool xsg_present_async();
	bool xsg_present_now();
	bool xsg_present_rest();
	bool xsg_presented();
	void xsg_present_wait();

	void tear_down_swapchain();
	void drain_swapchain(bool in_tear_down);
")
xsg_patch(${_wsi_cpp} "namespace Vulkan
{
WSI::WSI()
{
" "#include <condition_variable>
#include <mutex>
#include <thread>
#include <atomic>
#include \"thread_name.hpp\"
int xsg_wsi_async_present;
std::atomic<bool> xsg_wsi_present_failed; // the picture given to the thread last did not reach the window
namespace Vulkan
{
struct WSI::XsgPresenter
{
	std::thread thread;
	std::mutex lock;
	std::condition_variable cond;
	bool busy = false, rest = false, quit = false;

	void run(WSI &wsi)
	{
		Util::set_current_thread_name(\"present\");
		std::unique_lock<std::mutex> holder{lock};
		for (;;)
		{
			cond.wait(holder, [&]() { return busy || quit; });
			if (quit)
				return;
			holder.unlock();
			if (!wsi.xsg_present_now())
				xsg_wsi_present_failed = true;
			holder.lock();
			busy = false;
			cond.notify_all();
		}
	}
};

bool WSI::xsg_present_async()
{
	if (!xsg_wsi_async_present || context->get_queue_info().xsg_present == VK_NULL_HANDLE)
		return false;
	if (!xsg_presenter)
	{
		xsg_presenter = new XsgPresenter;
		xsg_presenter->thread = std::thread([this]() { xsg_presenter->run(*this); });
	}
	std::lock_guard<std::mutex> holder{xsg_presenter->lock};
	xsg_presenter->busy = xsg_presenter->rest = true;
	xsg_presenter->cond.notify_all();
	return true;
}

void WSI::xsg_present_wait()
{
	if (!xsg_presenter)
		return;
	std::unique_lock<std::mutex> holder{xsg_presenter->lock};
	xsg_presenter->cond.wait(holder, [&]() { return !xsg_presenter->busy; });
}

// The last present is done, and what follows it, on this thread.
bool WSI::xsg_presented()
{
	if (!xsg_presenter)
		return true;
	{
		std::lock_guard<std::mutex> holder{xsg_presenter->lock};
		if (xsg_presenter->busy)
			return false;
	}
	if (xsg_presenter->rest)
	{
		xsg_presenter->rest = false;
		xsg_present_rest();
	}
	return true;
}

WSI::WSI()
{
")
xsg_patch(${_wsi_cpp} "	device->next_frame_context();
	external_release.reset();
" "	device->next_frame_context();
	external_release.reset();
	if (!xsg_presented())
		return false;
")
xsg_patch(${_wsi_cpp} "			return end_frame_dxgi();
#endif

		auto release = device->consume_release_semaphore();
" "			return end_frame_dxgi();
#endif

		xsg_release = device->consume_release_semaphore();
		return xsg_present_async() || (xsg_present_now() && xsg_present_rest());
	}

	nonblock_delete_swapchain_resources();
	return true;
}

bool WSI::xsg_present_now()
{
	{
		auto release = std::move(xsg_release);
")
xsg_patch(${_wsi_cpp} "		device->external_queue_lock();
		emit_marker_pre_present();
" "		const VkQueue xsg_queue = context->get_queue_info().xsg_present;
		if (!xsg_queue)
			device->external_queue_lock();
		emit_marker_pre_present();
")
xsg_patch(${_wsi_cpp} "		VkResult overall = table->vkQueuePresentKHR(device->get_current_present_queue(), &info);
#endif
		emit_marker_post_present();
		device->external_queue_unlock();
" "		VkResult overall = table->vkQueuePresentKHR(xsg_queue ? xsg_queue : device->get_current_present_queue(), &info);
#endif
		emit_marker_post_present();
		if (!xsg_queue)
			device->external_queue_unlock();
")
xsg_patch(${_wsi_cpp} "			release.reset();
			tear_down_swapchain();
			return false;
" "			release.reset();
			if (xsg_presenter)
			{
				swapchain_is_suboptimal = true; // begin_frame makes another
				return false;
			}
			tear_down_swapchain();
			return false;
")
xsg_patch(${_wsi_cpp} "		// Re-init swapchain.
		if (present_mode != current_present_mode ||
" "	}
	return true;
}

bool WSI::xsg_present_rest()
{
	{
		// Re-init swapchain.
		if (present_mode != current_present_mode ||
")
xsg_patch(${_wsi_cpp} "void WSI::drain_swapchain(bool in_tear_down)
{
" "void WSI::drain_swapchain(bool in_tear_down)
{
	xsg_present_wait();
")
xsg_patch(${_wsi_cpp} "void WSI::set_present_mode(PresentMode mode)
{
" "void WSI::set_present_mode(PresentMode mode)
{
	xsg_present_wait();
")
xsg_patch(${_wsi_cpp} "void WSI::teardown()
{
" "void WSI::teardown()
{
	xsg_present_wait();
	if (xsg_presenter)
	{
		{
			std::lock_guard<std::mutex> holder{xsg_presenter->lock};
			xsg_presenter->quit = true;
			xsg_presenter->cond.notify_all();
		}
		xsg_presenter->thread.join();
		delete xsg_presenter;
		xsg_presenter = nullptr;
	}
")

# [display] frame_rate: a thread beside the one that owns the device's frames presents pictures of its own, several between two of
# those frames.  begin_frame and end_frame go on to the device's next frame, for which nobody may be recording, and both GSes
# nearly always are.  These two do not; what needs a new swapchain is left to begin_frame, on the other thread.
xsg_patch(${_granite}/wsi.hpp "	bool end_frame();

	// Signals that the next present is merely a dupe (or generated) of a previous one,
" "	bool end_frame();
	// xsg: 0: there is an image, 1: not within `timeout` ns, 2: the swapchain has to be made again (begin_frame)
	int xsg_begin(uint64_t timeout);
	// The image, whose commands the device has been given, to the window.
	bool xsg_end();

	// Signals that the next present is merely a dupe (or generated) of a previous one,
")
xsg_patch(${_wsi_cpp} "bool WSI::has_backbuffer_format_delta() const
{
" "}
void xsg_wsi_nap(); // half a millisecond (xsg-gpu)
namespace Vulkan
{
int WSI::xsg_begin(uint64_t timeout)
{
	if (xsg_presenter)
	{
		std::unique_lock<std::mutex> holder{xsg_presenter->lock};
		if (!xsg_presenter->cond.wait_for(holder, std::chrono::nanoseconds(timeout), [&]() { return !xsg_presenter->busy; }))
			return 1;
	}
	if (swapchain == VK_NULL_HANDLE || platform->should_resize() || swapchain_is_suboptimal || present_mode != current_present_mode)
		return 2;
	if (has_acquired_swapchain_index)
		return 0;
	nonblock_delete_swapchain_resources();
	auto acquire = device->request_semaphore(VK_SEMAPHORE_TYPE_BINARY);
	// (asked again and again: a driver may wait for an image wide awake, a whole processor for a GPU that is behind)
	VkResult result;
	for (const auto until = std::chrono::steady_clock::now() + std::chrono::nanoseconds(timeout);;)
	{
		result = table->vkAcquireNextImageKHR(context->get_device(), swapchain, 0, acquire->get_semaphore(), VK_NULL_HANDLE, &swapchain_index);
		if (result != VK_TIMEOUT && result != VK_NOT_READY)
			break;
		if (std::chrono::steady_clock::now() >= until)
			return 1;
		xsg_wsi_nap();
	}
	if (result < 0)
	{
		swapchain_is_suboptimal = true;
		return 2;
	}
	swapchain_is_suboptimal = result == VK_SUBOPTIMAL_KHR;
	has_acquired_swapchain_index = true;
	acquire->signal_external();
	acquire->set_signal_is_foreign_queue();
	wait_swapchain_latency();
	platform->event_swapchain_index(device.get(), swapchain_index);
	device->set_acquire_semaphore(swapchain_index, acquire);
	if (device->get_device_features().present_id_features.presentId || device->get_device_features().present_id2_features.presentId2)
		device->set_present_id(swapchain, next_present_id);
	return 0;
}

bool WSI::xsg_end()
{
	if (!device->swapchain_touched())
		return false;
	has_acquired_swapchain_index = false;
	xsg_release = device->consume_release_semaphore();
	return xsg_present_async() || xsg_present_now();
}

bool WSI::has_backbuffer_format_delta() const
{
")

# A character with a specular pass changes blending and write masks with every batch, 6,000 to 8,000 times a frame in ev1020,
# and binding another pipeline each time was half of the renderer's time there.  A pipeline can leave them to the command
# buffer (VK_EXT_extended_dynamic_state3); the engine sets them (engine/eg_fixed.h).
xsg_patch(${_granite}/context.hpp "	VkPhysicalDeviceAntiLagFeaturesAMD anti_lag_features = {};
" "	VkPhysicalDeviceAntiLagFeaturesAMD anti_lag_features = {};
	VkPhysicalDeviceExtendedDynamicState3FeaturesEXT xsg_dynamic3_features = {};
")
xsg_patch(${_granite}/context.cpp "	if (has_extension(VK_EXT_MEMORY_BUDGET_EXTENSION_NAME))
	{
" "	if (ext.device_api_core_version >= VK_API_VERSION_1_3 && has_extension(VK_EXT_EXTENDED_DYNAMIC_STATE_3_EXTENSION_NAME))
	{
		enabled_extensions.push_back(VK_EXT_EXTENDED_DYNAMIC_STATE_3_EXTENSION_NAME);
		ADD_CHAIN(ext.xsg_dynamic3_features, EXTENDED_DYNAMIC_STATE_3_FEATURES_EXT);
	}

	if (has_extension(VK_EXT_MEMORY_BUDGET_EXTENSION_NAME))
	{
")
xsg_patch(${_granite}/command_buffer.hpp "		uint32_t robustness : 1;
		uint32_t padding : 7;
" "		uint32_t robustness : 1;
		uint32_t xsg_dynamic : 1;
		uint32_t padding : 6;
")
xsg_patch(${_granite}/command_buffer.hpp "	inline void set_color_write_mask(uint32_t write_mask)
	{
" "	// xsg: blending, depth test and write masks are set in the command buffer, by the caller
	inline void set_xsg_dynamic(bool xsg_dynamic)
	{
		SET_STATIC_STATE(xsg_dynamic);
	}

	inline void set_color_write_mask(uint32_t write_mask)
	{
")
xsg_patch(${_granite}/command_buffer.cpp "	VkDynamicState states[7] = {
" "	VkDynamicState states[13] = {
")
xsg_patch(${_granite}/command_buffer.cpp "	// Blend state
	VkPipelineColorBlendAttachmentState blend_attachments[VULKAN_NUM_ATTACHMENTS];
" "	if (compile.static_state.state.xsg_dynamic)
		for (auto state : { VK_DYNAMIC_STATE_DEPTH_TEST_ENABLE, VK_DYNAMIC_STATE_DEPTH_WRITE_ENABLE,
		                    VK_DYNAMIC_STATE_DEPTH_COMPARE_OP, VK_DYNAMIC_STATE_COLOR_BLEND_ENABLE_EXT,
		                    VK_DYNAMIC_STATE_COLOR_BLEND_EQUATION_EXT, VK_DYNAMIC_STATE_COLOR_WRITE_MASK_EXT })
			states[dyn.dynamicStateCount++] = state;

	// Blend state
	VkPipelineColorBlendAttachmentState blend_attachments[VULKAN_NUM_ATTACHMENTS];
")

# A prim whose blend factor is not the alpha it writes (ALPHA.C = FIX, or FBA) is one draw with the factor as a second output
# (engine/eg_prim.cpp Blends) instead of two, its alpha first: half the work of the opening film's soft focus (eleven layers).
xsg_patch(${_granite}/context.cpp "		if (pdf2.features.independentBlend)
			enabled_features.independentBlend = VK_TRUE;
" "		if (pdf2.features.independentBlend)
			enabled_features.independentBlend = VK_TRUE;
		if (pdf2.features.dualSrcBlend)
			enabled_features.dualSrcBlend = VK_TRUE;
")

if(APPLE)
  # macOS has no clock_nanosleep: relative sleeps up to the time.
  xsg_patch(${parallel_gs_SOURCE_DIR}/Granite/util/timer.cpp "	while ((ret = clock_nanosleep(timebase, TIMER_ABSTIME, &ts, nullptr)) == EINTR) {}
" "	(void)ret;
	(void)ts;
	for (int64_t left; (left = timepoint - get_current_time_nsecs()) > 0;)
	{
		const struct timespec d = { time_t(left / 1000000000ll), long(left % 1000000000ll) };
		nanosleep(&d, nullptr);
	}
")
endif()

# The pipelines a draw or dispatch has to make itself, as they are met, for [debug] pipelines_seen (engine/eg_warm.cpp).
xsg_patch(${_granite}/command_buffer.hpp "	uint32_t subgroup_size_tag;
};
" "	uint32_t subgroup_size_tag;
};

// xsg: told of each pipeline a draw or dispatch had to make; attachments: the render pass's (none for a dispatch)
extern void (*xsg_pipeline_made)(const DeferredPipelineCompile &compile, const ImageView *const *attachments);
")
xsg_patch(${_granite}/command_buffer.cpp "	if (current_pipeline.pipeline == VK_NULL_HANDLE)
		current_pipeline = build_graphics_pipeline(device, pipeline_state, mode);
	return current_pipeline.pipeline != VK_NULL_HANDLE;
" "	if (current_pipeline.pipeline == VK_NULL_HANDLE)
	{
		current_pipeline = build_graphics_pipeline(device, pipeline_state, mode);
		if (xsg_pipeline_made && current_pipeline.pipeline != VK_NULL_HANDLE)
			xsg_pipeline_made(pipeline_state, framebuffer_attachments);
	}
	return current_pipeline.pipeline != VK_NULL_HANDLE;
")
xsg_patch(${_granite}/command_buffer.cpp "			synchronous ? CompileMode::Sync : CompileMode::FailOnCompileRequired);
	}
" "			synchronous ? CompileMode::Sync : CompileMode::FailOnCompileRequired);
		if (xsg_pipeline_made && current_pipeline.pipeline != VK_NULL_HANDLE)
			xsg_pipeline_made(pipeline_state, nullptr);
	}
")
xsg_patch(${_granite}/command_buffer.cpp "bool CommandBuffer::flush_graphics_pipeline(bool synchronous)
" "void (*xsg_pipeline_made)(const DeferredPipelineCompile &, const ImageView *const *);

bool CommandBuffer::flush_graphics_pipeline(bool synchronous)
")

# A card that has descriptor buffers, but not as Granite wants them (Intel's on Windows, 101.8991): Granite takes the
# descriptor sets of old for its command buffers then, but its pipeline layouts still leave out their update templates,
# and every image view still writes its descriptors into the heap that was never made, because those two look at the
# feature and not at whether Granite uses it.  The renderer died at its first draw (a null template in the driver) or
# with its heap overwritten.  Off when unused, so that every part of Granite goes by the same answer.
xsg_patch(${_granite}/context.cpp "				ext.descriptor_buffer_properties.combinedImageSamplerDescriptorSingleArray;
	}
" "				ext.descriptor_buffer_properties.combinedImageSamplerDescriptorSingleArray;
		if (!ext.supports_descriptor_buffer)
			ext.descriptor_buffer_features.descriptorBuffer = VK_FALSE;
	}
")

# Reading the pipeline cache out (xsg_gpu.cpp PipelineCacheSave, every 10 s while it grows) while another thread compiles
# a pipeline into it: Vulkan allows it, but Intel's driver on Windows (101.8991) crashed in vkGetPipelineCacheData then,
# twice in a run with the PS2 graphics chip, whose paraLLEl-GS compiles on threads of its own.  Compiles hold this lock
# together; the read takes it alone and only when it is free at once (else it gives nothing, and the save's own thread
# tries again), so no compile waits for a save.
xsg_patch(${_granite}/pipeline_cache.hpp "#include <utility>
" "#include <utility>
#include <shared_mutex>
")
xsg_patch(${_granite}/pipeline_cache.hpp "	VkResult create_pipeline(void *info, VkPipelineCache cache, VkPipeline *pipe);
" "	VkResult create_pipeline(void *info, VkPipelineCache cache, VkPipeline *pipe);
	std::shared_timed_mutex legacy_cache_lock;   // (xsg: port/gpu/CMakeLists.txt)
")
xsg_patch(${_granite}/pipeline_cache.cpp "	if (!device.get_device_features().pipeline_binary_features.pipelineBinaries)
	{
		if (compute_info)" "	if (!device.get_device_features().pipeline_binary_features.pipelineBinaries)
	{
		std::shared_lock<std::shared_timed_mutex> hold(legacy_cache_lock);
		if (compute_info)")
xsg_patch(${_granite}/device.cpp "		return pipeline_binary_cache.get_serialized_size();
" "		return pipeline_binary_cache.get_serialized_size();
	std::unique_lock<std::shared_timed_mutex> hold(pipeline_binary_cache.legacy_cache_lock, std::try_to_lock);
	if (!hold.owns_lock())
		return 0;
")
xsg_patch(${_granite}/device.cpp "		return pipeline_binary_cache.serialize(data, size);
" "		return pipeline_binary_cache.serialize(data, size);
	std::unique_lock<std::shared_timed_mutex> hold(pipeline_binary_cache.legacy_cache_lock, std::try_to_lock);
	if (!hold.owns_lock())
		return false;
")

# Standalone mode (what upstream's PCSX2 integration uses): prebuilt shaders, no
# runtime shader compiler, no Granite application framework, GRANITE_PLATFORM=null.
# Window system integration is done here with SDL3.
set(PARALLEL_GS_STANDALONE ON CACHE BOOL "" FORCE)
add_subdirectory(${parallel_gs_SOURCE_DIR} ${parallel_gs_BINARY_DIR} EXCLUDE_FROM_ALL SYSTEM)
# 64-bit ARM (the Mac): the SSE fast paths through arm64/xsg_sse_neon.h, which stands in for the x86 headers.
if(CMAKE_SYSTEM_PROCESSOR MATCHES "^(arm64|aarch64|ARM64)$")
  set(XSG_SSE41 -I${CMAKE_CURRENT_SOURCE_DIR}/arm64)
else()
  set(XSG_SSE41 -msse4.1)
endif()
set_property(SOURCE ${_pgs_if} TARGET_DIRECTORY parallel-gs APPEND PROPERTY COMPILE_OPTIONS ${XSG_SSE41})

if(WIN32)
  # Windows (port/docs/WINDOWS.md): SDL3 from the official MinGW devel release, pinned,
  # unpacked under .work/tools (SDL3-devel-3.4.20-mingw.tar.gz,
  # sha256 d2d3bf3fb97a90b22e908a306d7362631ef1bab229d988fe6669595dc29cd9ed).
  set(XSG_SDL3_VERSION 3.4.20)
  set(XSG_SDL3_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../../.work/tools/SDL3-${XSG_SDL3_VERSION}/x86_64-w64-mingw32"
      CACHE PATH "SDL3 MinGW devel tree (include/, lib/, bin/SDL3.dll)")
  if(EXISTS ${XSG_SDL3_DIR}/include/SDL3/SDL.h)
    add_library(xsg_sdl3 SHARED IMPORTED)
    set_target_properties(xsg_sdl3 PROPERTIES
      IMPORTED_LOCATION ${XSG_SDL3_DIR}/bin/SDL3.dll
      IMPORTED_IMPLIB ${XSG_SDL3_DIR}/lib/libSDL3.dll.a
      INTERFACE_INCLUDE_DIRECTORIES ${XSG_SDL3_DIR}/include)
    add_library(PkgConfig::SDL3 ALIAS xsg_sdl3)
    set(SDL3_FOUND TRUE)
  endif()
elseif(APPLE)
  # macOS (port/docs/MACOS.md): SDL3.framework from the official release's SDL3-3.4.20.dmg (SDL3.xcframework,
  # sha256 36b7e4cefcf7d55d227b3df5e686f8f33ab34193173a976445d1b57c80009e44), copied next to xsg-gpu.
  set(XSG_SDL3_VERSION 3.4.20)
  set(XSG_SDL3_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../../.work/tools/SDL3-${XSG_SDL3_VERSION}/SDL3.xcframework/macos-arm64_x86_64"
      CACHE PATH "the folder with SDL3.framework")
  if(EXISTS ${XSG_SDL3_DIR}/SDL3.framework/Headers/SDL.h)
    add_library(xsg_sdl3 SHARED IMPORTED)
    set_target_properties(xsg_sdl3 PROPERTIES
      IMPORTED_LOCATION ${XSG_SDL3_DIR}/SDL3.framework/SDL3
      FRAMEWORK TRUE
      INTERFACE_COMPILE_OPTIONS "-F${XSG_SDL3_DIR}")
    add_library(PkgConfig::SDL3 ALIAS xsg_sdl3)
    set(SDL3_FOUND TRUE)
  endif()
else()
  find_package(PkgConfig REQUIRED)
  pkg_check_modules(SDL3 IMPORTED_TARGET sdl3)
endif()

# The software GS's local-memory swizzle (vendored, MIT) decodes VRAM for the stream.
set(XSG_GS_DIR ${CMAKE_CURRENT_SOURCE_DIR}/../third_party/ps2-port-engine-gs)
# Shaders -> SPIR-V word lists included by the sources: the CRT filter's here, then the renderers'.
find_program(XSG_GLSLC glslc REQUIRED)
set(XSG_EMBED_INC)
function(xsg_shader out src)
  set(out ${CMAKE_CURRENT_BINARY_DIR}/${out}.inc)
  add_custom_command(OUTPUT ${out}
    COMMAND ${XSG_GLSLC} -O --target-env=vulkan1.1 -mfmt=num ${ARGN} -o ${out} ${CMAKE_CURRENT_SOURCE_DIR}/${src}
    DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/${src} VERBATIM)
  set(XSG_EMBED_INC ${XSG_EMBED_INC} ${out} PARENT_SCOPE)
endfunction()
function(xsg_shader_variant out src stage)
  set(out ${CMAKE_CURRENT_BINARY_DIR}/${out}.inc)
  add_custom_command(OUTPUT ${out}
    COMMAND ${XSG_GLSLC} -O --target-env=vulkan1.1 -mfmt=num ${ARGN} -fshader-stage=${stage} -o ${out} ${CMAKE_CURRENT_SOURCE_DIR}/${src}
    DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/${src} VERBATIM)
  set(XSG_EMBED_INC ${XSG_EMBED_INC} ${out} PARENT_SCOPE)
endfunction()
xsg_shader(crt.vert crt.vert)
xsg_shader(crt.frag crt.frag)
# The new renderer (engine/).
xsg_shader_variant(eg_part.vert engine/eg_part.vert vert)
xsg_shader_variant(eg_part.frag engine/eg_part.frag frag)
xsg_shader_variant(eg_solid.frag engine/eg_part.frag frag -DSOLID)
xsg_shader_variant(eg_sky.vert engine/eg_part.vert vert -DSKY)
xsg_shader_variant(eg_sky.frag engine/eg_part.frag frag -DSKY)
xsg_shader_variant(eg_side.vert engine/eg_part.vert vert -DSIDE)
xsg_shader_variant(eg_side.frag engine/eg_side.frag frag)
xsg_shader_variant(eg_mapped.vert engine/eg_part.vert vert -DMAPS)
xsg_shader_variant(eg_mapped.frag engine/eg_part.frag frag -DMAPS)
xsg_shader_variant(eg_side_mapped.frag engine/eg_side.frag frag -DMAPS)
xsg_shader_variant(eg_kind.vert engine/eg_part.vert vert -DMAPS -DKIND)
xsg_shader_variant(eg_kind.frag engine/eg_part.frag frag -DMAPS -DKIND)
xsg_shader_variant(eg_view.vert engine/eg_part.vert vert -DVIEW)
xsg_shader_variant(eg_depth.frag engine/eg_depth.frag frag)
xsg_shader_variant(eg_book.frag engine/eg_book.frag frag)
xsg_shader_variant(eg_outline.comp engine/eg_outline.comp comp)
xsg_shader_variant(eg_outline_hdr.comp engine/eg_outline.comp comp -DHDR)
xsg_shader_variant(eg_edges.comp engine/eg_edges.comp comp)
xsg_shader_variant(eg_edges.frag engine/eg_edges.frag frag)
add_custom_command(OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/eg_kind.frag.inc DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/engine/eg_kind.glsl APPEND)
foreach(v eg_part.frag eg_solid.frag eg_sky.vert eg_sky.frag eg_side.frag eg_depth.frag eg_book.frag eg_mapped.frag eg_side_mapped.frag eg_kind.frag)
  add_custom_command(OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/${v}.inc DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/engine/eg_texture.glsl ${CMAKE_CURRENT_SOURCE_DIR}/engine/eg_maps.glsl ${CMAKE_CURRENT_SOURCE_DIR}/engine/eg_beside.glsl ${CMAKE_CURRENT_SOURCE_DIR}/engine/eg_surface.glsl ${CMAKE_CURRENT_SOURCE_DIR}/sky.glsl APPEND)
endforeach()
xsg_shader_variant(eg_light.vert engine/eg_light.vert vert)
xsg_shader_variant(eg_layers.frag engine/eg_layers.frag frag)
xsg_shader_variant(eg_shadow.frag engine/eg_shadow.frag frag)
xsg_shader_variant(eg_figure.frag engine/eg_figure.frag frag)
xsg_shader_variant(eg_effect.frag engine/eg_effect.frag frag)
xsg_shader_variant(eg_beam.frag engine/eg_beam.frag frag)
xsg_shader_variant(eg_beam_lay.frag engine/eg_beam_lay.frag frag)
xsg_shader_variant(eg_dust.vert engine/eg_dust.vert vert)
xsg_shader_variant(eg_dust.frag engine/eg_dust.frag frag)
foreach(v eg_beam.frag eg_beam_lay.frag eg_dust.vert eg_dust.frag)
  add_custom_command(OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/${v}.inc DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/engine/eg_beam.glsl APPEND)
endforeach()
foreach(v eg_shadow.frag eg_figure.frag)
  add_custom_command(OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/${v}.inc DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/engine/eg_casters.glsl APPEND)
endforeach()
xsg_shader_variant(eg_ao_prep.comp engine/eg_ao_prep.comp comp)
xsg_shader_variant(eg_ao_trace.comp engine/eg_ao_trace.comp comp -DSLICES=3 -DSTEPS=6)
xsg_shader_variant(eg_ao_trace_small.comp engine/eg_ao_trace.comp comp -DSLICES=2 -DSTEPS=4)
xsg_shader_variant(eg_ao_blur.comp engine/eg_ao_blur.comp comp)
xsg_shader_variant(eg_ao_lay.frag engine/eg_ao_lay.frag frag)
xsg_shader_variant(eg_ao_bounce.frag engine/eg_ao_lay.frag frag -DBOUNCE)
xsg_shader_variant(eg_ao_rim.frag engine/eg_ao_lay.frag frag -DRIM)
xsg_shader_variant(eg_reflect.frag engine/eg_reflect.frag frag)
xsg_shader_variant(eg_haze_mean.comp engine/eg_haze_mean.comp comp)
xsg_shader_variant(eg_haze.frag engine/eg_haze.frag frag)
xsg_shader_variant(eg_detail.frag engine/eg_detail.frag frag)
foreach(v eg_ao_prep.comp eg_ao_trace.comp eg_ao_trace_small.comp eg_ao_blur.comp eg_ao_lay.frag eg_ao_bounce.frag eg_ao_rim.frag eg_reflect.frag eg_haze_mean.comp eg_haze.frag eg_detail.frag)
  add_custom_command(OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/${v}.inc DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/engine/eg_ao.glsl APPEND)
endforeach()
xsg_shader_variant(eg_prim.vert engine/eg_prim.vert vert)
xsg_shader_variant(eg_prim.frag engine/eg_prim.frag frag)
xsg_shader_variant(eg_prim_dual.frag engine/eg_prim.frag frag -DDUAL)
xsg_shader_variant(eg_picture_x.comp engine/eg_picture.comp comp -DALONG_X)
xsg_shader_variant(eg_picture_y.comp engine/eg_picture.comp comp -DALONG_Y)
xsg_shader_variant(eg_picture_smooth.comp engine/eg_picture.comp comp -DSMOOTH)
xsg_shader_variant(eg_picture_sharpen.comp engine/eg_picture.comp comp -DSHARPEN)
xsg_shader_variant(eg_picture_finish.comp engine/eg_picture.comp comp -DFINISH)
xsg_shader_variant(eg_fine_edges.comp engine/eg_fine.comp comp -DEDGES)
xsg_shader_variant(eg_fine_weights.comp engine/eg_fine.comp comp -DWEIGHTS)
xsg_shader_variant(eg_fine_blend.comp engine/eg_fine.comp comp -DBLEND)
xsg_shader_variant(eg_glow_bright.comp engine/eg_glow.comp comp -DBRIGHT)
xsg_shader_variant(eg_glow_down.comp engine/eg_glow.comp comp -DDOWN)
xsg_shader_variant(eg_glow_up.comp engine/eg_glow.comp comp -DUP)
xsg_shader_variant(eg_glow_lay.comp engine/eg_glow.comp comp -DLAY)
xsg_shader_variant(eg_picture_finish_hdr.comp engine/eg_picture.comp comp -DFINISH -DHDR)
xsg_shader_variant(eg_hdr.frag engine/eg_hdr.frag frag)
xsg_shader_variant(eg_photo.comp engine/eg_photo.comp comp)
xsg_shader_variant(eg_post_focus.comp engine/eg_post.comp comp -DFOCUS)
xsg_shader_variant(eg_post_blur.comp engine/eg_post.comp comp -DBLUR)
xsg_shader_variant(eg_post_grade.comp engine/eg_post.comp comp -DGRADE)
xsg_shader_variant(eg_taa.comp engine/eg_taa.comp comp)
xsg_shader_variant(eg_photo_hdr.comp engine/eg_photo.comp comp -DHDR)
xsg_shader_variant(eg_surface_net_first.comp engine/eg_surface_net.comp comp -DFIRST)
xsg_shader_variant(eg_surface_net.comp engine/eg_surface_net.comp comp)
xsg_shader_variant(eg_surface_net_last.comp engine/eg_surface_net.comp comp -DLAST)
file(GLOB XSG_ENGINE_SRCS CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/engine/*.cpp)
# The UI (pcui/, ui/, menu/; port/docs/MENU.md) draws with Dear ImGui's draw lists and
# font atlas (MIT, vendored in port/third_party/imgui), through Granite.
set(XSG_IMGUI_DIR ${CMAKE_CURRENT_SOURCE_DIR}/../third_party/imgui)
foreach(src imgui.vert imgui.frag)
  set(out ${CMAKE_CURRENT_BINARY_DIR}/${src}.inc)
  add_custom_command(OUTPUT ${out}
    COMMAND ${XSG_GLSLC} -O --target-env=vulkan1.1 -mfmt=num -o ${out} ${CMAKE_CURRENT_SOURCE_DIR}/menu/${src}
    DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/menu/${src} VERBATIM)
  list(APPEND XSG_EMBED_INC ${out})
endforeach()
# The native PC UI (pcui/): Barlow (SIL OFL 1.1) and a subset of Phosphor Icons (MIT), pcui/fonts/.
foreach(font Barlow-Medium.ttf Barlow-SemiBold.ttf BarlowCondensed-Medium.ttf BarlowCondensed-SemiBold.ttf greek.ttf icons.ttf)
  set(out ${CMAKE_CURRENT_BINARY_DIR}/${font}.inc)
  add_custom_command(OUTPUT ${out}
    COMMAND ${CMAKE_COMMAND} -DIN=${CMAKE_CURRENT_SOURCE_DIR}/pcui/fonts/${font} -DOUT=${out}
            -P ${CMAKE_CURRENT_SOURCE_DIR}/menu/embed.cmake
    DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/pcui/fonts/${font} ${CMAKE_CURRENT_SOURCE_DIR}/menu/embed.cmake VERBATIM)
  list(APPEND XSG_EMBED_INC ${out})
endforeach()
file(GLOB XSG_PCUI_SRCS CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/pcui/*.cpp)
set(XSG_MENU_SRCS ${XSG_PCUI_SRCS} ui/hud.cpp ui/dialog.cpp ui/battle.cpp ui/screens.cpp ui/title.cpp ui/agws.cpp ui/marks.cpp ui/poker.cpp ui/casino.cpp ui/xenocard.cpp ui/xenodeck.cpp ui/xenomenu.cpp ui/xenoslots.cpp ui/xenoview.cpp ui/xenopacks.cpp
    ui/xenohelp.cpp
    ui/print.cpp ui/log.cpp ui/minimap.cpp ui/photo.cpp ui/inspect.cpp ui/areamap.cpp ui/art.cpp ui/prompts.cpp ui/pointer.cpp menu/menu.cpp menu/menu_render.cpp menu/cfg.cpp
  ${XSG_IMGUI_DIR}/imgui.cpp ${XSG_IMGUI_DIR}/imgui_draw.cpp ${XSG_IMGUI_DIR}/imgui_tables.cpp
  ${XSG_IMGUI_DIR}/imgui_widgets.cpp)
find_package(Git QUIET)
set(XSG_BUILD_VERSION "unknown")
if(GIT_FOUND)
  execute_process(COMMAND ${GIT_EXECUTABLE} describe --always --dirty --tags
    WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR} OUTPUT_VARIABLE XSG_BUILD_VERSION
    OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
endif()
string(TIMESTAMP XSG_BUILD_DATE "%Y-%m-%d")
set_source_files_properties(menu/menu.cpp PROPERTIES COMPILE_DEFINITIONS
  "XSG_BUILD_VERSION=\"${XSG_BUILD_VERSION} (${XSG_BUILD_DATE})\"")
include(${CMAKE_CURRENT_SOURCE_DIR}/../libchdr.cmake)
add_library(xsg_chdr STATIC ${XSG_LIBCHDR_UNITY} ${CMAKE_CURRENT_SOURCE_DIR}/../runtime/xsg_image.c
  ${CMAKE_CURRENT_SOURCE_DIR}/../runtime/xsg_image_dir.c)
target_include_directories(xsg_chdr PRIVATE ${XSG_LIBCHDR_INCS} ${CMAKE_CURRENT_SOURCE_DIR}/../runtime)
target_compile_definitions(xsg_chdr PRIVATE ${XSG_LIBCHDR_DEFS})
set_source_files_properties(${XSG_LIBCHDR_UNITY} PROPERTIES COMPILE_OPTIONS "-w")
# mods (port/runtime/xsg_mods.h) and the interface's languages (xsg_lang.h), C, so apart from xsg-gpu's C++ compile options
add_library(xsg_mods STATIC ${CMAKE_CURRENT_SOURCE_DIR}/../runtime/mods.c ${CMAKE_CURRENT_SOURCE_DIR}/../runtime/lang.c)
add_executable(xsg-gpu xsg_gpu.cpp alive.cpp message.cpp once.cpp bye.cpp frame_rate.cpp deck.cpp lost.cpp look.cpp monitor.cpp picture_shape.cpp still_sides.cpp stream_domain.cpp gs_texture.cpp sky.cpp audio.cpp xsg_input.cpp glyphs.cpp between.cpp gpu_prof.cpp ${XSG_ENGINE_SRCS} ${XSG_MENU_SRCS} ${XSG_EMBED_INC} ${XSG_GS_DIR}/src/gs_memory.cpp)
set_source_files_properties(${XSG_GS_DIR}/src/gs_memory.cpp PROPERTIES COMPILE_OPTIONS "${XSG_SSE41};-w")
if(CMAKE_SYSTEM_PROCESSOR MATCHES "^(arm64|aarch64|ARM64)$")
  # (and char signed, as on x86, where this code was written)
  target_include_directories(xsg-gpu PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/arm64)
  target_compile_options(xsg-gpu PRIVATE -fsigned-char)
endif()
target_include_directories(xsg-gpu PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../runtime ${CMAKE_CURRENT_SOURCE_DIR}/../runtime/pcmenu ${XSG_GS_DIR}/include
  ${CMAKE_CURRENT_BINARY_DIR} ${parallel_gs_SOURCE_DIR}/Granite/third_party/stb/stb ${XSG_IMGUI_DIR})
if(WIN32)
  # Only SDL3.dll (copied next to the exe) besides system DLLs: the MinGW runtime is static.
  target_link_libraries(xsg-gpu PRIVATE parallel-gs granite-vulkan xsg_chdr xsg_mods winhttp crypt32)   # winhttp, crypt32: achievements (pcui/ach_net.cpp)
  target_sources(xsg-gpu PRIVATE win_files.cpp)            # rename with tries, the Pictures folder (xsg_win_compat.h)
  target_link_libraries(xsg-gpu PRIVATE shell32 ole32)     # SHGetKnownFolderPath, CoTaskMemFree (win_files.cpp)
  target_link_options(xsg-gpu PRIVATE -static -static-libgcc -static-libstdc++)
  # POSIX stand-ins (mkdir, pread, setenv) and 64-bit file offsets for xsg-gpu's own sources.
  target_compile_options(xsg-gpu PRIVATE -include ${CMAKE_CURRENT_SOURCE_DIR}/xsg_win_compat.h)
  target_compile_definitions(xsg-gpu PRIVATE _FILE_OFFSET_BITS=64 NOMINMAX WIN32_LEAN_AND_MEAN)
else()
  find_package(CURL REQUIRED)   # achievements (pcui/ach_net.cpp); on Linux only its header: libcurl is opened at run time
  target_link_libraries(xsg-gpu PRIVATE parallel-gs granite-vulkan xsg_chdr xsg_mods pthread $<IF:$<BOOL:${APPLE}>,CURL::libcurl,${CMAKE_DL_LIBS}>)
  target_include_directories(xsg-gpu PRIVATE ${CURL_INCLUDE_DIRS})
endif()
if(APPLE)
  # The Vulkan loader and both drivers on Metal from LunarG's Vulkan SDK go next to xsg-gpu, with the drivers'
  # manifests in vulkan/icd.d (mac.cpp finds them): KosmicKrisp (Mesa, MIT) and MoltenVK (Apache-2.0), where the
  # first cannot run.  SDL3.framework too.  Nothing to install for the player.
  target_sources(xsg-gpu PRIVATE mac.cpp)
  target_link_libraries(xsg-gpu PRIVATE "-framework CoreFoundation")   # alive.cpp
  # reading aloud (pcui/aloud_mac.mm): VoiceOver through AppKit, which SDL loads anyway; AVFoundation is opened when it is used
  enable_language(OBJCXX)
  target_sources(xsg-gpu PRIVATE pcui/aloud_mac.mm)
  set_source_files_properties(pcui/aloud_mac.mm PROPERTIES COMPILE_OPTIONS "-fno-objc-arc")
  target_link_libraries(xsg-gpu PRIVATE "-framework AppKit")
  set(XSG_VULKAN_SDK "${CMAKE_CURRENT_SOURCE_DIR}/../../.work/tools/VulkanSDK/macOS" CACHE PATH "LunarG Vulkan SDK (macOS/)")
  set_target_properties(xsg-gpu PROPERTIES BUILD_RPATH "@executable_path" INSTALL_RPATH "@executable_path")
  add_custom_command(TARGET xsg-gpu POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different ${XSG_VULKAN_SDK}/lib/libvulkan.1.dylib ${XSG_VULKAN_SDK}/lib/libMoltenVK.dylib
            ${XSG_VULKAN_SDK}/lib/libvulkan_kosmickrisp.dylib $<TARGET_FILE_DIR:xsg-gpu>
    COMMAND ${CMAKE_COMMAND} -E make_directory $<TARGET_FILE_DIR:xsg-gpu>/vulkan/icd.d
    COMMAND ${CMAKE_COMMAND} -DIN=${XSG_VULKAN_SDK}/share/vulkan/icd.d/MoltenVK_icd.json -DOUT=$<TARGET_FILE_DIR:xsg-gpu>/vulkan/icd.d/MoltenVK_icd.json
            -P ${CMAKE_CURRENT_SOURCE_DIR}/mac_icd.cmake
    COMMAND ${CMAKE_COMMAND} -DIN=${XSG_VULKAN_SDK}/share/vulkan/icd.d/libkosmickrisp_icd.json
            -DOUT=$<TARGET_FILE_DIR:xsg-gpu>/vulkan/icd.d/KosmicKrisp_icd.json -P ${CMAKE_CURRENT_SOURCE_DIR}/mac_icd.cmake
    COMMAND ${CMAKE_COMMAND} -E copy_directory_if_different ${XSG_SDL3_DIR}/SDL3.framework $<TARGET_FILE_DIR:xsg-gpu>/SDL3.framework
    VERBATIM)
endif()
if(WIN32)
  # icon + version resource (port/packaging/windows)
  enable_language(RC)
  include(${CMAKE_CURRENT_SOURCE_DIR}/../packaging/windows/resources.cmake)
  xsg_windows_rc(XSG_GPU_RC xsg-gpu "Xenosaga Episode I (PC port) renderer")
  target_sources(xsg-gpu PRIVATE ${XSG_GPU_RC})
endif()
if(SDL3_FOUND)
  target_compile_definitions(xsg-gpu PRIVATE XSG_GPU_SDL=1)
  target_link_libraries(xsg-gpu PRIVATE PkgConfig::SDL3)
  if(WIN32)
    add_custom_command(TARGET xsg-gpu POST_BUILD
      COMMAND ${CMAKE_COMMAND} -E copy_if_different ${XSG_SDL3_DIR}/bin/SDL3.dll $<TARGET_FILE_DIR:xsg-gpu>/SDL3.dll)
  endif()
else()
  message(WARNING "xsg-gpu: SDL3 not found (pkg-config sdl3); headless only")
endif()
target_compile_options(xsg-gpu PRIVATE -O2 -g -Wall -Wno-unused-parameter)
set_source_files_properties(${XSG_IMGUI_DIR}/imgui.cpp ${XSG_IMGUI_DIR}/imgui_draw.cpp ${XSG_IMGUI_DIR}/imgui_tables.cpp
  ${XSG_IMGUI_DIR}/imgui_widgets.cpp PROPERTIES COMPILE_OPTIONS "-w")

# Input prompt icons (port/assets/prompts, CC0): read from the source tree.
# Packaged builds (XSG_PACKAGED, port/packaging) compile in no source-tree path: the icons are
# found next to the executable instead (ui/prompts.cpp).
option(XSG_PACKAGED "Build for a package: no source/build-tree paths compiled in" OFF)
if(XSG_PACKAGED)
  set_source_files_properties(ui/prompts.cpp PROPERTIES COMPILE_DEFINITIONS "XSG_PROMPTS_DIR=\"\"")
else()
  set_source_files_properties(pcui/art.cpp engine/eg_surface.cpp PROPERTIES COMPILE_DEFINITIONS "XSG_ASSETS_DIR=\"${CMAKE_CURRENT_SOURCE_DIR}/../assets\"")
  set_source_files_properties(ui/prompts.cpp PROPERTIES COMPILE_DEFINITIONS "XSG_PROMPTS_DIR=\"${CMAKE_CURRENT_SOURCE_DIR}/../assets/prompts\"")
endif()

# The list of pipelines made ahead (engine/eg_warm.cpp) against this build's shaders and program names, no card needed:
# an entry that no longer fits is dropped at the start and made in play, a stutter.  A packaged build stops on one.
find_package(Python3 COMPONENTS Interpreter)
if(Python3_FOUND)
  set(_warm_stamp ${CMAKE_CURRENT_BINARY_DIR}/pipelines_check.txt)
  set(_warm_strict)
  if(XSG_PACKAGED)
    set(_warm_strict --strict)
  endif()
  set(_warm_banks ${parallel_gs_SOURCE_DIR}/gs/shaders/slangmosh.hpp)
  add_custom_command(OUTPUT ${_warm_stamp}
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/../tools/pipelines_check.py ${CMAKE_CURRENT_SOURCE_DIR}/engine/eg_warm_list.inc
            ${_warm_stamp} ${_warm_strict} ${XSG_EMBED_INC} ${_warm_banks}
    DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/../tools/pipelines_check.py ${CMAKE_CURRENT_SOURCE_DIR}/engine/eg_warm_list.inc ${XSG_EMBED_INC}
            ${_warm_banks} ${XSG_ENGINE_SRCS} ${XSG_MENU_SRCS} VERBATIM)
  add_custom_target(xsg_pipelines_check DEPENDS ${_warm_stamp})
  add_dependencies(xsg-gpu xsg_pipelines_check)
elseif(XSG_PACKAGED)
  message(FATAL_ERROR "A packaged build checks the pipeline list with Python 3 (port/tools/pipelines_check.py), which was not found")
endif()
