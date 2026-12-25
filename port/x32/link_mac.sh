#!/bin/sh
# The 64-bit game for macOS, its last step, on the Mac: the host layer compiled with Apple's clang and linked with the
# objects lowered on Linux (port/packaging/mac_game_parts.sh), as build_x32.py's native step does elsewhere (X32.md).
#
#   port/x32/link_mac.sh PARTS        -> PARTS/xsg (arm64)
set -eu
[ $# -eq 1 ] || { sed -n '2,5p' "$0"; exit 2; }
parts=$(cd "$1" && pwd)
host=$(cd "$(dirname "$0")/host" && pwd)
mkdir -p "$parts/host"
for s in "$host"/*.c "$host"/*.S; do
    [ -e "$s" ] || continue
    case $(basename "$s") in host_win_*) continue;; esac   # the Windows host layer
    clang -O2 -g -std=gnu11 -Wall -Wno-unused-function -mmacosx-version-min=14.4 -I"$host" -c "$s" \
        -o "$parts/host/$(basename "$s").o"
done
clang -mmacosx-version-min=14.4 "$parts"/host/*.o "$parts"/obj/*.o -Wl,-alias_list,"$parts/aliases.txt" -lm -o "$parts/xsg"
echo "linked $parts/xsg"
