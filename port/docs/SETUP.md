# First-run setup: the disc image

The only thing a player needs is their own disc image of Xenosaga Episode I (USA,
SLUS-20469).  When the game starts without a usable one, it shows a setup screen
instead of the game, saves the image the player picks as `[game] iso` in
`~/.config/xsg/settings.ini`, and boots.  No terminal, no editing settings.

![setup](screenshots/setup_found.png)

## What counts as usable

`port/runtime/xsg_iso_check.h` (header-only C, used by both processes, so they
always agree):

| check | message |
|---|---|
| no `[game] iso` and no image (`*.iso`, `*.chd`, `*.cso`, `*.zso`, `*.cue`, `*.bin`, `*.img`) or folder holding `SYSTEM.CNF` in `<game_dir>/iso` (a packaged build: in the folder holding the AppImage or `xsg.exe`) | No disc image found |
| the configured path is gone | The disc image set before is gone (`<path>` was moved or deleted) |
| not a regular file / cannot open | `<file>` is not a file / Cannot read `<file>`: errno |
| a `.cue` whose `.bin` is not beside it | `<file>` names a .bin file that is not there: keep the two together |
| no ISO9660 PVD at sector 16 (of any of the kinds below) | not a disc image (below it: the kinds that are read) |
| raw 2352-byte sectors whose sync has no data behind it | raw CD sectors with no data in them (an audio CD?) |
| a CD-mode CHD with no data track | a CHD with no data track: make it again with `chdman createdvd` |
| no `SYSTEM.CNF` in the root (a folder: in it) | not a PlayStation 2 disc |
| `BOOT2` names another executable | `<file>` is another game, or another release of it (`SLES_...`); below it: the North American release (SLUS-20469) is needed |
| a zip, 7z, rar, gz, xz, zst or bz2 file (by its first bytes), whatever its name | `<file>` is a packed archive (`.7z`), not a disc image; below it: unpack it first, then choose the disc image that comes out of it |
| layer 0 longer than the file, the second layer's end (its PVD's size, at sector `vol0 − 16` on) past the file's end or unreadable, or no `SLUS_204.69` | Part of `<file>` is missing; below it, with the sizes: "It holds 4.0 GB of the disc's 7.9 GB: a copy or a download that stopped early leaves such a file. Copy it again, or make the image from the disc again." (cut in layer 0: "of at least 4.0 GB") |
| no `XENOSAGA.20` in layer 0 and no second layer behind it (a copy of layer 0's files) | `<name>` has only the first of the disc's two layers; below it: `XENOSAGA.20` to `.24` are missing |
| a program file differs from the US release's, same size (the game's check, `datafill.c xsg_data_check`) | `<name>` is a modified copy of the game (a fan translation or an undub); **Start the game** plays it and turns on `[game] modified_disc` |
| a program file of another size | `<name>` is another build of the game: its program files are not the US release's |
| all good | Found: `<file>` (`7.9 GB`) |

Below the heading the screen puts what to do first and the path last, so a long path hides nothing.
With no image chosen and a `.7z`, `.zip` or `.rar` over 256 MB next to the game, it says that file is still packed
instead of naming the folder searched. The disc set before on a drive that is not connected (a Windows drive letter that
is not there; a missing folder under `/mnt`, `/Volumes`, `/media` or `/run/media`) gets "The drive with the disc image
isn't connected": connect it and the screen finds the image by itself (it looks again every second, not on a network
share), as it does for a file that was moved away and put back. When `settings.ini` cannot be written (a full disk, a
folder that does not allow writing), Start says "Your choice could not be saved" and why; a second Start plays the
image anyway, and the next start asks again.  On Windows, the game started from inside its zip file (Explorer's
`Temp1_` folder, 7-Zip's or WinRAR's) says so and asks to unpack the whole zip first (`gpu_client.cpp kInZip`).

