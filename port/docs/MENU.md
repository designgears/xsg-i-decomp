# The system screen and the settings (xsg-gpu)

Every setting a player can use, the key and button bindings, and the ways out of the game are one screen: the last
page of the game's menu, and a screen of its own that opens over anything else (walking, a battle, a cutscene, a
movie, a shop, the title). It is part of the native PC UI (`port/gpu/pcui/`), drawn by the renderer process
`xsg-gpu`, so it needs `[renderer] gs = gpu` (the default) or `both`. The first-run setup screen (SETUP.md) and the
performance figures share its look.

| file | what |
|---|---|
| `port/gpu/pcui/page_system.cpp` | the page: its sections are tables of rows (setting, name, help, choices), the bindings, quitting |
| `port/gpu/pcui/page_pause.cpp`, `pause.h` | the pause page over a running game, and the controls at a glance |
| `port/gpu/pcui/hud_hint.cpp` | the first-time control hints over the field and in fights |
| `port/gpu/pcui/page_setup.cpp`, `overlay.cpp`, `file_dialog.cpp` | the setup screen, the figures and the fast-forward badge, the system's file dialogs (also for other pages) |
| `port/gpu/pcui/pcui.cpp` | the shell: `SystemAsk`, the frame around the page, input |
| `port/gpu/menu/menu.cpp` | the host: ImGui's frame and fonts, who gets the window's input, the port's own keys, what the game is told |
| `port/gpu/menu/cfg.cpp` | settings.ini |
| `port/runtime/pcmenu/pm_system.c` | the game's side: standing still, "Quit to title" |

## Keys

