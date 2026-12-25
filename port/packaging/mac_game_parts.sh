#!/bin/sh
# The Mac app's game, its Linux half: what build_x32.py lowered for arm64 macOS, gathered for the Mac (PACKAGING.md, Mac app).
#
#   port/packaging/mac_game_parts.sh BUILD LOWERED SDL_LICENSE OUT
#
#   BUILD        the normal build, configured with -DXSG_PACKAGED=ON (its fetched libraries hold licence texts)
#   LOWERED      build_x32.py --target arm64-apple-macos14 --packaged --only lower --out LOWERED
#   SDL_LICENSE  SDL3's licence text (the same zlib text as the SDL3 the app bundles)
#   OUT          gets obj/ (the lowered objects and gen.s assembled), aliases.txt and licenses/; on the Mac,
#                port/x32/link_mac.sh OUT links them with the host layer
#
# gen.s takes the game's data image in by its path on this machine, so it is assembled here; Apple's linker needs
# nothing else from Linux.
set -eu
[ $# -eq 4 ] || { sed -n '4,11p' "$0"; exit 2; }
build=$1 low=$2 sdl=$3 out=$4
here=$(cd "$(dirname "$0")" && pwd)
[ -f "$low/gen/gen.s" ] && [ -f "$low/gen/aliases.txt" ] || { echo "$low: not lowered (no gen/gen.s)" >&2; exit 1; }
rm -rf "$out"
mkdir -p "$out/obj"
# the game's objects; not the x32 tool's own (tool_*.cpp.o) nor a host layer built here (host_host_*, host_gen_s.o,
# gen_s.o): the Mac compiles its own.  (host_main_c_*.o is the game's: its file is called host_main.c)
find "$low/obj" -maxdepth 1 -name '*.o' ! -name 'tool_*.cpp.o' ! -name 'host_host_*' ! -name 'host_gen_s.o' \
    ! -name 'gen_s.o' -exec cp {} "$out/obj/" \;
clang --target=arm64-apple-macos14 -c "$low/gen/gen.s" -o "$out/obj/gen_s.o"
cp "$low/gen/aliases.txt" "$out/"
bash "$here/licenses.sh" "$out/licenses" "$build" "$sdl" mac
echo "$(ls "$out/obj" | wc -l) objects in $out"
