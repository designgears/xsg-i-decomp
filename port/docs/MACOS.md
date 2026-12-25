# macOS port

Native on Apple Silicon (arm64), no Wine, no Rosetta. Two halves, as on Linux and Windows: the game process (`xsg`,
64-bit by x32 lowering, `X32.md`) and the renderer process (`xsg-gpu`, these sections). The renderer plays recordings of the
game's stream, so it was built and checked before the game runs on the Mac.

## The renderer: status (2026-12-25)

Checked on a Mac mini M1 (16 GB) with macOS 27, headless, by playing recordings (`*.gpu`) and comparing with the same
recording played on Linux (RTX 5090):

| what | result |
|---|---|
| build | `xsg-gpu` arm64, Xcode's clang 21, CMake 4.5.2 + Ninja 1.13.2 as downloaded binaries |
| new engine, room (cf0230 @ 2794) | the same picture as Linux: mean difference 0.01 of 255, no pixel off by more than 24 |
| new engine, cutscene (ev2110 @ 2400) | mean 0.05; six pixels off by more than 24 (edges) |
| new engine, fight (fight_boss @ 2300) | mean 0.07, none off by more than 24 |
| classic renderer (paraLLEl-GS + native) | the same picture as Linux (mean 0.00); the room plays about 3 times slower than on the 5090 |
| ambient occlusion (`renderer.ao`) | runs; the picture as Linux's with it (mean 0.02) |
| texture network (`renderer.textures = enhanced`) | runs on the card; the same textures as on Linux (the same dB per texture) |

The game itself, the 64-bit one lowered for arm64 (X32.md, "On the Mac"), starts `xsg-gpu` and plays through it
headless: the opening and the title as on Linux. The `.app`: PACKAGING.md.

Not checked yet (they need a window on somebody's screen): the window, full screen, Retina scale, a
ProMotion display, input through SDL, sound, the menus with a real pointer. The code already takes the window's size in
pixels (`SDL_WINDOW_HIGH_PIXEL_DENSITY`) and the pointer in the window's own units, as on Windows with scaling.

## The renderer: Vulkan on Metal

Two drivers come with the program, both from LunarG's Vulkan SDK 1.4.370 for macOS
(`vulkansdk-macos-1.4.370.0.zip`, sha256 `9129b49478ec1712354b67b48bc862875cde6616eb8477a994c41b3d8aac8348`),
next to the executable with the Vulkan loader (`libvulkan.1.dylib`) and their manifests in `vulkan/icd.d`:

- **KosmicKrisp** (Mesa, MIT): the one used. On the M1 its compute is some forty times faster for the texture
  network: all 496 textures of cf0230 made in 19 s, against none in the same time with MoltenVK, whose slices of
  work came back at about 100 times below what the chip can do.
- **MoltenVK** (Apache-2.0): where KosmicKrisp cannot run. Pictures, AO and the classic renderer are the same with
  it; the texture network is correct but so slow that it is of no use.

Both show the M1 as a GPU, so `[renderer] gpu` chooses: `0` (or blank) KosmicKrisp, `1` MoltenVK. `mac.cpp`
lists the manifests in `VK_DRIVER_FILES` with KosmicKrisp last, since the bundled loader goes through the list from
its end and Granite takes the first of equal GPUs. `GRANITE_VULKAN_LIBRARY` or `VK_DRIVER_FILES` set by the player
win over the bundled ones. The log names the loader and drivers (`[xsg-gpu] Vulkan: ...`), and the one that runs as
the driver names itself, on every system (`[engine] driver: KosmicKrisp vulkan-sdk-1.4.370`; on Linux, say,
`NVIDIA 620.85.02`); Settings > Graphics > Graphics card shows it after the GPU (`Apple M1 (KosmicKrisp)`).

Why KosmicKrisp stays the default (2026-12-25, M1, the new engine at its defaults, 1920 x 1080), correctness first:
the two draw the same, pixel for pixel, in test room `field`, a cutscene close-up and `battle_fx`'s effect, and both
match Linux there; but only KosmicKrisp makes the texture network (`renderer.textures`) usable. Speed is even:
unthrottled, MoltenVK ran cf0230 at 157 game frames/s against 148 (6.2 ms on the card a picture against 6.7), and
the fight at 478 against 510 (2.05 ms against 1.47); `xsg-gpu` took about a fifth more CPU time a vblank with
MoltenVK (1.39 ms against 1.12 in cf0230). At the game's own pace both hold 60 vblanks/s. The profile's "of them
from the scene's end on" reads 0.00 with KosmicKrisp: measured in `battle_fx` (2026-12-25, the new engine at 100 %),
the timestamp written at the scene's end comes back equal to the one written at the picture's end (0.000 ms apart,
against 1.07 ms with MoltenVK), and the start to it took 12.1 ms, MoltenVK's whole picture. KosmicKrisp gives a
timestamp written between two passes the time of a later pass's end (believed: Apple's GPUs take timestamps only
where a pass begins or ends, not between commands), so only the whole picture's time compares across the two; it is
right with both, and automatic resolution uses only that. In a room with no 2D after the scene (test room `field`)
both read 0.00: there is no scene's end to time.

