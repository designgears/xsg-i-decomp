#!/usr/bin/env bash
# Package the Windows build of the PC port as one zip: Xenosaga_Episode_I_Redux-Windows.zip.
# See port/docs/PACKAGING.md and port/docs/WINDOWS.md.
#
#   port/packaging/make_windows_zip.sh [--build] [--out FILE] [--keep-dir] [--game64 EXE]
#
#   --build     configure + build the packaged tree first (XSG_PACKAGED=ON: no source-tree
#               paths compiled in), under the build lock
#   --out FILE  output path (default: <repo>/Xenosaga_Episode_I_Redux-Windows.zip)
#   --keep-dir  leave the staging folder in <build>/zip/Xenosaga_Episode_I_Redux afterwards
#   --game64 EXE  pack the 64-bit game (port/x32/build_x32.py --target x86_64-w64-windows-gnu) as
#               xsg.exe, the one a player starts, and the 32-bit one beside it as xsg32.exe (with its
#               xsg.dll), both with the same gpu\ and share\ (port/docs/X32.md)
#
# Env: XSG_WIN_BUILD (default port/build-win32-pkg), XSG_GAME_DIR (build time only: where
# the build reads the IOP modules; default <repo>/game), XSG_PGS_SOURCE_DIR (optional).
set -euo pipefail

cat >&2 <<'EOF'
==============================================================================
 Xenosaga Episode I Redux -- Windows zip packager

 The binaries packed here (xsg.exe/xsg.dll, xsg-gpu.exe) hold the decompiled
 code and the layout of the game's data, but none of the game's bytes: the game
 reads its data from your own ISO at start-up ([game] iso in settings.ini, or
 the first-run setup screen).  If you pack uncensored/3039C_un.pss, that file
 is game data: keep such a package to yourself.
==============================================================================
EOF

here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
repo=$(cd "$here/../.." && pwd)
build=${XSG_WIN_BUILD:-$repo/port/build-win32-pkg}
out=$repo/Xenosaga_Episode_I_Redux-Windows.zip
keep=0 do_build=0 game64=
while [ $# -gt 0 ]; do
    case $1 in
        --build) do_build=1 ;;
        --out) out=$(realpath -m "$2"); shift ;;
        --keep-dir) keep=1 ;;
        --game64) game64=$(realpath -m "$2"); shift ;;
        -h|--help) sed -n '2,16p' "$0"; exit 0 ;;
        *) echo "unknown option: $1" >&2; exit 2 ;;
    esac
    shift
done

P32=i686-w64-mingw32 P64=x86_64-w64-mingw32
for t in $P32-gcc $P64-gcc $P32-objdump $P64-objdump $P32-strip $P64-strip zip; do
    command -v "$t" >/dev/null || { echo "missing tool: $t" >&2; exit 1; }
done

if [ "$do_build" = 1 ]; then
    args=(-G Ninja -DCMAKE_TOOLCHAIN_FILE="$repo/port/cmake/mingw-i686.cmake" -DXSG_PACKAGED=ON
          -DXSG_GAME_DIR="${XSG_GAME_DIR:-$repo/game}")
    [ -n "${XSG_PGS_SOURCE_DIR:-}" ] && args+=(-DXSG_PGS_SOURCE_DIR="$XSG_PGS_SOURCE_DIR")
    (cd "$repo" && cmake -S port -B "$build" "${args[@]}" >&2 &&
        flock /tmp/xsg-build.lock cmake --build "$build" -j"$(nproc)" >&2)
fi

exe=$build/xsg.exe dll=$build/xsg.dll gpu=$build/gpu/xsg-gpu.exe sdl=$build/gpu/SDL3.dll
for f in "$exe" "$dll" "$gpu" "$sdl"; do [ -f "$f" ] || { echo "missing $f (build first, or pass --build)" >&2; exit 1; }; done
file -L "$exe" "$dll" | grep -q 'PE32 .*Intel 80386\|PE32 .*Intel i386' || { echo "$exe/$dll are not 32-bit PE" >&2; exit 1; }
file -L "$gpu" | grep -q 'PE32+ .*x86-64' || { echo "$gpu is not a 64-bit PE" >&2; exit 1; }
if [ -n "$game64" ]; then
    [ -f "$game64" ] || { echo "missing $game64" >&2; exit 1; }
    file -L "$game64" | grep -q 'PE32+ .*x86-64' || { echo "$game64 is not a 64-bit PE" >&2; exit 1; }
fi
grep -q 'XSG_PACKAGED:BOOL=ON' "$build/CMakeCache.txt" 2>/dev/null ||
    echo "warning: $build was not configured with -DXSG_PACKAGED=ON (source-tree paths are compiled in)" >&2

work=$build/zip    # (beside its build: two checkouts may package at once)
stage=$work/Xenosaga_Episode_I_Redux
rm -rf "$stage"
mkdir -p "$stage/gpu" "$stage/share/xsg"

