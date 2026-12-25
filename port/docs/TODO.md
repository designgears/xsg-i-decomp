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
- A first start (ENGINE.md, Pipelines ahead): pipelines still made on the draw thread in the first second, on the black screen before the first logo (the new
  engine's first 2D one, paraLLEl-GS's compute ones in the classic one); a native pipeline whose hash differs from run to run was met once in a room (58 ms);
  the list was made on one NVIDIA card, never on AMD, Intel or Windows. A classic shader changed means recording the list again.
- Standard (`shadows = 0`) draws a solid black wedge on the box left of Momo and KOS-MOS in ev3391 (1500 vblanks in, `.work/shots/looks/momo_std.png`);
  the PS2 picture has none there, and High and Ultra leave that mark out. Probably the game's drop shadow falling on the box: not looked into.
- Presets (ENGINE.md "Presets"): the shadows and the occlusion only judged in stills (whether they swim or peel off as figures walk: not seen); the
  first-start choice never run on Intel, on a card of its own under 4 GB, or on Windows.
- The motion target works (seen 2026-12-25 with `debug.engine_sides` and `engine_shot`: `shown-motion_*.raw`), but nothing reads it yet.
- Written but never seen working: the programs for point lights (sets 4 and 5, switched on by event scripts with `Chr.setPointLight*` and
  `Light.setGlobalPointLight*`; no scene that does so was found). The FBA bit of parts was seen at work in ev2020 (Ziggy's mark), not with drop shadows.
- HDR has never been seen on an HDR screen, only read back and tone-mapped (`debug.hdr_test`). To judge there: paper white against the desktop, whether lamps and spells glare, dark rooms against SDR, and that the Display rows come up when Windows or KDE switch HDR on. Not built or run on Windows; Wayland on NVIDIA not tried.
- HDR highlights: the game's own 2D over a lamp can be lifted with it; fog or a bright wall could be taken for a light. `resolution = exact` has none.
- The margin covers the targets beside the colour, not the colour: what bleeds in from past the edge (a glow, the lamp at the upper edge above) still stops there.
- Then: one check of all rooms, scenes and fights with the engine alone, `XSG_CLASSIC` off by default, and the classic renderer's files taken out
  (ENGINE.md, "Before the classic renderer's files go"). `XSG_CLASSIC` off was built and run on Linux only, not on Windows or macOS.
- Other cards (ENGINE.md, Other graphics cards): NVIDIA, AMD's Raphael graphics (RADV) and lavapipe on Linux, Intel on Windows (t3box1). Not a Steam
  Deck, macOS (MoltenVK, KosmicKrisp), AMD or NVIDIA under Windows; the card check's fallback to the PS2 chip was seen only through `debug.card_basic`,
  not on a card that lacks a format.
- With descriptor sets (the way Intel takes; tried on the RTX 5090) the validation layers' synchronization checks report one read-after-write hazard
  in the field, 40 times (the limit): a fragment shader samples an image an earlier draw wrote as a colour target, no barrier between, GENERAL layout.
  With descriptor heaps (NVIDIA's and RADV's way) they report nothing, perhaps as they cannot follow a read through a heap. Not looked into: which
  draw it is, and whether a picture shows it.
- lavapipe: the PS2 chip (`engine = ps2`) ends xsg-gpu with a crash in one of paraLLEl-GS's compute shaders in the opening, around vblank 1200. The white
  corners in the tutorial fight are Mesa's clipper (ENGINE.md, Other graphics cards); its patch was not built or offered to Mesa.
- A lost graphics card (STAGE9_GPU.md): only pretended (`debug.gpu_lost`), never a real driver reset; Linux only, Windows not run; with the new engine only,
  not the classic renderer (its caches in `gs_bridge` are not sent again) or the PS2 chip (what the GS drew itself is gone until drawn again).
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
  (linepay_check), the last prize of a kind taken. The nine reels, the data viewer and all of Xenocard still show the PS2's 4:3 screens.

## macOS (MACOS.md)

- The renderer on the Mac in a real window: full screen, Retina, a ProMotion display, the pointer in the menus, input through SDL, sound.
- The game on the Mac (X32.md, "On the Mac"): seen in the field, played as the packaged app from New Game to cf0240 with
  five fights won, pause, quicksave, quit and Continue, a later room with the third-person camera and pictures between
  the game's steps, the opening film, saves both ways with Linux, the speed, the menus, the sound's level, VU1 in a
  battle effect and a cutscene close-up, the menu's restart. A fight's course varies from run to run on Linux as on the
  Mac (shown with the same presses on Linux), so no fight is repeated frame for frame. Not yet: the sound heard.
- The `.app` (PACKAGING.md): seen headless, from a new owner's first start (setup screen, wrong and missing disc) to the
  title; not yet opened from the Finder in a window, so Gatekeeper's dialogs are written from Apple's documented
  behaviour, not seen.
- KosmicKrisp on a Mac where it cannot run: that MoltenVK takes over is believed, not seen.
- A development build finds no texture network (`sr/...f16`) outside an AppImage or a package, on Linux too: `eg_surface.cpp` looks only beside the executable.

## Windows (WINDOWS.md)

What only Windows can show. The cross build of 2026-12-25 (`XSG_CLASSIC` on and off) compiles, links and packs, but
`t3box1` was in use at each look that day, so nothing merged since 2026-12-24 has run on Windows:

- The new engine as the default renderer, and the build without the classic one (`XSG_CLASSIC` off): a boot, a room,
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
- Not checked in the 64-bit build: achievements with a real login, an A.G.W.S. fight of the story (only the minigame's), Xenocard
  against the computer (its command cards now return what the PS2 left in v0, `card_enemy.c`; not seen played). The story route
  (`route.py`) played 21 legs on it, the simulator to D4's crane, without a fault in the log and with the memory flat (the game 70 to
  95 MB, the renderer 335 to 590 MB); it stopped at `vaporizer` on the route's own climb down the crane's ladder (`nav.py`).
- Functions that end without a value their callers read (`gcc -flto -Wlto-type-mismatch -Wreturn-type` over the 32-bit build, X32.md):
  five fixed, the rest checked unused. Not seen played: an A.G.W.S. hit while dashing (`_DamageExecCmd`), a fight with all object
  tasks taken (`objDmgNumCreate`).
- Test runs write only into their run folder (`wingame.py`: XDG folders and HOME of their own, pictures there too); its Windows
  counterpart (APPDATA, LOCALAPPDATA) not run.
- The two builds part on floats (X32.md, Status): to compare them, the 32-bit build would need SSE floats, which it gave up for
  misaligned Vector4s. A fight compares only from a seed set at the room's start; a test run that starts in lockstep from
  the first vblank would not need that.
- The sampling profiler (`[debug] sample`, `prof.c`) finds no stack: the x32 world's `backtrace()` returns nothing.
  The crash report's eip, esp and stack scan are zero for the same reason; its native stack below them is complete.
- Windows x64 (`xsg64.exe`, X32.md, On Windows): built by `.work/linux/winbuild.sh` and packed beside `xsg.exe`,
  has never run. Its folders are `xsg.exe`'s now. First run on t3box1 (`.work/tools/builds/t3box1-steps.md`): the
  self-test, a field room, a fight, a save loaded by the other build, frame times of both. Not done after that:
  merging more than two placeholders at once is done two at a time, which is what Microsoft documents, untried with
  more.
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
- The native menus' keys and buttons are fixed (Enter, Esc, Q / E, Z / C, R, F, Tab; the pad's shoulders and faces): rebinding does not move them.

