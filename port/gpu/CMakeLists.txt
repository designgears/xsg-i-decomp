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
# linked ONLY into this executable.  Nothing from them enters the MIT game binary,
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
# vertices again.  The native renderer splits transfers at its effect snapshots;
# the battle help page's frame-feedback blend was drawn twice (washed-out,
# flickering frames).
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

# Standalone mode (what upstream's PCSX2 integration uses): prebuilt shaders, no
# runtime shader compiler, no Granite application framework, GRANITE_PLATFORM=null.
# Window system integration is done here with SDL3.
set(PARALLEL_GS_STANDALONE ON CACHE BOOL "" FORCE)
add_subdirectory(${parallel_gs_SOURCE_DIR} ${parallel_gs_BINARY_DIR} EXCLUDE_FROM_ALL SYSTEM)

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
else()
  find_package(PkgConfig REQUIRED)
  pkg_check_modules(SDL3 IMPORTED_TARGET sdl3)
endif()

# The software GS's local-memory swizzle (MIT, ours) decodes VRAM for the stream.
set(XSG_GS_DIR ${CMAKE_CURRENT_SOURCE_DIR}/../third_party/ps2-port-engine-gs)
# Native renderer shaders (native.vert/.frag, composite.comp) -> SPIR-V word lists included by native.cpp.
find_program(XSG_GLSLC glslc REQUIRED)
set(XSG_NATIVE_INC)
foreach(src native.vert native.frag composite.comp native_skin.vert native_mv.comp native_fx.comp crt.vert crt.frag shadow.comp outline.comp)
  set(out ${CMAKE_CURRENT_BINARY_DIR}/${src}.inc)
  add_custom_command(OUTPUT ${out}
    COMMAND ${XSG_GLSLC} -O --target-env=vulkan1.1 -mfmt=num -o ${out} ${CMAKE_CURRENT_SOURCE_DIR}/${src}
    DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/${src} VERBATIM)
  list(APPEND XSG_NATIVE_INC ${out})
endforeach()
# native.frag again with per-pixel character lighting (SKIN_PPL), for native_skin.cpp.
set(out ${CMAKE_CURRENT_BINARY_DIR}/native_ppl.frag.inc)
add_custom_command(OUTPUT ${out}
  COMMAND ${XSG_GLSLC} -O --target-env=vulkan1.1 -mfmt=num -DSKIN_PPL -fshader-stage=frag -o ${out} ${CMAKE_CURRENT_SOURCE_DIR}/native.frag
  DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/native.frag VERBATIM)
list(APPEND XSG_NATIVE_INC ${out})
# In-game menu (menu/, port/docs/MENU.md): Dear ImGui (MIT, vendored in
# port/third_party/imgui) with its SDL3 platform backend, drawn through Granite.
set(XSG_IMGUI_DIR ${CMAKE_CURRENT_SOURCE_DIR}/../third_party/imgui)
foreach(src imgui.vert imgui.frag)
  set(out ${CMAKE_CURRENT_BINARY_DIR}/${src}.inc)
  add_custom_command(OUTPUT ${out}
    COMMAND ${XSG_GLSLC} -O --target-env=vulkan1.1 -mfmt=num -o ${out} ${CMAKE_CURRENT_SOURCE_DIR}/menu/${src}
    DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/menu/${src} VERBATIM)
  list(APPEND XSG_NATIVE_INC ${out})
endforeach()
# The menu font (Rajdhani, SIL OFL 1.1, menu/fonts/OFL.txt) embedded as byte lists.
# The rebuilt game UI's fonts (Exo 2, Saira Semi Condensed; SIL OFL 1.1, menu/fonts/OFL-game-ui.txt).
foreach(font Rajdhani-Medium.ttf Rajdhani-SemiBold.ttf Exo2-Medium.ttf Exo2-SemiBold.ttf Exo2-ExtraBold.ttf SairaSemiCondensed-ExtraBold.ttf SairaSemiCondensed-Medium.ttf)
  set(out ${CMAKE_CURRENT_BINARY_DIR}/${font}.inc)
  add_custom_command(OUTPUT ${out}
    COMMAND ${CMAKE_COMMAND} -DIN=${CMAKE_CURRENT_SOURCE_DIR}/menu/fonts/${font} -DOUT=${out}
            -P ${CMAKE_CURRENT_SOURCE_DIR}/menu/embed.cmake
    DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/menu/fonts/${font} ${CMAKE_CURRENT_SOURCE_DIR}/menu/embed.cmake VERBATIM)
  list(APPEND XSG_NATIVE_INC ${out})
