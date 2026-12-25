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
| no `[game] iso` and no `*.iso` / `*.chd` in `<game_dir>/iso` (a packaged build: in the folder holding the AppImage or `xsg.exe`) | No disc image found |
| the configured path is gone | The disc image set before is gone (`<path>` was moved or deleted) |
| not a regular file / cannot open | `<file>` is not a file / Cannot read `<file>`: errno |
| no ISO9660 PVD at sector 16 (2048-byte sectors) | not a disc image (below it: an .iso or .chd made from the disc) |
| PVD at 16 x 2352 (+16 / +24) | raw 2352-byte sectors (.bin/.cue): convert it to an .iso |
| a CHD with CD units (`chdman createcd`) | a CD-mode CHD: make it with `chdman createdvd` |
| no `SYSTEM.CNF` in the root | not a PlayStation 2 disc |
| `BOOT2` names another executable | `<file>` is another game, or another release of it (`SLES_...`); below it: the North American release (SLUS-20469) is needed |
| layer 0 longer than the file, or no `SLUS_204.69` | Xenosaga Episode I, but part of it is missing: make the image from the disc again |
| all good | Found: `<file>` (`7.9 GB`) |

The extension does not matter: a `.bin` / `.img` with 2048-byte sectors is accepted.
A CHD made with `chdman createdvd` (MAME's compressed format, about 20 % smaller) is read
through libchdr (`port/runtime/xsg_image.c`, fetched by `port/libchdr.cmake`); its uncompressed
size stands in for the file size in the checks above.
Paths with spaces and non-ASCII characters work (Latin-1 characters render in the
screen's font; others show as `?`, but the path itself is kept exactly).

## Flow

1. `host_main.c main()`: after the PS2 memory map, `xsg_disc_setup()` (disc.c)
   resolves the image as `xsg_disc_init` does (`[game] iso`, else the first `*.iso`
   by name in `<game_dir>/iso`) and checks it.  OK: nothing happens.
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

## On a Steam Deck

The Linux AppImage runs on the Deck as it is; it needs no Proton.

1. In Desktop Mode, make a folder for the game (for example `Games/Xenosaga` in your home folder),
   and put the AppImage and your disc image (`.iso` or `.chd`) in it.  The game finds an image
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
