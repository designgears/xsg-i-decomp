# What is left to do

As of 2026-12-25. Take a line out when it is done.

## The new graphics engine (ENGINE.md)

- Play it: a dozen fights, minigames, films and cutscenes were each looked at once beside the classic renderer, and were alike. The minigames were played
  to an end each on 2026-12-25 (MINIGAMES.md, Testing); what was left of them is under The minigames below.
- Game cameras that follow her: where the stick changes, the picture now stays where it was until the next step (ENGINE.md "Time"). At 120 pictures a
  second (2026-12-25, `.work/tools/feel/turn.py`): starts and stops, turning on the spot and a stick swung round while she runs came back 0 times with the
  game's camera; the third-person one went back twice by under 1 cm, where the swung stick itself reversed. Voices 45 ms earlier while the picture is
  ahead: not checked by ear.
- Watched between two steps with the test link's shot at quarter steps (`s PATH|t`, 2026-12-25): the minimap's arrow turns smoothly and stays in the middle
  while the view slides; effects, figures and the camera of a fight move on evenly; the third-person camera (the shot sets its eye) walks, turns and
  stops without a jerk; the A.G.W.S. sight keeps its place, and the clock its second, in all of one step pair; the target cursor stays on a drone that sways (battle_kosmos); a damage number stays over Shion through a step pair (battle_boss). Not seen:
  the goal's ring (no goal in sight in the field room), the target cursor on an enemy that walks (no test fight has one).
- Texture packs (`MODS_TEXTURES.md`): no addressing by the artists' file names (`spec/RENDER2_SURFACE.md` S7), only by key; effects and 2D are not covered;
  never run on Windows.
- A first start (ENGINE.md, Pipelines ahead): pipelines still made on the draw thread in the first picture, on the black screen before the first logo (the new
  engine's first two, seven of paraLLEl-GS's with `ps2`), and once one of paraLLEl-GS's in ev1010 (142 ms) that no recording run met (five, two of them made for it); the list was made
  on one NVIDIA card, never on AMD, Intel or Windows.