Neither driver has the extended dynamic state 3 blend and write-mask features; `native.cpp` binds pipelines instead,
as on other cards without them. MoltenVK has no geometry shaders or logic op either (the renderer uses neither), and
reports no time domain for calibrated timestamps (an `[ERROR]` line in the log, harmless).

## Speed as a player has it (2026-12-25)

The packaged app on the Mac mini (M1, KosmicKrisp), headless, one game at a time, `[display] frame_rate = original`,
each preset as Settings > Graphics sets it with `resolution = auto`; the card's own time a picture after the room's
start (typical, then the longest), and the size automatic resolution settled at (`.work/tools/mac-game/maccosts.sh`,
the logs and pictures in `.work/shots/mac-game/cost`):

| | Standard 1080p | 1440p | High 1080p | 1440p | Ultra 1080p | 1440p |
|---|---|---|---|---|---|---|
| test room `field` | 7.2 ms, 26 (67 %) | 8.4, 45 (50 %) | 9.0, 28 (50 %) | 10.7, 46 (50 %) | 11.9, 38 (50 %) | 14.0, 68 (50 %) |
| the church, cf2450 | 7.8, 28 (67 %) | 8.3, 45 (50 %) | 7.9, 28 (50 %) | 10.7, 46 (50 %) | 10.4, 39 (50 %) | 13.7, 67 (50 %) |
| the effects fight, `battle_fx` | 4.6, 28 (100 %, 50 % from its opening effect on) | 7.5, 45 (50 %) | 8.2, 28 (50 %) | 10.1, 46 (50 %) | 10.7, 39 (50 %) | 13.7, 67 (50 %) |

