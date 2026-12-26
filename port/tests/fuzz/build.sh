#!/usr/bin/env bash
# Builds the damaged-file drivers (README.md here) under the address and undefined-behaviour checkers.
#   port/tests/fuzz/build.sh OUT [STB_DIR]
# OUT gets the drivers and the objects they share; STB_DIR is the stb folder of the renderer's
# dependencies (by default the one CMake fetched into port/build).
set -euo pipefail
cd "$(dirname "$0")/../../.."
out=$1
stb=${2:-port/build/deps/parallel_gs/Granite/third_party/stb/stb}
mkdir -p "$out"
[ -f "$stb/stb_image.h" ] || { echo "build.sh: no stb_image.h in $stb (build the renderer once, or name the folder)" >&2; exit 2; }

CC=${CC:-clang}
CXX=${CXX:-clang++}
# -DNDEBUG as in the release: stb's own asserts are off there, so the drivers see what a player's copy does.
san=(-O1 -g -DNDEBUG -fsanitize=address,undefined -fno-sanitize-recover=undefined -fno-omit-frame-pointer)
imgui=port/third_party/imgui

# Dear ImGui once per OUT: it does not change with the drivers.
for f in imgui imgui_draw imgui_tables imgui_widgets; do
    [ "$out/$f.o" -nt "$imgui/$f.cpp" ] || "$CXX" -std=c++17 "${san[@]}" -I"$imgui" -c "$imgui/$f.cpp" -o "$out/$f.o"
done
"$CXX" -std=c++17 "${san[@]}" -I"$imgui" -Iport/tests/fuzz port/tests/fuzz/fuzz_font.cpp port/gpu/pcui/font_check.cpp \
    "$out"/imgui.o "$out"/imgui_draw.o "$out"/imgui_tables.o "$out"/imgui_widgets.o -o "$out/fuzz_font"

# stb does memcpy(NULL, p, 0) on an empty row, which is harmless: not reported.
"$CXX" -std=c++17 "${san[@]}" -fno-sanitize=nonnull-attribute -Wno-unused-function -isystem "$stb" -Iport/tests/fuzz \
    port/tests/fuzz/fuzz_picture.cpp -o "$out/fuzz_picture"

# The game's JPEG decoder with the game's own flags (port/CMakeLists.txt, XSG_FLAGS), as the 32-bit game it is.
"$CC" -m32 -std=gnu89 -fno-strict-aliasing -fwrapv -ffp-contract=off -fsigned-char -fno-common -fgnu89-inline -fno-builtin \
    -fno-delete-null-pointer-checks -mno-sse -mno-sse2 -Wno-implicit-function-declaration -Wno-int-conversion \
    -Wno-incompatible-pointer-types -include port/include/ps2_host_compat.h -DPORT_HOST -Iinclude -I. -Iport/runtime \
    "${san[@]}" -c src/main/xgl_jpeg.c -o "$out/xgl_jpeg.o"
"$CC" -m32 "${san[@]}" -Iport/runtime -Iport/runtime/pcmenu -Iinclude port/tests/fuzz/fuzz_save.c \
    port/tests/fuzz/jpeg_env.c port/runtime/pcmenu/pm_thumb.c port/runtime/ps2_card.c port/runtime/lang.c "$out/xgl_jpeg.o" \
    -o "$out/fuzz_save" -lpthread -lm
