# Damaged files through the port's readers

Files players get from others (mod fonts, pictures, saves to import, translations, settings) and answers from the
network reach code that was written for files the game
or the port made themselves.  These drivers give those readers damaged copies of good files, many thousands a
second, under the address and undefined-behaviour checkers, so that a file that would make the game read or write
outside its memory stops the driver with the place it happened.  They need no file of the game's: the good files
are drawn by the drivers or are the port's own fonts.  `port/tests/check.sh` builds them and runs them all side by
side, 20 seconds each; `.github/workflows/checks.yml` runs that on every push.

| Driver | What it reads | The good files |
|---|---|---|
| `fuzz_font.cpp` | a mod's font: `pcui/font_check.cpp`, then Dear ImGui's atlas (stb_truetype), merged into Barlow as the interface does | `port/gpu/pcui/fonts/*.ttf` |
| `fuzz_picture.cpp` | PNGs and JPEGs by stb_image as xsg-gpu builds it (texture packs, button pictures, the art book, achievement badges, the U.M.N. pictures a mod's `files/umn/NNNN.uml` brings) | drawn by the driver, the JPEGs by stb's writer |
| `fuzz_pack.cpp` | a texture pack's PNG and DDS files through `engine/eg_surface_make.cpp` (MODS_TEXTURES.md), its size check first | drawn by the driver |
| `fuzz_lang.c` | `.po` translations through `runtime/lang.c` (both programs have it): headers, plural forms, escapes | made by the driver |
| `fuzz_settings.cpp` | `settings.ini` through both its readers, the renderer's (`menu/cfg.cpp`, with the control profiles' sections) and the game's (`runtime/settings.c`, in `fuzz_settings_game.c`); some are written back by the menu's writer and read again | every setting of the table, bindings and two profiles, as the menu writes them |
| `fuzz_ra.c` | RetroAchievements' answers (rcheevos's client, a server that answers at once, with damaged JSON and odd status codes) and a save's achievement progress (`SAVE.rach`) through `runtime/ach_progress.c` | made by the driver and by rcheevos |
| `../cache_trim.cpp` | not a damaged file: the enhanced textures' cache kept under its limit, the oldest out first, never this run's and never a file the port did not write | made by the test |
| `fuzz_save.c` | the Saves page (`pcmenu/pm_save.c`): PS2 saves to import (bare, `.psu`, memory cards, other tools' files) and the port's own `.xsgsave` files; a PS2 save's picture through `pcmenu/pm_thumb.c` and the game's own JPEG decoder (`src/main/xgl_jpeg.c`) | made by the driver, the picture by the port's encoder |

`hurt.h` damages a file: up to twelve places changed (mostly near its start, where the lengths and offsets are)
to odd values of one, two or four bytes, sometimes cut short, sometimes with a block copied over another.
`jpeg_env.c` is what the game's decoder needs around it: the JPEG header and tables it shares with the encoder,
built from the JPEG standard (they are the game's own: the same bytes but the quality tables), its work area at
the PS2 scratchpad's address between two pages that may not be touched, and VU0 and GS calls that do nothing.

## Running one

```sh
port/tests/fuzz/build.sh OUT [STB [RCHEEVOS]]    # OUT: a folder for the drivers (clang; 32-bit libraries for fuzz_save)
OUT/fuzz_font SEED SECONDS port/gpu/pcui/fonts/Barlow-Medium.ttf port/gpu/pcui/fonts/*.ttf
OUT/fuzz_picture SEED SECONDS
OUT/fuzz_pack SEED SECONDS FOLDER                # FOLDER: an empty one the driver writes its files into
OUT/fuzz_lang SEED SECONDS FOLDER
OUT/fuzz_settings SEED SECONDS FOLDER
OUT/fuzz_ra SEED SECONDS                         # ASAN_OPTIONS=detect_leaks=0, as check.sh: rcheevos's own small leak
OUT/fuzz_save SEED SECONDS FOLDER
OUT/cache_trim FOLDER
```

STB and RCHEEVOS default to the fetched copies in `port/build` (`deps/parallel_gs/Granite/third_party/stb/stb`,
`_deps/rcheevos-src`); build the renderer once first, as its configure step patches stb_image (below) and build.sh
refuses an stb without those patches.  check.sh finds them by itself, also in another build folder:
`XSG_CHECK_BUILD=0 port/tests/check.sh port/build-win` checks a Windows cross build's sources without building them
again (MinGW programs do not run here; the drivers are built for this machine from the same sources).  On a Mac, or
anywhere without a 32-bit toolchain, `fuzz_save` is left out (the PS2 code in it has 32-bit pointers) and said so;
`fuzz_ra` is then built for 64 bits.

A seed gives the same damaged files again, so a failure check.sh reports (it names the seed) is run again with
that seed.  `FZ_KEEP=FILE` makes `fuzz_font` write each font before it is read, so the one that failed is left in
FILE.  `FZ_RAW=1` makes `fuzz_save` give the damaged pictures to the game's decoder without `pm_thumb.c`'s check:
it then reads past the save within a second, which is why the check is there.  The same holds for `fuzz_ra`
without `ach_progress.c`'s check: rcheevos 12.5 trusts a progress file's chunk sizes and counts and reads past it
within seconds.

## What the drivers found in other people's code

- **stb_image 2.26's JPEG reader** (Granite's copy, which xsg-gpu uses) wrote past a table for a Huffman table of more
  than 256 codes, read past one for a DC code of 16 bits or a symbol out of range, and overflowed a signed number on
  a large DC difference.  `port/gpu/CMakeLists.txt` adds the four checks to the fetched copy at configure time
  (`xsg_patch`, which stops the configure step if a newer stb no longer matches) and `umn_doc.cpp` reads no picture
  over 4096 texels a side.
- **rcheevos 12.5** reads a progress file as it trusts it (above); `ach_progress.c` checks the layout and the
  checksum first and gives rcheevos room for what it may read.

`fuzz_picture`'s JPEGs are baseline ones from stb's writer, half of them marked progressive, which mostly tries the
headers: for the progressive decoder itself, run it by hand on progressive files from another encoder (an image
program's "progressive" option) with a driver that damages those.

Built as the release builds them (`-DNDEBUG`: stb's own asserts are off in a player's copy).  For more than the
twenty seconds of check.sh, run a few seeds side by side for a minute or two.
