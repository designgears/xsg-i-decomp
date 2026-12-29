#!/usr/bin/env bash
# licenses.sh OUT BUILD SDL_LICENSE [linux|windows|mac]: the licence texts of everything a package carries, into OUT
# (a package's licenses/ folder), for make_appimage.sh, make_windows_zip.sh and make_mac_app.sh (mac: run on Linux,
# where the game is lowered, and the folder handed to the packager on the Mac).  BUILD is the build folder: the
# fetched libraries (paraLLEl-GS, rcheevos, libchdr) are found in it.  SDL_LICENSE: the licence of the SDL3 that
# is bundled.  A text that cannot be found stops the packaging: a package without its licences must not go out.
# What each component is and how it is used: THIRD_PARTY.md, copied along.
set -euo pipefail
out=$1 build=$2 sdl=$3 os=${4:-linux}
here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
repo=$(cd "$here/../.." && pwd)
spdx=/usr/share/licenses/spdx
mkdir -p "$out"

need() {   # need SRC NAME: SRC copied as OUT/NAME
    [ -n "$1" ] && [ -f "$1" ] || { echo "licenses.sh: no licence text for $2 (${1:-not found})" >&2; exit 1; }
    install -m 644 "$1" "$out/$2"
}
found() {  # found PATH-PATTERN: the first file under BUILD whose path matches (fetched trees lie at different depths:
           # volk's licence is 7 down in a tree CMake fetched, gpu/_deps/parallel_gs-src/Granite/third_party/volk)
    find "$build" -maxdepth 8 -path "$1" -print -quit 2>/dev/null
}
notice() { # notice FILE NAME: the comment that holds a licence notice copied with code into FILE
    [ -f "$1" ] || { echo "licenses.sh: $1 is missing" >&2; exit 1; }
    awk '/\/\*/ { buf = ""; on = 1 } on { buf = buf $0 "\n" } /\*\// && on { on = 0; if (buf ~ /Permission is hereby granted/) { printf "%s", buf; exit } }' "$1" > "$out/$2"
    [ -s "$out/$2" ] || { echo "licenses.sh: no licence notice in $1" >&2; exit 1; }
}
mit() {    # mit NAME "Copyright line": the MIT text for code adapted with its attribution in our headers
    { echo "$2"; echo; sed -n '/^Permission is hereby granted/,$p' "$repo/port/third_party/imgui/LICENSE.txt"; } > "$out/$1"   # (the MIT text as such)
    grep -q 'Permission is hereby granted' "$out/$1" || { echo "licenses.sh: no MIT text for $1" >&2; exit 1; }
}

# The game itself (GPL-3.0), with the notice of the decompilation it grew out of (MIT)
need "$repo/NOTICE.md" NOTICE.md
need "$repo/LICENSE" LICENSE
need "$repo/port/third_party/THIRD_PARTY.md" THIRD_PARTY.md
# The renderer (xsg-gpu)
need "$(found '*parallel_gs*/COPYING.LGPLv3')" paraLLEl-GS.LGPL-3.0.txt
need "$spdx/GPL-3.0-only.txt" GPL-3.0.txt                               # the LGPL-3.0 is the GPL-3.0's terms plus its own
need "$(found '*parallel_gs*/Granite/LICENSE')" Granite.MIT.txt
need "$(found '*Granite/third_party/volk/LICENSE.md')" volk.MIT.txt
need "$repo/port/third_party/imgui/LICENSE.txt" Dear-ImGui.MIT.txt
need "$repo/port/gpu/pcui/fonts/OFL-Barlow.txt" Barlow.OFL-1.1.txt
need "$repo/port/gpu/pcui/fonts/OFL-Fira.txt" Fira.OFL-1.1.txt
need "$repo/port/gpu/pcui/fonts/LICENSE-Phosphor.txt" Phosphor-Icons.MIT.txt
mit TotK-Recomp.MIT.txt "Copyright (c) 2026 Valiantsin Dzerakh"
need "$sdl" SDL3.Zlib.txt
# The game (xsg)
need "$repo/port/third_party/ps2-port-engine-gs/LICENSE" ps2-port-engine-gs.MIT.txt
notice "$repo/port/runtime/spu2_tables.c" ico-pc.MIT.txt
notice "$repo/port/runtime/spu2_libsd_tables.c" ps2-port-engine.MIT.txt
need "$(found '*rcheevos*/LICENSE')" rcheevos.MIT.txt
need "$(found '*libchdr*/LICENSE.txt')" libchdr.BSD-3-Clause.txt
need "$(found '*libchdr*/deps/lzma*/LICENSE')" lzma-sdk.txt
notice "$(found '*libchdr*/deps/miniz*/miniz.c')" miniz.MIT.txt   # libchdr's deflate (CHD's zlib hunks); its notice is in the source
need /usr/share/licenses/zstd/LICENSE zstd.BSD-3-Clause.txt             # libchdr's zstd decoder (zstd: BSD-3-Clause or GPL-2.0)
# Each platform's runtime libraries in the package
if [ "$os" = windows ]; then
    # The MinGW-w64 runtime and winpthreads are linked in statically (libstdc++ and libgcc: GPL with the GCC
    # Runtime Library Exception, which asks for nothing in a program built with them).
    need "$(find /usr/share/licenses/mingw-w64-winpthreads /usr/share/licenses/mingw-w64-crt -name 'COPYING.MinGW-w64-runtime.txt' -print -quit 2>/dev/null)" MinGW-w64-runtime.txt
