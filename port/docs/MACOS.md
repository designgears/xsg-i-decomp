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

## The renderer: building

On the Mac, without Homebrew, sudo or anything installed in the system:

```sh
# tools: CMake (cmake-4.5.2-macos-universal.tar.gz) and Ninja (ninja-mac.zip) from their releases;
# SDL3.xcframework from the official SDL3-3.4.20.dmg; the Vulkan SDK installed headless into a folder:
#   InstallVulkan.app/Contents/MacOS/InstallVulkan --root DIR --accept-licenses --default-answer \
#       --confirm-command install com.lunarg.vulkan.core com.lunarg.vulkan.moltenvk copy_only=1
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

## Between the two processes

`port/runtime/xsg_mac_ipc.h` is for both halves, and `gpu_ipc.h` keeps the one layout for every system:

- **Shared memory:** `xsg_mac_shm_create(size)` makes it with `shm_open` (a name with the pid, `O_EXCL`), unlinks the
  name at once and sizes it with `ftruncate`; the descriptor is all that is left, as with Linux's `memfd`.
- **Start:** the game passes the descriptor to `xsg-gpu` and its number as the first argument (`xsg-gpu 3`), as
  on Linux; `xsg-gpu` maps it.
- **Waiting:** `xsg_mac_futex()` replaces the futex: `os_sync_wait_on_address(_with_timeout)` and
  `os_sync_wake_by_address_any/all` with `OS_SYNC_*_SHARED`, on the same 32-bit words.
- **The end:** `xsg-gpu` watches the game's pid and ends with it.

## Testing the renderer without the game

`.work/tools/mac-gpu/gpuplay.py` plays a recording into `xsg-gpu` on Linux or the Mac (the POSIX twin of
`gpustream.Player`) and writes the new engine's picture at the vblanks asked for:

```sh
python3 gpuplay.py build/xsg-gpu cf0230.gpu out 2794 [renderer.ao=60] [engine=classic debug.native_shot=2794] [wait=S]
```

It opens no window, plays no sound and keeps its caches in its own folder (`XDG_CACHE_HOME`). `cmp.py` puts two
pictures side by side with their difference.
