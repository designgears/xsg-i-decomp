#!/usr/bin/env bash
# The quick checks that need no disc and no game files, in about a minute on a build that is there already:
# the build (the shaders are compiled by it), no game data in port/data, the links in the docs, the settings table
# against MENU.md, the readers of files players get from others, given damaged files under the address and
# undefined-behaviour checkers (port/tests/fuzz/README.md), and the texture cache's limit.  Run by
# .github/workflows/checks.yml.  Linux and the Mac (there without fuzz_save, which needs a 32-bit toolchain).
#   port/tests/check.sh [BUILD]      BUILD: the build folder (port/build); configured here when it has none
# XSG_CHECK_SECONDS: how long each reader is given damaged files (20); XSG_CHECK_SEED: the seed (the day of the year);
# XSG_CHECK_BUILD=0: BUILD is not built here, for the Windows cross build, which is built in its container
# (WINDOWS.md): the readers are then built for this machine from the same sources and BUILD's dependencies.
set -uo pipefail
cd "$(dirname "$0")/../.."
build=${1:-port/build}
secs=${XSG_CHECK_SECONDS:-20}
seed=${XSG_CHECK_SEED:-$(date -u +%j | sed 's/^0*//')}
cpus=$(getconf _NPROCESSORS_ONLN 2> /dev/null || sysctl -n hw.ncpu 2> /dev/null || echo 4)
fuzz=$build/fuzz
failed=()
step() { echo "== $1"; }
fail() { echo "FAILED: $1"; failed+=("$1"); }

# The drivers want stb (with the renderer's dependencies, once its build has fetched and patched them) and rcheevos
# (fetched when the game's build is configured, or handed in as a local tree); built beside the game when both are there.
deps() {
    stb=$(find -L "$build" -path '*Granite/third_party/stb/stb/stb_image.h' -print -quit 2> /dev/null)
    rc=$(sed -n 's/^FETCHCONTENT_SOURCE_DIR_RCHEEVOS:PATH=//p' "$build/CMakeCache.txt" 2> /dev/null)
    rc=${rc:-$build/_deps/rcheevos-src}
    [ -n "$stb" ] && grep -q 'if (n > 256) return stbi__err' "$stb" && [ -f "$rc/include/rc_client.h" ]
}
drivers=
start_drivers() {
    bash port/tests/fuzz/build.sh "$fuzz" "${stb%/stb_image.h}" "$rc" > "$build/check_fuzz_build.log" 2>&1 &
    drivers=$!
}

step build
mkdir -p "$build"
if [ "${XSG_CHECK_BUILD:-1}" = 0 ]; then
    echo "not built here (XSG_CHECK_BUILD=0)"
else
    if [ ! -f "$build/build.ninja" ]; then
        cmake -S port -B "$build" -G Ninja -DCMAKE_BUILD_TYPE=Release > "$build/check_configure.log" 2>&1 ||
            { tail -20 "$build/check_configure.log"; fail "configure"; }
    fi
    deps && start_drivers
    cmake --build "$build" -j"$cpus" > "$build/check_build.log" 2>&1 ||
        { grep -E ' error|error:|FAILED' "$build/check_build.log" | head -30; fail "build"; }
fi

step "texts"
python3 port/scripts/check_no_game_data.py port/data || fail "game data in port/data"
python3 port/tools/doc_links.py > "$build/check_links.log" || { cat "$build/check_links.log"; fail "links in the docs"; }
tail -1 "$build/check_links.log"
python3 port/tests/check_settings_doc.py || fail "settings table against MENU.md"

step "readers, damaged files (seed $seed, $secs s each, side by side)"
[ -n "$drivers" ] || { deps && start_drivers; }
if [ -n "$drivers" ] && wait "$drivers"; then
    fonts=(port/gpu/pcui/fonts/*.ttf)
    rm -rf "$fuzz/saves" "$fuzz/lang" "$fuzz/pack" "$fuzz/cache" "$fuzz/settings" &&
        mkdir -p "$fuzz/saves" "$fuzz/lang" "$fuzz/pack" "$fuzz/cache" "$fuzz/settings"
    running=()
    run() {   # NAME COMMAND...: in the background, its output in $fuzz/NAME.log
        local name=$1
        shift
        "$@" > "$fuzz/$name.log" 2>&1 &
        running+=("$name $!")
    }
    # rcheevos leaks a little of a set it could not read (a few hundred bytes a damaged answer): not the port's
    ASAN_OPTIONS=${ASAN_OPTIONS:-detect_leaks=0} run achievements "$fuzz/fuzz_ra" "$seed" "$secs"
    run font "$fuzz/fuzz_font" "$seed" "$secs" port/gpu/pcui/fonts/Barlow-Medium.ttf "${fonts[@]}"
    run picture "$fuzz/fuzz_picture" "$seed" "$secs"
    run translation "$fuzz/fuzz_lang" "$seed" "$secs" "$fuzz/lang"
    run pack "$fuzz/fuzz_pack" "$seed" "$secs" "$fuzz/pack"
    run cache "$fuzz/cache_trim" "$fuzz/cache"
    run settings "$fuzz/fuzz_settings" "$seed" "$secs" "$fuzz/settings"
    if [ -x "$fuzz/fuzz_save" ]; then run save "$fuzz/fuzz_save" "$seed" "$secs" "$fuzz/saves"; fi
    if [ -f "$fuzz/skipped" ]; then echo "left out here: the $(cat "$fuzz/skipped") reader (no 32-bit toolchain)"; fi
    for job in "${running[@]}"; do
        set -- $job
        if wait "$2"; then tail -1 "$fuzz/$1.log"; else
            grep -m1 -B2 -A12 -E 'ERROR|runtime error|refused|FAILED' "$fuzz/$1.log" || tail -20 "$fuzz/$1.log"
            fail "the $1 reader (seed $seed: port/tests/fuzz/README.md tells how to run it again)"
        fi
    done
    rm -rf "$fuzz/saves" "$fuzz/lang" "$fuzz/pack" "$fuzz/cache" "$fuzz/settings"
elif [ -n "$drivers" ]; then
    tail -30 "$build/check_fuzz_build.log"
    fail "building the readers' drivers"
else
    echo "no stb with its checks, or no rcheevos, in $build: its build has not fetched them"
    fail "building the readers' drivers"
fi

if [ ${#failed[@]} -gt 0 ]; then
    printf 'check.sh: %d failed: %s\n' ${#failed[@]} "$(IFS=';'; echo "${failed[*]}")"
    exit 1
fi
echo "check.sh: all passed"
