# Damaged files through the port's readers

Files players get from others (mod fonts, pictures, saves to import) reach code that was written for files the game
or the port made themselves.  These drivers give those readers damaged copies of good files, many thousands a
second, under the address and undefined-behaviour checkers, so that a file that would make the game read or write
outside its memory stops the driver with the place it happened.  They need no file of the game's: the good files
are drawn by the drivers or are the port's own fonts.  `port/tests/check.sh` builds and runs each for 20 seconds;
`.github/workflows/checks.yml` runs that on every push.

| Driver | What it reads | The good files |
|---|---|---|
| `fuzz_font.cpp` | a mod's font: `pcui/font_check.cpp`, then Dear ImGui's atlas (stb_truetype), merged into Barlow as the interface does | `port/gpu/pcui/fonts/*.ttf` |
| `fuzz_picture.cpp` | PNGs by stb_image as xsg-gpu builds it (texture packs, button pictures, the art book, achievement badges) | drawn by the driver |
| `fuzz_save.c` | the Saves page (`pcmenu/pm_save.c`): PS2 saves to import (bare, `.psu`, memory cards, other tools' files) and the port's own `.xsgsave` files; a PS2 save's picture through `pcmenu/pm_thumb.c` and the game's own JPEG decoder (`src/main/xgl_jpeg.c`) | made by the driver, the picture by the port's encoder |

`hurt.h` damages a file: up to twelve places changed (mostly near its start, where the lengths and offsets are)
to odd values of one, two or four bytes, sometimes cut short, sometimes with a block copied over another.
`jpeg_env.c` is what the game's decoder needs around it: the JPEG header and tables it shares with the encoder,
built from the JPEG standard (they are the game's own: the same bytes but the quality tables), its work area at
the PS2 scratchpad's address between two pages that may not be touched, and VU0 and GS calls that do nothing.

## Running one

```sh
port/tests/fuzz/build.sh OUT                     # OUT: a folder for the drivers (clang, 32-bit libraries for fuzz_save)
OUT/fuzz_font SEED SECONDS port/gpu/pcui/fonts/Barlow-Medium.ttf port/gpu/pcui/fonts/*.ttf
OUT/fuzz_picture SEED SECONDS
OUT/fuzz_save SEED SECONDS FOLDER                # FOLDER: an empty one it writes saves into
```

A seed gives the same damaged files again, so a failure check.sh reports (it names the seed) is run again with
that seed.  `FZ_KEEP=FILE` makes `fuzz_font` write each font before it is read, so the one that failed is left in
FILE.  `FZ_RAW=1` makes `fuzz_save` give the damaged pictures to the game's decoder without `pm_thumb.c`'s check:
it then reads past the save within a second, which is why the check is there.

Built as the release builds them (`-DNDEBUG`: stb's own asserts are off in a player's copy).  For more than the
twenty seconds of check.sh, run a few seeds side by side for a minute or two.
