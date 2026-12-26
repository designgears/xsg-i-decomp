#!/usr/bin/env bash
# Builds the damaged-file drivers (README.md here) and the cache's test under the address and undefined-behaviour
# checkers, side by side.
#   port/tests/fuzz/build.sh OUT [STB_DIR [RCHEEVOS_DIR]]
# OUT gets the drivers and the objects they share; STB_DIR is the stb folder of the renderer's dependencies (by default
# the one CMake fetched into port/build; Granite, which has it, is taken from there too); RCHEEVOS_DIR the rcheevos
# checkout the game's build fetched.  Without a 32-bit toolchain (the Mac) fuzz_save is left out and fuzz_ra is built
# for this machine; the file `OUT/skipped` names what was left out.
set -euo pipefail
cd "$(dirname "$0")/../../.."
out=$1
stb=${2:-port/build/deps/parallel_gs/Granite/third_party/stb/stb}
rc=${3:-port/build/_deps/rcheevos-src}
granite=${stb%/third_party/stb/stb}
mkdir -p "$out/rc"
[ -f "$stb/stb_image.h" ] || { echo "build.sh: no stb_image.h in $stb (build the renderer once, or name the folder)" >&2; exit 2; }
grep -q 'if (n > 256) return stbi__err' "$stb/stb_image.h" ||
    { echo "build.sh: $stb/stb_image.h has not the checks port/gpu/CMakeLists.txt adds (build the renderer once)" >&2; exit 2; }
[ -f "$rc/include/rc_client.h" ] || { echo "build.sh: no rcheevos in $rc (configure the game once, or name the folder)" >&2; exit 2; }

CC=${CC:-clang}
CXX=${CXX:-clang++}
# -DNDEBUG as in the release: stb's own asserts are off there, so the drivers see what a player's copy does.
san=(-O1 -g -DNDEBUG -fsanitize=address,undefined -fno-sanitize-recover=undefined -fno-omit-frame-pointer)
imgui=port/third_party/imgui

# Each compiler call runs in the background; `joined` waits for all of them and fails if one did.
pids=()
job() { "$@" & pids+=($!); }
joined() {
    local bad=0 p
    for p in ${pids[@]+"${pids[@]}"}; do wait "$p" || bad=1; done
    pids=()
    return $bad
}

m32=()
printf 'int main(void) { return 0; }\n' > "$out/m32.c"
if "$CC" -m32 "${san[@]}" "$out/m32.c" -o "$out/m32" 2> /dev/null; then m32=(-m32); fi
rm -f "$out/m32" "$out/m32.c" "$out/skipped"

# Dear ImGui once per OUT: it does not change with the drivers.  rcheevos likewise, as the game builds it (-m32), with
# the checks left out that its own idioms set off and that do no harm on x86 and arm: offsetof by a NULL pointer
# (RC_ALLOC_WITH_TRAILING), memcmp of length 0 with NULL, a byte shifted into an int's sign bit, unaligned reads.
for f in imgui imgui_draw imgui_tables imgui_widgets; do
    [ "$out/$f.o" -nt "$imgui/$f.cpp" ] || job "$CXX" -std=c++17 "${san[@]}" -I"$imgui" -c "$imgui/$f.cpp" -o "$out/$f.o"
done
rc_objs=()
for s in rc_client rc_compat rc_util rc_version rapi/rc_api_common rapi/rc_api_info rapi/rc_api_runtime rapi/rc_api_user \
         rcheevos/alloc rcheevos/condition rcheevos/condset rcheevos/consoleinfo rcheevos/format rcheevos/lboard \
         rcheevos/memref rcheevos/operand rcheevos/rc_validate rcheevos/richpresence rcheevos/runtime \
         rcheevos/runtime_progress rcheevos/trigger rcheevos/value rhash/md5; do
    o=$out/rc/$(basename "$s").o
    rc_objs+=("$o")
    [ "$o" -nt "$rc/src/$s.c" ] || job "$CC" ${m32[@]+"${m32[@]}"} -std=gnu11 "${san[@]}" \
        -fno-sanitize=null,alignment,object-size,shift,nonnull-attribute -w -I"$rc/include" -I"$rc/src/rhash" \
        -I"$rc/src" -c "$rc/src/$s.c" -o "$o"