## The first hour, as a new player sees it (2026-12-25)

Played from the AppImage with an empty profile (setup screen in a real window), then headless at 1920x1080: New Game, the opening,
the simulator's tutorial fight, the ruins' fights, every menu tab, the first save, the hangar's shop, a mail, the pause menu, Continue,
keyboard and pad hints. The setup screen's messages, New Game's two texts and both READMEs were reworded; what stays:
- Nothing in the field says how to open the menu (F, or Y / Triangle) or pause (Esc); the game's own tutorial does not either.
- The pause menu opens with Resume focused but Display's settings beside it, which reads as Resume's page.
- New Game: two settings in two large, mostly empty panels.
- The setup card's body text and the fight's event-slot label ("Points x2", "Critical up") are about 15 to 18 px at 1080p.
- Not checked: the Windows README on Windows, a real pad, the mouse on these screens, Continue's "Load at room entrance".

## Bugs
- Third-person camera, a player trying to break it (`.work/tools/feel/brk.py`, 27 rooms the story spends most time in, 2026-12-25): no wall
  in the lens, no lost sight, no sudden turn. Jolts left: turning at full speed while she stands, the edge of a pillar coming in moves the
  camera 0.2 to 0.4 m in one frame (0.6 m in a room's first frames, cf1850, cf0621); looking steeply down from above, walking under a lintel
  or a beam brings it 0.6 to 1.1 m nearer at once (cf0239, cf0249, cf3010, cf1040), and over a doorway open behind her it follows the ground's
  edge (cf0561, 1.1 m). Black seen: cf1800 looking down beside the walkway (the pit below), cf0541 down past a railing, cf1040, cf3010.
  Not done: ladders, lifts, a cutscene starting mid-turn, the way back from a fight (the tool keeps fights off).
- Third-person camera: Kukai's streets (cf2030, cf2160, cf2210) have no sky in the game's data, so the free camera sees black
  above them. A night sky would be new content (an option), not a repair.
- Widescreen, classic renderer: scenery ends at the side in ev2401 and ev2090; the new engine frames those shots narrower (`CAMERA.md`).
  The Gnosis is as made; ev2500 and ev2520 are alike in both renderers, the new engine has more wall beside 4:3 (`spec/WIDEEV.md`).
- Widescreen, classic renderer: the red alarm of ev2042 ends at 16:9 (the new engine stretches it).
- New engine, longest pictures (`ENGINE.md`, Measured, 2026-12-25): what is left is the game's own work in one step. A room change (the game setting the
  room up on its thread: scripts, models, motions; reading and unpacking are under 1 % of it, and moving them to another thread would change what the scripts
  see when, so they stay), the start of a fight (the encounter's effect, drawn by the game: `grPutFT4`, `encEffObj`; 12 and 16 ms late in two steps at
  3440 x 1440, the card under 0.7 ms a picture), loading a large effect. The camp menu's first snapshot with 544 items is 4 to 6 ms, most of it the game's own
  checks per item (who may equip it). Entering cf1210 the picture waited 2.5 and 7.5 ms for the 256 x 256 star sky (20 to 23 ms to make on its thread,
  with a second game running).