The last two are found by the game, which hashes the program files (the setup screen's own check
reads only the image's structure): a patched image dropped on the screen shows Found, and Start
brings the screen back with the reason.  A folder picked by its `SYSTEM.CNF` goes by the folder's name.

## Disc image kinds

`port/runtime/xsg_image.c` reads each kind as 2048-byte sectors, by what is in the file, not by
its extension; its uncompressed size stands in for the file size in the checks above.

| kind | made with | read |
|---|---|---|
| `.iso`, `.img`, `.bin` with 2048-byte sectors | any disc copier | as it is |
| `.bin` with 2352-byte sectors, with or without its `.cue` | CD rippers | the data of each sector (mode 1 at +16, mode 2 at +24) |
| `.chd` from `chdman createdvd` | MAME's chdman | libchdr (`port/libchdr.cmake`): zlib, LZMA, zstd, FLAC hunks |
| `.chd` from `chdman createcd` | chdman | libchdr; the first data track, its sectors' data out of the 2448-byte frames |
| `.cso` (CISO v1 and v2), `.zso` | maxcso and PSP/PS2 compressors | blocks of deflate (miniz, from libchdr) or LZ4 (own decoder) |
| a folder of the disc's files, picked by its `SYSTEM.CNF` | copying the files off the disc | a virtual ISO9660 volume (`xsg_image_dir.c`) |

The disc has two layers; a folder needs the files of both (`XENOSAGA.20` to `.24` are on the
second; most copying tools show only the first).  The game finds its files by name, so a folder's
other sector numbers do not matter.

Speed (2026-12-25, `.work/tools/discs/readcheck.c`, each image made from the same disc, 512 MB of
`XENOSAGA.01` in 256 KB reads; 4000 random 32 KB reads): `.iso` 5108 MB/s; folder 6283; raw `.bin`
4433; CD `.chd` (uncompressed) 5105; `.zso` (LZ4) 2137; `.cso` (deflate) 284; `.chd` from
`createdvd` (zlib) 219.  The game streams at most a few MB/s, so every kind keeps up; a CSO is as
fast as a CHD or faster.  Compressed kinds keep the last 16 blocks they unpacked.
Paths with spaces and non-ASCII characters work (Latin-1 characters render in the
screen's font; others show as `?`, but the path itself is kept exactly).

## Flow

1. `host_main.c main()`: after the PS2 memory map, `xsg_disc_setup()` (disc.c)
   resolves the image as `xsg_disc_init` does (`[game] iso`, else the first image of a
   kind above by name in `<game_dir>/iso`, else the first folder there holding `SYSTEM.CNF`)
   and checks it, its program files' hashes too.  OK: nothing happens.
2. Otherwise it starts xsg-gpu early (`gs_bridge.cpp xsg_gs_start_gpu`, the same
   start the first GS call would do) and sends `GPU_MSG_SETUP` (gpu_ipc.h:
   `GpuSetupReq` = reason, the path tried, the folder searched).  The game waits for
   the reply (`gpu_client.cpp xsg_gpu_setup`).
3. xsg-gpu (`xsg_gpu.cpp Renderer::Setup`) runs its own ~60 Hz loop: SDL events,
   `xsgmenu::Frame` (which draws only the setup screen while it is active), present.
   **Choose disc image** opens `SDL_ShowOpenFileDialog` (`pcui/file_dialog.cpp`) (the XDG portal on Linux;
   its callback may come on another thread and is handed to the main thread under a
   mutex); `SDL_EVENT_DROP_FILE` takes a file dropped on the window.  Each pick is
   checked at once; **Start the game** is enabled only for a good image.  Mouse, keyboard
   (arrows, Enter; R = choose) and gamepad (D-pad / stick, A; X = choose) all work.
4. Start the game: the image is checked again, saved with `xsgcfg::Set("game.iso")` +
   `SaveNow()` (the gpu side is the only writer), and replied (`GpuSetupReply`).
   The game checks it once more, reloads settings.ini and continues: `xsg_disc_init`,
   then `xsg_load_main_image`, then everything else.  Nothing reads the disc before.
5. Quit, or closing the window: xsg-gpu replies "quit" (the game `_exit(0)`s) or
   exits (the game's `CheckChild` exits with it).

The next start finds `[game] iso` and goes straight to the game.  If that file is
later moved or deleted, the setup screen comes back saying so.

## Only the ISO is needed

The main executable's segments (`xsg_load_main_image`) come from `[game] elf`, else
`<game_dir>/extracted-iso/SLUS_204.69`, else **`SLUS_204.69` read from the disc image**
(`disc.c xsg_disc_read_file`; byte-identical to the extracted file).  No other runtime
code reads `extracted-iso/` or `game_dir`, except the data fill: the bytes of the
game's data (SLUS_204.69, OV*.OVL, IOP/SSD.IRX, IOP/RSSD.IRX) are copied from
`extracted-iso/` when present, else from the disc image ([DATA.md](DATA.md)).  The
build needs no game files.

## Which discs

Supported: the North American release, SLUS-20469, in any kind above, and copies of it patched in
place (fan translations, undubs; PACKAGING.md "Patched images").

An undub that copies the Japanese voices into the US image works when the patch leaves the program
files alone (it is then simply the US game) or keeps their size (the setup screen says it is
modified and starts it with `[game] modified_disc`).

**The Japanese release is not supported**, and a Japanese disc is refused as another release (its
`SYSTEM.CNF` names its own executable).  What it would take, from the code, without a Japanese disc
to check against (2026-12-25):

- The port is the US executable and its five overlays rewritten in C (`src/`); some 770 tables of
  game data are copied out of exactly those files at fixed offsets (`port/data/fill_index.c`,
  checked by size and SHA-256, `datafill.c`).  The Japanese executable is another build, with its
  code and data elsewhere: it would need the whole matching work done again for its executable and
  overlays.  Not a setting.
- Text: the US text is single-byte.  The game's own font code still has its double-byte (kanji)
  path (`xgl_font.c`), and the card titles are converted from EUC to Shift-JIS (`xgl_mc.c`), but the
  menus the port draws itself (`pcui`) have English strings and Latin fonts.
- Files are found by path in the archives' lists (`XENOSAGA.00` to `.24`, `cd_index.c`); whether the
  Japanese disc keeps the same paths and formats is not known here.
- "Voices from another disc" (the Japanese voices and movies, the US game): possible in principle,
  since voices and movies are files the game finds by path (`data\sound\...`, `data\movie\...`).  A
  second image could be opened and those paths read from it.  Not built: whether the Japanese files
  have the same paths, sizes and timing as the US scripts expect (subtitles, lip sync, scenes
  retimed for the English dub) can't be checked without the disc.

## Headless and test configs

`[debug] headless = 1`, or `[renderer] gs = soft` (no xsg-gpu window): no setup
screen; the game logs the reason and where to set `[game] iso`, then carries on as
before.  Configs that set `[game] iso` to a good image never see setup.  xsg-gpu with no
display to open a window on (it falls back to headless) answers the request with "no window"
(`GpuSetupReply.ok = 2`), and the game carries on the same way.

## Testing

Test hooks in `[debug] menu_test_set` (MENU.md): `SETUP_DROP=<path>` as a dropped
file, `SETUP=continue|quit|choose` as the buttons; vsyncs count from the screen's
open.  A fresh profile: `env HOME=/tmp/h XDG_CONFIG_HOME= ...` with
`[game] game_dir = <empty folder>` in `/tmp/h/.config/xsg/settings.ini`.
The picture at the top was made so (2026-12-25): a 1280 x 800 window, the image dropped by
`SETUP_DROP` from an empty home mounted as `/home/player`, xsg-gpu's own `SHOT`, then `SETUP=quit`.
`python3 port/tools/doc_links.py` lists links in README.md and port/docs that point to no file.
It is one of the quick checks of `port/tests/check.sh` (the build, no game data, these links, the settings table against
MENU.md, the readers of files from others given damaged files: [tests/fuzz](../tests/fuzz/README.md)), about a minute on a build
that is there (`XSG_CHECK_BUILD=0` leaves the build out, for a Windows cross build's folder; on a Mac the save reader is left out); `.github/workflows/checks.yml` runs it on every push and before the release builds anything.

Verified 2026-11-12 (Hyprland, workspace 9): setup shown, a wrong ISO (SLES boot)
rejected, the real image (via a symlink `My Games/Xenosaga ü disc.img`) found,
Continue boots the game; the next start skips setup; with an empty `game_dir` (no
extracted-iso) SLUS comes from the ISO and the game reaches the first field scene
(cf0210, MC_VOK21), as with extracted-iso; a moved image shows "set before is gone";
Quit exits both processes; headless runs unchanged.

Verified 2026-12-25 (CachyOS, a hidden KWin Wayland session, NVIDIA): the AppImage of a packaged
tree, copied to a folder of its own, with an empty home: the setup screen appears ("No disc image
selected"); R opens the KDE file dialog through the portal; a random 3 MB `wrong.iso` typed into it is
refused ("not a disc image"); the real image is found, a mouse click on Start the game saves it as
`[game] iso` in `~/.config/xsg/settings.ini` and boots. With a gamepad, on the "can't be found" screen of
a long path: X opens the dialog, Right skips the greyed Start to Quit, A quits both processes; the hints
show the pad's buttons. A path with no space in it used to run past the card's edge; it now breaks
where it fills the line (`ui.cpp Para`).

Verified 2026-12-25 (CachyOS, headless): every kind above made from the owner's image by
`.work/tools/discs/mkdisc.c` (CSO v1 and v2 with LZ4, deflate and stored blocks, ZSO, CHD v4 zlib, CD
CHDs of mode 1 and mode 2, raw `.bin` with and without `.cue`, a folder of both layers' files) reads
back every file of both layers and 400 random sector runs the same as the `.iso`
(`.work/tools/discs/readcheck.c`); the game boots from the folder and from the ZSO to the menu.  The
setup screen: a folder of layer 0's files only shows the two-layer message; a folder with one byte of
`OV01.OVL` changed shows "modified", and Start the game turns on `modified_disc` and boots it.
`.work/tools/discs/setupshots.py`, `setupmod.py`.

## On a Steam Deck

The Linux AppImage runs on the Deck as it is; it needs no Proton.

1. In Desktop Mode, make a folder for the game (for example `Games/Xenosaga` in your home folder),
   and put the AppImage and your disc image (`.iso`, `.chd`, `.cso` ...) in it.  The game finds an image
   next to it by itself, so no file dialog is needed.  Right-click the AppImage, Properties,
   Permissions, and tick "Is executable".
2. Open Steam, Games, "Add a Non-Steam Game to My Library", Browse, and pick the AppImage.  Leave its
   compatibility setting off.
3. Go back to Gaming Mode and start it from your library.

On its first start the game knows it is on a Deck (from the maker and model the Deck reports, with
no network), so it starts full screen with the "Steam Deck" graphics preset and the Deck's own button
pictures.  The preset is the new engine at the screen's resolution without dynamic shadows, ambient
occlusion or enhanced textures, to hold 60 fps on the battery.  It has not been tried on a real Deck
yet; it is chosen by the built-in graphics of a Ryzen 9800X3D, a quarter of the Deck's: 4.8 to 7.1 ms a
picture at 1280 x 800 in a street, a square, a fight and a cutscene.  Docked to a larger screen, Standard
(the resolution set to auto) fits the picture to the time.  System, Graphics changes it.  Text fields (a save's name, the
achievements login) bring up Steam's on-screen keyboard.  Quit with System, Quit to desktop,
or with the Steam button's Exit game: a save being written and the last settings change are kept.

`port/gpu/deck.cpp` tells the Deck from `/sys/class/dmi/id` (`Valve`, `Jupiter` or `Galileo`) or
`SteamDeck=1`, and on Windows from the BIOS keys in the registry.  It takes the preset only on the first
start (no `settings.ini` yet).  It asks for Steam's keyboard only when Steam started the game
(`SteamGameId`/`SteamAppId`).  The game ends cleanly on SIGTERM or SIGHUP, which Steam and a logout
send (`gpu_client.cpp OnTerm`).
