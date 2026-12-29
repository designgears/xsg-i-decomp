# Packaging: one AppImage (Linux), one zip (Windows), one app (macOS)

`port/packaging/make_appimage.sh` packs the built port (`port/build`) into
`Xenosaga_Episode_I_Redux-x86_64.AppImage`, which runs on a typical x86-64 Linux desktop
with Vulkan, including one with no 32-bit (multilib) libraries installed.

## No game data in the package

`xsg` and `xsg-gpu` hold the decompiled code and the *layout* of the game's data
(labels, sizes, pointer words), but none of the game's bytes: those are copied from
the player's disc image at start-up ([DATA.md](DATA.md)). Building needs no game
files, so the packages can be built anywhere, CI included (`.github/workflows/release.yml`),
and published. The game reads your ISO at run time (`[game] iso` in
`~/.config/xsg/settings.ini`, or the first-run setup screen). The script refuses to
pack anything that looks like game data (`*.iso`, `*.bin`, `*.img`, `*.chd`, `*.7z`,
`SLUS_*`, `*.irx`, `*.pss`, `*.elf`, or any file over 60 MB).
The one exception is `uncensored/3039C_un.pss` (below), which you add yourself; a
package with it is not for publishing.

## Patched images (fan translations, undubs)

The port checks the program files it copies data from (`SLUS_204.69`, the `OV*.OVL`
overlays, `IOP/SSD.IRX`, `IOP/RSSD.IRX`) against the US release's sha256; if one differs
the setup screen says so (the log names the file) and offers to start it anyway (SETUP.md). Everything else on the image (scripts, text and
texture archives, movies, audio) is read as it is, so a translation that changes only
those works with no setting.

