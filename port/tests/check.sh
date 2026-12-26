#!/usr/bin/env bash
# The quick checks that need no disc and no game files, in about two minutes on a build that is there already:
# the build (the shaders are compiled by it), no game data in port/data, the links in the docs, the settings table
# against MENU.md, and the readers of files players get from others, given damaged files under the address and
# undefined-behaviour checkers (port/tests/fuzz/README.md).  Run by .github/workflows/checks.yml.
#   port/tests/check.sh [BUILD]      BUILD: the build folder (port/build); configured here when it has none
# XSG_CHECK_SECONDS: how long each reader is given damaged files (20); XSG_CHECK_SEED: the seed (the day of the year).
set -uo pipefail
cd "$(dirname "$0")/../.."
build=${1:-port/build}
secs=${XSG_CHECK_SECONDS:-20}
seed=${XSG_CHECK_SEED:-$(date -u +%j | sed 's/^0*//')}
fuzz=$build/fuzz
failed=()
step() { echo "== $1"; }
fail() { echo "FAILED: $1"; failed+=("$1"); }

step build
mkdir -p "$build"
if [ ! -f "$build/build.ninja" ]; then
    cmake -S port -B "$build" -G Ninja -DCMAKE_BUILD_TYPE=Release > "$build/check_configure.log" 2>&1 ||
        { tail -20 "$build/check_configure.log"; fail "configure"; }
fi
cmake --build "$build" -j"$(nproc)" > "$build/check_build.log" 2>&1 ||
    { grep -E ' error|error:|FAILED' "$build/check_build.log" | head -30; fail "build"; }

step "texts"
python3 port/scripts/check_no_game_data.py port/data || fail "game data in port/data"
python3 port/tools/doc_links.py > "$build/check_links.log" || { cat "$build/check_links.log"; fail "links in the docs"; }
tail -1 "$build/check_links.log"
python3 port/tests/check_settings_doc.py || fail "settings table against MENU.md"

step "readers, damaged files (seed $seed, $secs s each)"
# stb comes with the renderer's dependencies, where CMake fetched them into the build folder
stb=$(find -L "$build" -path '*Granite/third_party/stb/stb/stb_image.h' -print -quit 2>/dev/null)
if bash port/tests/fuzz/build.sh "$fuzz" "${stb%/stb_image.h}" > "$build/check_fuzz_build.log" 2>&1; then
    fonts=(port/gpu/pcui/fonts/*.ttf)
    rm -rf "$fuzz/saves" && mkdir -p "$fuzz/saves"
    "$fuzz/fuzz_font" "$seed" "$secs" port/gpu/pcui/fonts/Barlow-Medium.ttf "${fonts[@]}" > "$fuzz/font.log" 2>&1 &
    a=$!
    "$fuzz/fuzz_picture" "$seed" "$secs" > "$fuzz/picture.log" 2>&1 &
    b=$!
    "$fuzz/fuzz_save" "$seed" "$secs" "$fuzz/saves" > "$fuzz/save.log" 2>&1 &
    c=$!
    for job in "font $a" "picture $b" "save $c"; do
        set -- $job
        if wait "$2"; then tail -1 "$fuzz/$1.log"; else
            grep -m1 -B2 -A12 -E 'ERROR|runtime error|refused' "$fuzz/$1.log" || tail -20 "$fuzz/$1.log"
            fail "the $1 reader (seed $seed: port/tests/fuzz/README.md tells how to run it again)"
        fi
    done
    rm -rf "$fuzz/saves"
else
    tail -30 "$build/check_fuzz_build.log"
    fail "building the readers' drivers"
fi

if [ ${#failed[@]} -gt 0 ]; then
    printf 'check.sh: %d failed: %s\n' ${#failed[@]} "$(IFS=';'; echo "${failed[*]}")"
    exit 1
fi
echo "check.sh: all passed"