endforeach()
set(XSG_MENU_SRCS ui/dialog.cpp ui/style.cpp ui/art.cpp ui/menus.cpp ui/layout.cpp ui/prompts.cpp ui/pointer.cpp menu/menu.cpp menu/menu_render.cpp menu/option_rows.cpp menu/cfg.cpp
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
add_library(xsg_chdr STATIC ${XSG_LIBCHDR_UNITY} ${CMAKE_CURRENT_SOURCE_DIR}/../runtime/xsg_image.c)
target_include_directories(xsg_chdr PRIVATE ${XSG_LIBCHDR_INCS} ${CMAKE_CURRENT_SOURCE_DIR}/../runtime)
target_compile_definitions(xsg_chdr PRIVATE ${XSG_LIBCHDR_DEFS})
set_source_files_properties(${XSG_LIBCHDR_UNITY} PROPERTIES COMPILE_OPTIONS "-w")
add_executable(xsg-gpu xsg_gpu.cpp audio.cpp xsg_input.cpp glyphs.cpp native.cpp native_skin.cpp native_fx.cpp native_prof.cpp ${XSG_MENU_SRCS} ${XSG_NATIVE_INC} ${XSG_GS_DIR}/src/gs_memory.cpp)
set_source_files_properties(${XSG_GS_DIR}/src/gs_memory.cpp PROPERTIES COMPILE_OPTIONS "-msse4.1;-w")
target_include_directories(xsg-gpu PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../runtime ${XSG_GS_DIR}/include
  ${CMAKE_CURRENT_BINARY_DIR} ${parallel_gs_SOURCE_DIR}/Granite/third_party/stb/stb ${XSG_IMGUI_DIR} ${XSG_IMGUI_DIR}/backends)
if(WIN32)
  # Only SDL3.dll (copied next to the exe) besides system DLLs: the MinGW runtime is static.
  target_link_libraries(xsg-gpu PRIVATE parallel-gs granite-vulkan xsg_chdr)
  target_link_options(xsg-gpu PRIVATE -static -static-libgcc -static-libstdc++)
  # POSIX stand-ins (mkdir, pread, setenv) and 64-bit file offsets for xsg-gpu's own sources.
  target_compile_options(xsg-gpu PRIVATE -include ${CMAKE_CURRENT_SOURCE_DIR}/xsg_win_compat.h)
  target_compile_definitions(xsg-gpu PRIVATE _FILE_OFFSET_BITS=64 NOMINMAX WIN32_LEAN_AND_MEAN)
else()
  target_link_libraries(xsg-gpu PRIVATE parallel-gs granite-vulkan xsg_chdr pthread)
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
  target_sources(xsg-gpu PRIVATE ${XSG_IMGUI_DIR}/backends/imgui_impl_sdl3.cpp)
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
  ${XSG_IMGUI_DIR}/imgui_widgets.cpp ${XSG_IMGUI_DIR}/backends/imgui_impl_sdl3.cpp PROPERTIES COMPILE_OPTIONS "-w")

# Input prompt icons (port/assets/prompts, CC0): read from the source tree.
# Packaged builds (XSG_PACKAGED, port/packaging) compile in no source-tree path: the icons are
# found next to the executable instead (ui/prompts.cpp).
option(XSG_PACKAGED "Build for a package: no source/build-tree paths compiled in" OFF)
if(XSG_PACKAGED)
  set_source_files_properties(ui/prompts.cpp PROPERTIES COMPILE_DEFINITIONS "XSG_PROMPTS_DIR=\"\"")
else()
  set_source_files_properties(ui/prompts.cpp PROPERTIES COMPILE_DEFINITIONS "XSG_PROMPTS_DIR=\"${CMAKE_CURRENT_SOURCE_DIR}/../assets/prompts\"")
endif()