| action | keyboard / mouse | gamepad |
|---|---|---|
| open the system screen (over a running game: the pause page); close it | F1 or Esc; F1, or Esc on the pause page or in the left column | View (Back), View + Menu, or Guide; B on the pause page or in the left column |
| find a setting | R in the left column, or Essentials > Find a setting | X in the left column |
| section | click; Q / E or Z / C | LB / RB or LT / RT (in the game's menu only LT / RT) |
| move, change | arrows or WASD, Enter; a click chooses, a click on the chosen one is Enter (buttons, tabs and a setting's value: at the first click; hovering only lights things up), the wheel, dragging a slider | D-pad or left stick, A |
| back to the standard value; clear a binding | R | X |
| fast-forward | Tab, held (or toggled: `[game] turbo_toggle`) | by default an extra button the game has no use for (a PlayStation touchpad's click, a back paddle, or Share / Capture except on Windows, whose Game Bar holds Share). A pad with none of them has no button for it: every usual one is the game's somewhere |
| the large map, while you explore; close it | M, a click on the minimap; M, Esc or a click | L3; B |
| quicksave, quickload | F5, F9 | |
| the story's current goal (the Log, `spec/log.md`) | J | |
| quick heal: the party's HP back up without the menu, while you explore (`[game] quick_heal`) | H | |
| performance figures: off, pictures per second, everything | F10 | |
| fullscreen | F11, Alt + Enter | |
| screenshot (the scene without any UI, to `[game] screenshot_dir`) | F12 | |
| photo mode (new engine), open and close | F8, or Photo mode on the system screen; Esc, a right click | R3; B |
| the next control profile; the minimap on or off | | |
| the inspector (`[display] inspector = 1`, "Looking inside"), open and close | `` ` ``; `` ` ``, Esc | View while LB and RB are held; B |

Fast-forward, the large map, the minimap, the goal, the quick heal, photo mode, the pause screen, the screenshot, the inspector and the
next control profile are bindings in Settings, Controls, Port controls (STAGE10_INPUT.md §3): any key, button or combination, and
several of them. The old `[game] turbo_button`, `log_button`, `heal_button` and `[display] map_button`, `photo_key`,
`photo_button` only make their defaults now. A default key is the game's instead when `[keyboard]` binds it. View is the game's when `[gamepad] back` is bound to
something other than SELECT (which the game has no use for by itself). While View is part of a combination (by default
View + the d-pad: goal, heal, quicksave, fast-forward; STAGE10_INPUT.md) the system screen opens when View is let go
with nothing else pressed.

These are the default bindings'. The native menus follow Controls > Key bindings (`pcui/menu_keys.cpp`): confirm is
what Confirm (CIRCLE) is on, back Cancel's (CROSS), the extra actions (find, clear, the pages' own) Shoot's (SQUARE) and
Menu's (TRIANGLE), the sections L1 / R1 and L2 / R2, and the keys bound to the directions move; the prompts show them.
So that nobody locks themselves out, Enter, Esc, the arrow keys, Page Up / Down and Tab, the gamepad's d-pad, left
stick, Start and View, and the mouse always do what the table says, whatever is bound; an action nothing is bound to
keeps its default key or button unless that one has another action now; and Controls > Reset brings the defaults
back. On a Nintendo controller the extra actions now follow the bindings too: Y (left) for SQUARE, X (top) for
TRIANGLE, where the menus used X and Y by their names before.

## The pause page, the sections, finding a setting

Over a running game (or a scene of the Theater) the system screen first shows the pause page (`page_pause.cpp`): a
short list, Resume, Settings, Controls, Help, Photo mode (new engine), Restart now (when a setting waits for it), Quit to
title (Back to the Theater) and Quit to desktop, with the story's current goal beside it and the play time and place
in the header. Back there resumes. Settings opens the settings below; Back in their left column comes back to the
list. Controls shows every key and button as they are bound now, in three panels (exploring, in battle, anywhere), the
keyboard's and the gamepad's side by side, with "Change keys and buttons" leading to Controls > Key bindings. Load
(not in the Theater, nor with the classic UI, whose title loads only from its memory cards) shows the Saves page in a loading-only form (`PM_SAVE_CTX_PAUSE`, pm_system.c `save_cmd`): the
newest save is chosen, a load asks first that the progress since the last save is lost, as F9 does, and then goes
through the title like any load from the game. It is refused in a minigame, while a save is written and over another
screen (a shop, the camp menu). New Game's note names the device's own pause button (`PauseButton`). At the title, and in the game's
camp menu (its System page), the settings come at once, with their ways out in the left column as before.

**Help** (after Controls; also the main menu's page 13, `kPgHelp`, `page_help.cpp`) explains the game in short pages,
one topic each, with an icon and a line per point and the keys as they are bound now: Fights (turns, AP, attacks,
Boost, the event slot, critical hits, the battle menu, the A.G.W.S.), Statuses (bad and good ones, what cures them),
Growing (the point kinds, Ethers, Techs, Skills), Field (map and radar, rooms and traps, the U.M.N.), The PC version
(saving, speed, extras), and Tutorial: the battle tutorial's own pages, read from the disc at run time (`pm_help.c`,
think001 and think004, `PmHelp` in the shared block; no game text in the repository), turned with Left and Right. The
tab shows only once they are read. Every text is in `pcui/help_text.h`. The facts are
the game's code (`.work/tools/digplay2/status.md`) and the tutorial's own words.

The sections, in this order: **Essentials** (the twelve things players look for first, repeated from their sections: the
graphics preset, display mode, frame rate, V-Sync, master and music volume, difficulty, battle and text speed, text size,
the camera and a link to the key bindings, with Find a setting first; at 1920x1080 they fit without scrolling),
Display, Graphics, Audio, Gameplay, Interface (the interface style, the HUD, the hints, the goal and log, the maps),
Controls, Accessibility, Cheats, Achievements, Mods, About; and Search results, which shows only after a search.
The column of sections takes rows as low as the panel needs to hold them all with their ways out, and its type follows
(`TextRoom`), so at text size 150 and 800 lines nothing runs past its foot. Achievements while off says what turning them on
brings, under its one row, instead of an empty page.

Each section shows what most players change first; its finer rows are behind its last row, **Advanced settings**
(Hidden / Shown, for this run; `[menu] advanced = 1`, "Show advanced settings" in About, shows them all everywhere and
hides those rows). **Find a setting** asks for a word and lists every row whose name, help, choices or settings.ini key
has every word of it (case, spaces and dashes aside, a plural's s too: "vsync", "tearing", "subtitles"), under the
names of their sections, advanced ones included. No key in settings.ini changed with this arrangement.
A word that is a section's name ("mods", "audio", "cheats") opens that section; "rebind", "remap", "keybind" and "bindings"
open Controls > Key bindings, "texture pack" the Mods page. Some words find rows that do not use them: "widescreen" the aspect
ratio, "brightness" the HDR rows, "headphones" and "speaker" the output device, "debug" the inspector.

What a player seldom needs went behind Advanced settings on 2026-12-26 (a new player's pass, `.work/shots/upgrade/sheet_*`):
Display's Cutscene shape (the aspect ratio above decides it for nearly everybody) and Blend TV lines (tuning of a filter that
is off); Gameplay's Auto battle items (Basic does), the third-person camera's distance (the mouse wheel sets it) and field of
view, and the uncensored scene's subtitles (on, and only of use with that file); Interface's HUD position (for ultrawide
displays); Controls' Hide cursor after. Essentials lost window size (greyed in fullscreen, the default), resolution (the preset
sets it), voice volume, the confirm button and the control hints (on by default), which stay in their sections.

## First-time control hints

`[game] hints` (on; Settings > Interface > Control hints) shows a small card at the foot of the screen
the first time a control is of use (`hud_hint.cpp`): moving, then looking around (the third-person camera only), talking
and looking at things, the menu, the large map, pause and settings, and in a fight, while an attack is being chosen
among two or more enemies, choosing another target. One at a time, each after some seconds of the field being the
player's (`PmLogHud.field`: no event, talk, fight, minigame or window) with no dialog and no page of the game's own
tutorial up; never over a menu or the map. Its key or button follows the device in use and the bindings, at
once when the pad is taken up in the field (`menu.cpp PadFrame`, not only at the next menu). Done is done
whether the hint showed or not: whoever finds a control alone never reads its hint. A done hint turns into a check and
goes; one left alone goes after 12 seconds and comes back later, three times at most. Done ones are kept in
`[game] hints_done` (a bit each); "Show the hints again" sets it to 0. Running needs no hint: it is the default, and
R2 (Shift) walks. The attack keys need none either: the battle's command list shows them on every move.

## The game stands still

`GpuSettings.hold` (gpu_ipc.h) says what for: `XSG_GPU_HOLD_SCREEN`, the system screen is wanted, or
`XSG_GPU_HOLD_AWAY`, the window is in the background and `[game] unfocused = pause`. The game looks at it once per
vblank (`kernel.c xsg_vblank` -> `pm_system.c xsg_pm_hold`) and stays in that vblank while it is set. No game thread
runs there: each waits for something, and nothing is half done, so this is safe at any moment. Meanwhile it

* sends the renderer a vsync marked `GPU_VSYNC_HELD` 60 times a second, 15 in the background with no screen up (only
  the "Paused" box is drawn then; the battery): input, UI and present go on, the last picture is kept (`xsg_gpu.cpp Vsync`);
* publishes `PM_SCREEN_SYSTEM` and answers the UI's commands: the menu sounds, the game's own options
  (`pm_options.c`), "Quit to title". A shop or the save screen below stays as it was;
* holds the sound (`iop_sound.c xsg_sound_hold`): a stream (a cutscene's voices, a movie) stops with its picture,
  sequenced music plays on. In the background everything is silent;
* does not count as play time.

**Quit to title** is the game's own soft reset. The field, events, movies and battles each look for the chord
L1 + R1 + SELECT + START in their loops, so `xsg_pm_reset_chord` presses it, once the screen has closed, until one of
them has taken it. **Quit to desktop** is the window's close button.

## Restart

A setting that is only read at the start says so. "Restart now" then appears in the left column and on the pause page (always in About):
the settings are saved, and the game ends xsg-gpu and runs itself again with the same command line
(`gpu_client.cpp Restart`).

`[menu] advanced = 1` ("Show advanced settings" in About) adds the finer rows in every section; each section's own
"Advanced settings" row does it for that one. The `[debug]` switches are for development
and only in settings.ini.

**Start-up settings.** Both processes read the same file at start: the game
(`port/runtime/settings.c`) for `[renderer] gs`, `[game]`, `[audio] enabled/sound_driver`
and the game-side `[debug]` keys; xsg-gpu (`menu/cfg.cpp`) for `[display]`, `[renderer]`,
the UI and the xsg-gpu-side `[debug]` keys. Nothing is passed through the environment any
more except `XSG_CONFIG`, which xsg-gpu inherits. The live-stream FIFO goes to xsg-gpu on its
command line (`--stream=`), since only one process may feed it.

**Volume classes** come from how the sound driver allocates SPU2 voices. Music is the
core 0 voices (the sequencer). Effects are core 1 voices 0–19. Voice is core 1 voices 20–23
(the VAG stream voices, `SsdAllocVoiceVagStream`, which carry scene voice and the movie
soundtracks) plus AutoDMA PCM. Scenes mix their background music into that same stream, so
it follows "Voice and movies". The gain curve is percent squared (50 % ≈ −12 dB), in Q15
per voice inside `spu2.c core_sample`. Master is applied to the final output and so also
affects `[debug] wav`. Audio off zeroes the master; `[audio] enabled = 0` at start opens no
audio device at all. The Stage 8 fallback decoder (`[audio] sound_driver = 0`) is not scaled.

## The monitor

`[display] monitor` (System > Display > Monitor; `port/gpu/monitor.cpp`): the display the game opens on, by its name, as SDL gives it;
`last` (the default, "The one it was on") goes by `[display] monitor_last`, which the game writes whenever the window comes to another
display (`SDL_EVENT_WINDOW_DISPLAY_CHANGED`).  A name that is not connected falls back to the last one, then to where the pointer is, as
before the setting.  A change applies at once; a display plugged in or out places the window again.  A name is also found under another of
SDL's video drivers when one begins with the other up to a space (KWin's virtual output is `Virtual-1` under Wayland, `Virtual-1 169093200"`
under X11); a real monitor's names may differ more between drivers.  The row shows once more than one display is connected (or the setting
is not `last`); the list is read again each time the section is open.

How: `SDL_SetWindowPosition(SDL_WINDOWPOS_CENTERED_DISPLAY(d))`.  A fullscreen window stays on the display it was made fullscreen on
whatever its position (SDL goes by that display), so a fullscreen window leaves fullscreen, is moved and goes back.
- Windows, macOS, X11: a window and a fullscreen window both move.
- Wayland: a program cannot place its window, neither where on a display nor on which; SDL refuses the move ("wayland cannot position
  non-popup windows").  It keeps the display asked for, though, and a fullscreen window is asked for on it (`xdg_toplevel.set_fullscreen`
  with that output), which the compositor honours.  So fullscreen goes to the chosen display; a window opens where the compositor puts it,
  and goes to the chosen display when made fullscreen.  Leaving fullscreen, KWin puts the window back where it was as a window.

Seen in `kwin_wayland --virtual` with two outputs (2026-12-26, `.work/tools/display/monitor.py`, `.work/shots/display/mon/`): Wayland
fullscreen opened on the second, moved live to the first and back, an unknown name fell back to the last; X11 (KWin's Xwayland) opened a
window on the second, moved it live as a window and fullscreen. Not run on Windows or macOS, nor with real monitors.

V-Sync (`[display] present`) in the System page: "On, low lag" (mailbox), "On" (fifo), "Adaptive" (auto: Granite's
`UnlockedMaybeTear`, fifo relaxed, a late picture shown at once), "Off" (immediate), each with a line on tearing and lag in the player's
words (checked 2026-12-26, unchanged).

## Game-process settings: `GpuSettings`

`port/runtime/gpu_ipc.h` (protocol version 4) adds `GpuSettings` at offset 2048 of the shm
header page, next to `GpuPad` at 1024. It is a seqlock like the pad, and holds `frame_us`
(`XSG_GPU_FRAME_US_KEEP` = leave pacing alone, 0 = uncapped), `audio_on`, `vol[4]`
(master, music, effects, voice), `restart`, and outside the seqlock `open_req` (the title's Settings), `hold` (above)
and `wide_w` (how wide the picture is, for the game's culling). xsg-gpu publishes it whenever a
setting changes. The game polls it once per vblank in `kernel.c settings_poll` →
`xsg_gpu_settings_poll`. A change is applied at that vblank: the frame period (kept when
`[debug] frame_us` is set), or `xsg_sound_set_volume` → `spu2_set_mix_gains`. All zero (no
xsg-gpu, or soft GS) keeps what the game read from settings.ini at start.

## Config file: `~/.config/xsg/settings.ini`

Location: `$XSG_CONFIG`, else `$XDG_CONFIG_HOME/xsg/settings.ini`, else
`~/.config/xsg/settings.ini`. **`XSG_CONFIG` is the only environment variable the port
reads** (besides `HOME`/`XDG_CONFIG_HOME` for the default path). Precedence is
**settings.ini > default**. Changes are written about 0.6 s after the last edit, and at
once when the menu closes. The file is rewritten whole: sections in a fixed order
(`display renderer game audio gamepad overlay keyboard debug`), unknown keys kept, comments
not kept. A line may end in a comment (` # ...`) only where the setting has a fixed list of
values (and for unknown keys); free text, a path above all, is taken whole, so a disc in a
folder named `Games #2` is found (settings.c and cfg.cpp read it so alike).
A write that fails (a full disk, a folder that may not be written) keeps the old file whole, leaves no `.tmp`, and is
tried again every 5 s. The System screen says so once, in a box with the file's path ("Settings not saved"), and
again only after a write has worked in between (`cfg.cpp WriteFailed`; `.work/tools/window/scen/m_unsaved.py`).

**Legacy environment variables (decision).** Every old `XSG_*` variable is **ignored**; the
environment never silently wins. When one is present, the game logs a deprecation line that
names the replacement, for example

```
[settings] DEPRECATED: XSG_MPEG is ignored; set [game] movies = 0 in /home/u/.config/xsg/settings.ini
```

They are not migrated automatically
(a run's env must not rewrite the user's file). Internal variables are gone:
`XSG_CFG_FROM_INI`, `XSG_SETTINGS_INI` (now `XSG_CONFIG`), `XSG_INPUT_INI`, `XSG_GPU_STREAM`
(now xsg-gpu's `--stream=` argument), `XSG_GPU_VSYNC=1` (now `[display] present = fifo`),
`XSG_FAST=1` (now `[game] fps_limit = uncapped`).

**Schema: one source.** `port/runtime/xsg_settings_table.h` is an X-macro list
`XSG_SETTING(key, legacy_env, default, values, live, description)`. The game's reader
(`settings.c`: `xsg_cfg`, `xsg_cfg_int`, `xsg_cfg_on`) and the menu's table (`menu/cfg.cpp`)
both include it, so keys, defaults and value lists cannot drift. A new setting is one line
there, and one row in page_system.cpp when a player should see it. `xsg_cfg()` returns NULL for an
empty value, like `getenv()` of an unset variable, so the old call sites kept their logic.

```ini
[display]
present = fifo
aspect = 4:3

[renderer]
gs = gpu
engine = new
native_scale = 4

[game]
fps_limit = 60
memcard_dir = /home/u/saves/xsg

[audio]
master = 80
music = 70

[gamepad]
deadzone = 8000
layout = playstation
south = CIRCLE

[overlay]
mode = fps

[keyboard]
# only differences from the default layout (STAGE10_INPUT.md §2); NONE unbinds a default
Space = CROSS
Escape = NONE
# a key that is only the button's second: the prompts show the other one
K = L2, second

[debug]
fps = 600
```

Ready-made files: `port/docs/examples/` (`field-run.ini`: the headless field recipe used by
the tools; `status-site.ini`: what the status site writes per run; `desktop.ini`: a windowed
player setup). Run one with `XSG_CONFIG=port/docs/examples/field-run.ini port/build/xsg`.

**Migration.** When settings.ini does not exist yet, `~/.config/xsg/input.ini` (same
sections and syntax) is read and written into settings.ini, and input.ini itself is left as
it is. A `[video]` section (before 2026-11-07) is moved to `[display]` on load. The
remapping syntax is unchanged. When a binding is edited in the menu, the
`[keyboard]`/`[gamepad]` sections are rewritten as the difference from the defaults.

Before xsg-gpu changes the file for an older version (the `[video]` move, `[renderer] native` to `engine`), it copies it
once to `settings.ini.old` next to it, so the version that wrote it can be put back with it. The rest of what an older
version wrote stays in the file as it was: a key this version no longer has is kept (and ignored), and a value it no longer
knows (v0.1.48's `[display] ui = rebuilt`, `prompt_style = drawn`) is read as the default but not overwritten.

### When settings.ini is wrong

A typo, a value from an older or a newer version, an empty or a binary file: the game starts and keeps what it can.
Both readers (`settings.c` for the game, `menu/cfg.cpp` for xsg-gpu) check each value against its row's `values` in
`xsg_settings_table.h`, with `port/runtime/xsg_settings_check.h`:

- a choice is matched without regard to case (`GPU` is `gpu`); `on`/`off`, `true`/`false`, `yes`/`no` are read for `0|1`;
- a number outside its range is taken as the nearest end (`window_scale = 99` is 5);
- anything else is the default, and the log says so once: `[settings] [display] ui = rebuilt is not one of
  modern|original: using modern`.

The file keeps what it says, for the version that wrote it; only a setting the player changes in the menu is written.
A key or button name that is not one is logged and skipped; the other bindings stay. `[debug]` values are not checked.
Before 2026-12-26 an unknown `[renderer] gs` ran the game with no picture and no window at all.

### Coming from v0.1.48 and before

Tested 2026-12-26 with the v0.1.48 Linux release itself, headless, in a home of its own
(`.work/tools/upgrade/scripts/`): it made a memory-card save at the test room's save point and wrote a settings.ini
with volumes, text speed, a pad layout and key bindings changed. Today's build in that home: the title's Continue
listed the card's save (imported once into the save folder, `imported.txt`; the card is not changed), the save loaded
at its place, the volumes, text speed and bindings were the player's, and `settings.ini.old` was kept. v0.1.48 run
again in the same home afterwards still showed and could load its card save. Saves made by today's build
(`.xsgsave`) are not seen by v0.1.48.

v0.1.48 kept the memory card in `~/.local/share/xsg/mc0` even when `XDG_DATA_HOME` was set elsewhere. Today's build
looks there too when `$XDG_DATA_HOME/xsg/mc0` does not exist (`memcard.c` `xsg_mc_legacy`), so such a player's saves are
found. Not tested: the Windows release's `%LOCALAPPDATA%\xsg` (the same path as today in the code), the Mac release.
Two defaults changed since: `[display] fullscreen` (now 1) and `ui` (now `modern`); a v0.1.48 player who never set
`fullscreen` starts in borderless fullscreen (Settings > Display > Fullscreen turns it off).

### settings.ini reference

Generated from `port/runtime/xsg_settings_table.h` (102 user settings, 96 `[debug]`
switches; plus the free-form binding entries of `[keyboard]`, `[keyboard_agws]`, `[keyboard_actions]`, `[gamepad]`,
`[gamepad_actions]`, `[modes]` and the stored profiles of `[control_profiles]`). "replaces" is the
environment variable the setting took over; it is no longer read.

| key | default | values | applies | replaces | description |
|---|---|---|---|---|---|
| `[display] fullscreen` | `1` | 0, 1 | live | `XSG_GPU_FULLSCREEN` | Borderless fullscreen (F11 and Alt + Enter toggle). |
| `[display] window_scale` | `3` | 1..5 | live | `XSG_GPU_SCALE` | The window's height when not fullscreen: 480, 720, 900, 1080 or 1440 lines. |
| `[display] monitor` | `last` | last, a display's name | live | – | The display the game opens on, by its name (the System page lists those connected; seen once more than one is). last: the one it was on. A display that is gone: the last one, else where the pointer is. Wayland lets a program choose only a fullscreen window's display: a window opens where the compositor puts it, and goes to the chosen display when made fullscreen ("The monitor" above). |
| `[display] monitor_last` | `` | a display's name | kept by the game | – | The display the game was on last, written when the window comes to another one. |
| `[display] present` | `mailbox` | mailbox, fifo, immediate, auto | live | `XSG_GPU_PRESENT` | Swapchain present mode (fifo = vsync; replaces XSG_GPU_VSYNC=1). |
| `[display] frame_rate` | `original` | original, 60, 120, 144, 165, 240, display, unlimited | live | – | Pictures a second: the game's own (30 mostly), or others drawn between them (new engine). The game's speed stays what it is; it is seen one of its pictures later. |
| `[display] hdr` | `0` | 0, 1 | live | – | HDR output, when the screen is in HDR mode (otherwise SDR, as before); the interface stays at paper white, lamps and spells of the new renderer go brighter. |
| `[display] hdr_white` | `auto` | auto, 100, 140, 200, 250, 300, 400, 500 | live | – | HDR: paper white in nits, how bright white of the picture and the interface is. auto: the system's SDR brightness. |
| `[display] hdr_peak` | `auto` | auto, 400, 600, 800, 1000, 1500, 2000, 4000 | live | – | HDR: the brightest a highlight may be, in nits. auto: what the screen reports. |
| `[display] hdr_format` | `auto` | auto, scrgb, hdr10 | live | – | HDR: how it goes to the screen. auto: scRGB where the driver offers it, else HDR10. |
| `[display] aspect` | `4:3` | 4:3, 16:9, stretch | live | `XSG_GPU_ASPECT` | Display aspect ratio. |
| `[display] scale_mode` | `fit` | fit, integer | live | `XSG_GPU_SCALEMODE` | Fit the window, or integer scaling: whole multiples of 448 lines. Only for a picture of the PS2's lines (engine = ps2, or resolution = exact). |
| `[display] filter` | `linear` | linear, nearest | live | `XSG_GPU_FILTER` | How a picture of the PS2's lines (engine = ps2, or resolution = exact) is enlarged to the window. The new engine draws others at the window's size. |
| `[display] ui` | `modern` | modern, original | live | `XSG_GPU_UI` | The game's interface: modern (native PC menus, saves and HUD, at any resolution) or original (the PS2's 2D). |
| `[display] language` | `auto` | auto, en, a language file's code (de) | live | – | The language of the port's own menus and messages (TRANSLATING.md): auto, the system's when there is a file for it, else English. The disc's texts stay as they are (a mod's text/). |
| `[display] prompts` | `auto` | auto, xbox, playstation, nintendo, deck, keyboard | live | – | Button prompts in the modern UI (auto: the connected controller, or the keyboard; on a Steam Deck its own). |
| `[display] prompt_style` | `default` | default, white, outline | live | – | How the gamepad's buttons are drawn (Kenney's Input Prompts, CC0): in colour, white, or as outlines. |
| `[display] text_size` | `100` | 80..150 | live | – | The size of what is there to be read (modern UI), in percent of the original's: dialogue, the subtitles of scenes and films, choices, a shop's wares and their descriptions, mail and the U.M.N. talk. Long lines wrap (a page of dialogue that has to is set anew as one paragraph; the game's breaks stay before a list's item, a quote, a dash and after a colon), long lists and mail scroll; a mail set in the PS2's columns grows only as far as its pane is wide. Over 100 the menus', the fight HUD's, the hints' and the notices' text grow too, as far as each screen has room (labels and lines fully, figures by three quarters, headings by half, titles by a quarter); a box that cannot grow takes the largest size its text fits. Under 900 lines (a Steam Deck's 800) no text is drawn under 17.5 pixels, key caps included (PCUI.md, Writing a page). |
| `[display] subtitle_backing` | `0` | 0, 1 | live | – | 1: a dark band behind the subtitles of scenes and films (modern UI). |
| `[display] ui_motion` | `1` | 0, 1 | live | – | Motion in the modern UI: lists that come in, the focus' trail, bars that fill (0: everything stands still). |
| `[display] screen_shake` | `100` | 0..100 | live | – | How much camera shake is left, in fights and scenes (percent; 0: none). |
| `[display] flashes` | `100` | 20..100 | live | – | How bright full-screen flashes are, in fights and scenes (percent; a flash still shows at the lowest, and a fade to white between two scenes stays whole; the new graphics engine). |
| `[display] color_safe` | `0` | 0, 1 | live | – | 1: marks told apart by color alone take colors every kind of color blindness keeps apart; a ring marks enemies on the maps, a warning sign a party member low on HP, a lock a door or ladder held shut. |
| `[display] widescreen` | `auto` | auto, 0, 1 | live | – | Widescreen (new engine): the 3D scene drawn wider, the PS2 2D in the center. auto: as wide as the window, up to 24:9; 1: up to 16:9; 0: off (display.aspect). |
| `[display] cutscene_shape` | `game` | game, 4:3, 16:10, 16:9, 21:9 | live | – | The picture's shape in cutscenes (new engine), black beside it; game: as the rest of the game. Fights, the field and the menus keep `widescreen`; a shape as wide as the window or wider fills it. The bars slide in and out over half a second (CAMERA.md "Cutscene shape"). |
| `[display] hud_inset` | `0` | 0..100 | live | – | How far the HUD (health, turns, minimap, goal, prompts) stands in from the screen's sides, for ultrawide displays (percent; 0: at the edges, 100: within the middle 4:3). The edges are the scene's: in a window wider than widescreen draws (past 24:9, or past 16:9 with `widescreen = 1`) the HUD stays beside the scene, not out in the black (`ui.cpp` `Begin`; 32:9, 2026-12-26). |
| `[display] minimap` | `1` | 0, 1 | live | – | The room's map in a corner while you explore (modern UI). |
| `[display] minimap_turn` | `camera` | camera, north | live | – | The minimap turns with the camera, or keeps north up. Either way an N on its rim marks north. |
| `[display] minimap_size` | `medium` | small, medium, large | live | – | The minimap's size. |
| `[display] minimap_corner` | `bottom_right` | top_left, top_right, bottom_left, bottom_right | live | – | The minimap's corner. |
| `[display] minimap_opacity` | `85` | 30..100 | live | – | How solid the minimap is (percent). |
| `[display] minimap_chests` | `0` | 0, 1 | live | – | Containers on the minimap and the large map (spoilers). |
| `[display] map_doors` | `1` | 0, 1 | live | – | Doors and exits on the minimap and the large map, and why a shut one is shut. |
| `[display] map_ladders` | `1` | 0, 1 | live | – | Ladders and lifts on the minimap and the large map. |
| `[display] map_saves` | `1` | 0, 1 | live | – | Save points on the minimap and the large map. |
| `[display] map_shops` | `1` | 0, 1 | live | – | Shops on the minimap and the large map. |
| `[display] map_machines` | `1` | 0, 1 | live | – | The EVS and its way back on the minimap and the large map. |
| `[display] map_button` | `l3` | none, l3, r3 | live | – | Only the default binding of the action, from before the bindings had it (STAGE10_INPUT.md §3). |
| `[display] photo_key` | `f8` | none, f2, f3, f4, f6, f7, f8, p, home, insert | live | – | Only the default binding of the action, from before the bindings had it (STAGE10_INPUT.md §3). |
| `[display] photo_button` | `r3` | none, r3, l3, l3+r3 | live | – | Only the default binding of the action, from before the bindings had it (STAGE10_INPUT.md §3). |
| `[display] photo_double` | `0` | 0, 1 | live | – | Photo mode's pictures at twice the size. |
| `[display] inspector` | `0` | 0, 1 | live | – | An inspector for modders and testers (the `` ` `` key, or View with LB and RB held): the room, its people, scripts, sounds and files read. It changes nothing in the game. |
| `[display] crt` | `off` | off, scanlines, consumer, trinitron, pvm, shadow | live | `XSG_GPU_CRT` | CRT filter style (the picture as on a tube TV). |
| `[display] crt_strength` | `100` | 0..100 | live | `XSG_GPU_CRT_STRENGTH` | CRT filter strength (percent). |
| `[display] crt_interlace` | `1` | 0, 1 | live | `XSG_GPU_CRT_INTERLACE` | CRT: one beam per field line, blending odd and even lines as an interlaced TV. |
| `[display] crt_scanlines` | `-1` | -1..100 | live | `XSG_GPU_CRT_SCANLINES` | CRT scanline darkness (percent; -1: the style's). |
| `[display] crt_mask` | `-1` | -1..100 | live | `XSG_GPU_CRT_MASK` | CRT phosphor mask strength (percent; -1: the style's). |
| `[display] crt_halation` | `-1` | -1..100 | live | `XSG_GPU_CRT_HALATION` | CRT halation, the wide glow (percent; -1: the style's). |
| `[display] crt_bloom` | `-1` | -1..100 | live | `XSG_GPU_CRT_BLOOM` | CRT bloom, bright areas spreading (percent; -1: the style's). |
| `[display] crt_curvature` | `-1` | -1..100 | live | `XSG_GPU_CRT_CURVATURE` | CRT screen curvature (percent; -1: the style's). |
| `[renderer] gs` | `gpu` | gpu, soft, both | restart | `XSG_GS` | GS backend: gpu (xsg-gpu, the menu), soft (software GS, no window/menu), both (compare). |
| `[renderer] native_scale` | `auto` | auto, 1, 2, 3, 4, 5, 6, 7, 8 | live | `XSG_GPU_NATIVE_SCALE` | With resolution = exact: 448 lines times this. auto: what the window's height needs. |
| `[renderer] sky` | `enhanced` | original, enhanced | live | | Skies and stars: original (the PS2's pictures, their gaps and seams repaired), or enhanced (clouds and stars drawn at your resolution; not with engine = ps2). |
| `[renderer] soft_particles` | `0` | 0, 1 | live | – | New renderer: effects fade out where they meet the floor and walls behind them, instead of ending in a straight line (an addition; the PS2 cut them). |
| `[renderer] engine` | `new` | new, ps2 | live | – | What draws the game: new, the PC engine (ENGINE.md); ps2, the PS2's graphics chip reproduced, at 512 x 448. Any other value (older files: classic) is read as new; an older file with native = 0 and no engine, as ps2. |
| `[renderer] resolution` | `auto` | exact, auto, 50, 67, 75, 100, 141, 200 | live | – | New engine: the scene's size in percent of the window's height and width. auto: up to 200, as the graphics card allows; exact: 448 lines times `native_scale`. |
| `[renderer] antialiasing` | `1` | 0, 1, 2, 3 | live | – | New engine: edges smoothed in the finished picture at a `resolution` of 100 or less (Edge smoothing): 1 fast (morphological), 2 fine (in the manner of SMAA), 3 temporal (TAA: the models drawn a fraction of a pixel aside each picture and laid over the pictures before; at any resolution, on the scene before it is scaled; fine where it cannot). High and Ultra take 2, Redux 3. |
| `[renderer] texture_filter` | `smooth` | original, smooth | live | – | New engine: mipmaps and 16x anisotropic filtering, or the PS2's sampling. |
| `[renderer] textures` | `original` | original, enhanced | live | – | New engine: the models' textures at four times their size, made in the background and kept in the cache folder. |
| `[renderer] texture_cache` | `2048` | 256..1048576 | live | – | New renderer: the most the cache folder's enhanced textures may take, in MB; the ones longest unused go first (all the game's come to about 1.4 GB). |
| `[renderer] texture_dump` | `0` | 0, 1 | live | – | New renderer: 1 writes each model texture once, when it is first drawn, into textures_written beside the mods folder, for texture packs (MODS_TEXTURES.md). |
| `[renderer] ao` | `0` | 0..100 | live | – | New renderer: how much darker it gets in corners, under furniture and at feet, in percent. 0 = off. |
| `[renderer] glow` | `0` | 0..100 | live | – | New engine: lamps, screens and other bright things that shine spill light over their edges, in percent. 0 = off. |
| `[renderer] bounce_light` | `0` | 0..100 | live | – | New engine: light from lit floors and walls near a figure falls on it, in percent. 0 = off. |
| `[renderer] sharpen` | `0` | 0..100 | live | – | New engine: the 3D picture is sharpened after it is enlarged to the window, before text and menus are drawn, in percent. 0 = off. |
| `[renderer] rim_light` | `0` | 0..100 | live | – | New engine: a soft edge of light round the characters, in the colors of what lies around them, in percent. 0 = off. |
| `[renderer] character_shading` | `1` | 0, 1 | live | – | New engine: hair, skin, cloth and eyes of character models from mods are lit as such (MODS.md, Models), and those figures throw a shadow on themselves. The game's own models stay as they are. |
| `[renderer] surface_detail` | `0` | 0..100 | live | – | New engine: relief out of the textures (Surface detail): where a texture is darker than around it (a seam, a groove) the picture darkens a little, the light the game gave is changed as by bumps of the texture's height, and what the artists named metal takes a faint shine. Faces, what glows and what is blended keep theirs. Redux 60. |
| `[renderer] relief` | `0` | 0..100 | live | – | New engine: the seams, tiles and panels of floors and walls are cut into them: they shift against each other as the camera moves, in percent of 4 cm at most. 0 = flat. Redux 50. |
| `[renderer] character_light` | `0` | 0..100 | live | – | New engine: the characters are lit from where the room's light comes from, as their shadows fall, and shade themselves and each other, in percent. 0 = as the game lights them. Needs `shadows`. Redux 80. |
| `[renderer] character_shine` | `0` | 0..100 | live | – | New engine: hair, metal and leather of the characters shine in the light, each in its own way, in percent. 0 = off. Needs `shadows`. Redux 60. |
| `[renderer] effect_light` | `0` | 0..100 | live | – | New engine: spells, shots and explosions shine on the floor, the walls and the people round them, in percent. 0 = off. Redux 60. |
| `[renderer] light_beams` | `0` | 0..100 | live | – | New engine: the air under a room's bright lamps is lit, and dust drifts through it, in percent. 0 = off. Redux 60. |
| `[renderer] distance_blur` | `0` | 0..100 | live | – | New engine: in play, what lies far behind the character is a little out of focus, in percent. 0 = off. Redux 50; cutscenes have `depth_of_field`. |
| `[renderer] haze` | `0` | 0..100 | live | – | New engine: what lies far in the picture gives way a little to the colour of the distance (from the picture itself), by the picture's own depth: the nearest stays clear, the farthest takes most. In percent. 0 = off. |
| `[renderer] reflections` | `0` | 0..100 | live | – | New engine: flat floors mirror what stands on them and around them, as far as the picture shows it, in percent. 0 = off. |
| `[renderer] depth_of_field` | `0` | 0..100 | live | – | New engine: in cutscene close-ups, what lies far from the character in focus is blurred as a camera lens would, in percent. 0 = off. |
| `[renderer] color_grade` | `0` | 0..100 | live | – | New engine: a gentle film look on the 3D picture (soft contrast curve, livelier color, warmer lights, cooler shadows), in percent; changes the original's colors. Text and menus are not touched. 0 = off. |
| `[renderer] light_quality` | `full` | small, full | live | – | New renderer: how finely `ao` is worked out. small: for graphics cards that are short of time. |
| `[renderer] shadows` | `0` | 0..100 | live | `XSG_GPU_SHADOWS` | Real shadows from the scene's key light (new engine, shadow map): strength in percent, 0 = off. |
| `[renderer] vulkan_overlays` | `0` | 0, 1 | restart | – | 1: let overlay and capture tools (Steam, GOG Galaxy, XSplit, OBS, RTSS, ...) hook the renderer's Vulkan calls. Off by default: they slow every draw. |
| `[renderer] gpu` | (empty) | text | restart | `XSG_GPU_DEVICE` | Vulkan GPU index (blank: the discrete one); the log lists them. |
| `[renderer] ssaa` | `1` | 1, 2, 4, 8, 16 | restart | `XSG_GPU_SSAA` | Super-sampling of the PS2 graphics chip reproduced (engine = ps2). Costs memory. |
| `[renderer] ssaa_textures` | `0` | 0, 1 | restart | `XSG_GPU_SSAA_TEX` | Super-sampled textures (SSAA >= 2). |
| `[renderer] hires_scanout` | `0` | 0, 1 | live | `XSG_GPU_HIRES` | High-resolution scanout (SSAA >= 4). |
| `[game] fps_limit` | `60` | 60, 30, 120, uncapped | live | `XSG_FAST` | Vblank rate = game speed; uncapped replaces XSG_FAST=1. |
| `[game] modified_disc` | `0` | 0, 1 | restart | – | 1: accept program files (SLUS, overlays) that differ from the US release but keep its size, e.g. a fan translation that patches text in place. |
| `[game] text_speed` | `normal` | normal, fast, instant | live | – | How fast dialogue text types out: normal (the original), fast (3x), instant (a line at once). |
| `[game] agws_controls` | `pc` | pc, sticks | live | – | The A.G.W.S. Battle: pc (keys and mouse, or a stick to walk and one to turn) or sticks (the PS2's: both sticks as a tank's levers). |
| `[game] camera` | `fixed` | fixed, free | live | – | The camera while walking: fixed (the game's own) or free (third person: behind the leader, turned with the right stick or the mouse; port/runtime/freecam.c). |
| `[game] camera_distance` | `32` | 10..80 | live | – | How far the third-person camera is from the leader, tenths of a metre. |
| `[game] camera_fov` | `50` | 35..80 | live | – | The third-person camera's field of view from top to bottom, degrees (the game's own has 40). |
| `[game] camera_speed` | `100` | 20..300 | live | – | How fast the right stick turns the third-person camera (percent). |
| `[game] camera_follow` | `1` | 0, 1 | live | – | The third-person camera comes round behind the leader while she runs and nobody turns it. |
| `[game] camera_invert` | `0` | 0, 1 | live | – | The third-person camera looks up when the stick or the mouse goes down. |
| `[game] camera_mouse` | `100` | 20..300 | live | – | How fast the mouse turns the third-person camera (percent). |
| `[game] camera_curve` | `standard` | linear, standard, precise | live | – | The right stick's response for the third-person camera: linear, or slower near the middle (standard: squared, precise: cubed). |
| `[game] camera_invert_x` | `0` | 0, 1 | live | – | The third-person camera turns left when the stick or the mouse goes right. |
| `[game] camera_center_button` | `r3` | none, l3, r3 | live | – | The game's button that turns the third-person camera behind the leader (R3: the right stick's click, the key 3). The large map's, the goal's and fast-forward's buttons stay theirs; it wins over photo mode's. |
| `[game] text_auto` | `0` | 0, 1 | live | – | 1: a page of dialogue or of the combat tutorial goes on by itself after the time it takes to read it (R1 while somebody talks). |
| `[game] progress_hints` | `0` | 0, 1 | live | – | On coming into an area, says when something is still to be found there. |
| `[game] hints` | `1` | 0, 1 | live | – | Short control hints the first time a control is of use (First-time control hints). |
| `[game] hints_done` | `0` | a number | live | – | The control hints already done, a bit each; 0 shows them all again. |
| `[game] progress_show_all` | `0` | 0, 1 | live | – | The Progress page also names what the party has not seen yet (switched on the page). |
| `[game] log_goal` | `change` | off, change, always | live | – | The story's current goal top left over the field: for a few seconds when it changes and after loading, small all the time, or only on J. |
| `[game] log_warnings` | `1` | 0, 1 | live | – | Once, shortly before the story leaves places behind for good, a note says how many things there have not been found. |
| `[game] log_sides` | `1` | 0, 1 | live | – | The Log lists side goals, and a note says when a Segment Address is found or opened. |
| `[game] log_button` | `none` | none, l3, r3 | live | – | Only the default binding of the action, from before the bindings had it (STAGE10_INPUT.md §3). |
| `[game] quick_heal` | `ethers` | off, ethers, items | live | – | H while exploring heals everybody under 90 % HP: with the healing Ethers there is EP for, then with items; or with items only. A note says what was used. |
| `[game] heal_button` | `none` | none, l3, r3 | live | – | Only the default binding of the action, from before the bindings had it (STAGE10_INPUT.md §3). |
| `[game] update_check` | `0` | 0, 1 | live | – | At the title, asks which release is the newest and says so when it is newer (Update check). |
| `[game] text_auto_speed` | `normal` | slow, normal, fast | live | – | How long `text_auto` leaves a page: 17 (slow), 25 or 43 (fast) letters a second. |
| `[game] battle_speed` | `normal` | normal, fast, fastest | live | – | Fights: what is only watched (attacks, Ether, the enemies' turns) at the original pace, twice (`fast`) or three times it (`fastest`). Menus, choosing a move and texts keep theirs. |
| `[game] difficulty` | `original` | story, easy, original, hard, expert | live | – | Fights: the damage the party deals and takes, the experience, points and money it wins, how fast its Boost gauge fills (see "Difficulty, cheats, auto battle"). |
| `[game] auto_battle` | `1` | 0, 1 | live | – | The fights have a button (L3) with which the party fights by itself until any other button is pressed. |
| `[game] auto_battle_items` | `basic` | basic, all | live | – | The items the auto battle may use: those the shops sell (Med Kit, S and DX, Ether Pack and S, Revive), or any that heals, revives or gives back EP. |
| `[game] turbo_speed` | `3` | 2, 3, 4, 8, uncapped | live | – | Fast-forward speed while Tab is held (or toggled). |
| `[game] turbo_sound` | `cutscenes` | cutscenes, always, never | live | – | What of the sound runs with the picture under fast-forward, at its own pitch: a cutscene's and a movie's, all of it (up to 4x), or none (as before 2026-12-26). |
| `[game] turbo_button` | `extra` | none, l3, r3, extra | live | – | Only the default binding of the action, from before the bindings had it (STAGE10_INPUT.md §3). |
| `[game] turbo_toggle` | `0` | 0, 1 | live | – | 1: Tab switches fast-forward on and off instead of while held. |
| `[game] skip` | `hold` | hold, press | live | – | How a cutscene is skipped: hold Triangle (the Menu key) for a second, or press it while the prompt shows. |
| `[game] movies` | `1` | 0, 1 | live | `XSG_MPEG` | Play the FMV movies. |
| `[game] unfocused` | `pause` | pause, mute, run | live | – | While the window is in the background: the game stands still, only its sound is off, or it goes on. |
| `[game] uncensored` | `0` | 0, 1 | live | – | Uncensored 3039C scene: plays uncensored/3039C_un.pss in place of the disc's 3039C.pss. |
| `[game] uncensored_subs` | `1` | 0, 1 | live | – | English subtitles at the top of the screen in the uncensored 3039C (its picture has the Japanese release's subtitles). |
| `[game] uncensored_dir` | (empty) | text | live | – | Folder holding 3039C_un.pss (empty: the uncensored folder in the install root, else <game_dir>/uncensored). |
| `[game] save_dir` | (empty) | text | restart | – | Folder for saves (empty: Saved Games\Xenosaga Episode I Redux; on Linux ~/.local/share/xsg/saves). |
| `[game] autosave` | `1` | 0, 1 | live | – | Save on entering a room, at most once a minute. |
| `[game] autosave_keep` | `3` | 1..20 | live | – | How many autosaves are kept. |
| `[game] autosave_scenes` | `1` | 0, 1 | live | – | Also save at the start of every cutscene (`scene.xsgsave`, one file, "Scene start" on the Saves page); its load starts that scene again. Modern menus only (spec/save.md §2). |
| `[game] save_anywhere` | `1` | 0, 1 | live | – | Save from the menu wherever it is safe, not only at save points. |
| `[game] memcard` | `1` | 0, 1 | live | `XSG_MC` | Memory card in slot 1. |
| `[game] memcard_dir` | (empty) | text | live | `XSG_MC_DIR` | Memory card folder (empty: ~/.local/share/xsg/mc0), or a card image (`.ps2`, as Saves, Export for PS2 makes): mounted read-only, the classic interface loads from it and cannot save to it. |
| `[game] game_dir` | (empty) | text | restart | `XSG_GAME_DIR` | Game data folder with iso/ (and optionally extracted-iso/) (empty: build default). |
| `[game] iso` | (empty) | text | restart | `XSG_ISO` | Disc image path (empty: the first image in <game_dir>/iso). Set by the first-run setup screen (SETUP.md). |
| `[game] elf` | (empty) | text | restart | `XSG_ELF` | SLUS_204.69 path (empty: <game_dir>/extracted-iso/SLUS_204.69, else read from the disc image). |
| `[game] screenshot_dir` | (empty) | text | live | `XSG_SCREENSHOT_DIR` | Folder for menu screenshots (empty: ~/Pictures/xsg). |
| `[cheat] one_hit` | `0` | 0, 1 | live | – | Every enemy the party hits falls, except where the story makes it unbeatable. |
| `[cheat] no_encounters` | `0` | 0, 1 | live | – | Touching an enemy on the map starts no fight. Fights that the story starts still come. |
| `[cheat] party_haste` | `0` | 0, 1 | live | – | The party has its turns about twice as often, as under Haste. |
| `[cheat] no_damage` | `0` | 0, 1 | live | – | The party loses no HP, in an A.G.W.S. too. Fights the story lets you lose stay as they are. |
| `[cheat] no_ailments` | `0` | 0, 1 | live | – | Poison, Stop and the other bad states do not take on the party. Fights the story lets you lose stay as they are. |
| `[cheat] keep_items` | `0` | 0, 1 | live | – | Using an item, in a fight or in the menu, does not use it up. |
| `[cheat] keep_ep` | `0` | 0, 1 | live | – | Ethers, techs and weapons cost the party no EP. |
| `[cheat] boost` | `0` | 0, 1 | live | – | The party can always Boost. |
| `[cheat] drops` | `off` | off, always, rare | live | – | off: the game's chance. always: every enemy drops an item. rare: the rare item where it has one. |
| `[cheat] exp_rate` | `1` | 1, 2, 3, 5, 10 | live | – | Experience after a fight, times this, after the difficulty. |
| `[cheat] money_rate` | `1` | 1, 2, 3, 5, 10 | live | – | Money after a fight, times this, after the difficulty. |
| `[cheat] points_rate` | `1` | 1, 2, 3, 5, 10 | live | – | T.Pts, E.Pts and S.Pts after a fight, times this, after the difficulty. |
| `[audio] enabled` | `1` | 0, 1 | live | `XSG_AUDIO` | Sound output (0 at start: no audio device is opened; live: mutes the mix). |
| `[audio] sound_driver` | `1` | 0, 1 | restart | `XSG_SOUND` | Run the game's sound driver (RSSD) at all. |
| `[audio] master` | `100` | 0..100 | live | – | Master volume. |
| `[audio] music` | `100` | 0..100 | live | – | Music volume. |
| `[audio] effects` | `100` | 0..100 | live | – | Effects volume. |
| `[audio] voice` | `100` | 0..100 | live | – | Voice volume (the cutscenes' voices and music stream). |
| `[audio] movie` | `100` | 0..100 | live | – | Movie volume. A settings file without it takes `voice`'s value once. |
| `[audio] device` | (empty) | text | live | – | The sound device by its name (empty: the system's default). While it is not there the default plays. |
| `[audio] latency` | `normal` | normal, low, high | live | – | Sound queued ahead of the device: about 25, 50 or 100 ms. |
| `[audio] music_repeat` | `all` | off, all, one | live | – | The Theater's music player, when a piece has ended: the next one, round the list (all), the same again (one), or nothing (off). |
| `[audio] music_shuffle` | `0` | 0, 1 | live | – | 1: the music player plays its pieces in a shuffled order. |
| `[audio] music_fade` | `0` | 0, 1 | live | – | 1: the music player fades a piece that goes round out after its second round (0: it goes round as in the game). |
| `[audio] read_aloud` | `0` | 0, 1 | live | – | 1: the system's voice reads the menus aloud, and in fights and the field what is chosen (Accessibility, "Reading aloud" below). |
| `[audio] read_talk` | `0` | 0, 1 | live | – | 1: with read_aloud, also the lines people say that have no voice of their own; 0: only who speaks. |
| `[audio] speech_rate` | `100` | 50..300 | live | – | How fast the voice reads, in percent of its usual pace. |
| `[gamepad] deadzone` | `8000` | 0..32000 | live | – | Left stick dead zone. |
| `[gamepad] deadzone_right` | `8000` | 0..32000 | live | – | Right stick dead zone. |
| `[gamepad] sensitivity_left` | `100` | 50..200 | live | – | How strongly the left stick counts past its dead zone (percent). |
| `[gamepad] sensitivity_right` | `100` | 50..200 | live | – | How strongly the right stick counts past its dead zone (percent). |
| `[gamepad] invert_lx`, `invert_ly`, `invert_rx`, `invert_ry` | `0` | 0, 1 | live | – | One stick axis the other way round. |
| `[gamepad] swap_sticks` | `0` | 0, 1 | live | – | The left stick does what the right one does and the other way round. |
| `[gamepad] trigger_threshold` | `8000` | 0..32000 | live | – | Left trigger press threshold. |
| `[gamepad] trigger_threshold_right` | `8000` | 0..32000 | live | – | Right trigger press threshold. |
| `[gamepad] device` | `all` | all, last, a GUID | live | – | Which controller plays: every one, the one used last, or one controller (all while that one is not connected). |
| `[gamepad] background` | `0` | 0, 1 | live | – | Controllers work while the window is in the background (with `[game] unfocused` run or mute). |
| `[gamepad] pause_on_disconnect` | `1` | 0, 1 | live | – | The game pauses when the controller you play with is disconnected. |
| `[gamepad] profile` | `Default` | text | live | – | The control profile in use; the others are kept in `[control_profiles]` (STAGE10_INPUT.md §3). |
| `[gamepad] layout` | `auto` | auto, xbox, playstation, nintendo | live | – | The gamepad's make, for its buttons' names and pictures. auto: what the gamepad says it is. |
| `[gamepad] confirm` | `pc` | pc, ps2 | live | – | Default buttons. pc: the bottom one confirms and the right one cancels (Nintendo: the other way round, A confirms); ps2: each where the PS2 pad had it, so the right one confirms. |
| `[gamepad] rumble` | `100` | 0..100 | live | – | Vibration strength (percent; 0: off). |
| `[gamepad] rumble_heavy` | `100` | 0..100 | live | – | Strength of the heavy motor's jolts (percent of the vibration's). |
| `[gamepad] rumble_light` | `100` | 0..100 | live | – | Strength of the light motor's buzz (percent of the vibration's). |
| `[mouse] enabled` | `1` | 0, 1 | live | – | Play with the mouse. |
| `[mouse] hover` | `1` | 0, 1 | live | – | Hovering an entry in battle and in the game's own lists selects it (off: only a click does). The rebuilt menus go by clicks either way. |
| `[mouse] field` | `hold` | off, hold, click | live | – | Walking: hold the left button to walk toward the pointer, or click a spot to walk there. |
| `[mouse] run_radius` | `96` | 16..400 | live | – | Pointer distance from the player (game px) at which walking becomes running. |
| `[mouse] click_advances` | `1` | 0, 1 | live | – | A left click where nothing is clickable confirms (advances text, talks). |
| `[mouse] turn_speed` | `100` | 20..300 | live | – | How far the mouse turns the A.G.W.S. in the A.G.W.S. Battle (percent). |
| `[mouse] hide_after` | `3` | 0..30 | live | – | Hide the pointer after this many idle seconds (0: never). |
| `[mouse] pointer_size` | `system` | system, large, larger | live | – | The mouse pointer: the system's own, or drawn twice or three times as large. |
| `[menu] advanced` | `0` | 0, 1 | live | – | The system screen shows the finer and riskier settings too. |
| `[achievements] enabled` | `0` | 0, 1 | live | – | RetroAchievements, casual mode (`ACHIEVEMENTS.md`): logs in with the kept token, loads the disc's set. |
| `[achievements] notices` | `1` | 0, 1 | live | – | A notice at the top of the screen when one is unlocked. |
| `[achievements] presence` | `1` | 0, 1 | live | – | 0: the site is not told what the player is doing. |
| `[achievements] host` | (empty) | URL | at the next start of achievements | – | Another server than retroachievements.org, for tests: `http://127.0.0.1:PORT`. |
| `[mods] enabled` | `1` | 0, 1 | live | – | Use the mods in the mods folders (0: the game as on the disc). MODS.md. |
| `[mods] order` | – | – | live | – | Mod folder names, comma-separated: the first wins where two have the same file. Others come after, by name. |
| `[mods] off` | – | – | live | – | Mod folder names, comma-separated, that are switched off. |
| `[mods] dir` | – | – | live | – | Another folder with mods in it, after the data folder's mods and the one beside the program. |
| `[mods] scan` | – | – | live | – | Changed by the Mods page's Look for new mods: both processes look at the mod folders again. |
| `[overlay] mode` | `off` | off, fps, full | live | `XSG_GPU_OVERLAY` | Performance overlay (F10 cycles). |
| `[debug] log` | (empty) | text | restart | `XSG_LOG` | Log level (number; empty: default). |
| `[debug] log_file` | (empty) | text | restart | `XSG_LOG_FILE` | Write the game log to this file instead of stderr. |
| `[debug] timeout` | (empty) | text | restart | `XSG_TIMEOUT` | Exit after N seconds. |
| `[debug] gpu_bin` | (empty) | text | restart | `XSG_GPU_BIN` | xsg-gpu binary (empty: gpu/xsg-gpu next to xsg). |
| `[debug] headless` | `0` | 0, 1 | restart | `XSG_GPU_HEADLESS` | xsg-gpu without a window. |
| `[debug] present_thread` | `1` | 0, 1 | restart | – | Hand frames to the window on a thread of their own; 0: on the renderer's, which waits for it. |
| `[debug] rebar` | (empty) | text | restart | – | 1: buffers streamed to the card each frame live in its memory (Resizable BAR); 0: in the computer's. Empty: in the card's when it lets the computer write over 1 GB of it. |
| `[debug] vulkan_validation` | `0` | 0, 1 | restart | `XSG_GPU_VVL` | Check every Vulkan call, sync included, and log what is wrong (slow; needs the Vulkan validation layer). |
| `[debug] card_basic` | `0` | 0, 1, blend | restart | – | 1: the new engine leaves out what it only uses where the graphics card has it (blending set while drawing, BC textures, anisotropic filtering, the driver's own copies, 16 bit targets), to try the ways without them. blend: only blending set while drawing, as on the Mac. |
| `[debug] engine_alone` | `1` | 0, 1 | live | – | 0: with the new renderer the PS2 chip is fed as well (the GS picture to compare with). |
| `[debug] pmode_raw` | `0` | 0, 1 | restart | `XSG_GPU_PMODE_RAW` | Scan out PMODE as the game wrote it. |
| `[debug] stream` | (empty) | text | restart | `XSG_STREAM` | Raw 512x448 RGB24 live stream FIFO path. |
| `[debug] agent_keys` | `0` | 0, 1 | restart | – | Test: the agent's buttons go along with the player's keys and pads instead of replacing them. |
| `[debug] freecam_patch` | (empty) | text | restart | – | Test: a file with lines like those of port/runtime/freecam_rooms.h, used in place of them. |
| `[debug] jump` | (empty) | text | restart | – | Test room: once the first field runs, jump to this scene (cf1234, ev0123; cf1234:N for entrance N; port/runtime/rooms.c). |
| `[debug] defocus9` | (empty) | text | restart | – | Test: FROM,TO: the dream's field interpolation (defocus type 9, EXTWRITE) between these vblanks in the field (port/runtime/rooms.c). |
| `[debug] engine_extwrite` | `1` | 0, 1 | restart | – | 0: the new renderer leaves out EXTWRITE's copy (defocus type 9, engine/eg_display.cpp), to see what it does. |
| `[debug] engine_solid` | `1` | 0, 1 | restart | – | 0: the new renderer draws every part with its shader's discard, as before 2026-12-25: the same picture, slower (to compare). |
| `[debug] engine_large` | (empty) | text | restart | – | from,to: the new renderer takes these steps for ones with something large missing, and keeps its last picture. |
| `[debug] engine_kept` | (empty) | text | restart | – | The new renderer: what it keeps of models and textures, in the log every 300 vblanks. |
| `[debug] engine_nap` | (empty) | text | restart | – | Milliseconds, at most, the new renderer's texture threads wait at random before each job (tests: work that comes late). |
| `[debug] engine_fail` | (empty) | text | restart | – | The new renderer: every Nth texture image comes back empty, as when the graphics card's memory is full (tests). |
| `[debug] card_mb` | (empty) | text | restart | – | Megabytes: the graphics card's own memory is taken as that small, and what would go over it fails as on a small card that is full (tests). |
| `[debug] text_log` | `0` | `0`, `1` | restart | – | The log gets a line when a dialogue, subtitle or choice comes, changes or goes, from the game's windows and from what the modern UI drew of it (Text log, below). |
| `[debug] card_log` | `0` | `0`, `1` | restart | – | Logs each piece of memory the renderer takes from the graphics card's driver and gives back (tests). |
| `[debug] engine_drops` | `0` | 0, 1 | restart | – | The new renderer: what it leaves out of its pictures (no model, no texture), by reason and name, in the log. |
| `[debug] engine_shot` | (empty) | text | restart | – | The new renderer's pictures made at these vblanks, raw, into native_dir. |
| `[debug] engine_mid` | (empty) | text | restart | – | The new renderer: every step made again from its two neighbours, its error in the log; those of these numbers raw into native_dir. |
| `[debug] pipelines_seen` | (empty) | text | restart | – | A file: the pipelines a draw had to make itself are added to it, as they are met, and none are made ahead (port/tools/pipelines_list.py makes the list of those from it). |
| `[debug] hdr_test` | (empty) | text | restart | – | HDR without a screen: a folder. The encoder's self test goes there at the start, and with display.hdr = 1 and a frame rate, the window's picture is encoded as for a screen of 200 and 1000 nits and written there, tone-mapped, every 120 pictures. |
| `[debug] jump2` | (empty) | text | restart | – | Test: a second jump, SCENE[:N]@V, once the field runs at vblank V or later (port/runtime/rooms.c). |
| `[debug] pos` | (empty) | text | restart | – | Test: place the player, X,Z@V;X,Z@V;... (vblanks ascending; Y from the floor height; port/runtime/rooms.c). |
| `[debug] pos_log` | (empty) | text | restart | – | Test: log the player position every N vblanks. |
| `[debug] room` | (empty) | text | restart | – | Test room by name: a scene plus pad steps (battle, battle_kosmos, menu, menu_skills, ...; port/runtime/rooms.c). |
| `[debug] give_all` | `0` | 0, 1 | restart | – | At the first field: whole party, A.G.W.S., money and every item, weapon, ammo and accessory (rooms.c). |
| `[debug] mix` | (empty) | text | restart | – | Test: a new game is a randomized one, SEED[:options] in hex (options 1 containers, 2 shops, 4 drops; port/runtime/xsg_mix.c). |
| `[debug] scene_list` | `0` | 0, 1 | restart | – | Log every scene file on the disc at the first field. |
| `[debug] skip_events` | `0` | 0, 1, jump | restart | `XSG_SKIP_EVENTS` | Skip story events (test runs; jump: until the debug.jump / room jump). |
| `[debug] frame_us` | (empty) | text | restart | `XSG_FRAME_US` | Fixed vblank period in us (overrides game.fps_limit; 0 = unthrottled). |
| `[debug] fast_until` | (empty) | text | restart | `XSG_FAST_UNTIL` | Unthrottled until this vblank. |
| `[debug] fps` | (empty) | text | restart | `XSG_FPS` | Log [fps] every N frames. |
| `[debug] pad` | (empty) | text | restart | `XSG_PAD` | Scripted pad input, e.g. 300:START,1100:START. |
| `[debug] pad_log` | (empty) | text | restart | `XSG_PAD_LOG` | Log pad reads. |
| `[debug] auto_log` | `0` | 0, 1 | live | – | Test: log the auto battle's choices (`auto_fight.c`). |
| `[debug] pad_live` | (empty) | text | restart | `XSG_PAD_LIVE` | Live pad command file. |
| `[debug] pad_stick` | (empty) | text | restart | `XSG_PAD_STICK` | Scripted analog stick input. |
| `[debug] remote_pad` | (empty) | text | restart | – | Remote pad state file (32-byte record, STATUS_SITE.md), read each vblank. |
| `[debug] agent` | (empty) | text | restart | – | Lockstep controller (agent.c, port/tools/agent): a Unix socket path, or on Windows a TCP port on 127.0.0.1. Pad and memory, a game frame at a time. |
| `[debug] twin_log` | (empty) | text | restart | `XSG_TWIN_LOG` | Twin (pad lock-step) log. |
| `[debug] shot` | (empty) | text | restart | `XSG_SHOT` | Frames to screenshot (list). |
| `[debug] shot_every` | (empty) | text | restart | `XSG_SHOT_EVERY` | Screenshot every N frames. |
| `[debug] shot_vram` | `0` | 0, 1 | restart | `XSG_SHOT_VRAM` | Also dump VRAM with each shot. |
| `[debug] shot_dir` | (empty) | text | restart | `XSG_SHOT_DIR` | Screenshot folder (empty: port/build/shots). |
| `[debug] shot_fbp` | (empty) | text | restart | `XSG_SHOT_FBP` | Force the screenshot frame buffer page. |
| `[debug] vu1_capture` | (empty) | text | restart | `XSG_VU1_CAPTURE` | VU1 capture folder. |
| `[debug] vu1_capture_from` | (empty) | text | restart | `XSG_VU1_CAPTURE_FROM` | VU1 capture first frame. |
| `[debug] vu1_capture_frames` | (empty) | text | restart | `XSG_VU1_CAPTURE_FRAMES` | VU1 capture frame count. |
| `[debug] vu1_capture_every` | (empty) | text | restart | `XSG_VU1_CAPTURE_EVERY` | VU1 capture interval. |
| `[debug] vu1_ref_unchecked` | (empty) | text | restart | – | 1: RefRun uses every C reference, also those not yet checked against the interpreter. |
| `[debug] vu1_capture_missing` | (empty) | text | restart | – | 1: capture only MSCNT runs no C reference covers (40 per program). |
| `[debug] gs_trace` | (empty) | text | restart | `XSG_GS_TRACE` | GS trace of frame N. |
| `[debug] gs_compare` | (empty) | text | restart | `XSG_GS_COMPARE` | renderer.gs=both: compare every N frames (empty: 60). |
| `[debug] dma_trace` | `0` | 0, 1 | restart | `XSG_DMA_TRACE` | Trace DMA kicks. |
| `[debug] disc_race` | `0` | 0, 1, 2 | restart | – | Log disc reads that land over memory still in use; 2: also land queued reads at a PS2 drive's pace (disc_race.c). |
| `[debug] mpg_trace` | `0` | 0, 1 | restart | `XSG_MPG_TRACE` | Trace MPEG uploads. |
| `[debug] ipu_log` | (empty) | text | restart | `XSG_IPU_LOG` | IPU log level. |
| `[debug] vu1` | (empty) | text | restart | `XSG_VU1` | 0 disables VU1 microprograms. |
| `[debug] vu_fast` | (empty) | text | restart | `XSG_VU_FAST` | 0: reference VU1 interpreter instead of the fast path. |
| `[debug] vu_flaglat` | (empty) | text | restart | `XSG_VU_FLAGLAT` | VU flag latency model. |
| `[debug] vu_hist` | (empty) | text | restart | `XSG_VU_HIST` | VU1 opcode histogram. |
| `[debug] vu_trace` | (empty) | text | restart | `XSG_VU_TRACE` | Trace N VU1 runs. |
| `[debug] vu_dump` | (empty) | text | restart | `XSG_VU_DUMP` | Dump VU1 state at frame N. |
| `[debug] vu_log` | (empty) | text | restart | `XSG_VU_LOG` | VU1 log level. |
| `[debug] vu0_stats` | (empty) | text | restart | `XSG_VU0_STATS` | VU0 statistics. |
| `[debug] prof` | (empty) | text | restart | `XSG_PROF` | Sampling profiler output file. |
| `[debug] prof_start` | (empty) | text | restart | `XSG_PROF_START` | Profiler start frame. |
| `[debug] prof_hz` | (empty) | text | restart | `XSG_PROF_HZ` | Profiler rate (empty: 1000). |
| `[debug] ps2_guard` | `0` | 0, 1 | restart | – | 1: log the game's reads and writes of the original program's PS2 addresses. |
| `[debug] sound_log` | (empty) | text | restart | `XSG_SOUND_LOG` | Sound driver log level. |
| `[debug] speech_log` | `0` | 0, 1, 2 | live | – | Test: 1 logs every line read aloud, with its time, as `[aloud]` lines; 2 also mutes the voice and logs whether it speaks each line. |
| `[debug] spu_trace` | (empty) | text | restart | `XSG_SPU_TRACE` | SPU2 trace folder. |
| `[debug] sound_clock` | `auto` | auto, game, real | restart | `XSG_SOUND_CLOCK` | IOP sound clock: auto = real time, cutscene voices and movies in step with the picture; game = vblanks; real = wall clock. |
| `[debug] sound_nap` | (empty) | text | restart | `XSG_SOUND_NAP` | Milliseconds the sound thread sleeps more each turn (tests). |
| `[debug] wav` | (empty) | text | restart | `XSG_WAV` | Record the mix to this WAV file. |
| `[debug] native_vu1` | `0` | 0, 1 | restart | `XSG_GPU_NATIVE_VU1` | 1: the models' batches run on the VU1 interpreter, not their C references (set 2 and the lit loops then go as programs), for A/B tests. |
| `[debug] native_miss` | (empty) | text | restart | `XSG_NATIVE_MISS` | 1: log the VU1 programs (pc, loop) that are left to the interpreter, every 600 frames. |
| `[debug] native_miss_dir` | (empty) | text | restart | `XSG_NATIVE_MISS_DIR` | With native_miss: write each VU1 microcode image seen there (micro_<crc>.bin). |
| `[debug] native_dir` | (empty) | text | restart | `XSG_GPU_NATIVE_DIR` | Where the new engine's raw pictures go (engine_shot, engine_mid). |
| `[debug] glyph_log` | `0` | 0, 1 | restart | `XSG_GPU_GLYPH_LOG` | Write every new small icon sprite the game draws, and its texture sheet, to debug.glyph_dir (the button icon catalogue; needs the GS: renderer.engine = ps2). |
| `[debug] glyph_dir` | (empty) | text | restart | `XSG_GPU_GLYPH_DIR` | Glyph catalogue folder (empty: /tmp/xsg_glyphs). |
| `[debug] frame_rate_log` | (empty) | text | restart | – | With display.frame_rate: a line for every picture shown, into this file (xsg_gpu.cpp OutputRun). |
| `[debug] gpu_prof` | (empty) | text | restart | `XSG_GPU_PROF` | xsg-gpu profiler. |
| `[debug] gpu_lost` | (empty) | text | live | – | Vblanks of the game, comma-separated: xsg-gpu acts as if the graphics card were lost at each, and the game starts it again (STAGE9_GPU.md). |
| `[debug] gpu_crash` | 0 | 0..100000 | live | – | Vblanks: each xsg-gpu that draws with the new engine crashes this many after it began (0: never), to try what the game does then (STAGE9_GPU.md). |
| `[debug] walk16` | 0 | 0, 1 | restart | – | Test: walking rounds the stick to the PS2's sixteen directions again, to compare. |
| `[debug] scene_probe` | 0 | 0, 1 | restart | – | Test: every scene change, rooms and fights too, is saved as a scene autosave to probe-SCENE.xsgsave. |
| `[debug] game_crash` | 0 | 0..10000000 | live | – | A vblank: the game faults in its loop there (0: never), to try the crash report and the crash screen ([When the game stops](#when-the-game-stops)). |
| `[debug] game_hang` | 0 | 0..10000000 | live | – | A vblank: the game's loop hangs there (0: never), to try what the watch does then (STAGE9_GPU.md). |
| `[debug] sample` | (empty) | text | restart | `XSG_SAMPLE` | Windows: log where the game thread spends its time. |
| `[debug] vu0_ref` | (empty) | text | restart | `XSG_VU0_REF` | 0: run the VU0 sin/cos program on the VU interpreter instead of its C version. |
| `[debug] vu0_ref_check` | (empty) | text | restart | `XSG_VU0_REF_CHECK` | 1: run the VU0 C program and the interpreter, log differences. |
| `[debug] vu1_ref_run` | `1` | 0, 1 | restart | `XSG_VU1_REF_RUN` | VU1 runs no native path takes go to their C reference where one exists (0: the interpreter). |
| `[debug] vu1_ref_check` | (empty) | text | restart | `XSG_VU1_REF_CHECK` | 1: run the VU1 C programs and the interpreter on the same input, log differences. |
| `[debug] vu0_runs_check` | (empty) | text | restart | `XSG_VU0_RUNS_CHECK` | 1: run each compiled VU0 op run and its ops, log differences. |
| `[debug] input_test` | (empty) | text | restart | `XSG_GPU_INPUT_TEST` | Synthetic SDL input events (STAGE10_INPUT.md). |
| `[debug] ui_size` | `1920x1080` | text | restart | – | Headless: the size of the picture the UI is laid out on, and UI shots (agent.c s PATH) are written at. |
| `[debug] menu_test_set` | (empty) | text | restart | `XSG_GPU_MENU_TEST_SET` | Timed settings changes: vsync:key=v,...;... (also MOVE=x/y, CLICK / PRESS / RELEASE=x/y[/button], WHEEL=n: the mouse at game x/y, 512 x 448) |

### Old env recipe → ini

Each `XSG_FOO=v` of an older doc or note is `[section] key = v` from the table above (the
"replaces" column). For instance the Stage 10 field recipe

```
XSG_GS=gpu XSG_GPU_HEADLESS=1 XSG_AUDIO=0 XSG_MPEG=0 XSG_SKIP_EVENTS=1 XSG_TIMEOUT=120 \
XSG_PAD='300:START,1100:START,1200:CROSS,1500:CIRCLE*400@60' port/build/xsg
```

is now `XSG_CONFIG=port/docs/examples/field-run.ini port/build/xsg`, with

```ini
[renderer]
gs = gpu
[game]
movies = 0
[audio]
enabled = 0
[debug]
headless = 1
skip_events = 1
timeout = 120
pad = 300:START,1100:START,1200:CROSS,1500:CIRCLE*400@60
```

The keyboard's and the gamepad's default bindings: STAGE10_INPUT.md §2.

## Outside the menus: the HUD (`[display] ui = modern`)

Text windows, choices, subtitles, the battle HUD and its results, the field radar, the title and pause are drawn
by xsg-gpu in the menus' language (`port/gpu/pcui/ui.h`): the same units, type, panels and gold slab. The game says
what there is, not how it looks.

| file | what |
|---|---|
| `port/runtime/hud_shared.h` | what the game publishes, in the shared header at `XSG_GPU_HUD_OFF` |
| `port/runtime/hud.c` | the game's side: one function per part, called from the code that drew it on the PS2 |
| `port/gpu/ui/hud.cpp` | takes the state once per frame; the radar, hold to skip, movie subtitles, shared pieces |
| `port/gpu/ui/dialog.cpp` | text windows, subtitles, choices, items found, the battle's messages |
| `port/gpu/ui/battle.cpp` | party (top left), target under it, the four buttons with their costs and the techs they lead to or the battle menu (lower left), the turns and the event slot's dial (lower right), numbers |
| `port/gpu/ui/screens.cpp` | a lost game, pause, the results ("Escaped" over them after an Escape Pack: the game shows them then too) |
| `port/gpu/ui/title.cpp` | the title (below) |
| `port/gpu/ui/log.cpp` | what was said, to read again |
| `port/runtime/minimap.c`, `port/gpu/ui/minimap.cpp` | the room's map in a corner, and the large map (below) |
| `port/gpu/ui/print.cpp` | text the game prints by itself over its own pictures (the card game, the casino) |
| `port/gpu/ui/agws.cpp` | the A.G.W.S. Battle: its title, controls, machines, weapons and fight |
| `port/gpu/ui/marks.cpp` | the player's own buttons over the pictures of Xenocard and the casino, and what they do now |

Each part has a sequence number, odd while it is written, and the vblank it was last published at. A part the game has
not published for more than four vblanks is off the screen, so nothing has to say "closed", and a part comes back by
itself when a native menu over it closes (while one is open none of this is drawn). While the picture stands still
(a paused cutscene) `xsg_hud_hold` keeps the last state alive.

A button's row in a fight names what it does and, under it, how: reach, kind and element ("Line, Beam"); for a gun its
ammunition left ("12 Ammo"), EP and AP at the right, where the PS2's key guide has the same three figures without words. An A.G.W.S.
can carry the same gun on two places, so its rows start with the place as the A.G.W.S. page names it, from the game's
own words and the slot's mount code (`hud.c technique`: "R. Arm", "L. Shoulder"), also before "Empty" or "4 AP short".
At text size 150 the longest weapon name (WCT02AG4) and "R. Shoulder · Near, Hit" fit (`.work/shots/wide2/h2_poke.jpg`).

The status chips under a party card and the target show how many of that unit's turns a status has left, as the game
counts them (`CalcUnitParam` +0xCC, `HudStat.turns`); a status that does not wear off by itself (the game's 0xFF, or one an
equipment forces) shows no number. The count goes down only at the end of that unit's own turn (`calcTurnEnd`), and the
status goes when it reaches 0: "1" ends with the unit's next turn. Checked on an enemy (`.work/tools/digplay2/statpoke.py`,
Evade Down 3 on the Cyclops of cf9004: 3, 2, 1, gone, each step at the end of one of its turns, as in memory). Enemies'
statuses are filled as the party's are (`hud.c`, `stats`). Beside the target's box each one has a row: its chip, the
turns, and one line from `pcui/help_text.h` (`kStatusLine` by kind, then "Ends after N of its turns."). The Analysis
window adds under "Weak to" that such a hit is always critical (`kWeakLine`).

The PS2's own windows and battle tasks still run: they hold the rules (which move can be used, how long a line stays,
where the cursor is). Only their drawing is silenced, by `xsg_ui_modern()` around it or `xsg_print_quiet` for a whole
list. A new part is published from where the PS2 version is drawn, with text through `pm_text` (UTF-8, buttons as
`PM_GLYPH_*`).

What belongs to a place in the scene (numbers, the target's marker, printed text) is placed on the picture;
everything else against the window's edges, however wide it is. The game's screen fade covers it all but hold to skip
and a movie's subtitles.

Nothing covers what is said (`port/gpu/pcui/clear.h`). Subtitles (a scene's and a film's), boxes of talk with their name
and prompts, items found, choices and what somebody says in a battle say where they are as they are drawn (`Said`); the
overlays (the goal card and the Log's notes, toasts such as "Autosaved." and the game's other notices, achievement
notices, the minimap, the radar and "Enemies alerted", hold to skip, the fast-forward chip) ask `Clear` first. Coming up,
an overlay takes the first of its places that meets no text (hold to skip: the top corner, else the foot one); with none
free it waits, the time it shows for held, and comes once the text is gone. It never moves while it is up: text that
comes over it sends it away where it is, and it comes back once the text has been gone half a second, so the pauses
between subtitles do not make it flicker. It holds at any size, text size and `hud_inset` because it compares the
places themselves. The performance figures (F10) are a tool and stay where they are.

While somebody talks, L1 (or the wheel) opens the log: every line of dialogue and every subtitle since the start, kept
by xsg-gpu. The game stands still under it (`XSG_GPU_HOLD_LOG`). R1 switches `[game] text_auto`: a page that waits for
the button goes on by itself after the time it takes to read it (`hud.c turn`; when the text only moves up, what was
there already takes none), and so do the combat tutorial's; a line along the box's foot shows how long it stays. Voiced scenes go on with their voices
either way.

### The title

`ui/title.cpp` draws the title over the whole window; `title.c` still runs it (the cursor, the demo's timer, what a row
does) and publishes `HudTitle`. Its parts:

- **The picture** is the disc's (512 x 448, the logo and the copyright lines on it), sent once with `xsg_ui_image(1, ..)`
  and taken by `TitleTake` (`ui/art.cpp`). The art upscaler (`pcui/sr.h`, the same network as the portraits') draws it
  four times as large on a worker thread, 2 to 4 s on up to four cores, once per PC: the result is kept in the cache
  folder as `title1_<checksum>.rgba`. Until it is there the bicubic picture shows and the sharp one fades in over it.
- **The rims**: the picture changes only from column to column (a white light in the middle, blue-grey at the sides).
  Beside the logo the columns are drawn wider, more so towards the window's edge, so they reach it at any width with no
  seam while the logo keeps its size and place.
- **The copyright lines** are too small to come out of the upscaler readable. On the US disc's picture (known by its
  checksum) they are painted out with the ground and set in type at their place; any other picture keeps its own.
- **The mark**: REDUX, under the end of the logo (`Mark`; `port/assets/title/redux.png`, and its letters in white for the
  light that runs over it every eight seconds, not with `ui_motion = 0`). It was drawn for this port; the disc's picture
  is not changed. The classic interface shows the title without it.
- **The dust**: the 256 motes the PS2 title blows outwards (`particle_reset`), at half its speed, small and faint;
  none with `ui_motion = 0`.
- **The menu**: New game, Continue (or Import save when there is no save), Theater, Settings, Quit. Continue shows the
  newest save (`xsg_pm_newest`): its name or place, the time played and its picture; it opens the Load page on it.
  Keys and pad move the game's own cursor; the mouse goes through `Hot` and `xsg_mouse_ui_pick` as everywhere.
  It is frosted glass in the art's white light with the rows in dark ink (the other screens' dark panel sat on the
  white like a hole); the focus is the menus' gold row, a hovered row a faint shade.
  The version stands at the foot, right.

The two logo films before it are 4:3. Namco's is white: while it plays (`xsg_hud_logo`, `HudTitle.logo = 1`) the
renderer stretches a column of it 8 pixels in over the sides and the film's own outer columns (`HudLogo`,
`BlitPicture`), so the white fills the window and follows the film's fades. The second's edges are clouds, which
stretched would streak: there the sides stay black and the film's edges fade into them (`logo = 2`). The classic
interface keeps both as they were. Game Over's picture is near-black, but not quite (RGB 1, 0, 2): beside black sides that made an
edge at 4:3. While it fades (`logo = 3`) and while its menu is up (`over`), a column of it 8 pixels in is stretched over the
sides alone; the picture itself is left as it is (`HudLogo` 2). The classic interface keeps the black sides.

### The minimap

`minimap.c` runs where the game draws its radar (`game_radar.c GameRadarDraw`, every field frame) and publishes
`map_shared.h` at `XSG_GPU_MAP_OFF` (128 KB into the shared header, after the HUD). The floor plan is the player's walk
mesh: the direct header of `CurrentColiHead` she stands on (`player + 0x4E0`, set by `Chr.setID`), not always the first;
cf2180's crates stand on the second, which reaches 9 units further back. Its triangles and their attributes are copied once when the room's
collision changes (at most 2048 triangles, a few hundred in most rooms, so the door has no hitch). Each frame follows the
player, the camera's yaw (as the stick uses it: `CfCameraDefine + 0x34`, or the third-person camera's), the room's
fade and the map units that are save points, shops, containers, the EVS's seat and its way back (`MapUnit` flags and
symbol kinds 8 and 9 as `game.c CheckGameSymbol`) and doors (`init_map_door.c`: units whose update is
`MAP_updateUnitDoor`, with their resting place, the way the leaf spans, its type and whether it stands open).
A shop a person keeps (no unit: the script's `Chr.talkto` handler opens it, `area_keepers` in `areamap_table.h`) is marked on that
person, wherever they walk and only while the script has them in the room; their radar arrow gives way to the mark while shops are
shown. A counter's talk point is hidden (`Chr.setVisible(0)`), so its mark goes on the person standing nearest it, within 1.5 units
(cf2051's), else on the counter.

xsg-gpu builds the outline from the mesh: an edge only one triangle has is a wall. Exits are the script triggers
(attribute bits 0x1f00) the room's scripts lead out by: the area map's doors of the room (below), so a trigger that only
starts an event is not one. Each has an arrow, or the reason it is shut (a lock, a clock, a hexagon) in red; ladders and
lifts are drawn at their landings. Only while the area map has not read the room yet are exits guessed as before: the
triggers at a dead end. Door leaves lie across their doorways, faint while open, red while shut when only a script
opens them (type 2); the others open as the player comes or at the button. Storeys are the triangles' heights: within 1.2 units of the player
in full, beyond 2.8 faint. The view fits the room (8 to 17 units from the middle to the side).

The game's radar (save option "Radar") is no longer a disc of its own when the minimap is on: its people and enemies
are drawn on the minimap, exactly as far as the radar sees them (14 units), and "Enemies alerted" moves with it. With
the minimap off the disc is as before. Hidden during talk, scripts, windows, cutscenes, fights and minigames (all
of which either stop `GameRadarDraw` or hold the player), and while the room fades. Containers only with
`[display] minimap_chests`, off: they give away what a room holds. Doors, ladders and lifts, save points, shops and
the EVS each have a switch (`[display] map_doors`, `map_ladders`, `map_saves`, `map_shops`, `map_machines`, on), which
both maps follow.

The large map (M, the map button, a click on the minimap) and the menu's Map page are the area map; the game stands
still under the large map (`XSG_GPU_HOLD_MAP`).

### The area map

A floor plan of the place the party is in, one sheet per level, with the rooms' real outlines joined at their doors.
Which rooms make a place, where each lies and which door leads where comes from
`port/runtime/areamap_table.h` (indices and offsets only), made by `.work/tools/map3/gen_map.py` from the scene
scripts (`entered()` triggers and their `jumpCF`, ladders, lifts, kick lines) and the rooms' entrances. A kick line (an
exit taken at a button) is a lift only where the script rides one on the way to its `jumpCF` (a unit set up by
`initElevator`, or named `ele`/`elv`, moved; the player set to a height read from the scene; a floor chosen from three or
more): cf2130's street entrances ("Enter / Don't enter") are doors, cf3050's car is a lift. Such a door has no trigger
strip and is placed by its landings. The room's outline is the walk-mesh part with the most floor (the area map and
`gen_map.py` alike): 17 rooms have more than one, and in cf2180 the bigger is the second, with the strip behind the
crates. A room is put where the two
sides of a door meet, turned by quarter turns; one that would lie over another goes to a new level, and rooms reached
only by a lift or a ladder start one, the two landings over each other. A room of a map set of its own whose doors all
lead into one other set joins that set's place (cf0200, `MC_VOK20`, the Woglinde's); the rooms behind Segment Addresses
7, 1, 17 and 6 (cf0200, cf2140, cf3100, cf3110) are pushed out through their door, half a unit at a time, until only the
doorway touches the rooms of that level, so each hangs by the door that leads into it. A small table in the tool moves a
room by hand.
Story variants of a map (`ELS02B`) are a place of their own.

`areamap.c` (called by `minimap.c` in every field frame) reads the rooms' collision files from the disc, one room a
frame after the place changes, outlines the walk mesh (edges one triangle has, without the exits' strips), simplifies it
to a fifth of a unit and sends it laid out (`MapArea` in `map_shared.h`). It keeps what the player knows: rooms entered,
doors used (the one whose entrance the party came in by), doors shut (a door trigger the room's scripts have turned
off, `0xe000`, while the party is there) and why where the scripts say: the story (one of the three exits a story flag
keeps shut, `area_conds` in the table, tests false), a Segment Address (the only door into the room of a prize not opened
yet: its decoder opens it), or what opens a door only scripts open (`SetDoorType(2)`; `areamap_holds.h`, made by
`.work/tools/digreports/doorwhy.py` from the decompiled scripts: per scene and door unit, the reason and the story flag
that holds it): a key item (the script tests `checkItem(10, n)` before it opens the door: the Master Key's doors in cf0840
and cf0849, the cells' in cf1860 to cf1863; the label names the item once the party has it, "Needs a key" before), a
Segment Address's decoder (flags 3221+), the room behind it (cf3120's west door, unlocked in cf3140: "Locked from the
other side"), or else the story. The door seen shut gives its own reason; a door not seen shut takes the one every
held door of that room's scenes agrees on. A switch elsewhere (cf3080's lowers a bulkhead in cf3120, not a door) is no
reason of its own. That is stored in the PC save
(`PmSaveFile.trail`, the story's reasons in `trail_story`); a save from before it, or
an imported PS2 save, counts the rooms whose finds were taken as entered. The finds per room are the Progress page's
(`pm_progress_room`), so nothing is counted twice.

A room is filled along its own outline (holes, such as the well of a stair or a pillar, stay open): the GPU fills it in
horizontal slices by the non-zero rule, so outlines that touch themselves are drawn as they are. A room's colour says
what is left, and a mark says it once more: rose with a count, finds still there; green with a tick, all found and every
way tried; blue with a glass, more to look at; a dim outline with a question mark, only seen through a door (no name).
Rooms no seen door leads to are not drawn. Each colour means one thing on the minimap and the large map: white is the
player (the arrow, a "You" tag over the current room, whose outline breathes white), rose what is still to find (finds
left, containers), violet the story's goal, gold only the room chosen on the map. Doors are marks on the outline (solid:
used, hollow: not yet, red with a lock: shut as last seen, a clock: the story opens it later, a hexagon: its Segment
Address, a key: a key item opens it, two arrows: it is unlocked from the other side); ladders and lifts have their own; save points, shops and the story's goal
(`pmLogGoalScene`) are marked. A shop a person keeps is marked where the script makes them (`gen_map.py` keepers): every
script makes its keeper whenever the room is entered, but cf2170's stands at one of two places by the story (flag 7092), and the
map marks both, so there a mark means "a shop is here at some time"; the minimap marks the person only where they are. No person
opens a save point, E.V.S., card game or casino; the minimap points at the rim toward the first door on the way to that goal. A room that
holds the prize of a Segment Address has a hexagon with the address's number: green once opened, grey with a lock until
then; the room's card says "Opened", "Decoder found" or "Shut" (flags 3201+, 3221+, 3241+, `pm_progress_room_segment`).
A room where a decoder not yet taken is hidden has a key with the address's number, and its card a row "Decoder N, Hidden here"
(`pm_progress_room_decoder`): once that Segment Address is found, or with the containers shown or the Progress page's Show everything.
With the containers shown (or Show everything), the card also names what is still to find there, six at most ("Revive x2, Snake Hunter",
`pm_progress_room_left`, `MapArea.find[]`); decoders are left to their own row.
A room with a shop the party has been in has a row "Shop sells N things" and the names, as many as three lines hold ("..., and 9 more"),
fewer (down to none, the count stays) where they would push the first way out off the card:
what its "Buy" tabs list now, with the story's cards, a randomized game's stock and the A.G.W.S. already bought taken out ("Nothing for
now" while "Buy" is locked). Which shop a room opens comes from its scripts (`pm_shop_where.h`, spec/shop.md); the stock from
`pm_shop_stock_names`, kept until the point or the party's A.G.W.S. change (`MapArea.shop[]`).
The EVS's seat has a screen mark. Choosing a room shows its card: its name, the finds there, its Segment Address,
what stands in it (save point, shop, E.V.S. point) and each way out in two lines: which side and what it leads to ("Left door
to Lab", "Bottom ladder to a new room", "... to a room you know"; the side of a door comes from the way through it, so an
L-shaped corridor does not call its left door the top one), then its state ("Used", "Not used yet", "Opens later in the
story", "Needs its decoder", "Open it with the decoder", "Needs the Master Key" or "Needs a key", "Locked from the other side",
"Locked when you saw it"); shut ways first, as many as fit, with "and N more"
beside the heading for the rest, and no heading when none fits. Its sign is the map's: a filled bar once used, hollow until then. Ways whose lines read
alike ("Top door to a new room" twice) get gold numbers, on the card and beside their doors on the map; the way under the
pointer on the card is ringed in gold on the map. The card has a fixed size, so nothing below it moves when the choice
does. With the mouse, pointing at a room names it (once seen) and says what is left there; with the d-pad or the keys
the room gone to says the same beside it for four seconds. The legend under the map lists only the
signs the shown level has, in plain words and at row size (`AreaLegend`, `AreaLegendHeight`).
People with something new to say are not marked: a talk's counters (`talkFlagN`, fields such as `peep`) belong to the
room's script object and start again with every entry, and no flag records a talk as heard, so the scripts cannot tell
honestly. Names are the game's
(`savemap.bin` via `pm_save_place`), which names the rooms with a save point; the others go by the place's name.

Input: d-pad and stick from room to room, LT/RT (Z/C) and the wheel zoom, a drag pans, a click chooses, A (Enter) goes
back to the player, Y (F) or the tabs change the level, X (R) shows the containers of the current room (the same
setting as the minimap's). The Map page adds the places of the whole game, as Progress counts them: the reached ones with
found, left within reach, lost, and one dim line for the rest ("10 more places later in the story"). A click on a place,
or Menu (Tab) from one reached place to the next, shows its card (found, left, within reach, lost, left in this room)
instead of the room's; choosing a room brings the room's back.

The goal card moves right of the minimap when that is in the top left corner.

Still the game's own drawing: the cards, table and windows of Xenocard, the casino's machines and tables
([MINIGAMES.md](MINIGAMES.md) has all of the minigames), and the HDD install screen.

Button prompts: `[display] prompts` (auto, xbox, playstation, nintendo, deck, keyboard; auto follows what is used, the
gamepad or the keyboard; deck, which auto takes on a Steam Deck, is the Xbox pad's A B X Y, View and Menu with the
PlayStation's L1 to R3, as the Deck labels them, in the white style) and `[display] prompt_style` (default, white, outline) pick the pictures of a gamepad's and the
mouse's buttons from Kenney's "Input Prompts" (CC0), vendored as a 96 px subset in `port/assets/prompts` by
`port/tools/vendor_prompts.py`. `ui/prompts.cpp` makes a texture for each size a picture is shown at, so it is as sharp as
the text beside it. Keys are drawn (`pcui/ui.cpp KeyCap`): whatever a player binds looks the same.

The battle's messages (`port/runtime/battle_text.c`) were laid out by hand for the game's own font: broken lines, runs of
spaces, headings in brackets. They are taken apart into a title, a note ("2 AP", "Ether, Fire") and paragraphs, and
xsg-gpu lays those out anew. The pictures between their words (the event slot's icons, the enemies' types) are
`PM_GLYPH_*` characters like the buttons. `pm_words()` writes out the abbreviations of descriptions and techniques
("Phys Def", "F-type").

A fight that begins after a trap in the field (`cfEncount`: slow, stop, or none) has no lettering of the PS2's
("FIELD / SLOW, BATTLE / +CRITICAL", three effects of `entry_first_init.c encountEffDisp`) but a notice of the display's
own for as long: "Trap", what it did, and what it gives in the battle (`hud.c xsg_hud_encounter`). The game's own
messages go first.

## Accessibility

Settings, Accessibility: each row is the game as it is until it is changed, and none changes what the game holds.  Text size, subtitle
background, interface animations, vibration and fast-forward's mode are repeated there from their own sections.

| row | key | what it does |
|---|---|---|
| Screen shake | `[display] screen_shake` | scales the fights' camera shake (`MCamShake`, `src/ov01/m_cam.c`) and the cutscenes' (the scene library's `Shake` and `VIBCamera_on`, which Earthquake, Shock, HDCamera and STCamera call: `sceneShake` in `src/main/init_vm.c`); a script that moves its camera to and fro by itself keeps its shake |
| Flash brightness | `[display] flashes` | a draw over all of the screen that adds light or mixes a light colour in, plain or flat or the fights' triangles past 4:3, adds less (`engine/eg_flash.cpp`); a flash mixed in by its alpha loses less the stronger it is, so one that whites the screen out to hide a change of place still covers it; the game's own fades (`HudOwnFade`) are left alone; new engine only |
| Heavy / light rumble | `[gamepad] rumble_heavy`, `rumble_light` | the large and the small motor each, on top of `rumble` |
| Color-blind-safe marks | `[display] color_safe` | people sky blue and enemies orange with a ring on the minimap and the radar, the target bar's side, the HP a bar just lost in white, Ether orange and commands gray, states and pace sky blue up and orange down, a warning sign beside a party member's HP in the red (in the fight and on the camp menu's cards), an A.G.W.S.'s low armour, fuel and a gun low on rounds, a lock on the casino prizes too dear, a lock beside a minimap door held shut and a locked ladder or lift, a warning sign by the nine-reels slot's timer running out and on a Xenocard deck of 5 or fewer (`pcui/color_safe.cpp`) |
| Skip cutscenes | `[game] skip` | hold, or press while the prompt shows (the first press shows it); the prompt says which (`mouse.cpp xsg_skip_hold`) |
| Pointer size | `[mouse] pointer_size` | the system's pointer, or an arrow and a hand drawn at 2 or 3 times its size (`pcui/pointer_art.cpp`) |

Typing with a pad: every question that asks for text (a save's or a control profile's name, Find a setting, Find an item, a
number, the seed, a sign-in) shows an on-screen keyboard under its field when the pad was the last device used
(`pcui/osk.cpp`): the d-pad moves, A types, X deletes, Y types a space, LB / RB shift for one letter, Menu is Done; the
mouse clicks keys too. A key pressed on the keyboard hides it again.

### Reading aloud

Settings, Accessibility, "Reading aloud" (`pcui/aloud.cpp`, `aloud_hud.cpp`, `aloud_mac.mm`): off by default, and off it
loads no library and starts no thread. Ctrl + Alt + R (Cmd + Option + R) turns it on or off anywhere, and says which.

- **What is read.** A page or section as it opens; the focused row: its name, its value, "unavailable" and why, and its
  place in the list ("3 of 12"); only the new value when a value changes; the help 0.6 s after the focus came to rest;
  a question with its buttons or its number of answers; toasts; a mail of the U.M.N. whole as it opens. In the menus H, or
  the left stick's button on a pad, reads the hint bar and the tab keys. The words are the ones drawn, collected where the
  focus slab is drawn (`ui.cpp` `Text`, `Slab`, `Frame`), so a translated menu is read in its language.
- **Fights and the field** (`aloud_hud.cpp`, from `hud_shared.h`): a fight's start, whose turn it is, the focused
  command with its cost and why it can't be chosen, the target with its HP, what is needed to choose ("4 AP"), each
  blow's HP and who falls, the result; the goal, an item found, a notice without a speaker ("Virtual Tutorial", with the
  key to go on), a choice and its rows. What people say with no voice of their own is read with "Read unvoiced
  dialogue"; without it only who speaks. Scenes keep their own voices.
- **How it speaks.** A thread of its own; the newest line cuts off the one before it, the help waits behind the focus,
  a line repeated within 2 s is dropped, a focus that is only passed through (held for less than 0.1 s) is not read.
  Speech rate sets the pace; the voice's language follows `[display] language`.
- **The voices,** none shipped: Linux, speech-dispatcher (`libspeechd.so.2`, opened at run time); Windows, JAWS
  when it runs (its COM API), else SAPI 5; the Mac, a VoiceOver announcement when VoiceOver is on, else
  AVSpeechSynthesizer. With no voice the setting's help says so; the log says why (`[aloud] voice:`).
- **Testing without sound.** `[debug] speech_log = 1` logs every line with its time. With 2 (read as the voice opens) the system's
  voice is asked to speak at volume 0 (Windows: into memory, no sound device needed), and 0.3 s after each line the log says whether it does. The work's walker drove all pages
  by keys with a stand-in `libspeechd.so.2` that only logs, and played three journeys by the log alone: a new game to
  its first save, buying and equipping a weapon, one whole fight.
- **Not read:** the original PS2-style UI (`[display] ui = original`); where an A.G.W.S.'s marker is to be placed (the
  HUD has no data for it); NVDA is not asked directly (it reads nothing of a game's own drawing: SAPI speaks instead).

## Graphics presets

Settings > Graphics > Graphics preset sets several rows at once (`kLooks`, `page_system.cpp`); it shows Custom when they match none.  The two Original
presets do not ask for shadows or widescreen, which the PS2 chip leaves out anyway, so the card check's fallback to it
(`xsg_gpu.cpp`) shows as Original and a fresh install as Standard (seen 2026-12-25).  Rows that do nothing with the engine in use
are hidden (Upscaling and Integer scaling with the new engine, which draws at the window's size) or greyed with the reason (Resolution where the card draws only the PS2's lines).

| Preset | engine | resolution | shadows | ao | textures | sky | other |
|---|---|---|---|---|---|---|---|
| Standard | new | auto | 0 | 0 | original | (kept) | crt off |
| High | new | auto | 60 | 0 | original | (kept) | crt off |
| Ultra | new | auto | 60 | 50 | enhanced | enhanced | crt off; glow, bounce light, rim light, sharpening, reflections, depth of field, color grading, haze, surface detail, relief, character lighting, material shine, light from effects, light beams, background blur off |
| Redux | new | auto | 75 | 65 | enhanced | enhanced | crt off; glow 35, bounce light 40, rim light 50, sharpening 40, reflections 40, depth of field 50, color grading 50, haze 40, surface detail 60, edge smoothing temporal, lighting quality full, texture filtering smooth; relief 50, character lighting 80, material shine 60, light from effects 60, light beams 60, background blur 50, character shading on |
| Original | ps2 | | | | | | 4:3, crt off |
| Original with CRT filter | ps2 | | | | | | 4:3, crt consumer |
| Steam Deck | new | 100 | 0 | 0 | original | (kept) | frame rate original |

**When Redux grows** (`pcui::FillLook`, at the start): a settings file that says Redux in every key it has, but was written before the preset had all of
today's, gets the others and is saved, or the preset would show Custom with what is new off. A file with one key set otherwise is left alone.

`auto` goes up to 200 % where the card has time for it (ENGINE.md), so Ultra on a strong card is drawn at twice the window: on the RTX 5090 it began and
stayed there, 0.8 ms a picture in the square at 1920 x 1080, 2.5 ms in the square and 2.0 ms in the effects fight at 3440 x 1440 (2026-12-25, of 8 ms it may take). Standard, High and Ultra
were compared in the square (cf2560), the tutorial fight and a cutscene's faces (ev1020) on 2026-12-25 (`.work/tools/scene/presets.py`): High grounds the
figures with their own shadows, Ultra adds sharper hair, clothes and floors and a little shade in corners; no halos, smears on faces or shadow acne were seen.
Steam Deck keeps 100 %: at 1280 x 800 the Ryzen 9800X3D's built-in Radeon, a quarter of a Deck's compute units, took 4.8 to 7.1 ms a picture with it in
those places and the street (effects up to 23 ms; ENGINE.md, "A weak card"), and `auto` would spend the Deck's spare time, and its battery, on 141 or 200 %.

The rows that do nothing with the engine in use are not shown: frame rate, dynamic shadows and sky with the PS2 chip, its anti-aliasing rows with the new
engine, and Upscaling and Integer scaling unless the picture is of the PS2's lines (the chip, or `resolution = exact`; the new engine draws any other size at
the window's size itself).

## Photo mode

Only with `[renderer] engine = new` (with `ps2` the entry and the key are not there). It opens from the
system screen (Photo mode, under Resume; in the field also from the game's camp menu's System page, where it opens once
the camp has closed), with `photo_key` or with `photo_button`, in the field, in a fight and in a cutscene, and closes
with Esc, B or a right click on the panel. The game stands still as on the system screen
(`XSG_GPU_HOLD_PHOTO`, "The game stands still"): nothing in it moves on, so it goes on exactly where it was. The
picture is the engine's last step drawn again from a free camera (ENGINE.md "Photo mode"). The panel's Game row lets
the game go on under the free camera instead, at its speed or at a third of it (each vblank three times as long, as
fast-forward makes it shorter; `[debug] frame_us` wins over both); every step it sends is then drawn from the free
camera. The game gets no input meanwhile, as under a menu, and the sound plays on.

| action | keyboard / mouse | gamepad |
|---|---|---|
| move, rise and sink | WASD, E / Q | left stick, RT / LT |
| turn | a drag with either button outside the panel | right stick |
| roll | Z / C | the Roll row of the panel |
| field of view | the wheel outside the panel | LB / RB |
| faster, slower | Shift (x4), Ctrl (x0.25); Camera speed on the panel | L3 (x4) |
| take the picture | R | X |
| hide and show the panel | F | Y |
| reset the camera | Tab | Menu |

The panel on the right (clicks, the arrows, the d-pad): Zoom, Roll, Camera speed, Hide party; Depth of field and the
focus distance (at first the distance to the party's leader); Exposure, Contrast, Saturation, a Look (black and white,
sepia, warm, cool, faded, vivid), Vignette; Double size (`photo_double`), Game (stands still, goes on, one-third speed;
it opens standing still), Step one frame (while the game stands still), Reset camera. The HUD is never
in the picture, and while it is open no other notice is shown (`menu.cpp`: achievement and link notices wait and come
after it closes; the goal card, the area name and toasts keep their time meanwhile, so a short one can be over by then). A picture goes the way F12's does (`[game] screenshot_dir`, the scene's full size, twice that with
Double size), and a notice names the file.

Step one frame bumps `GpuSettings.photo_step`: `photo.c xsg_photo_step` lets the game out of its hold for one step of
the engine (or 8 vblanks at most) and holds it again. The sound goes on during that step. The game also tells the
renderer, while it stands, which actors are the party's (`photo_party`, `photo_leader`), for Hide party and the focus.

Test hooks (`pcui::PreviewPress`, the agent's `g.ui`): `photo` opens and closes it, `photo take`, `photo ui`,
`photo reset`, `photo steer=RIGHT/UP/FORWARD/RISE/YAW/PITCH/ROLL/ZOOM` (one second of that steering), `photo game=N`
(0 stands still, 1 goes on, 2 one-third speed).
`.work/tools/photo/shot.py` drives them.

## Looking inside

The inspector is for people who mod or test the game. `[display] inspector = 1` (System > Interface > Inspector, shown
with Show advanced settings) turns it on; then `` ` `` (or View while LB and RB are held) opens and closes it, in the
field, in a fight and in a scene. The game goes on while it is open; only the input is the inspector's, as on the
large map. It reads the game and changes nothing in it, and with the setting off it costs nothing (the game's hooks
compare the settings' change count and return).

| action | keyboard / mouse | gamepad |
|---|---|---|
| tab: Room, People, Scripts, Sound, Files, Lines | Q / E, a click on the tab | LB / RB |
| choose a row | arrows, a click, the wheel | D-pad, left stick |
| copy the chosen row as one line of text (on Lines: turn the switch on or off) | R, Ctrl + C, Enter or a click on the chosen row | X, A |
| clear the lists (flags and files start afresh) | Tab | Menu |
| close | `` ` ``, Esc | B, or View with LB and RB |

* **Room:** the scene's name (`cf2130`), the room's name on the area map, the map, the leader's place (x, y, z in metres)
  and facing; then the story flags that changed since the setting was turned on (or the lists cleared), newest first: the flag's bit and width (as
  `xglFlagsSet` takes them), old and new value, and the script that set it (`Class.method`).
* **People:** every live actor: its slot, its script class (or talk handler), whether it is the leader, hidden or held
  by another, its model's file (`char/pc/shion`, the `.lex`, `.xtx` and `.jnt` of that name), place, facing and the
  number of the motion it plays. The chosen one is ringed in the picture and, with the new engine, outlined.
* **Scripts:** every script thread that has not ended: class and method, the byte offset in the method's code where it
  waits (the scripts keep no line numbers), who it runs for (that one is marked), how deep it calls, and the file its
  class was read from. An idle thread (called again by the game when it has something to do) shows the method it was
  last called with.
* **Sound:** the music sequences that play (channel), the effect banks loaded (bank), the open streams (voices, a
  scene's music, films), by file name; "mod" when a mod's file was read instead. Music and effects that came out of an
  archive the game read earlier (a room's, `res_get_path.c`) have no name of their own: "file not known".
* **Files:** the last 40 files read or streamed, newest first, with their size; "mod" and the mod's own file
  (`id: files/...`) when a mod replaced one, "mod text" when a mod's texts or tables were merged into it.
* **Lines:** four switches that draw the room over the picture, through the game's own camera, and stay while the panel
  is closed: **Walls** (where the leader's floor ends, a fence a metre high), **Floor** (its triangles), **Doors and
  triggers** (the map's doors, green open, red shut, 2.2 m high; the floor that starts a script when she steps on it,
  gold, grey while the script has it off) and **Enemies' sight** (the fan each field enemy sees the party in:
  `EnemyParams.sight_distance` and `sight_angle`, as `Check_InsideFan` tests it). Walls, floor, doors and triggers
  come from the minimap's plan (`map_shared.h`, the leader's own collision), so they are there in the field while the
  leader is the player's to walk, with the modern interface. The lines are not hidden by what stands in front of
  them, and they are not drawn in photo mode, on the large map or under a menu.

How it works: the game publishes all of it once a vblank while the inspector is shown (`port/runtime/inspect.cpp`,
`inspect_shared.h`, a block of its own after the achievements' in the shared memory); the hooks are one call each in
`xglFlagsSet`, `xglCdReadFilePart`, `xglCdStreamOpen` / `Close`, `xglSoundSendSmd2` / `SendSed`, `xsg_mod_open` and
`JNI_callMethod`. A sequence's, a model's and a script's file are found by where in memory a file was read to. The
panel is `port/gpu/ui/inspect.cpp`. While a line is switched on the game also publishes its field camera's projection
(`InsNow.cam`) and the renderer projects the plan's corners itself (`mouse.cpp Project`). Test hooks: `inspect` opens
and closes it, `inspect tab=N`, `inspect row=N`, `inspect lines=BITS` (1 walls, 2 floor, 4 doors and triggers, 8 sight).

A free camera while the game runs, a frame step and a third of the speed are photo mode's (below, its Game row).

## Update check

Off until the player switches it on: at the first start (the box on the setup screen) or on the About page (`[game]
update_check`). Then the title asks GitHub once per start which release is the newest (one GET of the public address of the
releases, `pcui/update.cpp`; the request names no player, PC or version) and says so above its own version line when that one
is newer. About > Check now asks by hand, and "Open the download page" opens the page in the browser. Nothing is downloaded or
installed. A build between two releases counts as the release before it.

`XSG_UPDATE_TEST_URL` (an address on 127.0.0.1 only) asks a test's own server instead, and `XSG_UPDATE_TEST_VERSION` is then the version it runs as.

## Fast-forward (Tab)

Tab multiplies the vblank rate by `[game] turbo_speed` (the game's logic, animation and script
waits all run per vblank, so everything speeds up together); a "▶▶ x3" badge shows in the top-left
corner. Effects play at half volume. `[game] turbo_sound` says what else (STAGE10_SOUND.md §4): by default
the voices and sound of a cutscene and a movie run with the picture at their own pitch, whole lines at
2x–4x, snatches at half volume at 8x, silence above 16x, and in step again as soon as it ends; music
and effects elsewhere keep their pace. `always` speeds up all of the sound (up to 4x), `never` keeps the
old way (music at its pace, voices faster at 2x, silent above). With `turbo_toggle = 1` a press switches it on and
off; otherwise it lasts while Tab is held. Binding Tab in `[keyboard]` gives the key to the game instead.

## Battle speed

`[game] battle_speed` makes the vblanks of a fight follow each other two or three times as fast while the player has nothing
to operate (`port/runtime/fight_pace.c`): attacks and Ether, the enemies' turns, the camera, numbers and pauses. The fight
takes the same steps with the same random numbers. It goes at its own pace while he chooses (a move, a target, any
menu), holds a boost button, or has a message, the tutorial or an analysis to read, and in the opening, the victory and
the results. In his own turn the attack he has pressed goes faster too; the next press has no time limit. Sounds keep
their pitch and volume and start with the picture; one can end early when the next of its kind begins. Fast-forward wins
where it is faster. The A.G.W.S. Battle and the other minigames are not affected.

## Difficulty, cheats, auto battle

`[game] difficulty` scales what a fight is decided by where the game computes it (`port/runtime/difficulty.c`, hooks in
`src/ov01/calc.c`): the damage of every hit the party deals or takes (calcHitDmg, after the game has found it; heals are
not scaled, at most 9999), the experience, T.Pts, E.Pts, S.Pts and money of the results (calcResult, so the results
screen shows the scaled numbers), and how fast the party's Boost gauge fills (calcBp, at most one Boost a time).

| Level | Damage dealt | Damage taken | Rewards | Boost gauge |
| --- | --- | --- | --- | --- |
| story | 200% | 40% | 150% | 200% |
| easy | 140% | 70% | 125% | 150% |
| original | 100% | 100% | 100% | 100% |
| hard | 80% | 140% | 100% | 75% |
| expert | 60% | 180% | 100% | 50% |

The enemies keep their HP: the scripts of bosses read HP as a share of the whole (`cmd.c cmdHpPerGet`), so what happens
at half HP still happens there. The fights in which the party cannot hurt the enemy (`cfEventGet() & 1`) stay so, and the
two that must be lost still end that way. `original` multiplies by nothing. A change applies from the next hit.

The section Cheats of the System page (`pcmenu/pm_cheats.c`) does things once: 100,000 G, 99 of every item the party
has or a shop sells, 1,000 T.Pts, E.Pts and S.Pts each, a level for everyone (as a fight's experience gives it, Skills
included), HP and EP full (in a fight only this, for those still standing). Its headings: Saves (the mark), Once, While on,
After a fight, Money and items, Characters.

The switches are settings (`[cheat]`, `port/runtime/cheats.c`), each off by default and live:

| Setting | Where | What it does |
| --- | --- | --- |
| `one_hit` | calcHitDmg | as the debug menu's one-hit switch |
| `no_encounters` | src/main/set_motion.c Check_Encount | a contact on the map starts no fight; the story's fights come with its other call |
| `party_haste` | calcWct | half the wait, as Haste |
| `no_damage` | calcHp | nothing takes HP from a party unit, an A.G.W.S. in a fight too |
| `no_ailments` | calcStatSet | the bad groups (0, 1, 4, 5: the HUD's) do not take on the party; a script's forced state does |
| `keep_items` | battle_init.c unitCmdSet, menu_item.c, pm_items.c | Use (in a fight, in either menu, the native Heal) takes no item; selling and throwing away do |
| `keep_ep` | calcTakeEpGet, calcTakeEpGetMenu | the party's EP costs are 0, so the menus show 0 and every Ether can be cast |
| `boost` | calcBoostChk | the party's Boost stock is filled to its most each time the game asks whether one can Boost |
| `drops` | monsGainSet | `always`: the game's roll for the rare item, else the common one; `rare`: the rare one where there is one. A stolen item is not dropped again, and at most eight a fight, as the record holds |
| `exp_rate`, `money_rate`, `points_rate` | calcResult, after the difficulty | times 2, 3, 5 or 10; each sum at most what the game holds (9,999,999 experience, 9,999 points of each kind, 999,999,999 G), so no field overflows |

`no_damage` and `no_ailments` do nothing in the fights the story lets the party lose (`cfEventGet() & 0x40`, the field's
`battle_flags`: no game over, the story goes on) or in which the party cannot hurt the enemy (`& 1`, Mission 3's Gnosis
hunt, the Woglinde's first Gnosis): a party that cannot fall would keep those from ending.

Values to edit (`PM_CHEATS_SET`, not during a fight): money (0 to 999,999,999), the count of an item (0 to 99; the
inventory's first kind, the one with names), and for a character chosen in the row above them the level, HP, EP, T.Pts,
E.Pts and S.Pts. A level only goes up, one at a time as a fight's experience brings it (calcLvUp: stats, Skills); HP goes
from 1 and EP from 0 to the most with what is worn (calcTotalParaMenu); points 0 to 9,999. The rows are numbers with
arrows: a held arrow steps ten times further every ten steps; Confirm or a click on the number asks for one typed, which
the game checks and refuses with a sentence when it is outside. The character's row lists the party on Confirm, the item's
finds one by a word of its name.

A game that has used a cheat, or runs with a switch on, is marked (`port/runtime/cheats.c`, `xsg_cheats_used()` for
the achievements). The mark is in the PC save's header (`PM_SAVEF_CHEATS`), not in the game's data, and a game loaded
from a marked save is marked from its start; the save list shows the mark beside the play time. Before the first cheat of
a game the page asks once. The switches are settings, not the save's: a game started or loaded while one is on says so
once, so that a clean game is not marked unawares.

The auto battle (`port/runtime/auto_fight.c`): L3, keyboard 1, or a click on "Auto battle" at the foot of the fight switches
it on; any other button, key or click switches it off and is kept from the game (unless a page of the battle's messages is
open: that press turns it). It plays through the game's own input
(battleCtrlMan, keyCmdGet), a button at a time once nothing is under way, and knows only what a player sees: the party's
numbers, the enemies' HP, the blows dealt so far, and an enemy's weaknesses once a hit has shown one or Analyze has put
it in the U.M.N. database. An ally in danger is healed first: one short of full HP whom the two hardest of the enemies'
blows could fell before its next turn (each enemy's the usual blow, the mean of those the ally took in this fight, or
that enemy's plain attack with a critical hit, or its blow on the whole party once one was seen, the harder; a blow that leaves exactly 1 HP, as Mintia's, is not
counted, as its size is the ally's HP). One only low, out of their reach, is not healed: the turn goes to the fight.
Two or more in danger: a heal on all the allies that saves two of them goes first. Else the lowest share of HP goes first, with the smallest Ether or item that lifts it above the blows to come before its
next turn and gives back at least one usual blow (less is a turn spent for less than an enemy's turn takes), else the
largest that lifts it out of the lowest third (one the next usual blow fells: above that blow) and makes it take one usual blow more before it falls (left there it
falls to the next blow, and a revive brings it back with less and costs a turn too; a heal that leaves it to the same
blows is lost with it); else a fallen ally
is revived, unless the members standing take the enemies' HP within two rounds (one brought back low falls again
before it acts). When the members standing take the enemies' HP within this round nobody is healed or revived: the
turn goes to the end (a heal then only puts the last blow off by a turn, and gives the enemy one more). Once all the
members standing but one have healed or revived in a row (a turn on anything else, a status Ether too, breaks the row), the next one attacks (cf1450's GUNO005: seven heals running,
the enemies untouched, the party lost), unless it is in danger itself and its own Ether saves it (it would fall with all its
turns; its EP does not come back, so it cannot go on and on). A member with no heal to give that turn, whose cheapest
Ether that heals a hurt ally (itself too) wants more EP than it has, takes the smallest item that gives back enough (an Ether Pack) in a
long fight (four rounds or more for the enemies' HP); in a short one the items are kept. An enemy that raises its
attack (Great Joe's Focus Ether Atk, before his blow on the whole party) or whose last action took no HP off anybody
counts as charged: its next blow is taken as twice its usual one, or as its blow on the whole party if that was
harder; with its attack raised, an ally short of full HP whom that blow fells is healed before it, and a Boost goes
to a member who can, even while another acts. In a long fight (four rounds or more for the enemies' HP) a member
casts an Ether that only sets a status, where the status is not yet and can be: a bad one on the enemy with the most
HP (not one it is proof against: KOS-MOS's Down Force and Down Dex on Great Joe), else a good one on an ally (Jr.'s Psycho
Arm, KOS-MOS's Mode A7 and Ether Limit); a bad one at most three times a fight, a good one once (cf1450: Protective
Wear and My Guard again on each ally as they wore off, a hurt enemy left standing), not when the turn's attack fells
the enemy it is aimed at, and with the EP for two of the member's heals kept. Which items it may take is `[game] auto_battle_items`: basic, those the shops sell (Med Kit, S
and DX, Ether Pack and S, Revive; `.work/tools/mods/tables/shops.csv`), or all. A member boards its A.G.W.S. when on foot the enemies would take it a dozen turns or more and the
machine can take two rounds of the enemies' hardest blows, unless it is the only one whose Ethers heal the others (there
are none in an A.G.W.S.), and leaves it for good in that fight when it does less than half as much there, or is about
to fall with more HP left to the pilot; one
whose attacks reach no enemy from where it stands moves first. Else it keeps on the enemy that falls soonest: one that
falls to this turn, else the one that needs the fewest turns, of two alike the one with less HP (a hurt one is finished
before a fresh one is begun); a helper, an enemy whose action raised another's HP or good statuses, as if it needed two
and a half turns fewer; and an enemy that the party's last three attacks took no HP off is left while another can be
hurt, until one of them falls (Sophie behind her Jaldabaoth). An attack Ether that does a
quarter more than the turn's buttons is cast on it (one that would do twice as much but wants more EP than the unit
has: an Ether Pack on itself first), else it presses the buttons that take the most off it within the
turn's AP. When no button is foreseen to hurt any enemy (a level far
too low, Albedo or Simeon at level 1), it still presses the cheapest one the game takes, since a critical hit or the
one-hit cheat can; it ends the turn and keeps the AP only when there is none. What a button does is known before it is
first pressed: the game's damage formula (calc.c calcDmg) on the unit's and the enemy's numbers, with the chance to miss
or graze, criticals and known weaknesses, the enemy's guard and resistances, on the average of the dice. A Boost in
stock is used (R1 and the member's button, as a player does) as soon as the game takes one, since the boosted member
keeps its own place in the round as well: on a member who can save an ally (not while a member is acting, which does
that itself), else on the one whose turn brings an enemy nearest its fall. It does not guard. A menu the player had open is closed. With `battle_speed` the fight stays fast while it plays. The pages of the tutorials turn by
themselves after the time to read them, as with `[game] text_auto`; a tutorial that asks for one command (the A.G.W.S.
one) goes on without it. It is off again in the next fight.

The items page's Heal (`PM_ITEMS_HEAL`, `pm_items.c heal_party`) heals whoever is under 90 % of HP: first with the
healing Ethers the party has set while there is EP (the most HP for the EP, on the most hurt; a save point gives EP
back), then with the weakest item that is enough. Its question says what it will use ("4 × Life Shot, 1 × Med Kit").

## Randomizer

New game on the title opens the new game's options (`pcui/page_random.cpp`, screen `PM_SCREEN_NEWGAME`): the randomizer
(off by default), its seed (OK to type one, a word works too; R or the dice for a new one) and what it mixes: containers and
finds, shop stock, drops and steals, and enemies in ordinary fights (off until chosen). Start (Tab, or the button) begins the
game; Back returns to the title. The rules, why the game stays finishable and what the save keeps: `spec/randomizer.md`. The
save list marks such a game "Randomized" and shows its seed in the details; in the camp menu's Saves, "Write the
randomizer's list" puts a text file of what is where (the unfound too) in the save folder's `Randomizer` folder.

## A lost fight

With the modern interface the defeat screen comes up where the fight ended (`pcmenu/pm_fight.c`): "Try again" starts the same fight from
the state just before it, "Change equipment first" opens the main menu in that state and starts the fight when it closes.
The state is kept in memory only. Every defeat in the game follows a fight; the two that the story lets the party lose
(`cf9006`, `cf9012`) go on without this screen, as on the PS2.

## When the game stops

A fault in the game (SIGSEGV, SIGBUS, SIGILL, SIGFPE; on Windows the exception that stands for one) no longer
makes the window vanish. The game's fault handler (`host_main.c on_fault`, `win32/platform_win32.c` for the 32-bit
Windows build) writes a report (`runtime/crash.c`), then asks xsg-gpu for the crash screen, then ends with 128 + the
signal.

**The report** is `crash-YYYYMMDD-HHMMSS.txt` (UTC) in a `crashes` folder:

| Build | Folder |
|---|---|
| Linux, both games | `$XDG_DATA_HOME/xsg/crashes`, else `~/.local/share/xsg/crashes` |
| Windows, `xsg.exe` (64-bit) | `%APPDATA%\xsg\crashes` (the host's `XSG_WIN_DATA`, as the mods) |
| macOS | `~/Library/Application Support/xsg/crashes` (the host sets `XDG_DATA_HOME` there) |
| Windows, `xsg32.exe` | `crashes` beside `settings.ini` and `xsg.log` |

Its head goes to the log as well, as `[fatal]` lines; the first is the line it always was (tools look for it):

* the signal, the address, the vblank and the overlay, then the time and the seconds since the start;
* the build id and which game it is (`64-bit, Linux|Windows|macOS`, as the host names its system; `32-bit, Linux|Windows`);
* the scene, the map, the story's point and its goal (the Log's title), and the last eight scenes and maps;
* the newest save as the save list last saw it (quicksave, autosave or a slot, how long before, the place), or "no
  save yet";
* the report's own path;
* what the host saw. The 64-bit game: the faulting instruction, the registers that matter and the native stack. On
  Linux the game's functions come with their names (`F.<unit>.<name>+0x..`: the game exports its symbols); on
  Windows as `xsg.exe+0x..`, for `llvm-symbolizer --obj=xsg.exe --relative-address 0x..` ([X32.md](X32.md), Crash
  addresses). The 32-bit game: `eip`, `esp`, `[esp]`, a scan of the stack for code addresses and the backtrace, as
  addresses for `addr2line -f -e xsg`;
* the log's last 16 KB.

The home folder is written as `~` in all of it (the `[fatal]` lines of the log too, the log's tail included), and the
RetroAchievements account's name, and the name the site shows for it when that is another, as `(account)` (rcheevos and the port
log them at login): a report players post in public names
neither their computer's account nor that one. The home is `HOME`, on Windows `USERPROFILE`, matched as a whole folder name
(`/home/bob` is not in `/home/bobby`), on Windows without regard to case and with either slash; the account's name as a whole word, in
any case. The token itself is never logged.

The build id finds the build the addresses belong to: on Linux the ELF one (`readelf -n`), on Windows the CodeView
GUID and age as `llvm-readobj --coff-debug-directory xsg.exe` shows them, on macOS the LC_UUID as `dwarfdump --uuid`
and macOS's own crash logs show it (the 32-bit Windows build has none).

**The screen** (`gpu/pcui/page_crash.cpp`, the setup screen's look): the game fills `GpuCrash`
(`runtime/crash_shared.h`, 2 KB below the renderer's header in the shared memory), marks it stopped and wakes
xsg-gpu, then waits until xsg-gpu ends (or 5 s pass without the screen coming up). xsg-gpu stops drawing the game and
shows "The game stopped": whether the newest save is safe and which it is ("Start the game again and choose
Continue"), or that there is no save yet; where the report is, with "Open the report's folder"; signal, vblank, map,
scene and build in small print; Close (the default). Each box is as tall as its text (a long path, a larger
`[display] text_size`), the panel as tall as the boxes make it and the buttons as wide as their labels; where the panel
would reach the hints at the screen's foot, the path loses its middle ("…", its start and the file's name kept) to two
lines, then one. On Linux and macOS the home folder shows as `~`, so a picture of the screen does not name the account;
"Open the report's folder" keeps the whole path. Close, Escape or the window's close button end xsg-gpu as Quit
does (settings and pipeline cache saved), and with it the game. Headless it stands 90 frames, then ends, and "Open the
report's folder" (`[debug] menu_test_set` `CRASH=folder`) only logs that it opened nothing: a test's press opened a
file manager on the desktop (2026-12-25). The system's file dialogs (`pcui/file_dialog.cpp AskFile`) open none
headless either.

Not shown: a fault of the game before xsg-gpu runs, or after it has gone (then only the report and the log: a signal
handler may not start a program), and a crash of xsg-gpu itself, which the game answers by starting a new one
([STAGE9_GPU.md](STAGE9_GPU.md)).

**When the renderer cannot start or come back** there is no window to say it in, and a game started from the desktop
or Steam has no console. The game then stops through `xsggpu::Stop` (`runtime/gpu_client.cpp`, `runtime/gpu_stop.cpp`):

| What happened | What the player reads |
|---|---|
| No Vulkan driver (xsg-gpu found no loader) | No Vulkan driver was found on this computer ... Install the newest driver ... |
| No card that Vulkan can use (no driver for it, too old a driver or card) | No graphics card on this computer could be used with Vulkan ... |
| The driver could not start paraLLEl-GS | The graphics card's driver could not start the game's renderer ... |
| xsg-gpu missing or not runnable (`[debug] gpu_bin` overrides the path) | The game's renderer (the program xsg-gpu, in the folder gpu beside the game) could not be started. Unpack or install the game again. |
| xsg-gpu did not come up in 20 s | The game's renderer did not start within 20 seconds. |
| Its restarts used up (crashes or lost cards, [STAGE9_GPU.md](STAGE9_GPU.md)) | The game's renderer stopped, and starting it again did not help ... What happened since your last save is lost. |
| It ended with an error status | The game's renderer stopped with an error ... |

xsg-gpu writes its own reason into `GpuCrash::why` before it says it failed (`ready = 2`); that wins over what the game
saw. The game finishes a save being written, writes a report as for a crash (`xsg_crash_stop`: the first `[fatal]`
line says "the game stopped ...: " and the words), prints the words and the report's path to stderr when the log is a
file, then shows them in the system's message box: it starts xsg-gpu as `xsg-gpu --message TITLE TEXT`
(`gpu/message.cpp`), which shows SDL's box without a window, Vulkan or the shared memory (Windows' MessageBox; on
Linux X11's, or Wayland's through zenity), and waits until the player closes it. Its sentences are broken into lines
of about 80 letters (SDL's X11 box breaks none); the report's path stays whole on its own line, spaces and all.
When xsg-gpu itself is what is missing, or it could not show one, the game shows the words itself: on Windows in MessageBox (the 32-bit game directly, the 64-bit one through its host,
`x32h_message_box`); on Linux through the first of `kdialog`, `zenity` and `notify-send` found in PATH, started without
a shell (a dialog closed by its X counts as seen: kdialog ends with 2, zenity with 1; a notification does not wait).
With none of them, the stderr text and the log are all there is (`[gpu] the message box: shown by ...` or `could not
be shown`). Headless runs get no box. An xsg-gpu that ends with status 0 (its window
closed) ends the game quietly as before.

**Trying it** (Linux, 2026-12-25): `VK_DRIVER_FILES=/nonexistent.json` (no card), `[debug] gpu_bin = /nonexistent`
(missing), and a `gpu_bin` script that runs the real xsg-gpu once with `[debug] gpu_crash = 400` and crashes every
later start (restarts used up): each gave the words, the report and, windowed in a KWin, the box. xsg-gpu missing,
windowed (2026-12-25): kdialog's box, closed by its X (`shown by kdialog`); with no helper in PATH, `could not be
shown`; headless, none started.
On Windows 11 (2026-12-25), xsg-gpu missing, for a home folder named in Chinese letters and accents: `xsg.exe`
and `xsg32.exe` each showed MessageBox with the words and the report's whole path (read through the window's text
on a locked screen, then closed), exit code 1. No Vulkan (a `vulkan-1.dll` that is no library beside xsg-gpu: the
loader ignores `VK_DRIVER_FILES` in an elevated process): SDL's box from `xsg-gpu --message`, the sentences wrapped and
the path whole (`shown, closed`).

**Trying it:** `[debug] game_crash = V` faults the game in its loop at vblank V (`[fatal] debug.game_crash` in the log
just before), e.g. 1900 in the test room `field`, after its autosave.

## Performance overlay (F10)

* **fps:** the pictures per second over the last half second, in the top right corner.
* **full:** the same with the rate of the slowest 1 % and 0.1 % of the last 2048 presents, average and longest time,
  a graph of the last 240, window and picture sizes, screen sync, which renderer draws, the
  ring's fill and the graphics card.

## Test hooks

`[debug]` keys (after restart):

```
menu_test_set = <vsync>:<key>=<value>[,...][;...]   timed settings without input;
    special keys SAVE=1, OPEN=0|1 (the system screen),
    AWAY=0|1 (the window in the background), SHOT=<png path>, RESTART=1, QUIT=1 (as the close button); on the first-run
    setup screen (SETUP.md) SETUP_DROP=<path> (as if the file were dropped on the window)
    and SETUP=continue|quit|choose (its buttons).  Setup runs before the game: its vsyncs
    count from 1 when the screen opens.
```

### Text log

`[debug] text_log = 1` logs every text the game's windows put up and every one the modern UI drew of it, so a lost
subtitle shows as a line with no counterpart. The game writes `[text] game F +S kind|name|line|...` when the window in
slot S (TWSYS_draw's four, 4 a movie's caption) comes or changes and `[text] game F -S` when it goes, at the game's
frame F, whichever UI is on (`hud.c` `xsg_text_log_*`, called from `twsys_init.c` and `game_movie.c`). xsg-gpu writes
`[text] ui F + box=x,y,w,h/W [cut ][over ][faded ]kind|...` for what the last frame drew, F the game frame of the
text it drew (`dialog.cpp` `TextLog`): `cut` past the screen's edge or wider than its room, `over` on another text,
`faded` with the HUD mixed half or more into the game's screen fade (`menu.cpp`).

`.work/tools/textcmp/textcmp.py` compares the two (run from the checkout's root):

```
python .work/tools/textcmp/textcmp.py run TAG ev1140 [ev3020 ...] [--size 2560x720] [--set display.text_size=150]
       [--taps N] [--turbo --set game.turbo_toggle=1] [--skip N]    # Theater scenes, headless
python .work/tools/textcmp/route_text.py simulator [ruins ...] [section.key=value ...]   # route.py's legs: field talk, choices
python .work/tools/textcmp/textcmp.py report TAG [TAG ...] | port/build/x32/runs/route_LEG
```

The report lists each game text the UI drew late, never, for less time (8 vblanks or more), cut, over another or
faded, and counts them. `mk_de.py` makes a pseudo-German text mod with lines 40 % longer (`--set mods.dir=... --set
mods.order=mod_de`). Seen 2026-12-26: the Theater's ev1010 (auto-advance), ev1030 at 1533x1330 and 2873x2149,
ev1140 (also fast-forwarded), ev1310, ev1410 (4:3, text size 150), ev2090 (32:9, text size 150), ev3020, and the
tutorial leg's field talks, choices and ev1020 read at a player's pace: every text drawn, none cut or over another; the
only faded one was under a skip's fade-out.

### Test rooms (`port/runtime/rooms.c`)

These jump straight to a screen for UI work. Once the first field scene runs, `debug.jump`
jumps to a scene the way the developers' debug menu does. `debug.room` picks a named
scene plus pad steps. Pad entries written `+N:BUTTON` count N vblanks from the moment the
jumped-to scene starts, so they don't depend on how long the title screen took. The title
still needs its own presses (`300:START,1100:START,1200:CROSS` with an empty memory card;
`WinGame.enter_room` in `tools/agent/wingame.py` makes them; without them the room never starts). Without
`skip_events = jump` it holds Triangle through the films on the way, as a player skips them (Start would open the pause
card); with saves in the run's folder the title's focus is on Continue, so it backs out of the Load screen that opens and takes New game.
The log shows every scene change as `[room] vblank V scene cfNNNN map NAME`.
`scene_list = 1` lists the 568 scenes on the disc. With `room` or `jump` set, New game skips the new game's options;
`mix = SEED[:options]` (hex) starts a randomized game instead.

| room | scene | shows |
|---|---|---|
| `battle_tutorial` | cf9001 | Shion + KOS-MOS vs attack drones, with tutorial pages and dialog |
| `battle_kosmos`, `battle_kosmos2` | cf9002, cf9003 | KOS-MOS: full command menu, AP, boost |
| `battle_boss` | cf9005 | boss, three-member turn list |
| `battle`, `battle_fx` | cf9011, cf9021 | U-TIC soldier; a battle that opens on a large effect |
| `field`, `menu` | cf9051 | free walking in MC_KOU01; the main menu |
| `menu_items`, `menu_agws`, `menu_options`, `menu_formation` | cf9051 | those main-menu pages |
| `menu_ether`, `menu_tech`, `menu_skills`, `menu_characters` | cf9051 | those pages, with Shion picked |
| `menu_ether_tree` | cf9051 | Ether > Shion > Use E.Pts (the Ether tree) |
| `save`, `save_files` | cf9051 | a save point's file menu, opened the way the field loop opens it; slot 1's file list |
| `shop`, `shop2`, `shop3`, `shop_buy`, `shop_sell` | cf9051 | shops 1-3 (`MenuShopMain`); shop 1's Buy and Sell lists |

The menu rooms imply `give_all` (from the developers' `ShopTest` set-up plus the full
item tables), so lists are full and A.G.W.S. is unlocked. U.M.N. stays locked (a story
flag). The cf90xx scenes are the developers' battle tests. cf9999 is the game's exit id, which
hangs the field loop.

`[debug] input_test` (STAGE10_INPUT.md) also drives the menu. Its synthetic key events go
through the menu first, both windowed and headless.

## Verification of settings.ini-only configuration (2026-11-07)

* **Ini-only run = env run.** The field recipe (gpu, headless, no audio, no movies, skip
  events, the pad script, shots at vblanks 1000/2000/3000/4500/6000) run with the old env
  recipe on the pre-change build and with only `XSG_CONFIG` on the new build: all five
  512×448 screenshots are byte-identical.
* **Menu change persists and takes effect.** `menu_test_set = 600:audio.master=40,
  display.filter=nearest,game.fps_limit=30,debug.fps=120,SAVE=1`: the game applied
  `vblank period 16666 us -> 33333 us` and `master 40` at vblank 601, the file gained
  `[display] filter = nearest`, `[game] fps_limit = 30`, `[audio] master = 40`,
  `[debug] fps = 120`, and the menu showed RESTART NOW `*` (a restart key changed). A second
  run of the same file started at 30 vblanks/s with master 40 and printed `[fps]` every 120
  vblanks (the after-restart key took effect).
* **Environment ignored.** `XSG_MPEG=1` alongside `[game] movies = 0`: movies stayed off and
  the log said `DEPRECATED: XSG_MPEG is ignored; set [game] movies = 1 in …`.
* **Status-site runner.** `server.py runner` against a private LIVE_DIR wrote its
  settings.ini, started the game with only `XSG_CONFIG` (a stale `XSG_GS=soft` in the
  server's environment was stripped), ran to vblank 2010 on the gpu renderer and wrote a
  shot every 30 vblanks. `[debug] stream` reached xsg-gpu through `--stream=` (485 MB of
  RGB24 read from the FIFO in 12 s).

## Verification of the system screen (2026-12-24, Windows 11, RTX 5090, headless)

Driven by `port/tools/agent/wingame.py`:

* **Stands still and goes on**: walking, a battle, a cutscene, a shop, the title. The game's vblank counter does not
  move while the screen is open and moves again after closing; the shop below keeps its selection.
* **Quit to title** from walking, a battle, a cutscene and a shop reaches the title; at the title it is refused.
* **In the background** (test hook `AWAY`): held for the 300 ticks it was away, then on.
* **Keys**: synthetic SDL events (`[debug] input_test`) for the default keyboard and gamepad buttons arrive as the
  right DualShock 2 buttons; Esc, View and B open and close the screen.
* **Vibration**: a strong vibration started in the game's memory arrives in `GpuPad.rumble` and fades as it should.
* **Shapes**: 1440 x 1080, 1920 x 1080 and 3440 x 1440, the scenes 21:9 on the last.

Not tried: a real window (fullscreen, the display it opens on, losing the focus, file dialogs), a real gamepad (its
make, rebinding on it, the motors), sound while the game stands still.

## Present-path fix found on the way: PMODE

The window and every scanout-based image were black, also with the pre-menu binaries. The
game leaves PMODE at 0x8004 or 0, which has both read circuits off and MMOD 0. paraLLEl-GS
honours that, while the software GS and `[debug] shot` ignore PMODE. xsg-gpu now passes PMODE to
paraLLEl-GS as EN1 + MMOD + ALP 0xFF, i.e. circuit 1 opaque, like the software GS. It
leaves PMODE alone when only EN2 is set. `[debug] pmode_raw = 1` restores the raw register.
The root cause is probably in the libgraph stubs (`sdk.c` labels bit 2 as MMOD, but bit 2 is
CRTMD). That was not investigated further.

## Limits

* The volume classes are a heuristic based on voice allocation; see above.
* The settings are applied behind the blurred picture: what a graphics setting does shows after closing.
* Only Latin-1 glyphs; the screen is English only.

## Status site (web controller)

`port/tools/status_site/server.py` runs the game headless and serves the live video with a virtual
DualShock 2. It feeds the game through `[debug] remote_pad`. See STATUS_SITE.md.