A fan translation distributed as a whole patched image usually also patches the program
files. If it keeps their size (text patched in place), `[game] modified_disc = 1` (set by the
setup screen's Start the game, or by hand) uses them anyway: the data the port copies sits at the same offsets, so translated tables and menu
text come along. The rebuilt code itself is still the US release's, so code changes a
patch makes (a new font routine, variable-width text) do not carry over. A program file
of a different size is still refused.

## The uncensored 3039C scene

`[game] uncensored` (Settings → Game → Uncensored 3039C, MENU.md) plays `3039C_un.pss` in
place of the disc's `movie\mpeg2\3039C.pss`. Nothing else can be swapped. The file must be a
PS2 `.pss` like the disc's (MPEG-2 video, SShd ADPCM audio). Ours is the Japanese release's
uncut 3039C with its audio replaced by the US release's English: the picture, which carries
Japanese subtitles, is untouched, so it plays exactly as the disc's movie does.

`3039C_un.cap` next to it holds the English subtitles (UTF-8, the layout of the game's own movie
captions: `m:s:f<tab>text`, time in pictures at 30 a second, `\` a line break). With `[game]
uncensored_subs` on, `GameMpeg2Play` opens them through `disc.c xsg_movie_caption_open` and reports its
picture count every frame (`xsg_movie_caption_frame`); the current line goes to xsg-gpu (`GpuMouse
g_caption`), which draws it centred at the top of the picture in the modern UI's font. The game's own
caption printer is not used: no US movie has captions, and its font draws English spaces and
punctuation as Japanese glyphs.

* Put it in `game/uncensored/3039C_un.pss` (git-ignored, like all of `game/`; or
  `$XSG_GAME_DIR/uncensored`). Both packaging scripts pack that folder as `uncensored/` at
  the package root: the AppImage's root, or next to `xsg.exe` in the zip. Without the file
  the folder is packed empty. The game-data refusal skips exactly that one path.
* The game looks for it (`disc.c xsg_cd_stream_override`) in `[game] uncensored_dir` when
  set, else in `<dir of the executable>/uncensored` (zip), `<dir of the executable>/../../uncensored`
  (AppImage: `/proc/self/exe` is the loader in `usr/bin`), `uncensored` beside the Mac app or the AppImage file
  (the Mac app is not packed with it: a file added inside the app would break its signature), then
  `<game_dir>/uncensored` (dev builds). Turning the toggle on with no file found logs where it looked and plays the disc's.
* A package with the file in it contains game data from another release of the game: keep it
  to yourself like the rest of the package.


## Build it

```sh
cmake --build port/build -j16              # or pass --build (takes /tmp/xsg-build.lock)
port/packaging/make_appimage.sh            # -> ./Xenosaga_Episode_I_Redux-x86_64.AppImage
port/packaging/make_appimage.sh --out /tmp/x.AppImage --keep-appdir
```

The script downloads two tools on first use to `.work/tools/appimage/` (not tracked)
and checks their sha256: appimagetool **1.9.1** and the type2 runtime
**20251108**, both from the official AppImage GitHub releases. The AppDir is built
in `<build>/appimage/AppDir` (beside the build, so two checkouts can package at once) and removed
afterwards unless you pass `--keep-appdir`.

For a package to hand out, pack a tree configured with `-DXSG_PACKAGED=ON` (no source or build path
compiled in; see the Windows zip below), e.g. `port/build-pkg`: `XSG_BUILD=port/build-pkg
port/packaging/make_appimage.sh`. `.work/linux/appimage.sh [OUT]` (outside git) configures, builds and
packs that tree, through the build queue.
Packaging needs the host's 32-bit glibc (`lib32-glibc`, `lib32-gcc-libs`), because
the libraries are copied from there. Running the AppImage doesn't need them.

Without FUSE, run it with `--appimage-extract-and-run` or `APPIMAGE_EXTRACT_AND_RUN=1`.

### The 64-bit game in the AppImage (`--game64`)

A Linux tree also has the 64-bit game ([X32.md](X32.md)), `<build>/x32/xsg`, when clang, lld and LLVM 23 were found
at configure time (`XSG_X32`, on by default then; Arch packages `clang lld llvm`). It is the game: `make_appimage.sh`
packs it as `usr/bin/xsg64` next to the 32-bit game whenever it is built (`--game64 beside`); `--game64 only` packs it
alone, with no 32-bit loader or libraries (and then the host needs no 32-bit glibc to package either), and
`--game64 none` leaves it out.
`.work/linux/appimage.sh` does either with `X32=beside` or `X32=only`.

The 64-bit game runs as the 32-bit one does: through a copy of the bundled 64-bit loader in `usr/bin`
(`ld-linux-x86-64.so.2 --library-path usr/lib64/glibc`), so `/proc/self/exe` is in `usr/bin`, the renderer is
found as `gpu/xsg-gpu`, and it needs neither a library of the host nor a glibc as new as the build machine's.
It needs only the glibc set: it brings its own C library (`port/x32/libc`), and the packer refuses any other
`NEEDED`. AppRun starts it whenever it is packed; `XSGPKG_GAME64=0` starts the 32-bit one instead, to compare
(`XSGPKG_`, not `XSG_`: the game reports every `XSG_` variable it does not read as ignored). It does not fall back
to the 32-bit game when the 64-bit one fails: AppRun `exec`s the game, and a game that ends early cannot be told
from one the player quit.

## What's inside

```
AppRun                          runs usr/bin/xsg64 when packed, else the bundled 32-bit loader on usr/bin/xsg
usr/bin/xsg64                   the 64-bit game (--game64, the default when built; see above)
usr/bin/xsg                     the 32-bit game (i386, non-PIE, debug info stripped)
usr/bin/ld-linux.so.2           32-bit glibc loader (next to xsg on purpose, see below)
usr/lib32/                      32-bit libc, libm, libstdc++, libgcc_s, + libpthread/libdl/librt/...
usr/bin/gpu/xsg-gpu             shell wrapper: the path the game spawns
usr/libexec/xsg/xsg-gpu         the real renderer (x86-64, debug info stripped)
usr/lib64/libSDL3.so.0          always used
usr/lib64/cxx/                  libstdc++, libgcc_s (+ VERSION: highest GLIBCXX_)
usr/lib64/glibc/                64-bit loader + libc set (+ VERSION)
usr/share/xsg/                  port/assets: prompts/ (input prompt icons, CC0), sr/ (the
                                upscaler's weights for [renderer] textures = enhanced), lang/ (TRANSLATING.md)
usr/share/licenses/xsg/         the licences of all that is inside (see Licences below)
uncensored/                     3039C_un.pss + 3039C_un.cap when game/uncensored has them (see above), else empty
xsg.desktop, xsg.png, .DirIcon  original icon (port/packaging/xsg.svg), no game art
```

Debug info is stripped from the bundled copies only (`strip --strip-debug`, which
keeps the symbol tables for backtraces). `port/build` keeps `-g`. The AppDir is 63 MB
before stripping and 29 MB after, and the AppImage (zstd squashfs) is about 13 MB.

Vulkan is never bundled: libvulkan, the ICDs and the GPU driver always come from
the host. Neither is a 32-bit libasound (the game's optional
ALSA path, normally unused because audio goes through xsg-gpu/SDL3).

## How it runs

**The game (32-bit).** AppRun runs
`usr/bin/ld-linux.so.2 --library-path usr/lib32 --argv0 xsg usr/bin/xsg`, so no host
32-bit library is used and no `LD_LIBRARY_PATH` is set. Its child (xsg-gpu)
gets the user's environment unchanged. Started this way, `/proc/self/exe` is
the loader, not `xsg`. That's why the loader sits in `usr/bin`:
`gpu_client.cpp DefaultBin()` resolves `<dir of /proc/self/exe>/gpu/xsg-gpu`, which
is `usr/bin/gpu/xsg-gpu`. "Restart now" (`Restart()`) `execv`s `/proc/self/exe`
with `/proc/self/cmdline`, which is the loader with its full argument list, so it
runs the same command again.

**The renderer (64-bit).** `usr/bin/gpu/xsg-gpu` loads host libraries into its own
process: libvulkan and the driver, plus whatever SDL3 opens (Wayland/X11, PipeWire).
Those need a glibc at least as new as the one they were built against, so the
wrapper picks the newer glibc:

* glibc: the host's (`/lib64/ld-linux-x86-64.so.2`) when its version is at least
  the bundled one, else the bundled loader and libc set in `lib64/glibc`;
* libstdc++/libgcc_s: the bundled pair unless the host's libstdc++ has a higher
  `GLIBCXX_` version;
* SDL3: always the bundled one.

libcurl (achievements) is neither bundled nor linked: `pcui/ach_net.cpp` opens the host's `libcurl.so.4`
when the achievements' network starts. The host's copy finds the host's certificates (a bundled one would look
where the build PC keeps them), and a host without it still runs the game, with no achievements (`[ach] no
libcurl.so.4` in the log).

It also uses `--library-path`, never `LD_LIBRARY_PATH`, and sets `SDL_APP_ID=xsg-gpu`
(the window class) unless you've already set it. For testing,
`XSGPKG_GLIBC=host|bundled` forces the glibc choice, and `XSGPKG_DEBUG=1` logs it.
These variables are read by the wrapper only, not by the port. The port reads only
`XSG_CONFIG` and warns about any other `XSG_*` variable.

The binaries are built on the packaging host (here Arch, glibc 2.44). They need
`GLIBC_2.43`, which the bundled glibc provides on older hosts.

## Tested (2026-11)

* Arch/Hyprland, NVIDIA + RADV: reaches the title. The game maps only bundled
  libraries (`/proc/PID/maps`).
* The same desktop under `bwrap --tmpfs /usr/lib32`, so there's no host 32-bit
  loader or libraries, with `XSGPKG_GLIBC=bundled`: reaches the title. `LD_DEBUG=libs`
  shows no host lib32 path.
* `debian:bookworm-slim` container (glibc 2.36, no lib32, no Vulkan): the game boots
  from the ISO to `main()`, and xsg-gpu starts on the bundled glibc 2.44, then stops
  at "no Vulkan loader" as expected.
* 2026-12-25, `--game64`: in an `ubuntu:24.04` container (glibc 2.39, no `/lib/ld-linux.so.2`, no lib32, no
  Vulkan), the `only` AppImage (15 MB) and the `beside` one (20 MB) with `XSGPKG_GAME64=1` boot the 64-bit game
  from the disc to `main()` (its function addresses are tokens, `0x0400xxxx`); `beside` without it starts the
  32-bit game, which needs no lib32 there either. Both stop at "no Vulkan loader", as a container must. On
  CachyOS in a hidden KWin, the `only` AppImage reaches the field in full screen and opens the menu, the same
  picture as the 32-bit game. A kernel without IA-32 emulation (the case for which AppRun picks it alone) was
  not at hand.
* 2026-12-25, after New Game+, the randomizer, the enemy book, the music player, photo mode and the new
  engine as default were merged: the AppImage (16 MB, 238 files) holds no debug info and no build path, and,
  started in a hidden KWin, reaches the field in full screen and opens the game's menu.
* 2026-12-25, CachyOS, a packaged tree (`port/build-pkg`), the AppImage copied to a folder of its own
  and started with an empty home in a KDE (KWin) Wayland session: the setup screen comes up, "Select
  disc image" opens the KDE file dialog through the portal, a wrong file is refused, the right one is
  saved as `[game] iso` and the game boots; prompt icons show ([SETUP.md](SETUP.md)).
* 2026-12-25, the AppImage of a packaged tree (20 MB, both games, the 64-bit one started) in three clean containers,
  each with only Mesa's Vulkan driver installed and the Raphael iGPU's render node passed in (`--device
  /dev/dri/renderD128`), `APPIMAGE_EXTRACT_AND_RUN=1`, `[debug] headless = 1`: `debian:12-slim` (glibc 2.36, Mesa
  22.3.6), `ubuntu:24.04` (2.39, Mesa 25.2.8) and `fedora:latest` (Fedora 45, 2.44, Mesa 26.3.2) each reach the title by vblank 1300
  (the picture the same in all three) and run on to the logos again, until `[debug] timeout` ends them. Lavapipe
  was listed in each but not used.

## Licences

`port/packaging/licenses.sh OUT BUILD SDL_LICENSE linux|windows` writes the licences of everything a package
holds into `usr/share/licenses/xsg/` (AppImage) or `licenses\` (zip), and both packers call it; it stops the
packing when a text is missing. Inside: the project's own license (`LICENSE` and
`NOTICE.md` of the repository), `THIRD_PARTY.md` (the list, `port/third_party/THIRD_PARTY.md`), the full
LGPL-3.0 and GPL-3.0 for paraLLEl-GS, the MIT, BSD, zlib and OFL texts of Granite, volk, Dear ImGui, the fonts
and icons, SDL3, rcheevos, libchdr, LZMA SDK, zstd and the code taken from other ports; on Linux also glibc's
LGPL-2.1 and GCC's runtime exception, on Windows the MinGW-w64 runtime's. `SOURCES.txt` says where the sources
of the game (with its commit) and of the LGPL parts are: paraLLEl-GS at the commit `port/gpu/CMakeLists.txt` pins, with the changes it applies
(`-DXSG_PGS_SOURCE_DIR` builds with a changed copy), glibc's version and its place in the AppImage, the
AppImage runtime.

## Known gaps

* An AppImage packed from `port/build` (not packaged) has the repo's paths compiled in: on another
  machine it finds its prompt icons and upscaler weights in `$APPDIR` all the same, but its default
  game dir is the build machine's. Hand out one packed from a `-DXSG_PACKAGED=ON` tree.
* `ps`/`top` show the game as `ld-linux.so.2` and the renderer as
  `ld-linux-x86-64.so.2` (the loader is the executable).
* The `XSG_GPU_BIN` column in `xsg_settings_table.h` is no longer read. Only
  `[debug] gpu_bin` in the ini overrides the renderer path.


## Windows zip

`port/packaging/make_windows_zip.sh` packs the MinGW cross build ([WINDOWS.md](WINDOWS.md)) into
`Xenosaga_Episode_I_Redux-Windows.zip`. The same rules apply as for the AppImage: your copy only, and no
game data (the same refusal list, plus `*.ovl`, with the same `uncensored/3039C_un.pss` exception).

```sh
XSG_GAME_DIR=$PWD/game port/packaging/make_windows_zip.sh --build   # configure+build port/build-win32-pkg (XSG_PACKAGED=ON)
port/packaging/make_windows_zip.sh --out /tmp/x.zip --keep-dir      # pack an existing build
```

`--game64 <x32-win>/xsg64.exe` packs the 64-bit game (X32.md, On Windows) as `xsg.exe`, the one a player starts,
and the 32-bit game as `xsg32.exe` beside it (with `xsg.dll`), each stripped by its own kind of PE, with a README
paragraph saying both share their folders and that `xsg.exe --selftest` checks the 64-bit one. An install whose
`xsg.exe` was the 32-bit game goes on with the new one: nothing is found by the program's name. The release job and
`.work/linux/winbuild.sh` pack it so (2026-12-25: the zip 14 MB instead of 11; the 64-bit game imports
only the UCRT, `KERNEL32`, `SHELL32`, `ole32`, `WINMM`, `WS2_32` and `api-ms-win-core-synch`; `licenses/` has
`MinGW-w64-runtime.txt` for its winpthread; no path of the build machine in it).

```
Xenosaga_Episode_I_Redux/
  xsg.exe                 the 64-bit game (--game64; static, icon + version resource)
  xsg32.exe               with --game64 (else xsg.exe): stub at image base 0x10000 (reserves PS2 RAM;
                          icon + version resource) that loads xsg.dll
  xsg.dll                 the game and runtime (32-bit)
  gpu/xsg-gpu.exe         the renderer (64-bit; icon + version resource)
  gpu/SDL3.dll            SDL 3.4.20 (official MinGW release)
  share/xsg/              port/assets, found relative to xsg-gpu.exe: prompts/ (input prompt icons,
                          CC0), sr/ (the upscaler's weights), lang/ (the interface's languages)
  uncensored/             3039C_un.pss + 3039C_un.cap when game/uncensored has them, else empty
  licenses/               the licences (see Licences above), SOURCES.txt with CRLF
  README.txt
```

* The MinGW runtime (libgcc, libstdc++, winpthreads) is linked statically, so no runtime DLL is
  needed. The script still reads every binary's imports (`objdump -p`). Any DLL the MinGW toolchain
  ships (`libstdc++-6.dll`, `libgcc_s_dw2-1.dll` / `libgcc_s_seh-1.dll`, `libwinpthread-1.dll`) is
  copied from the matching 32-bit or 64-bit toolchain; everything else is a system DLL or the UCRT.
* Binaries are stripped of debug info (`strip --strip-debug`; symbol tables stay for crash
  addresses): 77 MB staged becomes 19 MB, and the zip is about 7 MB.
* `-DXSG_PACKAGED=ON` keeps source-tree and build-tree paths out of the binaries (checked:
  `strings` finds none). That means no default game dir, so a fresh install shows the setup
  screen, and the icons are found next to the executable.
* Staged in `<build>/zip/Xenosaga_Episode_I_Redux` beside the build. `.work/linux/winbuild.sh [OUT.zip]`
  (outside git) cross-builds a checkout into the zip in an Arch container ([WINDOWS.md](WINDOWS.md#building)).
* README.txt says where the saves, settings, mods, shader cache and crash reports are (all outside the game's folder,
  so a newer zip unpacked over an older one keeps them), and that the game says why it stopped and writes a report.
  The release notes (`release.yml`, job `release`) say the same for the AppImage.

**Checked before a release** (2026-12-25, the jobs run locally by `.work/tools/builds/ci/run_job.sh linux|windows|
macos-game`): the AppImage 19 MB (both games, `--game64 beside`), the zip 14 MB, the Mac parts 21 MB; no disc file in
any; `grep` for home folders, host and user names finds only the original developers' `host0:/home/xeno/...` paths
the game itself holds, and in the zip's `xsg.dll` the container's own build paths (`/w/port/...`) of libchdr's and
rcheevos's assert messages; every library compiled in has its licence text (libchdr's bundled miniz had none until
then: `licenses.sh` now copies its notice from `miniz.c`). Not built here: the Mac app and its disk image (the `macos`
job needs a Mac).

## Mac app

Apple silicon only (arm64; no universal build). Made in three steps, the first two on Linux:

1. `build_x32.py --target arm64-apple-macos14 --packaged --out port/build/x32mac-pkg --only lower` from the normal
   build (`--packaged`: the two folders an `XSG_PACKAGED` build leaves out, the game folder and the shots folder,
   are left out of the game's IR too) ([X32.md](X32.md#on-the-mac)).
2. `port/packaging/mac_game_parts.sh port/build port/build/x32mac-pkg SDL3_LICENSE OUT`: the game's objects, `gen.s`
   assembled with `clang --target=arm64-apple-macos14`, the alias list, and the licence texts (`licenses.sh … mac`,
   which needs Linux's SPDX texts and the fetched libraries' trees), all in OUT, to be copied to the Mac.
3. On the Mac: `port/x32/link_mac.sh OUT` compiles `port/x32/host` with Apple's clang and links the game
   (`OUT/xsg`); `xsg-gpu` built with `-DXSG_PACKAGED=ON` ([MACOS.md](MACOS.md)); then
   `port/packaging/make_mac_app.sh OUT/xsg GPU_BUILD OUT/licenses [APP]`.

The release workflow does the same: job `macos-game` (the Linux container, steps 1 and 2, SDL3's licence from Arch's
`sdl3` package, byte for byte the one in SDL3-3.4.20.dmg) hands its folder to job `macos` (`macos-15`, Apple silicon),
which fetches CMake 4.5.2, Ninja 1.13.2, SDL3 3.4.20 and the Vulkan SDK 1.4.370.0 by their pinned SHA-256 sums (the
SDK installed headless into the job's folder), and makes `Xenosaga_Episode_I_Redux-macos.dmg` for the release. Tried
(2026-12-25) by running the `macos` job's own steps, as Actions runs them (`.work/tools/mac-game/ci/runjob.py`: the
workflow's and job's environment, `GITHUB_ENV` and `GITHUB_PATH`, `bash -eo pipefail`), on the Mac mini in an empty
folder holding a clean checkout (`git ls-files`, nothing of `.work`) and the `macos-game` folder made here: tools
55 s, the renderer 192 s (its libraries fetched by CMake), the app and disk image 6 s; the app in that disk image
passes `codesign --verify --deep --strict` and its first start as a new owner (below) reaches the title. Not run:
Actions itself, and `macos-game` in a fresh container (its steps are the `linux` job's and the two commands above).
Again on 2026-12-26, from base ce7f2e44, with `macos-game` in a fresh local container (`run_job.sh macos-game`) and the `macos`
job's commands on the Mac mini with its pinned tools (`.work/tools/mac-game/mac-release.sh`): the renderer 164 s, the disk image
18.8 MB, the app 46 MB in 225 files, no disc file, the licence texts with THIRD_PARTY.md and SOURCES.txt, the signature intact, and a
headless start of the program inside the opened image reaches the title. Both programs carried the build machine's folders until then,
in ld64's list of the object files it linked (debug entries): `make_mac_app.sh` strips those (`strip -S`; the symbols stay for crash
reports). The one home folder left is LunarG's own, in the Vulkan SDK's `libvulkan.1.dylib` as it ships.
The stripped app stopped by the planted fault (`[debug] room = shop`, `game_crash = 1500`, headless and silent) writes
its report to `~/Library/Application Support/xsg/crashes` and shows the crash screen, as on Linux, with the game's
function names in the native stack (X32.md, Crash addresses). The AppImage's and the zip's programs have no ld64-style list: `strings` on
`xsg`, `xsg64`, `xsg-gpu`, `xsg.exe`, `xsg.dll`, `xsg32.exe` and `xsg-gpu.exe` finds no `/Users/` and no home folder but the
game's own, only the container's `/w/port/...` assert paths above and MinGW's own `/build/mingw-w64-...` ones.

It makes `Xenosaga Episode I Redux.app`, signed ad hoc (no Apple account), and `Xenosaga Episode I Redux.dmg` (the app and a
link to Applications, made with `hdiutil` without mounting anything). The same rules apply: your copy only, no
game data.

```
Xenosaga Episode I Redux.app/Contents/
  Info.plist              CFBundleIconFile xsg, LSMinimumSystemVersion 14.4
  MacOS/xsg               the game (arm64, the x32 lowering)
  MacOS/gpu -> ../Resources/gpu
  Resources/xsg.icns      port/packaging/xsg.svg, drawn by macOS (sips) at 824 of 1024 pixels, as other apps' icons
  Resources/gpu/          xsg-gpu, the Vulkan loader, KosmicKrisp and MoltenVK with their manifests, SDL3.framework
  Resources/share/xsg/    port/assets (input prompt icons, the upscaler's weights, the interface's languages)
  Resources/licenses/     licenses.sh's texts, THIRD_PARTY.md and SOURCES.txt
```

* The game starts its renderer as `<its folder>/gpu/Xenosaga Episode I Redux`, a link to `xsg-gpu` beside it (else as
  `gpu/xsg-gpu`): macOS names a program without a bundle of its own by the file it was started as, so the menu bar,
  the Dock and the app switcher say "Xenosaga Episode I Redux", not "xsg-gpu". xsg-gpu shows `Resources/xsg.png` as its
  Dock icon (`mac.cpp ShowIcon`, through `SDL_SetWindowIcon`). Tried (2026-12-26, `.work/tools/window/mac/probe*.sh`,
  a one-run agent in the GUI session with no window and no Dock tile): an `Info.plist` section in the binary or beside
  it gives `NSBundle`'s name but leaves `NSRunningApplication.localizedName` "xsg-gpu"; a link, or the file renamed,
  gives "Xenosaga Episode I Redux"; argv[0] alone does not; a nested bundle would too, but changes the layout. The link
  survives `codesign --verify --deep --strict` and the disk image, and the app started headless from the opened image
  runs `…/gpu/Xenosaga Episode I Redux` (`.work/tools/window/mac/start.sh`). Only an eye on the screen can confirm the bold
  name in the menu bar, the Dock tile's name and icon, and that no second tile (the outer app's, bouncing) appears; if
  one does, `LSUIElement` in the outer app's `Info.plist` is the thing to try.
* The renderer's folder lies in `Resources` because
  codesign wants no data files (the drivers' manifests) among the programs in `MacOS`.
* The build folder's `SDL3.framework` has its links resolved; the script makes it a versioned framework again,
  without headers, which codesign needs. It drops `xsg-gpu`'s search path into the SDK.
* Settings, saves and the memory card go to `~/Library/Application Support/xsg`, caches to `~/Library/Caches/xsg`.
* A disc image in the folder holding the app (Applications, say) is found with no setup screen, as one beside the
  AppImage or `xsg.exe`.
* Seen (2026-12-25, Mac mini M1, macOS 27, headless, a stand-in home): `codesign --verify --strict` and
  `hdiutil verify` pass; `spctl` rejects the app (ad hoc, hence step 2 below). Started as the Finder starts it (its
  own path, an empty environment), it shows the setup screen with no disc image chosen, takes the disc image dropped
  on it, starts the game to the title and writes `[game] iso` into `Application Support/xsg/settings.ini`; the second start finds
  the disc through it, and a start with the image beside the app finds that one. The app is 48 MB, the disk image
  20 MB. The game and `xsg-gpu` in it hold no folder of the build machines. The title it reaches is the modern one
  filling the window, the same as Linux's at the same vblank (pictures with the interface, `[debug] shot`: a
  picture taken with `menu_test_set` `SHOT=` leaves the interface out, as F12 does, and shows only the game's 4:3
  frame behind it). Its `Resources/share/xsg` holds the same 183 files as `port/assets` (the texture network, the
  prompts, the licences), byte for byte; the fonts are compiled in.
* A new owner's first start (2026-12-25, the same Mac, `.work/tools/mac-game/mac-newowner.sh`): the app copied with
  `ditto` into a folder with spaces in its path keeps its signature; with an empty home the setup screen says "No disc
  image selected. None was found next to the game, in <the app's folder>"; a 3 MB file named `wrong.iso` dropped on it
  is refused ("wrong.iso is not a disc image. Choose the .iso or .chd made from your Xenosaga Episode I disc …", Start
  stays grey); the disc image dropped (through a link with a space in its name) shows "Found: … (7.9 GB)", Start
  the game saves it as `[game] iso` and the modern title follows. With that image gone, the next start says "The disc
  image can't be found. <path> was moved or deleted. Choose it again.", and Quit ends the game and `xsg-gpu`. Played from New Game on (`playthrough.py`, 6 minutes of game time, 70 s):
  the opening, cf0210, cf9001, cf0230 and cf0240, five fights won, nothing found wrong; the pause screen, a quicksave,
  Quit to desktop by the menu, and Continue from the title loading that save to the same room, place, flags, party
  and items (`xplay.py journey`).

### Opening it from the Finder (not yet done: it needs a window on the Mac's screen)

1. Copy `Xenosaga Episode I Redux.dmg` to the Mac and double-click it; a window shows the app and an Applications folder.
   Drag the app onto Applications, then eject the disk image.
2. In Applications, double-click the app. A disk image copied with `scp` or from a USB stick is not marked, and
   the app opens at once. One that was downloaded (a browser, Mail or AirDrop mark it) meets Gatekeeper, because
   the app is signed ad hoc and not by a developer Apple knows (`spctl --assess` says "rejected"; `codesign -dv`:
   `Signature=adhoc`, no team). What the owner sees, in macOS 15 and later (Apple's documented behaviour; not seen
   here, as it needs a window):
   * "“Xenosaga Episode I Redux” Not Opened. Apple could not verify “Xenosaga Episode I Redux” is free of malware that may harm
     your Mac or compromise your privacy." with Done and Move to Trash. Click Done. (Control-click > Open no longer
     gets past it.)
   * Open System Settings > Privacy & Security and scroll down to "“Xenosaga Episode I Redux” was blocked to protect your
     Mac." Click Open Anyway, then Open Anyway again in the question that follows, and confirm with the Mac's
     password or Touch ID. Only the first start asks; the app then opens like any other.
   * Started from the disk image itself, or from Downloads without moving it first, a marked app runs from a
     hidden read-only copy (App Translocation): a disc image beside it is not found there, and the setup screen
     asks for one. Drag the app to Applications with the Finder first.
   * "“Xenosaga Episode I Redux” is damaged and can't be opened. You should move it to the Trash." means the app's
     signature no longer matches its files: something inside the app was changed or added (put the disc image
     beside the app, never in it). Copy a fresh app from the disk image.
   * In Terminal, `xattr -dr com.apple.quarantine "/Applications/Xenosaga Episode I Redux.app"` takes the mark off, with
     the same result as Open Anyway.
3. Expected: the app's icon (a star in two orbits on dark blue) in the Dock, one window of 1920 x 1080 or the
   screen's size, and the setup screen saying no disc image is selected (none in /Applications). Click Select disc
   image and pick it, or drag it onto the window; the box turns green with "Found: …". Click Start the game: the
   logos, the opening and the title follow, with sound.
4. Quit (Cmd-Q, or close the window): both processes end (Activity Monitor shows no `xsg` or `xsg-gpu`). The next
   start goes past the setup screen straight to the logos. `~/Library/Application Support/xsg` holds `settings.ini`
   and `saves`.
5. Once, what a Mac user expects (2026-12-25; read in the code and SDL's, not seen, as each needs a window):
   * The app menu's items read Xenosaga Episode I Redux (About, Hide, Quit): `xsg-gpu` names itself with `SDL_SetAppMetadata`
     before `SDL_Init`, and SDL's `GetApplicationName` (SDL_cocoaevents.m) takes that before any Info.plist. The bold
     name beside the Apple menu and the Dock's come from the process, not from SDL: xsg-gpu lies outside
     `Contents/MacOS` with no Info.plist of its own, so they may read `xsg-gpu` (a small bundle of its own around it
     would name it). Cmd-Q is SDL's `terminate:`, which only queues SDL_EVENT_QUIT: the same end as the close button
     (settings and a save being written finished, no question); only Quit to desktop in the game's menu asks first.
   * Cmd-comma opens the System screen (the settings), as Esc and F1 do.
   * Full screen by the green button, Control-Command-F (SDL's Window menu) and Option-Return; Settings > Display >
     Display mode follows each (`SDL_EVENT_WINDOW_ENTER_FULLSCREEN`), and the next start keeps it. F11 reaches the
     game only where macOS does not keep it for showing the desktop (fn-F11 on most Mac keyboards); the Display rows
     say so. F11 and Option-Return go by the window's own state (`SDL_GetWindowFlags`), so after the green button
     the first press leaves full screen (2026-12-26; seen with KWin's own full screen, not yet on a Mac).
   * Retina: the window asks for the screen's pixels (`SDL_WINDOW_HIGH_PIXEL_DENSITY`, `NSHighResolutionCapable`), so
     text and menus should be as sharp as the system's, and Settings > Graphics > Resolution 100 % the screen's pixels.
   * A pad paired in System Settings > Bluetooth (Xbox, DualSense, Switch Pro) is found by SDL with no setup, and the
     prompts change to its buttons.
   * The key hints say Return, Option, Control and Command (`KeyLabel`, the prompts, photo mode), and the Shortcuts list
     names Cmd-comma and fn for the F keys (seen headless: the Display rows and the prompts).
   * Believed, to look at: the Dock may show a second, plain icon for `xsg-gpu` beside the app's, since the window
     belongs to that helper and not to `MacOS/xsg`; with natural scrolling the wheel zooms the other way in photo mode
     and the third-person camera (`wheel.direction` is not read).