done
if [ ${#m32[@]} -gt 0 ]; then
    # The game's JPEG decoder with the game's own flags (port/CMakeLists.txt, XSG_FLAGS), as the 32-bit game it is.
    job "$CC" -m32 -std=gnu89 -fno-strict-aliasing -fwrapv -ffp-contract=off -fsigned-char -fno-common -fgnu89-inline \
        -fno-builtin -fno-delete-null-pointer-checks -mno-sse -mno-sse2 -Wno-implicit-function-declaration \
        -Wno-int-conversion -Wno-incompatible-pointer-types -include port/include/ps2_host_compat.h -DPORT_HOST -Iinclude \
        -I. -Iport/runtime "${san[@]}" -c src/main/xgl_jpeg.c -o "$out/xgl_jpeg.o"
fi

# stb does memcpy(NULL, p, 0) on an empty row, which is harmless: not reported; its JPEG writer, which makes the good
# files, shifts negative numbers.
job "$CXX" -std=c++17 "${san[@]}" -fno-sanitize=nonnull-attribute,shift -Wno-unused-function -isystem "$stb" -Iport/tests/fuzz \
    port/tests/fuzz/fuzz_picture.cpp -o "$out/fuzz_picture"

# The translations' reader, as both programs have it (lang.c is compiled into each).
job "$CC" "${san[@]}" -Wno-unused-function -Iport/runtime port/tests/fuzz/fuzz_lang.c -o "$out/fuzz_lang"

# Texture packs' files, through the renderer's reader; its headers want Granite's.
job "$CXX" -std=c++17 "${san[@]}" -fno-sanitize=nonnull-attribute -Wno-unused-function -isystem "$stb" \
    -isystem "$granite/vulkan" -isystem "$granite/util" -isystem "$granite/math" -isystem "$granite/application/global" \
    -isystem "$granite/third_party/volk" -isystem "$granite/third_party/khronos/vulkan-headers/include" -Iport/tests/fuzz \
    port/tests/fuzz/fuzz_pack.cpp port/gpu/engine/eg_surface_make.cpp -o "$out/fuzz_pack" -lpthread

# The enhanced textures' cache kept under its limit (not damaged files: the oldest out, never this run's).
job "$CXX" -std=c++17 "${san[@]}" port/tests/cache_trim.cpp port/gpu/engine/eg_surface_trim.cpp -o "$out/cache_trim" -lpthread

# settings.ini through the game's reader (C, here) and the renderer's (fuzz_settings.cpp includes it). macOS names the
# modification time differently; the game is not built there, its reader is.
mtim=()
[ "$(uname)" = Darwin ] && mtim=(-Dst_mtim=st_mtimespec)
job "$CC" "${san[@]}" ${mtim[@]+"${mtim[@]}"} -Iport/runtime -c port/tests/fuzz/fuzz_settings_game.c -o "$out/settings_game.o"
joined

job "$CXX" -std=c++17 "${san[@]}" -I"$imgui" -Iport/tests/fuzz port/tests/fuzz/fuzz_font.cpp port/gpu/pcui/font_check.cpp \
    "$out"/imgui.o "$out"/imgui_draw.o "$out"/imgui_tables.o "$out"/imgui_widgets.o -o "$out/fuzz_font"

job "$CXX" -std=c++17 "${san[@]}" -Iport/runtime -Iport/tests/fuzz port/tests/fuzz/fuzz_settings.cpp "$out/settings_game.o" \
    -o "$out/fuzz_settings" -lpthread

# RetroAchievements' answers and a save's progress, through rcheevos and the port's check of the progress.
job "$CC" ${m32[@]+"${m32[@]}"} -std=gnu11 "${san[@]}" -I"$rc/include" -I"$rc/src/rhash" -I"$rc/src" -Iport/runtime \
    -Iport/tests/fuzz port/tests/fuzz/fuzz_ra.c port/runtime/ach_progress.c "${rc_objs[@]}" -o "$out/fuzz_ra"

if [ ${#m32[@]} -gt 0 ]; then
    job "$CC" -m32 "${san[@]}" -Iport/runtime -Iport/runtime/pcmenu -Iinclude port/tests/fuzz/fuzz_save.c \
        port/tests/fuzz/jpeg_env.c port/runtime/pcmenu/pm_thumb.c port/runtime/ps2_card.c port/runtime/lang.c \
        "$out/xgl_jpeg.o" -o "$out/fuzz_save" -lpthread -lm
else
    # The game's code in it is the PS2's, with 32-bit pointers: only the 32-bit build runs it as the game does.
    rm -f "$out/fuzz_save"
    echo "save" > "$out/skipped"
fi
joined