The longest pictures are not the room's: the runs pass through the opening film (ev1010) on the way in, and its soft focus,
eleven layers over the screen, took 25.8 ms a picture at 1080p and 100 % (and the fight's opening effect); after them a picture's time varies little (the field at Ultra 1440p: 14.2 to 14.6 ms). Automatic resolution aims at half a 60 Hz vblank (8 ms), so on the M1 it
goes down to 67 or 50 % at 1080p and to its floor of 50 % at 1440p with every preset; at the game's 30 pictures a
second even Ultra at 1440p (14 ms) leaves time, but it draws a quarter of the pixels. At 100 % the field takes 8.4 ms at
1080p (4.3 to 12.5 by stretch), about 6 ms for each million of the scene's pixels and 0.7 for each million of the
window's: the M1 behaves like a chip that waits on memory, as AMD's Raphael graphics do (ENGINE.md, "Presets").
Shadows (High) add 2 to 4 ms; Ultra 3 to 5 more.

A first start: KosmicKrisp shows the M1 as a graphics chip in the processor (seen: automatic resolution begins at
100 %, `resolution: 1.00 of the window (the window, and the card's memory)`, which only such a chip does), so
`eg::card::Look` gives Standard (read in the code; a first start itself was not run, as without a settings file it
opens a window).
That is right for Apple's chips up to the M1's class, by the table: High and Ultra keep only half the pixels at
1080p. A larger chip (Pro, Max) would afford more; it reports the same type, and none was tried.

Where the time goes, so far: the parts' fragment shader (`eg_part.frag`) may discard (alpha test, a triangle the VU
would drop, a side not drawn), which keeps Apple's GPUs from leaving hidden surfaces unshaded. Without any `discard` (an
experiment, the pictures wrong) the field at 100 % took 6.9 ms instead of 8.4. Since 2026-12-25 the draws that cannot need
it go without (ENGINE.md, "Less work for the card"): the field 8.31 to 7.49 ms at 1080p and 100 %. The soft focus is one draw
a layer instead of two (dual-source blending, which KosmicKrisp has): 36.2 to 31.4 ms, in runs while the Mac's desktop played
an animated wallpaper (25.8 ms in the morning's, without the change). The table above is from before both.

The soft focus switches between two buffers about 5.5 times a picture, and each switch is a render pass that stored and
loaded depth and stencil. On a tiled GPU that could have been the cost, so it was measured (2026-12-25, the app at 1080p
and 100 %, the opening with the wallpaper playing): a pass that neither tests nor writes depth left it out, one that only
tests it did not store it, and the stencil was kept only where a later pass reads it. The soft focus took 10.00 ms a
picture against 9.89 without the change, the stretch after it 8.66 against 8.47, and the late film 12.0 to 12.4 both
ways, so the change was dropped. Few of its passes can leave depth out anyway: its layers test depth (GREATER, without writing
it). Where its 10 ms go is open; its colour traffic comes to about 1.5 ms.

## The renderer: building

On the Mac, without Homebrew, sudo or anything installed in the system:

```sh
# tools: CMake (cmake-4.5.2-macos-universal.tar.gz) and Ninja (ninja-mac.zip) from their releases;
# SDL3.xcframework from the official SDL3-3.4.20.dmg; the Vulkan SDK 1.4.370.0 installed headless into a folder
# (the release workflow's job macos has these steps with the downloads' SHA-256 sums):
#   vulkansdk-macOS-1.4.370.0.app/Contents/MacOS/vulkansdk-macOS-1.4.370.0 --root DIR --accept-licenses \
#       --default-answer --confirm-command install com.lunarg.vulkan.core com.lunarg.vulkan.moltenvk copy_only=1
cmake -S port/gpu -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_OSX_DEPLOYMENT_TARGET=14.4 \
      -DXSG_SDL3_DIR=.../SDL3.xcframework/macos-arm64_x86_64 -DXSG_VULKAN_SDK=.../VulkanSDK/macOS
cmake --build build
```

The build copies the loader, both drivers, their manifests (pointing at `../../`, see `mac_icd.cmake`) and
`SDL3.framework` next to `xsg-gpu`; nothing needs installing to run it. 14.4 is the oldest macOS with
`os_sync_wait_on_address` between processes.

Differences from Linux in the code, all under `__APPLE__` or for 64-bit ARM:

- `arm64/`: the SSE 4.1 intrinsics paraLLEl-GS, the GS memory and `pcui/sr.cpp` use, in NEON, bit for bit. The
  folder stands in for the x86 headers. AVX rows (`sr.cpp`) are x86 only. `char` is signed, as on x86.
- `Bits()` in `engine/eg_frame.h` and `native.cpp` take 64-bit masks: FRAME.FBMSK is 32 bits wide, `1u << 32` is
  undefined, and clang on arm64 made it a mask that drew nothing (the engine's picture was black).
- `mac.cpp`: the end with the game (kqueue `NOTE_EXIT` instead of `PR_SET_PDEATHSIG`), the bundled Vulkan.
- `frame_rate.cpp` and Granite's `timer.cpp` (patched in `CMakeLists.txt`): no `clock_nanosleep` on macOS.
- What a Mac user expects (PACKAGING.md, "Mac app", step 5, for what is still to be seen): `xsg_gpu.cpp` names the
  app for the menu bar (`SDL_SetAppMetadata`) and keeps `display.fullscreen` with the system's full screen (the
  green button, Control-Command-F); `menu.cpp` opens the System screen on Cmd-comma; `xsg_input.cpp`, the prompts
  (`pcui/ui.cpp`) and photo mode's legend name the keys as a Mac's are labelled (Return, Option, Control, Command); `page_system.cpp` says which keys switch full screen.

## Between the two processes

`port/runtime/xsg_mac_ipc.h` is for both halves, and `gpu_ipc.h` keeps the one layout for every system:

- **Shared memory:** the game's `memfd_create`, which the x32 host (`port/x32/host/host_core.c` `x32h_memfd_create`) makes
  with `shm_open` (a name with the pid, `O_EXCL`) and unlinks at once; the descriptor is all that is left, as with Linux's `memfd`.
- **Start:** the game passes the descriptor to `xsg-gpu` and its number as the first argument (`xsg-gpu 3`), as
  on Linux; `xsg-gpu` maps it.
- **Waiting:** `xsg_mac_futex()` replaces the futex: `os_sync_wait_on_address(_with_timeout)` and
  `os_sync_wake_by_address_any/all` with `OS_SYNC_*_SHARED`, on the same 32-bit words.
- **The end:** `xsg-gpu` watches the game's pid and ends with it.

## Testing the renderer without the game

`.work/tools/mac-gpu/gpuplay.py` plays a recording into `xsg-gpu` on Linux or the Mac (the POSIX twin of
`gpustream.Player`) and writes the new engine's picture at the vblanks asked for:

```sh
python3 gpuplay.py build/xsg-gpu cf0230.gpu out 2794 [renderer.ao=60] [wait=S]
```

It opens no window, plays no sound and keeps its caches in its own folder (`XDG_CACHE_HOME`). `cmp.py` puts two
pictures side by side with their difference. Recordings made before 2026-12-25 (`cf0230.gpu` among them) mark only set 0's strips as
batches (ENGINE.md, "What the classic renderer left behind"): make them again with `gpustream.record` before comparing.