put() { install -m 644 "$1" "$2"; }
# with the 64-bit game, xsg.exe is it (what a player starts, and what an install's old xsg.exe is replaced by:
# the settings and saves do not depend on the name) and the 32-bit one is xsg32.exe, kept to compare with
exe32=$stage/xsg.exe
[ -z "$game64" ] || exe32=$stage/xsg32.exe
put "$exe" "$exe32"
put "$dll" "$stage/xsg.dll"
put "$gpu" "$stage/gpu/xsg-gpu.exe"
put "$sdl" "$stage/gpu/SDL3.dll"
[ -z "$game64" ] || put "$game64" "$stage/xsg.exe"

# ---- MinGW runtime DLLs each binary imports (the default build links them statically,
#      so normally none; a build that links them dynamically gets the right 32/64-bit copies) ----
# A DLL that MinGW ships (libstdc++-6, libgcc_s_dw2-1 / libgcc_s_seh-1, libwinpthread-1, ...) is
# bundled from that toolchain; any other import is a Windows system DLL (or one we ship).
imports() { "$1-objdump" -p "$2" | sed -n 's/^[[:space:]]*DLL Name: //p'; }
mingw_dll() {   # prefix name -> path of the toolchain's copy, or nothing
    local f
    for f in "/usr/$1/bin/$2" "$("$1-gcc" -print-file-name="$2")"; do
        [ -f "$f" ] && { echo "$f"; return; }
    done
    find "/usr/$1" "/usr/lib/gcc/$1" -iname "$2" 2>/dev/null | head -n1
}
bundle_deps() {   # prefix binary destdir
    local p=$1 bin=$2 dest=$3 dll src
    for dll in $(imports "$p" "$bin"); do
        case $dll in api-ms-win-*|xsg.dll|SDL3.dll) continue ;; esac
        [ -f "$dest/$dll" ] && continue
        src=$(mingw_dll "$p" "$dll")
        if [ -z "$src" ]; then
            case $dll in lib*.dll) echo "$bin needs $dll, not found for $p" >&2; exit 1 ;; esac
            continue   # a system DLL
        fi
        echo "bundling $dll ($p) for $(basename "$bin")" >&2
        put "$src" "$dest/$dll"
        bundle_deps "$p" "$dest/$dll" "$dest"
    done
}
bundle_deps $P32 "$stage/xsg.dll" "$stage"
bundle_deps $P32 "$exe32" "$stage"
[ -z "$game64" ] || bundle_deps $P64 "$stage/xsg.exe" "$stage"
bundle_deps $P64 "$stage/gpu/xsg-gpu.exe" "$stage/gpu"
bundle_deps $P64 "$stage/gpu/SDL3.dll" "$stage/gpu"

# ---- runtime data (port/assets): input prompt icons (CC0) and the upscaler's weights (sr/), found
#      relative to xsg-gpu.exe (ui/prompts.cpp, pcui/art.cpp) ----
cp -r "$repo/port/assets/." "$stage/share/xsg/"

# ---- the licences of all that is in the zip (licenses.sh); SDL3's from the SDL3 the build used ----
sdl_dir=$(sed -n 's/^XSG_SDL3_DIR:[A-Z]*=//p' "$build/gpu/CMakeCache.txt" 2>/dev/null)
bash "$here/licenses.sh" "$stage/licenses" "$build" "$(dirname "${sdl_dir:-/nonexistent/x}")/LICENSE.txt" windows

# ---- the uncensored 3039C scene ([game] uncensored, MENU.md): uncensored\ next to xsg.exe,
# with <game dir>/uncensored/3039C_un.pss in it when you have it ----
gamedir=${XSG_GAME_DIR:-$repo/game}
mkdir -p "$stage/uncensored"
if [ -f "$gamedir/uncensored/3039C_un.pss" ]; then
    put "$gamedir/uncensored/3039C_un.pss" "$stage/uncensored/3039C_un.pss"
    echo "packing the uncensored 3039C scene ($(du -h "$stage/uncensored/3039C_un.pss" | cut -f1))" >&2
else
    echo "no $gamedir/uncensored/3039C_un.pss: the uncensored folder is packed empty" >&2
fi
if [ -f "$gamedir/uncensored/3039C_un.cap" ]; then   # its English subtitles ([game] uncensored_subs)
    put "$gamedir/uncensored/3039C_un.cap" "$stage/uncensored/3039C_un.cap"
fi