- Presets (ENGINE.md "Presets"): in motion only a walk, a turn and a slope in the square, a fight and a close-up looked at; the contact patch
  also up cf1850's ramp and cf2210's stairs and under a flying Wyrm in a fight (not a jump of the leader's);
  the first-start choice never run on Intel, on a card of its own under 4 GB, or on Windows.
- In the distance (ENGINE.md "Textures"): only the square and Kukai's street measured; hair edges and thin lines crawl in every preset at
  `resolution = 100` (only `resolution` over 100 smooths them; nothing else was tried).
- The motion target works (seen 2026-12-25 with `debug.engine_sides` and `engine_shot`: `shown-motion_*.raw`), but nothing reads it yet.
- Written but never seen working: the programs for point lights (sets 4 and 5, switched on by event scripts with `Chr.setPointLight*` and
  `Light.setGlobalPointLight*`; no scene that does so was found). The FBA bit of parts was seen at work in ev2020 (Ziggy's mark), not with drop shadows.
- HDR has never been seen on an HDR screen, only read back and tone-mapped (`debug.hdr_test`). To judge there: paper white against the desktop, whether lamps and spells glare, dark rooms against SDR, and that the Display rows come up when Windows or KDE switch HDR on. Not built or run on Windows; Wayland on NVIDIA not tried.
- HDR highlights: the game's own 2D over a lamp can be lifted with it; fog or a bright wall could be taken for a light. `resolution = exact` has none.
- The margin covers the targets beside the colour, not the colour: what bleeds in from past the edge (a glow, the lamp at the upper edge above) still stops there.
- The classic renderer is gone (ENGINE.md, "What the classic renderer left behind"): built and run without it on Linux, built for Windows, not run
  there or on macOS; what the game filled only for it went too (`clean`), so `*.gpu` recordings older than that mark only set 0's strips as batches:
  the Mac's (MACOS.md) are to be made again; none are kept in `.work`.
- Other cards (ENGINE.md, Other graphics cards): NVIDIA, AMD's Raphael graphics (RADV) and lavapipe on Linux, Intel on Windows (t3box1). Not a Steam
  Deck, macOS (MoltenVK, KosmicKrisp), AMD or NVIDIA under Windows; the card check's fallback to the PS2 chip was seen only through `debug.card_basic`,
  not on a card that lacks a format.
- lavapipe: the PS2 chip (`engine = ps2`) ends xsg-gpu with a crash in one of paraLLEl-GS's compute shaders in the opening, around vblank 1200. The white
  corners in the tutorial fight are Mesa's clipper (ENGINE.md, Other graphics cards); its patch was not built or offered to Mesa.
- A lost graphics card (STAGE9_GPU.md): only pretended (`debug.gpu_lost`), never a real driver reset; Linux only, Windows not run; the PS2 chip goes on
  after one in a room (seen once), with what the GS drew itself gone until drawn again.
- The window was tried only on a virtual X screen without a window manager: real minimising, another screen with another scale or refresh rate, and
  the PC's sleep (rather than the process stopped) were not.

## The minigames (MINIGAMES.md)

Played to an end each on 2026-12-25 with the new engine and the modern UI, keyboard, pad and mouse: the A.G.W.S. Battle (won, lost, back to
its title; also at 3440 x 1440 with `hud_inset = 60`), Xenocard (won, a card pack given, left), the casino (coins bought, a prize taken, slot,
poker, nine reels, left), the drill (run, stopped, left; all five boxes drilled, the Drill Passport given). Fixed since: the
A.G.W.S. machines' blotchy shadows (new engine), the arms under the weapons' panel, Xenocard's menu back (to Exit, then out).
Left over:

- The modern look of the casino and Xenocard: poker has its own screen (MINIGAMES.md, The casino's poker; a round played by keys at 1440 x 1080, 1920 x
  1080 and 3440 x 1440, one by clicks alone and one by pad, with a lost double-up and the coins running out, at 1920 x 1080). The hidden
  royal flush was not seen on it. The menu, both exchanges and the slot machine have theirs too (MINIGAMES.md, The casino's menu,
  exchanges and slot machine; by clicks at 1920 x 1080 and 3440 x 1440, by pad at 1440 x 1080 with the largest text size, won spins by a
  debug poke of the reels). Not seen on them: Double Score, Nine Reel and Time Bonus banners, a spin that cannot be paid in full
  (linepay_check), the last prize of a kind taken. The nine reels and the data viewer still show the PS2's 4:3 screens.
- Xenocard's table and deck building have their own screens (MINIGAMES.md, Xenocard's table and deck building; an
  exhibition match and the deck editor at 1920 x 1080, the editor at 1440 x 1080 with the largest text size, the table
  at 3440 x 1440; the START menu, a won match's end and loading a deck at 1920 x 1080, loading also at 1440 x 1080 and
  3440 x 1440). Still the PS2's: help, card packs, the card viewer, the tutorial. Not seen on the new screens: saving a
  deck (the same screen as loading), a 2P match's end. Not seen: a 2P match on the new table, a hand strip of the opponent's cards, a card's HP after
  real damage (a poked one only).

## macOS (MACOS.md)

- The renderer on the Mac in a real window, once (PACKAGING.md, "Mac app", step 5): the menu bar's name, Cmd-Q, Cmd-comma, full screen by
  the green button, Control-Command-F, Option-Return and F11, Retina sharpness, a Bluetooth pad, the key hints, how many Dock icons, the
  wheel's direction with natural scrolling; a ProMotion display, the pointer in the menus, sound.
- The release workflow's macOS jobs (`macos-game`, `macos`): the Mac job's steps ran on the Mac mini in an empty folder, not on Actions;
  `macos-game` not in a fresh container.
- The game on the Mac (X32.md, "On the Mac"): seen in the field, played as the packaged app from New Game to cf0240 with
  five fights won, pause, quicksave, quit and Continue, a later room with the third-person camera and pictures between
  the game's steps, the opening film, saves both ways with Linux, the speed, the menus, the sound's level, VU1 in a
  battle effect and a cutscene close-up, the menu's restart. A fight's course varies from run to run on Linux as on the
  Mac (shown with the same presses on Linux), so no fight is repeated frame for frame. Not yet: the sound heard.
- The `.app` (PACKAGING.md): seen headless, from a new owner's first start (setup screen, wrong and missing disc) to the
  title; not yet opened from the Finder in a window, so Gatekeeper's dialogs are written from Apple's documented
  behaviour, not seen.
- KosmicKrisp on a Mac where it cannot run: that MoltenVK takes over is believed, not seen.
- Speed on Apple's GPUs (MACOS.md, "Speed as a player has it"; ENGINE.md, "Less work for the card"): the parts that cannot need it
  are drawn without `discard` (the field 8.3 to 7.5 ms at 1080p, against 6.9 with none at all). Still with it: textures with an alpha
  test that never fails on their pixels (14 % of the field's triangles; the engine would have to know the texture has no holes), the
  figures whose bones may carry a batch out of view (12 %), batches that reach out of the clip volume (12 %); the side and depth
  shaders (`eg_side.frag`, `eg_depth.frag`) were not looked at. The opening's soft focus ping-pongs between two buffers, each switch
  a render pass that stores and loads colour, depth and stencil: on a tiled GPU likely most of its 31 ms on the M1 (not measured).
  Parts with FBA still draw their alpha first by itself (`eg_scene.cpp` Add), as prims did before dual-source blending. A Pro or Max
  chip, which would afford High, gets Standard at a first start as the M1 does: not tried.
- A development build finds no texture network (`sr/...f16`) outside an AppImage or a package, on Linux too: `eg_surface.cpp` looks only beside the executable.

## Windows (WINDOWS.md)

What only Windows can show. The cross builds of 2026-12-25 (with the classic renderer and after it went) compile, link and pack, but
`t3box1` was in use at each look that day, so nothing merged since 2026-12-24 has run on Windows:

- The new engine as the renderer, with the classic one gone: a boot, a room,
  a fight, a cutscene; its pipeline list (`eg_warm.cpp`) and its HDR rows on a Windows HDR screen.
- New Game+, the randomizer, the enemy book (its sheets written to `%LOCALAPPDATA%\xsg\cache\book` while a fight
  goes on, replaced over an existing sheet), the music player, photo mode (its picture in `Pictures\xsg`), the title
  and text sizes: one look each, and a save and its load, all from the zip.
- The UTF-8 manifest (`port/packaging/windows/xsg.manifest`): an account whose name is outside the system code page
  (`山田` on a Western Windows), its settings, saves, mods, cache and enemy book found; that a `settings.ini` with a
  non-ASCII disc path from a build without the manifest only asks for the disc once more.
- `Pictures` moved by OneDrive or by hand: screenshots now go to the folder the shell names (`gpu/win_files.cpp`),
  built but not run on Windows.
- A virus scanner holding a sheet, a cache file or `settings.ini` while it is replaced: both sides now try again
  for up to 200 ms; not seen on Windows.
- Achievements (WinHTTP, DPAPI) and mods: built, never run on Windows.

## The 64-bit game process: x32 lowering (X32.md)

- Linux x86-64: the 64-bit game is the default (X32.md, Status), with the 32-bit one packed beside it to compare. Left: the
  owner's play-through on it, then the AppImage with `--game64 only` (PACKAGING.md), which drops the 32-bit libraries.
- The default AppImage (`beside`) played headless with its own folders (title, New Game, the Drone SPX fight, saves and loads), and
  release.yml's Linux steps run by hand in a fresh folder (clang, lld and llvm 23 from the host, not its container): it packs since
  `licenses.sh` finds the licences of fetched trees. Not tried: the release job itself, the 64-bit game on the Steam Deck.
- Not checked in the 64-bit build: achievements with a real login, Xenocard
  against the computer (its command cards now return what the PS2 left in v0, `card_enemy.c`; not seen played). The story route
  (`route.py`) played 21 legs on it, the simulator to D4's crane, without a fault in the log and with the memory flat (the game 70 to
  95 MB, the renderer 335 to 590 MB); it stopped at `vaporizer` on the route's own climb down the crane's ladder (`nav.py`).
- Functions that end without a value their callers read (`gcc -flto -Wlto-type-mismatch -Wreturn-type` over the 32-bit build, X32.md):
  five fixed, the rest checked unused.
- Test runs write only into their run folder (`wingame.py`: XDG folders and HOME of their own, pictures there too); its Windows
  counterpart (APPDATA, LOCALAPPDATA) not run.
- The two builds part on floats (X32.md, Status): to compare them, the 32-bit build would need SSE floats, which it gave up for
  misaligned Vector4s. A fight compares only from a seed set at the room's start; a test run that starts in lockstep from
  the first vblank would not need that.
- The 64-bit game's crash report has its eip, esp and stack scan at zero: the x32 world's `backtrace()` returns nothing and
  its fault handler gets no ucontext; the native stack below them is complete. (`[debug] prof` samples through the host now.)
- Windows x64 (the zip's `xsg.exe`, X32.md, On Windows): ran on t3box1's Intel card on 2026-12-25
  (`.work/tools/builds/t3box1-steps.md`); not yet: its frame times against the 32-bit build's and the graphics
  presets on a quiet machine, an NVIDIA or AMD card under Windows, a first start from the release job's own zip.
  Placeholders are merged two at a time, as Microsoft documents; more at once is untried.
- `x32 lower`: InitialExec TLS on ELF.

## Accessibility and controls (MENU.md, Accessibility)

- `screen_shake` in cutscenes reaches the scene library's `Shake` and `VIBCamera_on` (what Earthquake, Shock, HDCamera and STCamera call);
  a script that moves its camera to and fro by itself keeps its shake. Seen at 0% in ev1120 only.
- `flashes` only in the new engine; the PS2 graphics chip draws them as they are. Seen softened in a cutscene (ev2450's white-out); no fight's
  attack was found with a full-screen flash, so none was looked at softened in a fight.
- Color-blind-safe marks: seen through simulated red-, green- and blue-weak eyes (`.work/tools/feel/cvd.py`) on the minimap and the radar in
  cf0381, a fight's cards and turns, the A.G.W.S. fight, poker, the casino's prizes (the lock on those too dear), the drill and a Xenocard match
  (2026-12-25). Not seen: the sign on an A.G.W.S. gun that runs low (no run fired one that far), the A.G.W.S.'s low armour's sign. Two enemies
  close together draw rings that overlap.
- The large pointer was made in a real window of a hidden KWin and swapped when the setting changed (its log line), but never seen on a screen:
  spectacle leaves the pointer out of that KWin's pictures.
- Skip by press, the centring button and rumble per motor were run through SDL's own virtual gamepad (`[debug] input_test` kind `pad`), not a
  real pad; rumble's effect on a motor was read from what SDL hands the pad, not felt.
- The native menus follow the bindings (MENU.md, Keys) since 2026-12-25; checked headless with odd bindings (confirm, back, the tabs and the
  extra actions all moved, keys and SDL's virtual pad) at the title's settings, the camp menu's Party, Items and Ether pages, a shop's Buy
  dialog, the battle screen's commands, the field's hints, and the minigames (2026-12-25, `.work/tools/hours/mini_odd.py`): the casino's menu,
  exchange, slot machine and poker, the A.G.W.S. Battle's title, choosing and fight, the drill, Xenocard's main menu (not its table). Not
  with a real pad. Headless, presses held under about 6 frames are sometimes lost (the renderer behind the game takes the press and its
  release at once); 8 frames always arrive. Not known whether a real tap is ever lost when the renderer stalls.

## The first hour, as a new player sees it (2026-12-25)

Played from the AppImage with an empty profile (setup screen in a real window), then headless at 1920x1080: New Game, the opening,
the simulator's tutorial fight, the ruins' fights, every menu tab, the first save, the hangar's shop, a mail, the pause menu, Continue,
keyboard and pad hints. The setup screen's messages, New Game's two texts and both READMEs were reworded. Since then the first-time
control hints, the pause page, Essentials and Find a setting, New Game's controls and figures and larger setup and event-slot text
(`MENU.md`) took the four weak points found; what stays:
- The control hints are drawn in the modern UI only; with the classic UI the game's own screens are all there is.
- Not checked: the Windows README on Windows, a real pad (the headless pad prompts were forced to the pad's layout), the mouse on
  these screens in a real window (headless by `input=` at 1920x1080 only: title, New Game, pause page, its Load, setup card), Continue's "Load at room entrance", the setup card's larger text (it shows only in a real window), the
  event slot's name while an event is up.
- Played again from New Game with the keyboard and mouse and with a pad (2026-12-25, headless): the opening, the simulator's tutorial fight.

## Bugs
- Third-person camera, a player trying to break it (`.work/tools/feel/brk.py`, `brk2.py`, 2026-12-25): no wall in the lens, no lost
  sight, no sudden turn. Turning at full speed into a wall or a pillar's edge no longer jolts it (cf1850, cf3010: 0; the doorway in
  cf0239 not run again). Jolts left: 0.59 m once in cf1850 (`brk.py`'s walls, frame 317), looking straight down from 3 m up as she
  starts to walk under something over her (the look ahead sees it two frames before), and 1.08 m once on cf0621's lift platform with the
  stick reversed while tilting up. Back from a fight and after the menu it goes on from where it was; walking against a chest-high crate after a
  fight (cf0239) it no longer drops (0). Black left as depth or night: cf1800 looking down beside the walkway (the pit below), cf0541 down
  past a railing, cf1040 up into a burning night. A lift that she rides in the field with this camera was not found in the game:
  cf0621's platforms stand still in the test room (nothing near them to press), and the story's lifts found from saves (cf0120's up to
  the bridge) are the game's own scripted rides with its own camera.
- Third-person camera, played as a player (`.work/tools/feel/play.py`, 2026-12-25: pad in cf0060, cf0241, cf1490, cf1850, cf2030, cf2210,
  cf3010, cf0510; keys and mouse in cf0241, cf1490, cf1850 and cf2210; enemies on, fights won): about two minutes in each, not longer (the
  run limit). The harness walks into glass (cf0060's people are behind it) and stops at railings and crates, so not every person or door
  was reached.
- Third-person camera, walking toward it where it backs onto a wall (`toward.py`, 2026-12-25; CAMERA.md): seen in cf0241's hangar
  against its shelves and in cf0510's small room, not again on the walkway at the top of cf0241's stairs (the harness now lands her on the
  floor below). Held into the security robot in cf0241 it stays looking down at 60 degrees and the robot hides her until the stick is let
  go or turned. Through doors with the stick held (`door.py`): three doors (cf0811, cf0870, cf0030), not a fourth in one leg (the third
  door of the way out comes after a fight). Not on Windows.
- Third-person camera, Kukai's night sky (`sky_night.cpp`, 2026-12-25): seen in cf2030, cf2070, cf2160, cf2210, at 16:9, 21:9 and 4:3,
  and with `engine = ps2`; not on Windows, not in a fight in those streets (the fight's own camera has no ball).
- New engine, longest pictures (`ENGINE.md`, Measured, 2026-12-25): what is left is the game's own work in one step. A room change (the game setting the
  room up on its thread: scripts, models, motions; reading and unpacking are under 1 % of it, and moving them to another thread would change what the scripts
  see when, so they stay), the start of a fight (the encounter's effect, drawn by the game: `grPutFT4`, `encEffObj`; 12 and 16 ms late in two steps at
  3440 x 1440, the card under 0.7 ms a picture), loading a large effect. The camp menu's first snapshot with 544 items is 4 to 6 ms, most of it the game's own
  checks per item (who may equip it). Entering cf1210 the picture waited 2.5 and 7.5 ms for the 256 x 256 star sky (20 to 23 ms to make on its thread,
  with a second game running).
- xsg-gpu's memory (`ENGINE.md`, Measured): 340 to 346 MB over 600 s uncapped through the eight rooms; its own memory still grows 1 to 2 MB a minute
  uncapped, less each round. Eight hours of play not run. `malloc_trim` after a while gave back 10 MB for 0.2 to 0.9 ms: not done.
- Pacing: fights have no forecast of their cameras (`eg_next.cpp Views` only knows the field's and cutscenes'), so a step is shown 37 ms after its pad
  was read there, 4 to 5 ms walking. The display's own queue (fifo, a fixed rate on a display a little slower than it) not measured: headless runs only.
- New engine, ev1310 from the Theater, headless at 1920 x 1080 with seven other runs: 15 s in, parts of the room are still black, more or fewer from run to run.
  Not seen again in eight runs with fewer cores (`spec/WIDEEV.md`, sixth round); the cause is not known.
- A load during play (the native menu): the room before cross-fades into the loaded one as at a room change, but its first one or two
  pictures show the old room only 4:3 wide, black beside it (the flip page is 4:3). `.work/shots/log/title_load/sheet_during.png`.
- `display.ui = original`: a save made at a save point in the test room (`debug.room = save`) shows a black picture in the PS2 file list.
  `.work/shots/log/orig_load/sheet_p.png`; card `.work/tools/log/mc_orig`.
- Third-person camera check (`.work/tools/camera/finalcheck.py`, 2026-12-25, `engine = new`): the same as the last one on Windows. Not seen:
  cf1891 (goes on to cf0541 by itself). Ten views see nothing at all. Nine stand on a door's walk-in triangles (cf2090, cf0660, cf1060, cf3110,
  cf3100, cf1830, cf2450): a player stepping there goes through the door, so nobody sees them (`.work/tools/camera4/reach.py`). The tenth, cf3020's
  view 9 at 10 m, is the lift's upper stop: she is there only while the room's script rides it with her control off and its own camera on.
  Its flicker figures mean nothing with `engine = new` and `fps_limit = uncapped`: a shot takes 84 vblanks there, so its three pictures are
  some 1.5 s apart (at 60 they are 4 vblanks apart and nothing flickers).

- Figures that are not there (`spec/save.md`, the VM's net and `pm_visit.c`): seen only in cf2020 (the café's save, both builds:
  the door scene plays to its end without Ziggy's group, the story goes on). The other rooms `.work/tools/middle/noactor_scan.py`
  lists (cf0810, cf2110, cf2170, cf2190, cf2210, cf2470, and enemies beaten in many) were read, not played; Camera's natives that
  do use their camera are outside the net.

## The story, played (`tools/agent/route.py`)

`python3 port/tools/agent/route.py --from simulator` plays it leg by leg on Linux, headless, new engine, modern interface; every leg is under
120 s and leaves its save in `.work/route/`. Played and checked (scene, flags, the Log's goal, no crash, no black picture, no errors in the log)
from the New Game screen through the simulator, Mission 2 and 3 on the Woglinde, the Elsa's rescue ("Rescue, Elsa", the story's own save
screens at both parts' ends) and the Pleroma from MOMO's cell (ev2042, point 107) through the Monitoring Room (ev2043), down its
ladder (ev2050, point 109, leg `ladder_down`), through cf0860's trench of ladders to the top of its ladder 1 (ev2060 and its fight,
cf9015, point 110, legs `ledge` and `lower`) and by the dock (cf0811), cf0870 and cf0820 to ev2070 (its fight cf9012, the Elsa's
cf0610 at point 115, leg `way_out`), and on the Elsa (legs `elsa_crew` to `elsa_report`): ev2110 by cf0520's lift, ev2131 in the
cabin over cf0620's two platform lifts, ev2140 on the bridge, ev2141 on the catapult deck, ev2150 to ev2180 to the damaged bridge
cf0516 at point 141 ("Repairs").
Not really played, helped:
- `soldier` (the chase in the A.G.W.S. hangar): `cheat.no_encounters`, walked straight past the chasers (`tag_helped`), not dodged. The
  other D4 legs (`crane`, `vaporizer`, `fences`, `d4_exit`) play without it. A Gnosis that catches Shion is a fight she cannot win: a
  defeat, as on the PS2 (the frozen original build and `display.ui = original` the same; at 60 fps too). The defeat screen offers Load
  game and Quit to title; its first choice, Retry, brings the same fight back, which autoplay used to take for ever. It now stops at a
  lost fight (`pm_fight.c xsg_fights_lost`) and the leg fails.
- `virgil` (cf0351, ev1280, ev1310's fight) and `way_off` (ev1390's fight, cf9005): `cheat.one_hit`. With the auto battle (below)
  `virgil` wins ev1310's fight without it, but leaves KOS-MOS at 1 of 186 HP, nobody with EP and no healing items; the doors back to a
  save point (cf0324's triggers 3 and 5) are shut, and ev1390's fight is then lost even with one-hit kills. The script buys nothing:
  Med Kits from the Woglinde's shops would carry it.
Since 2026-12-25 the script lets the party fight with the game's auto battle (`[game] auto_battle`, L3; `battle.py`) and uses the
menu's Heal (Med Kits) after each fight (`autoplay.py`); with that the Pleroma (`facility` to `momo`) plays without cheats: Ziggy alone
wins the soldiers' fights, the crane's switch, down the ladder (`nav.ladder`), the master key from the Monitoring Room's box (cf0850),
MOMO's door, the Monitoring Room's terminal. Outside a fight it also casts the Ethers that heal while there is EP (`fieldheal.py`).
From `lower` on the legs turn the auto battle on themselves (`"auto_battle": True`); it won cf0860's fights and the two scripted ones
(cf9015, cf9012) on the base of 2026-12-25 08:00, after losing cf9015 on the base before. cf0860's ladders on a wall in front of her
are left at the top by a step to the side (`nav.ladder`, `get_ladder.c On_Ladder`), and its second pit and the corridor after it are
walked by points (the planner sticks there). On the Elsa there is no fight from point 115 to 141; the party arrives at 141 (Shion and
KOS-MOS level 8, chaos 11, all full) with no Med Kit left, 4 Ether Packs, 3 Ether Pack S and 4,330 G: the Pleroma's last fights and the
heals after them used the Med Kits up. The first shop on the way is in cf0670 (shop 2), the first room after 141. Lifts that ask
before they move (cf0620, cf0520/cf0540) are crossed with the stick's ways known (`ELSA_STICK`): `nav.walk_to`'s probe of them would
step back over the line that asks, or out of cf0580's east door where she comes in. No fault of the game on the way. Next: the
damaged Elsa from point 141 (cf0516, the shop in cf0670, then cf0730 and cf0740's fight, ev2290).

The middle has its own legs (`tools/agent/route_middle.py`, the same machinery; `python3 port/tools/agent/route_middle.py LEG`), from
a card save at ev3000 (point 197, `m_start`). Played and checked: the Durandal (`m_durandal`, point 303), its train to the Park
(`m_park`, ev3020, 304), Shion's room and the Kukai family (`m_room`, ev3030 to ev3050, 310), the Dock's shuttle to the Kukai
Foundation (`m_kukai`, ev3060 to ev3062, cf2020, 314, "The Kukai Foundation"). No fault of the game on the way. What the script needs:
the train and the shuttle ride with `skip_events` off (their scripts count frames, cut short they leave Shion in the train's door or on
the shuttle's stairs); the escalators steered by hand (the planner takes the one going the other way); a menu answered only once it
takes the pad (state 14 in `twsys_init.c`, not while it fades in).

Then the second chapter, played and checked the same way: the night at the Foundation's hotel (`m_hotel`, cf2050, flag 7123 to 2;
before it the party will not board the Elsa), back to the Elsa at the Durandal's Dock and aboard (`m_elsa`, ev3080 to ev3140, the
soldiers' fight, cf1751, 326, "The dive"), Shion's gun from cf1881 and the train through the soldiers to the Dock (`m_dock`), over
the ledge onto the Elsa's roof and down inside (`m_aboard`, cf0621), her two lifts to the dive (`m_dive`, ev3160 to ev3190, the
Encephalon cf2420, 330, "Where are we?"). No fault of the game on the way. What the script needs: Matthews by the gangway asks about
the Dock Colony to whoever presses near him (passed on the gangway's far side); the attacked Dock's ledge is reached by two ladders the
planner does not know; a lift's line in cf0621 asks again at every second crossing, so she leaves a lift with the stick held, not
with the walker's first probing steps. `m_dock` takes up to 100 s, nearly all of it in its fights.

## Never tested

- Hours 6 to 40 had nine short sessions (`spec/PLAY8.md` 0b), not a play from end to end.  From the Dock Colony (point 373) to the
  Song of Nephilim's end (389) played in one piece (0c), but not its three towers' weight lifts (cf2720 to cf2840, points 376 and 377).
- ev3000 in widescreen (a film; the scene after it was seen from the Theater only with films off); the late cutscenes only at a picture every 2 s. The new engine's framing
  and alarm (`CAMERA.md`) only at 21:9 and 16:9 (1720x720, 1280x720), not at 3440x1440 itself or on Windows; ev2131's tint. Fights at 21:9: an ether cast from the menu, a story boss or summon.
- The Log (`spec/log.md`): the goals after MOMO's cell on the Pleroma (point 107), seen only in a few saves; their words checked against
  the room scripts, not in play.
- G-Sync / VRR in a real window: only a VRR display shows it. Look at `[display] frame_rate = display` in full screen, the
  `frame rate:` lines in the log (pictures drawn between the game's, spacing), and on KDE whether KWin turns VRR on for the
  game's window (Display Configuration: Adaptive sync "Automatic" or "Always").
- The defeat screen with the mouse, "Load game" and "Quit to title" on it.
- The modern title (MENU.md, The title): its menu with the mouse (a test can't move the HUD's pointer); the first start's fade from the bicubic
  picture to the upscaled one, seen only in the log; the upscaler's time on Windows; a disc other than the US one (its copyright lines stay the
  upscaler's). The way into New game and Load is the 0.16 s fade every page opens with: looked at, nothing jumps, but not changed.
- `[display] text_size` at 150 in a shop's A.G.W.S. parts (Buy, Sell, a mail set as prose and the U.M.N. talk were looked at, at 1920x1080;
  the repairs' rows keep their size).
- The fights (2026-12-25): the developers' 17 battle tests (cf9001 to cf9026, `.work/tools/play/bosses.sh`) seen to
  their end with the level-1 pair they bring, on `story` with one-hit and haste; Tiamat (cf9021), which only Shion and
  Jr. can end, with the late party of a level-40 save (`.work/tools/play/boss.py`). Every Ether of the six, their tech
  attacks and the A.G.W.S. weapons of the four who can board (KOS-MOS and Ziggy see Board greyed) in the Simeon test
  fight (`.work/tools/play/techs.py`), at 16:9 and a row at 21:9, 3440x1440 and 1440x1080. The story's own bosses,
  started by their own map events from the nearest save with the room's flags (`.work/tools/play/story_boss.py`):
  cf0740, cf0850, cf1440 to cf1460, cf2170, cf3021's four rounds and cf3130 seen from their start to the map after the
  result screen, with a save there; the auto battle wins cf2170 and cf3130 without one-hit, cf0740 from save 110's low
  levels about one fight in two (the boss's blow to all is near the party's HP, and it heals itself). Tiamat's
  result screen comes before its scene. The defeat screen's Try again, Load game and Quit to title leave no fight, HUD
  or battle music behind; an Escape Pack ends a fight, its results say "Escaped". A fight touched from the enemy's back
  or with it at hers starts as one face to face: the battle reads no side (`encounter_side` is written in set_motion.c
  only). cf2790's boss comes from map trigger 3, the line at the shaft's bottom (y 15 and below), after the breakables
  and the lift; the auto battle won it. In cf3130 the first save after the fight is refused ("You cannot save right
  now.") in the original build too, the next one is taken; no scene waits there. cf3020 after cf3021's last round is
  dark in both builds (the player stands at the shaft's bottom). Change equipment first opens the camp menu and starts
  the fight again when it closes, by pad and by mouse; a click on a defeat row acts at once, as in the title menu. In
  cf0740 the party record is the fight's in both builds (Jr.'s A.G.W.S., 18, alone at place 8): the menu shows its
  pilot (MenuMaryIdChange named every A.G.W.S. but 17 Shion) and "Set by this fight" over the empty places. The +20 /
  +26 EXP of one win were two moments of the result screen's count; both logs say 4500 EXP and Jr. 12 to 14. After
  cf2170 no script starts a fight that was not played but cf2180/cf2041 (Mintia, MOMO leading), cf2799 (the E.V.S.'s
  cf2790 boss) and cf1881 (Great Joe, Jr. leading); with cf1030 (story 152) each ran once, with no crash, hang or
  wrong HUD: the auto battle won cf1030 and cf2799, held Mintia 112 s without an end and lost to Great Joe at 326's
  levels; with one-hit both give their scene. The hit list of an A.G.W.S. fight has no enemies in both builds.
  With the saves nearest their point (story 361 and 374, no cheats) neither Mintia nor Great Joe ends within a test's
  120 s on the original difficulty: the party holds Mintia (cf2180 and cf2041, 5817 and 2589 of 7777 left, the latter
  on easy), and Great Joe wipes it with his all-party blow after his strengthening Ether (516, 804, 529 at once). On
  the story difficulty the auto battle won both (cf2041 in 86 s, cf1881 in 44 s): the result counted to 11000 and
  9000 EXP each and 18000 and 300 G, and each boss's talk followed. The auto battle's faults seen in those fights are
  fixed (MENU.md): Mintia's blow that leaves 1 HP counted as a usual blow (it then let Jr. stay at 1 HP), the smallest
  item when no heal clears the next blows (50 HP to KOS-MOS at 280 of 951), a second Boost for an emergency the acting
  member handles, revives into a fight nearly won. Seen won as well: the E.V.S. copies (cf1449 Svarozic, cf1459
  Stribog, cf1469 Perun, chaos in his E.S.; 18 EXP each and an item), the ordinary fights of cf1040 (53 EXP), cf1050,
  cf1060 and cf1090 (66 EXP; its soldier stands at the way in, the fight begins on entering) on the U-TIC ship, and
  cf0230, cf0231, cf0240, cf0241 on the Woglinde. The Woglinde's Gnosis before the Hilbert Effect take no damage:
  cf0320's and cf0321's Goblins end in the game's own escape with no result, cf0381's Manticore and cf0411's Goblin
  deal Shion 9999 (Mission 3: a Gnosis that catches her ends the game). Not seen: cf0210's enemy (none placed from the
  point-1 save, with 1019 cleared too), cf0382, cf0412, cf0413. By reading, not played: `_DamageExecCmd` returns its
  command's result on every path and `_BodyExecCmd` ORs it into the robot's accepted commands (rg_robot.c); a 0 from
  `objDmgNumCreate` (no object task free) is checked by the HUD (`xsg_hud_weak`) and ignored by the PS2 path. The
  story's A.G.W.S. fight (cf1030) was won in the 64-bit build. Clicks in a running game (story 373, 1920x1080): a skill
  slot, a U.M.N. area and a row of the Theater's music act on one click; hovering only lights the row (+17 brightness,
  nothing else changes).
- Great Joe (cf1881, story 374, Jr., KOS-MOS, Shion) is not beaten by the auto battle on the original difficulty: four
  runs of up to 5 minutes on the 64-bit build, all lost (at 106, 148, 241 and 159 s), with him at 1121, 1892, 1988 and
  1812 of 9999 HP at the auto battle's last look (once he got HP back, 1391 to 1812). His blow on the whole party (517)
  came five to eight times a fight, mostly without his Focus Ether Atk (629) before it; after 629 it did 538, 786 and 810 at once, which
  fells Jr. and Shion from full HP on a critical hit. Down Force and Down Dex do not take on him (the game's own status
  check says no). The auto battle's answers (MENU.md: no heal when the fight ends this round, an attack raised counts
  double, a heal worth at least a usual blow, support Ethers in long fights) made the fights longer and, with a quiet
  action of his no longer taken for a sure charge, cut the items of a run from 51 to 29, but did not win. Whether a player at that point has a fair
  chance on the original difficulty, or the fight wants the story difficulty (won in 44 s), is not settled. Mintia
  (cf2180, story 361, original): lost once at 199 s with her at 4393 of 7777 (76 items); on the next build held 290 s
  with the party standing and her at 3315 (74 items: her drain and her blow that leaves 1 HP keep it healing). KOS-MOS
  never casts an Ether because those she has set at 374 are all support (Mode A7, Down Dex, Down Force, Ether Limit) and
  the auto battle chose only heals, revives and attacks; now it casts them in long fights (Mode A7 and Ether Limit seen,
  with Jr.'s Psycho Arm, Dandyism and Ether Flare). Shion's Analyze (another job) is not cast; MOMO's Sheep Beam was not
  seen, as Mintia's second run was on the build before. The items page's Heal
  casts the healing Ethers first (Pleroma save: 4 × Life Shot, no item, EP 15 to 7; its plan changes nothing); the
  route runs' Med Kits ran out through that page, which used items only. Not run: a Pleroma fight with the auto log,
  so whether the auto battle healed near full HP there is not seen (by its rules it does not: under 75 % only).
  Woglinde (story 35, Shion alone, 64-bit build): cf0382 and cf0413's Manticore and cf0412's Goblin take 0 from her,
  criticals too, and deal 9999 at their first action: the game is over (Mission 3). cf0320 on the frozen original build
  (`.work/original`, played by buttons: it has no auto battle): her first blow does 0 (the formula's 4), and the fight is
  over and the map back with no result screen 1200 frames later, as the 64-bit build's escape. cf0210 has no enemy at
  story 35 either (the white test hall, an event room).

## Features

- RetroAchievements (`ACHIEVEMENTS.md`, built, off by default, tested against a stand-in only): the pauses for the randomizer and New Game+
  not run (cheats and difficulty were), nor the "(paused: ...)" line seen; the owner's first login and its work list
  (`achievements_addresses.txt`); pointers in what the set reads; the comparison with PCSX2; the Windows build (compiles, not run on Windows yet); the client's
  name and its registration with RAdmin.
- Mods (MODS.md): new models (a glTF to `.lex` converter); Chinese, Japanese and Korean fonts. The names from
  `names.po` reach only the modern interface's pages and the battle display, not the PS2's own screens and windows;
  the meaning of most of the tables' byte columns (`x0B`) is not known.
- Difficulty, cheats, auto battle (MENU.md "Difficulty, cheats, auto battle"): the auto battle does not guard, steal or
  analyse, and does not hold its Boosts back for a burst before an enemy heals; its A.G.W.S., move and Ether rules are
  seen only in cf0740, cf2170, cf3130 and the test rooms. A Revive on an ally the next blow fells again is still cast. Not seen: `no_encounters` on a map with enemies (cf0381 is no use, a barrier is in the way).
- The Log: Hammer's trades and flag 8108 are not in the room scripts (`spec/log.md`); the new errands (Tom's doll, the Professor's junk, robot parts) seen in the Log on a save with their flags set by hand, not played.
- Minimap: where a room has no area door of its own the exits are still guessed from the scripts' triggers at dead ends; people with something new to say are left out (their talk counters live in the script objects and are reset on every entry, so nothing says which talk is new); not tried on Windows.
- Area map: a shut door gives only three reasons: the story (known only after the party stood in that room, and only for the three exits whose scripts test a story flag), its Segment Address, or "shut when last seen"; no exit tests a key item, so no door says it needs a key; a Segment Address is still marked on the room that holds its prize as well; most rooms have no name of their own (only the save rooms are named in `savemap.bin`); a few rooms of the places other than the Elsa still touch their neighbours by a corridor's length where both rooms model the same corridor; not tried on Windows.
- Map, Progress and Log made readable for a new player (2026-12-25, `.work/shots/log/readable/sheet_*.png`, `s4*`): seen at 1920x1080, 1280x800, 1440x1080 and 3440x1440, the pad by the menu's test presses only, not with a real one; the gold ring on the way under the pointer not seen clearly in a picture (the numbers were).
- New Game+ (`spec/newgameplus.md`): `tools/agent/route.py` starts a plain new game through the new screen; a New Game+ through it was not played; the fights of its section 7 were read, not played with a strong party; only the enemy
  database is kept of the progress records; a whole New Game+ to the end and the PS2's own clear data from a card in
  another round have not been played; not tried on Windows.
- Enemy book (`spec/book.md`, Progress, view Enemies): the turning model is a sheet the new renderer takes in a fight (not
  the live model): none with the classic battle display, no idle motion, an enemy's effect parts
  left out; sheets taken of the battle tests' sets (`.work/tools/enemybook/all.py`, 71 sets that hold all 110 enemies, in the battle
  test room with KOS-MOS and Shion, not in the enemies' own arenas): no sheet of Mintia (effect parts only), nor of the enemies of
  sets the test party loses before its first turn (Jaldabaoth and Sophie, Gigas, Schutz, DOMO-β, often the Byproducts); Steal seen with
  Psycho Pocket only, not MOMO's tech 90; the right stick and triggers on a real pad not tried (the large view); no way to open
  the targeted enemy's entry in a fight; the weak bits 8 and 9 (on no enemy known),
  the critical bit 0x4000 and the record past +0x1C are left out until their meaning is proven; not tried on Windows.
- Steam Deck (SETUP.md "On a Steam Deck"): never run on one. Its graphics preset is chosen by the costs on a weaker AMD card (the Ryzen's built-in one); Gaming Mode
  (gamescope), Steam's on-screen keyboard and Steam's Exit game were not seen; the registry check on Windows was never run. The menus were seen at
  1280 x 800 only in headless pictures (smallest letters about 11 px high, no interface scale added).
- Randomizer (`spec/randomizer.md`): not run on Windows; no steal and no box opened by walking seen in a mixed game (believed from the code).
- Music player (Theater, Music): what played before coming back when the tab or the Theater is left cannot be reached (the Theater opens only from the title, where nothing plays) and was only read; nobody has listened to it, it was checked by the samples in the mixer.
- Nothing covers what is said (`pcui/clear.h`): the performance figures (F10) are left out on purpose; the achievement notice was not seen waiting in a run; Windows not run.
- Photo mode (MENU.md, ENGINE.md "Photo mode"): the free camera goes through walls (no collision away from the player); the sound plays on during Step one
  frame; in the field only the leader and those who follow her count as the party for Hide party; mouse and pad were checked with synthetic SDL events
  (STAGE10_INPUT.md), not with a real mouse or pad; the shadows of a hidden party not checked by hand; not tried on Windows.