- xsg-gpu's memory (`ENGINE.md`, textures ahead): 412 to 432 MB through the eight rooms (110 s), 417 to 480 over 330 s.
  What still grows (about 10 MB a minute uncapped, less each round) is the card driver's memory behind Granite's command pools on the four threads of
  "Textures ahead": every texture uploaded takes a command buffer of its thread, and a pool keeps as many as its thread ever used in one frame, with their
  memory (`.work/tools/smooth/eg_livetrace_tmp.cpp.txt` found it). Several uploads to one command buffer, or Granite giving pools back, would bound it lower.
  `malloc_trim` after a while gave back 10 MB for 0.2 to 0.9 ms: not done.
- Test fights `battle_boss` and `battle_fx` (fightshots) with `game.auto_battle = 1`: the game ends with signal 11 in `auto_fight.c` (a null read at 0x10
  under `calcUPGet`); they run with it off (2026-12-25).
- New engine, ev1310 from the Theater, headless at 1920 x 1080 with seven other runs: 15 s in, parts of the room are still black, more or fewer from run to run.
- New engine, widescreen: the scene's last column beside 4:3 is not drawn where the room has nothing there: it keeps
  older pixels (grey 17 to 27 in cf0840) and ev2042's alarm, drawn over it each picture, adds up to full red (255) there: a thin red line
  at the right edge, rows 0 to 475 at 1920 x 1080 (x 1919), at the room's right edge at 3440 x 1440 (x 3001). It is in the wider scene: not
  in the 4:3 frame, and the last scaling only spreads it (one scene pixel over 1.2 to 1.6 of the window's with `resolution = exact`).
  Not the films' column (those pictures are drawn narrow now). Save: `.work/route/momo.xsgsave`; pictures
  `.work/shots/log/edge_1920.png`, `edge_3440.png` (`.work/tools/log/edge.py` reads the columns). The same room at 21:9 is drawn about
  16:9 wide between black bars (x 437 to 3001 of 3440), and so are cf0851 and cf0860 (`.work/shots/log/wide/`), the minimap in the
  right bar; not looked into whether that is meant.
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


## The story, played (`tools/agent/route.py`)

`python3 port/tools/agent/route.py --from simulator` plays it leg by leg on Linux, headless, new engine, modern interface; every leg is under
120 s and leaves its save in `.work/route/`. Played and checked (scene, flags, the Log's goal, no crash, no black picture, no errors in the log)
from the New Game screen through the simulator, Mission 2 and 3 on the Woglinde, the Elsa's rescue ("Rescue, Elsa", the story's own save
screens at both parts' ends) and the Pleroma from MOMO's cell (ev2042, point 107) through the Monitoring Room (ev2043) and down its
ladder (ev2050, point 109, leg `ladder_down`, cf0860).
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
Next: cf0860 (ev2060) and cf0820 (ev2070), then the Elsa from point 115.

## Never tested

- Hours 6 to 40 had nine short sessions (`spec/PLAY8.md` 0b), not a play from end to end.
- ev3000 in widescreen (it does not start from the test jump); the late cutscenes only at a picture every 2 s. The new engine's framing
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
  result screen, with a save there; cf0740, cf2170 and cf3130 needed one-hit (the auto battle loses them). Tiamat's
  result screen comes before its scene. The defeat screen's Try again, Load game and Quit to title leave no fight, HUD
  or battle music behind; an Escape Pack ends a fight, its results say "Escaped". A fight touched from the enemy's back
  or with it at hers starts as one face to face: the battle reads no side (`encounter_side` is written in set_motion.c
  only). Not yet: cf2790 (the boss does not come after the two breakables the script waits for are shot and the lift is
  ridden); in cf3130 the map refuses a save right after the fight; Change equipment first.

## Features

- RetroAchievements (`ACHIEVEMENTS.md`, built, off by default, tested against a stand-in only): the pauses for the randomizer and New Game+
  not run (cheats and difficulty were), nor the "(paused: ...)" line seen; the owner's first login and its work list
  (`achievements_addresses.txt`); pointers in what the set reads; the comparison with PCSX2; the Windows build (compiles, not run on Windows yet); the client's
  name and its registration with RAdmin.
- Mods (MODS.md): new models (a glTF to `.lex` converter); Chinese, Japanese and Korean fonts. The names from
  `names.po` reach only the modern interface's pages and the battle display, not the PS2's own screens and windows;
  the meaning of most of the tables' byte columns (`x0B`) is not known.
- Difficulty, cheats, auto battle (MENU.md "Difficulty, cheats, auto battle"): the auto battle does not guard, does not
  board or leave an A.G.W.S. by itself, and heals with no item but the Med Kit and Med Kit S. Its Boost has been seen
  only in the test rooms' short fights. Not seen: `no_encounters` on a map with enemies (cf0381 is no use, a barrier is in the way).
- The Log: Hammer's trades and flag 8108 are not in the room scripts (`spec/log.md`); the new errands (Tom's doll, the Professor's junk, robot parts) seen in the Log on a save with their flags set by hand, not played.
- Minimap: where a room has no area door of its own the exits are still guessed from the scripts' triggers at dead ends; people with something new to say are left out (their talk counters live in the script objects and are reset on every entry, so nothing says which talk is new); not tried on Windows.
- Area map: a shut door gives only three reasons: the story (known only after the party stood in that room, and only for the three exits whose scripts test a story flag), its Segment Address, or "shut when last seen"; no exit tests a key item, so no door says it needs a key; a Segment Address is still marked on the room that holds its prize as well; most rooms have no name of their own (only the save rooms are named in `savemap.bin`); a few rooms of the places other than the Elsa still touch their neighbours by a corridor's length where both rooms model the same corridor; the camp menu's Map page with the longer legend not looked at; not tried on Windows.
- New Game+ (`spec/newgameplus.md`): `tools/agent/route.py` starts a plain new game through the new screen; a New Game+ through it was not played; the fights of its section 7 were read, not played with a strong party; only the enemy
  database is kept of the progress records; a whole New Game+ to the end and the PS2's own clear data from a card in
  another round have not been played; not tried on Windows.
- Enemy book (`spec/book.md`, Progress, view Enemies): the turning model is a sheet the new renderer takes in a fight (not
  the live model): none with the classic renderer or the classic battle display, no idle motion, an enemy's effect parts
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
