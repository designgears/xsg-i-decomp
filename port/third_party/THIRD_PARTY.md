# Third-party code used by the PC port

The project itself is under the GPL, version 3: `LICENSE` and `NOTICE.md` at the root of the repository. What is listed here keeps its own license; all of them may be combined with the GPL-3.0.

| component | licence | how it is used | where |
|---|---|---|---|
| ps2-port-engine GS | MIT | vendored, built into the game (`xsg`) as the software GS; `gs_memory.cpp` is also compiled into `xsg-gpu` to decode local memory | `ps2-port-engine-gs/` (see its own THIRD_PARTY.md) |
| paraLLEl-GS (Arntzen Software AS, Hans-Kristian Arntzen) | LGPL-3.0-or-later | **not vendored.** Fetched at configure time by `port/gpu/CMakeLists.txt` (FetchContent, pinned to commit `cc6184af7e0c03da603045ca371ffa5dae9b0655`) and linked only into the separate renderer executable `xsg-gpu` | https://github.com/Arntzen-Software/parallel-gs |
| Granite (Hans-Kristian Arntzen), paraLLEl-GS's submodule, and the libraries it bundles (volk, Vulkan headers, …) | MIT (Granite); their own permissive licences | fetched with paraLLEl-GS, linked only into `xsg-gpu` | paraLLEl-GS's `Granite/` submodule |
| SDL3 | Zlib | system library (`pkg-config sdl3`), linked only into `xsg-gpu` for its window | system |
| ico-pc (the ico decompilation contributors) | MIT | Stage 10: the SPU2 hardware tables (4-point Gaussian interpolation table, reverb FIR, the ten libsd reverb presets; transcribed there from psx-spx) copied into `port/runtime/spu2_tables.c` with the licence notice kept. The rest of the software SPU2 (`spu2.c`) is our own code | https://github.com/nathanialf/ico-pc, `port/audio/spu2_tables.c` |
| ps2-port-engine (Daniel Gomes Vieira) | MIT | Stage 10: libsd's ten reverb presets and work-area sizes (`kEffectParams`/`kEffectSizes`), copied into `port/runtime/spu2_libsd_tables.c` with the licence notice kept; the echo/delay rewrite of the delay and feedback registers follows its `Spu2::SetEffectAttr` | https://github.com/ (ps2-port-engine), `host/src/spu2.cpp` |
| Dear ImGui 1.91.9 (Omar Cornut and contributors) | MIT | vendored unmodified in `imgui/` (the core), built only into `xsg-gpu`: draw lists and font atlas of its UI (port/docs/MENU.md). The draw data is rendered through Granite by our `port/gpu/menu/menu_render.cpp` (same vertex layout and shader as `imgui_impl_vulkan`, which is not used: Granite owns the device, queue and swapchain) | https://github.com/ocornut/imgui, `imgui/LICENSE.txt` |
| TotK Recomp (Valiantsin Dzerakh) | MIT | the first in-game menu was adapted from its `runtime/ui/`; what is left of that is the F10 figures (`port/gpu/menu/menu.cpp`), the settings table with defaults and a debounced save after `runtime/cfg.h` (`port/gpu/menu/cfg.cpp`), and the stick-to-D-pad hysteresis. Attribution in the headers of those files | https://github.com/valentderah/totk-pc-recomp (MIT, Copyright (c) 2026 Valiantsin Dzerakh) |
| Barlow, Barlow Condensed (Jeremy Tribby) | SIL Open Font License 1.1 | the native UI's type: `port/gpu/pcui/fonts/Barlow*.ttf`, embedded into `xsg-gpu`; licence in `port/gpu/pcui/fonts/OFL-Barlow.txt` | https://github.com/jpt/barlow |
| Fira Sans Condensed (The Mozilla Foundation, Telefonica S.A.) | SIL Open Font License 1.1 | two Greek letters (α, β) the item names use, subset by `port/tools/make_greek_font.py` into `port/gpu/pcui/fonts/greek.ttf` under another name ("Fira" is reserved), embedded into `xsg-gpu`; licence in `port/gpu/pcui/fonts/OFL-Fira.txt` | https://github.com/google/fonts (ofl/firasanscondensed) |
| rcheevos v12.5.0 (RetroAchievements.org) | MIT | **not vendored.** Fetched at configure time by `port/rcheevos.cmake` (FetchContent, pinned to commit `1433173220a7eaede6a9ed7a18e94117be1821e0`); `rc_client`, `rapi`, the runtime and rhash's `md5.c` are built into the game (`xsg`) for achievements (`port/docs/ACHIEVEMENTS.md`). Its `LICENSE` is in the fetched tree | https://github.com/RetroAchievements/rcheevos |
| libcurl | curl (MIT-like) | system library, for the achievements' requests and badges: on Linux `xsg-gpu` opens the system's `libcurl.so.4` at run time (not linked, not bundled), on macOS it is linked. Windows uses the system's WinHTTP | system |
| Vulkan loader (Khronos), MoltenVK (Khronos), KosmicKrisp (LunarG, part of Mesa) | Apache-2.0, Apache-2.0, MIT | macOS only: bundled unmodified from LunarG's Vulkan SDK next to `xsg-gpu` in the app (`port/docs/MACOS.md`), loaded only by `xsg-gpu` | https://vulkan.lunarg.com |
| stb_image (Sean Barrett) | MIT / public domain | from Granite's `third_party/stb`, compiled file-local into `xsg-gpu` (`port/gpu/pcui/ach_net.cpp`) to decode the badges | Granite's `third_party/stb` |
| Phosphor Icons | MIT | the native UI's icons: a subset of the fill weight, `port/gpu/pcui/fonts/icons.ttf` (`port/tools/make_icon_font.py`), embedded into `xsg-gpu`; licence in `port/gpu/pcui/fonts/LICENSE-Phosphor.txt` | https://github.com/phosphor-icons/web |