elif [ "$os" = mac ]; then
    # The app bundles the Vulkan loader and both drivers from LunarG's Vulkan SDK (MACOS.md); the system's libc++
    # and libSystem are not bundled.
    need "$spdx/Apache-2.0.txt" Vulkan-Loader.Apache-2.0.txt
    need "$spdx/Apache-2.0.txt" MoltenVK.Apache-2.0.txt
    mit KosmicKrisp.MIT.txt "KosmicKrisp, part of Mesa (https://mesa3d.org): copyright its authors"
else
    # The AppImage bundles glibc (both sides), libstdc++ and libgcc_s: their licences, and where the sources are.
    need "$spdx/LGPL-2.1-only.txt" glibc.LGPL-2.1.txt
    need "$(find /usr/share/licenses/libstdc++ /usr/share/licenses/gcc-libs /usr/share/licenses/lib32-gcc-libs -name RUNTIME.LIBRARY.EXCEPTION -print -quit 2>/dev/null)" GCC-Runtime-Library-Exception.txt
fi
commit=$(git -c safe.directory="$repo" -C "$repo" rev-parse HEAD 2>/dev/null || true)   # (none in a source archive)
cat > "$out/SOURCES.txt" <<EOF
Where the source code of what is in this package is
===================================================

The game and its renderer (GPL-3.0): https://github.com/designgears/xenosaga-redux${commit:+ at commit $commit}

paraLLEl-GS (LGPL-3.0-or-later), in gpu/xsg-gpu: https://github.com/Arntzen-Software/parallel-gs at the commit
  port/gpu/CMakeLists.txt pins (XSG_PGS_COMMIT).  All changes to it are the patches in port/gpu/CMakeLists.txt
  (its string(REPLACE) and xsg_patch lines, applied to the fetched tree while configuring), published with the
  port's source; there are none besides.  xsg-gpu can be rebuilt against a changed paraLLEl-GS:
  -DXSG_PGS_SOURCE_DIR=<checkout> (port/third_party/THIRD_PARTY.md).
EOF
if [ "$os" = linux ]; then
    cat >> "$out/SOURCES.txt" <<EOF
glibc $(getconf GNU_LIBC_VERSION | sed 's/^glibc //') (LGPL-2.1-or-later), bundled for the game (usr/lib32) and the renderer (usr/lib64/glibc):
  https://sourceware.org/glibc/ .  They are separate files in the AppImage (--appimage-extract): other builds of them
  can take their place, and the renderer uses the system's glibc when that is at least as new.
The AppImage runtime (type2-runtime: MIT; it links libfuse, LGPL-2.1, and squashfuse, BSD-2-Clause):
  https://github.com/AppImage/type2-runtime
EOF
fi
if [ "$os" = mac ]; then
    cat >> "$out/SOURCES.txt" <<EOF
The Vulkan loader (Apache-2.0), MoltenVK (Apache-2.0) and KosmicKrisp (MIT), in Contents/Resources/gpu: unmodified,
  from LunarG's Vulkan SDK for macOS (https://vulkan.lunarg.com); their sources:
  https://github.com/KhronosGroup/Vulkan-Loader, https://github.com/KhronosGroup/MoltenVK,
  https://github.com/LunarG/KosmicKrisp (the commits are in the SDK's VERSIONS.txt).
EOF
fi
[ "$os" = windows ] && sed -i 's/$/\r/' "$out/SOURCES.txt"   # (CRLF for Notepad, as README.txt)
exit 0
