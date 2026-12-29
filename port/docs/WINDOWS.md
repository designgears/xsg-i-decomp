# Windows port: cross-built with MinGW, run on Windows

Branch `pc-port`, from 2026-11-12. Both processes cross-compile on Linux with MinGW-w64 (gcc 16.2) into
native Windows programs: the 32-bit game (`xsg.dll` and the small `xsg.exe` that loads it) and the 64-bit
renderer (`gpu\xsg-gpu.exe` + `SDL3.dll`). The 64-bit game is built from the same sources by the x32 lowering
(X32.md, On Windows): with `X32=ON` (the default) `.work/linux/winbuild.sh` builds it on this machine (it needs
`port/build` configured, and takes the MinGW headers and libraries out of the image into
`.work/tools/builds/mingw64`), as the release job does. The zip has the 64-bit game as `xsg.exe`, the one a player
starts, and the 32-bit one beside it as `xsg32.exe` (with `xsg.dll`), kept to compare with (2026-12-25; before, the
32-bit game was `xsg.exe` and the 64-bit one `xsg64.exe`). Both use the same folders for settings, saves, the memory
card and mods, whatever their names, so an install whose `xsg.exe` is replaced goes on as it was. Windows builds
are run on Windows only, not under Wine or Proton.

Seen on real Windows: on Windows 11 with an RTX 5090, 2026-12-23 and 24, the same cross build (made in
Docker on that PC) played windowed and headless through walking, battles, cutscenes, shops, menus and
saves ([MENU.md](MENU.md#verification-of-the-system-screen-2026-12-24-windows-11-rtx-5090-headless)). So
the fixed low addresses below are free under WOW64 there. Players run the release zip on Windows too
(issues #3, #4: a capture tool's Vulkan layer, slow overlays; see `xsg_gpu.cpp main`).

## Status

| milestone | result |
|---|---|
| M1 link | `port/build-win32/xsg.exe` (stub, 5 KB), `xsg.dll` (21 MB), `gpu/xsg-gpu.exe` |
| M2 boot | PS2 RAM mapped at 0x10000 with its 0x2/0x3xxxxxxx alias views, ISO opened, SLUS segments copied, `xsg-gpu.exe` started with a Vulkan window |
| M3 title | software GS: frames 300-1500 are pixel-identical to the Linux build (2026-11-12). xsg-gpu: `screenshots/windows_wine_title.png` |
| M4 field | `room = field` script reaches ev1000 → cf0210 → cf9051 → cf1210 (MC_KOU01) at 60 fps: `screenshots/windows_wine_field.png` |

## Building

```sh
# prerequisites: the PS2 build is configured (build/<unit>/ exists), and the game dir holds
# extracted-iso/IOP/{SSD,RSSD}.IRX (the sound driver's tables are generated from them at build time)
cmake -S port -B port/build-win32 -G Ninja \
      -DCMAKE_TOOLCHAIN_FILE=$PWD/port/cmake/mingw-i686.cmake \
      -DXSG_GAME_DIR=$PWD/game \
      -DXSG_PGS_SOURCE_DIR=$PWD/.work/win/parallel_gs-src    # optional: a local paraLLEl-GS checkout
ninja -C port/build-win32
```

The release zip is made the same way in an Arch Linux container with `mingw-w64-gcc`
(`.github/workflows/release.yml`). Locally, `.work/linux/winbuild.sh [OUT.zip]` (outside git) builds a
checkout into the zip in such a container (image `xsg-win`, no network while building), through the same
build queue and compiler cache as the Linux build: 53 s from scratch on 2026-12-25. rcheevos, which CMake
would fetch while configuring, is fetched by the script beforehand at the commit `port/rcheevos.cmake` pins
(`port/build-win/deps/rcheevos`) and handed in as `FETCHCONTENT_SOURCE_DIR_RCHEEVOS`. It built and linked with
no change on 2026-12-25 (after New Game+, the randomizer, the enemy book, the music player, photo mode and the
new engine as default were merged), with the classic renderer and, before it went, without it.

`<windows.h>` defines `near` and `far` as empty macros: a struct field or variable of that name in a header
the renderer's Windows sources include breaks their build (a HUD field was renamed `nearness` for it).

* The top-level project builds the game with `mingw-i686.cmake`. Its ExternalProject builds
  `port/build-win32/gpu/xsg-gpu.exe` with `mingw-x86_64.cmake`, and copies `SDL3.dll` next to it.
* SDL3 is the official MinGW devel release, **3.4.20**
  (`SDL3-devel-3.4.20-mingw.tar.gz`, sha256 `d2d3bf3f…cd9ed`). It is unpacked in
  `.work/tools/SDL3-3.4.20/`, outside git; override the location with `-DXSG_SDL3_DIR=<…>/x86_64-w64-mingw32`.
* Shaders are compiled by the build machine's `glslc`, as on Linux.
* The MinGW runtime (libgcc, libstdc++, winpthreads) is linked statically. The executables import
  only system DLLs, the UCRT, winmm and `SDL3.dll`. The Vulkan loader (`vulkan-1.dll`) is loaded at
  run time.
* The xsg-gpu project also builds on its own:
  `cmake -S port/gpu -B port/build-win64 -DCMAKE_TOOLCHAIN_FILE=$PWD/port/cmake/mingw-x86_64.cmake`.

Linux is unchanged. Every Windows path is under `if(WIN32)` / `#ifdef _WIN32`, or in files only
the Windows build uses. The Linux build also needs `XSG_GAME_DIR`'s `extracted-iso/IOP/*.IRX` at
build time (the default is `<repo>/game`). If that directory is missing, `iop_sound_data.S` has no
rule. Point `-DXSG_GAME_DIR` at the real folder.

## Running

Unpack the zip anywhere and start `xsg.exe`.

* Default locations: settings in `%APPDATA%\xsg\settings.ini`, mods in `%APPDATA%\xsg\mods` (and `mods\`
  beside `xsg.exe`), the PC saves in `Xenosaga Episode I Redux` in the user's Saved Games folder (`[game] save_dir`),
  the memory card in `%LOCALAPPDATA%\xsg\mc0`, the pipeline cache, the
  engine's surfaces, the art and the enemy book's sheets (`book\`) in `%LOCALAPPDATA%\xsg\cache`,
  screenshots and photo-mode pictures in `xsg` in the user's Pictures folder (`[game] screenshot_dir`): the one
  the shell names (`SHGetKnownFolderPath`), so a folder OneDrive or the user moved, else `%USERPROFILE%\Pictures`.
  `XSG_CONFIG` overrides the settings file.
* Windows paths in settings.ini, e.g. `iso = D:\Games\xenosaga.iso`.
* With no `[debug] log_file`, the log goes to `xsg.log` next to settings.ini (the console closes with the
  game); xsg-gpu writes into it too.

## Design

### PS2 RAM at fixed low addresses

The decompiled code uses PS2 addresses as host pointers. It needs EE RAM at
0x10000-0x2000000, plus two aliases of the same memory at 0x20000000 and 0x30000000 (the
uncached views, e.g. sef's `atanTbl_0 = 0x2040FAC0`).

In a Windows process, the heap, the main stack and the NLS tables land at low addresses
(0x110000 and up) before any of the program's code runs. They are already there when
`CREATE_SUSPENDED` returns, so a launcher that does `VirtualAllocEx` on a suspended child fails
with error 487. Only the main executable's image is mapped earlier than those. Hence:

* **`xsg.exe` is a stub** (`runtime/win32/stub.c`):
  * no CRT, no relocations, image base **0x10000**;
  * a 32 MB bss array makes its image span the whole RAM range;
  * it imports `xsg.dll`, and its entry point calls `xsg_win32_start`.
* **`xsg.dll`** holds the game and runtime. It is linked at a fixed **0x40000000** with no
  relocation section, so the absolute `--defsym` PS2 addresses can never be rebased.
* **`xsg_win32_start`** (`runtime/win32/platform_win32.c`):
  * notes the exe path, sets binary file mode and `timeBeginPeriod(1)`, then runs the usual `main()`;
  * when that main maps memory, it unmaps the stub's image (`NtUnmapViewOfSection`) and maps one
    pagefile-backed section three times: at 0x10000, 0x20010000 and 0x30010000, the same as the
    Linux memfd.
  * Nothing else runs at that moment, so nothing can take the range in between.
  * EE hardware, VU, GS privileged registers and the scratchpad come from `VirtualAlloc` at their
    fixed addresses.
  * Failures print which allocation is in the way.
* Holds on Windows 11 (WOW64): nothing else takes the range, and the game runs on the alias views.

### Linking (`scripts/link_xsg.py --target pe`)

The ELF pipeline is reused as-is: per-unit `ld -r`, globalized statics, overlay tables, localized
overlay clashes, defsyms, trampolines and autostubs. It runs on COFF objects with the
`i686-w64-mingw32-` binutils. PE-specific steps:

* **Underscores.** i386 COFF prefixes C names with `_`. Names read from `nm` drop it, and names
  written to symbol lists, `--defsym` and the generated assembly get it back (`sym()`).
* **`__asm__("name")` aliases** are emitted verbatim by GCC. They are renamed to `_name`: every
  bare identifier, plus `_`-led names found in the sources.
* **The data assembly from `gen_host_data.py`** is rewritten (`coff_source()`): `.type`/`.size`
  dropped, `"dw"`/`"bw"` section flags, prefixed symbols.
* **No weak definitions** (`scripts/coff_weak_defs.py`). A COFF weak external points at its default
  by symbol index, and `ld -r` does not renumber that index; `RssdWork` resolved into `.text`. A weak
  label that the C defines becomes a local label; any other becomes a plain global.
* **The IOP sound driver** is compiled with `-fno-leading-underscore` and prefixed `_ssdiop_`
  through `--redefine-syms` (`scripts/coff_prefix_symbols.py`). `objcopy --prefix-symbols` also
  renames COFF section symbols, which breaks relocations against static data.
* **Smaller fixes:**
  * The PS2 `main` overlay-table entry maps to `xsg_host_main`.
  * `__executable_start` is defined as the DLL's `__ImageBase`, and `etext` comes from the default
    script.
  * `bcopy` is supplied, since only glibc has it.
  * `gen_vu0_microcode.py` emits `XSG_SYM()`-prefixed `.set` labels.
  * `gen_iop_sound_data.py` guards its GNU-stack note with `#ifdef __ELF__`.
* **Linux i386 ABI for game code.** Game C and the IOP driver are compiled with `-mno-ms-bitfields
  -mno-align-double -fpcc-struct-return`, so `long long`/`double` struct members are 4-aligned,
  bitfields use the GCC layout, and structs are returned in memory. The runtime keeps the MinGW
  defaults, because it shares `struct stat` and similar structs with the CRT; runtime C and C++
  only add `-mno-ms-bitfields`.
* **`-faligned-new=8` for the runtime C++.** The 32-bit CRT's malloc aligns to 8, but GCC assumed
  16 for `operator new`; `vu1.cpp`'s 16-byte `DP` faulted on `movaps`.

Result: 502 overlay symbols scoped, 87 defsyms, 76 trampolines, 1 function stub and 2 data stubs,
the same counts as the Linux link.

### Platform layer

* `runtime/win32/xsg_win_compat.h` is force-included into the runtime. It covers `mkdir`,
  64-bit `pread`, `pipe2`, `O_CLOEXEC`, `fcntl`, `gmtime_r`, `aligned_alloc`, and a
  **high-resolution `clock_nanosleep`/`nanosleep`**: a high-resolution waitable timer, then a
  yield loop for the last millisecond. This drives vblank pacing and the sound clock.
* `runtime/win32/include/` holds shim headers (`dlfcn.h`, `execinfo.h`, `elf.h`, `fnmatch.h`,
  `spawn.h`, `sys/wait.h`). `platform_win32.c` implements them: `backtrace` via
  `RtlCaptureStackBackTrace`, `posix_spawn`/`waitpid`/`kill` over `CreateProcess` (used to
  start xsg-gpu), and `fnmatch`.
* **EE threads** (`kernel.c`) are fibers instead of ucontexts: 1 MiB reserve,
  `FIBER_FLAG_FLOAT_SWITCH`. The calls go through `platform_win32.c`, because `<windows.h>` clashes
  with the EE kernel's names (`CreateThread`, …).
* **Crashes:** a vectored exception handler logs the exception, `eip`, `esp`, `[esp]` and a
  stack scan of `.text` words. Resolve them with `addr2line -f -e xsg.dll`.
* **`[debug] timeout`** runs on a watchdog thread.
* **xsg-gpu IPC** (`runtime/xsg_win32_ipc.h`, shared by both processes):
  * The shared memory is an inheritable pagefile mapping. Its handle value is `argv[1]` (Linux
    passes fd 3), with `--parent=<pid>`.
  * Windows has no cross-process futex, so each shared word gets a named auto-reset event,
    `Local\xsg-gpu-<pid>-<offset>`. The waiter-flag protocol is unchanged.
  * xsg-gpu runs in a kill-on-close job object, which replaces `PR_SET_PDEATHSIG`. It also checks
    the parent process handle, which replaces `getppid()`.
  * The `gpu_ipc.h` layout is unchanged: only 32-bit fields, so the static_asserts still hold
    on Win64.
* **Paths:** `settings.c`, `memcard.c`, `mods.c`, `pcmenu/pm_save.c`, `menu/cfg.cpp`, `pcui/art.cpp`,
  `engine/eg_surface.cpp`, `engine/eg_book.cpp`, `menu/menu.cpp` and the pipeline cache use the folders
  listed under Running. `rename()` over an existing file goes through `MoveFileEx` with
  `MOVEFILE_REPLACE_EXISTING` on the xsg-gpu side (`gpu/xsg_win_compat.h`, `gpu/win_files.cpp`); `pm_save.c` calls
  `MoveFileExW` itself. Both try again for up to 200 ms while a virus scanner or the indexer holds the file.
* **UTF-8 as the code page.** The paths are UTF-8 strings everywhere: `pm_save.c`, `mods.c` and the enemy
  book (`std::filesystem::u8path`) turn them into wide strings as UTF-8, the rest hand them to `fopen`,
  `getenv` and `mkdir`, which use the ANSI code page. Both exes carry a manifest
  (`port/packaging/windows/xsg.manifest`, through `xsg.rc.in`) with `activeCodePage` UTF-8, so on Windows 10
  1903 and later the two are the same and a user name such as `José` or `山田` gives one folder on both
  sides. Before that manifest, a name outside the system code page turned `%APPDATA%` into `?` and nothing
  was found. A `settings.ini` written by an older build with a non-ASCII path in the system code page is
  not read as UTF-8: that disc has to be chosen once more.

### The processor

SSE4.1 (Intel Core 2 of 2008, AMD of 2011): `vu1.cpp`, `ipu.cpp` and xsg-gpu are built for it. `platform_win32.c`
asks for it in the first constructor of `xsg.dll` and says so in a message box; the static constructors of those files
use it already, so neither `stub.c` nor `host_main.c` would be early enough.

### Not on Windows (logged instead)

* the SIGPROF sampling profiler (`[debug] prof`);
* ALSA output (`audio.c`: sound goes through xsg-gpu and SDL3 anyway);
* the `[debug] stream` FIFO.

## Game bug found by this port

`InitUwamono` (`src/main/init_uwamono_sys.c`) passes a 0x3C-byte local `InitUwamonoQuery` to
`UnduParamInit`, which fills a whole 0x4C-byte `UnduQuery`. The 64-bit `includedAttributes` ends 4
bytes past the copy. On Linux that lands in frame padding; MinGW's frame keeps the saved `ebx`
there, so `MAP_updateUnit` crashed when MC_KOU01 loaded. The struct is padded under `PORT_HOST`
only; the PS2 build is untouched. 19 other `UnduParamInit` callers have not been audited.

## Packaging (phase 2): `Xenosaga_Episode_I_Redux-Windows.zip`

`port/packaging/make_windows_zip.sh --build` configures and builds `port/build-win32-pkg` with
`-DXSG_PACKAGED=ON`, then packs `<repo>/Xenosaga_Episode_I_Redux-Windows.zip` (about 7 MB). See
[PACKAGING.md](PACKAGING.md#windows-zip). `XSG_PACKAGED` compiles no source-tree or build-tree path
into the binaries:

* the default game dir is empty, so a fresh install always shows the first-run setup screen;
* the prompt icons are found relative to `xsg-gpu.exe` (`ui/prompts.cpp`): `<exe dir>/../share/xsg/prompts`;
* the shot dir defaults to `shots`.

`XSG_GAME_DIR` then only tells the build where to read the IOP modules.

The stub and xsg-gpu.exe carry an icon (`port/packaging/xsg.svg` rendered with ImageMagick), a
version resource and the manifest above (`port/packaging/windows/xsg.rc.in`, `resources.cmake`). The `.rsrc` section sits
after the stub's reservation (0x2001000).

What the zip does on a first start (found in the early tests of 2026-11; the setup screen itself was
checked on Linux on 2026-12-25, [SETUP.md](SETUP.md)):

* No settings: `[setup] No disc image found`, and the setup screen appears
  (`screenshots/windows_zip_setup.png`). "Choose disc image…" opens the Windows common file dialog
  through SDL (`screenshots/windows_zip_file_dialog.png`), starting in `%USERPROFILE%`. The start
  folder is passed with backslashes; with forward slashes the dialog took it as a file name.
* With `[game] iso` set in `%APPDATA%\xsg\settings.ini`: boots to the title
  (`screenshots/windows_zip_title.png`). SLUS_204.69 is read from the disc image. The memory card
  is in `%LOCALAPPDATA%\xsg\mc0` and the pipeline cache in `%LOCALAPPDATA%\xsg\cache\pipeline_cache.bin`.

## Left for phase 2 (packaging) and later

* **Done in phase 2:** the zip, the exe-relative prompt icons, and the setup screen with the
  native file dialog (above).
* **Real Windows:**
  * the zip's first start on a clean Windows (no settings, the setup screen, the file dialog): the
    check on `t3box1` was left out four times on 2026-12-25, its desktop was in use each time (see
    [TODO.md](TODO.md#windows));
  * achievements (WinHTTP, DPAPI) and mods: they compile since 2026-12-25, but have not run on Windows;
  * Defender may scan the 21 MB DLL;
  * code-signing.
* **Open:** audit the other `UnduParamInit` callers' local query sizes, and mixed-layout structs
  between game and runtime if any carry `long long`/`double` fields.