## In the packages

The AppImage (`usr/share/licenses/xsg/`), the Windows zip (`licenses\`) and the Mac app (`Contents/Resources/licenses/`)
carry the licence texts of everything they hold, this file, and `SOURCES.txt` (where the LGPL sources are):
`port/packaging/licenses.sh`, run by the packagers,
which stops when a text is missing. Besides the table above: the bundled runtime libraries (the AppImage: glibc,
LGPL-2.1, and libstdc++/libgcc_s, GPL with the GCC Runtime Library Exception; the zip: the MinGW-w64 runtime and
winpthreads, linked statically), libchdr's decoders (LZMA SDK, public domain; zstd, BSD-3-Clause; miniz, MIT;
dr_flac, public domain or MIT-0, which asks for no notice) and volk (MIT).

## The LGPL boundary (Stage 9)

* The game executable `xsg` (GPL-3.0 code plus the vendored MIT software GS)
  contains no paraLLEl-GS or Granite code. It talks to `xsg-gpu` only through a
  shared-memory command ring whose protocol is defined in our own header
  `port/runtime/gpu_ipc.h`.
* `xsg-gpu` (64-bit) is the only binary that links paraLLEl-GS. Its own source
  (`port/gpu/xsg_gpu.cpp`) is GPL-3.0; the combined executable is distributed under
  it, with the LGPL's terms for the library part: the paraLLEl-GS source is the public
  upstream at the pinned commit, and all changes to it (in paraLLEl-GS and in
  Granite) are the patches in `port/gpu/CMakeLists.txt` (its `string(REPLACE)`
  and `xsg_patch` lines, applied in place to the fetched tree while
  configuring); a clean checkout configured that way is the tree that is built. Anyone can rebuild `xsg-gpu` against a
  modified paraLLEl-GS with `-DXSG_PGS_SOURCE_DIR=/path/to/checkout`
  (or `-DFETCHCONTENT_SOURCE_DIR_PARALLEL_GS=` when building `port/gpu` alone).
* Nothing from paraLLEl-GS is committed to this repository. The fetched tree
  lives in the build directory.