# ---- strip (the build tree keeps -g); keep the symbol tables for crash addresses ----
before=$(du -sb "$stage" | cut -f1)
for f in "$stage"/*.exe "$stage"/*.dll; do
    if file -L "$f" | grep -q 'PE32+'; then "$P64-strip" --strip-debug "$f"; else "$P32-strip" --strip-debug "$f"; fi
done
for f in "$stage"/gpu/*.exe "$stage"/gpu/*.dll; do "$P64-strip" --strip-debug "$f"; done
after=$(du -sb "$stage" | cut -f1)

cat > "$stage/README.txt" <<'EOF'
Xenosaga Episode I Redux for Windows
====================================

What you need
  - Your own copy of Xenosaga Episode I for the PlayStation 2, North American
    release (SLUS-20469), made into a disc image: an .iso or a .chd file.
    This download holds no game files; the game reads everything from your image.
  - 64-bit Windows 10 or 11, and a graphics card that supports Vulkan 1.1,
    with current drivers.

First start
  1. Unzip the whole folder somewhere you like and keep its files together.
  2. Put your disc image in the same folder as xsg.exe (easiest), or anywhere.
  3. Double-click xsg.exe.  If the image is next to it, the game starts.
     Otherwise a setup screen asks for it once and remembers your choice.
  Windows may warn about an unknown publisher the first time: choose
  "More info", then "Run anyway".

Controls
  A gamepad works as soon as it is connected.  Keyboard and mouse:
    Move              W A S D or the arrow keys
    Confirm / talk    Space or Enter, or click
    Back              Esc, X or Backspace
    Menu              F
    Pause, settings   Esc
  Settings > Controls shows every key and lets you change them.

Where your things are
  Saves         Saved Games\Xenosaga Episode I Redux  (in your user folder)
  Settings      %APPDATA%\xsg\settings.ini
  Screenshots   Pictures\xsg
  Shader cache  %LOCALAPPDATA%\xsg\cache  (safe to delete)
  Mods          %APPDATA%\xsg\mods
  Crash reports %APPDATA%\xsg\crashes
  Saves from a PS2 memory card: Import save on the title screen.
  A newer version unzipped over this one keeps all of these.
  An earlier release's memory card (%LOCALAPPDATA%\xsg\mc0) is listed with
  the saves by itself and left as it was.

If something goes wrong
  When the game stops it says why: on its own screen, or in a message box
  when its renderer cannot start (no Vulkan driver, for instance).  It also
  writes a report to %APPDATA%\xsg\crashes; send that file with a few words
  on what you did when you report a problem.  xsg.exe writes what it does to
  its console window, xsg32.exe to xsg.log beside settings.ini; set log_file
  under [debug] in settings.ini to keep it in a file of your choosing.

Licenses
  The game program is free software under the GNU General Public License,
  version 3, without any warranty (licenses\NOTICE.md says what is under it).
  The licenses of the libraries and fonts in this package are in licenses\ too
  (THIRD_PARTY.md there says what each one is; SOURCES.txt where the sources are).
EOF
if [ -f "$stage/uncensored/3039C_un.pss" ]; then
    cat >> "$stage/README.txt" <<'EOF'

The uncensored 3039C scene is included (uncensored folder: the Japanese
release's uncut picture with the English voices, and its English subtitles).
Turn it on in Settings > Gameplay > Uncensored scene; "Uncensored scene
subtitles" shows the English lines at the top of the screen.
EOF
else
    cat >> "$stage/README.txt" <<'EOF'

The uncensored 3039C scene: put 3039C_un.pss (and its English subtitles,
3039C_un.cap) in the uncensored folder next to xsg.exe, then turn on
Settings > Gameplay > Uncensored scene.
EOF
fi
if [ -n "$game64" ]; then
    cat >> "$stage/README.txt" <<'EOF'

xsg.exe is the game built as a 64-bit program; xsg32.exe (with xsg.dll) is
the 32-bit build of the same game, kept to compare with.  Both use the same
gpu\ folder, settings, saves, memory card and mods, so either loads what the
other saved.  An xsg64.exe left from an older package can be deleted.
"xsg.exe --selftest" checks what it needs from Windows, without the disc.
EOF
fi
sed -i 's/$/\r/' "$stage/README.txt"   # CRLF for Notepad

# ---- no game data may be in here ----
# (the one exception: uncensored/3039C_un.pss, packed above on purpose)
bad=$(find "$stage" -path "$stage/uncensored/3039C_un.pss" -prune -o \( -type f \( -iname '*.iso' -o -iname '*.bin' \
        -o -iname '*.img' -o -iname '*.chd' -o -iname '*.7z' -o -iname 'SLUS_*' -o -iname '*.irx' -o -iname '*.pss' -o -iname '*.elf' \
        -o -iname '*.ovl' \) -o -size +60M -type f \) -print)
[ -z "$bad" ] || { echo "refusing to pack game files / unexpected large files:" >&2; echo "$bad" >&2; exit 1; }

echo >&2
echo "staging: $(numfmt --to=iec "$before") with debug info, $(numfmt --to=iec "$after") stripped" >&2
rm -f "$out"
(cd "$work" && zip -q -9 -r "$out" Xenosaga_Episode_I_Redux)
[ "$keep" = 1 ] || rm -rf "$stage"
echo "$out: $(du -h "$out" | cut -f1)" >&2
