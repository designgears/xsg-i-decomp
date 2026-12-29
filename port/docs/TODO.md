# What is left to do

As of 2026-12-26. Take a line out when it is done.

## What matters most

The open things in order of how many players meet them and how bad they are (2026-12-26: the docs, notes, tools, commits and
reports of the agents since 2026-12-22 read together, what was settled since taken out). The sections after it hold the details.

1. New engine, ev1310 from the Theater: parts of the room black 15 s in, two runs of many. The likely cause, a texture the
   card had no room for, is fixed; not proven to be this one (Bugs).
2. The window on Windows and the Mac: alt-tab, a second monitor, sleep, a title bar held, a second start were tried on Linux only.
3. Real gamepads: rumble, paddles, the touchpad, two pads, a pad in the background were only run through SDL's virtual pad
   (Accessibility and controls).
4. Windows and the Mac: most of the new engine never run on Windows or under MoltenVK or KosmicKrisp; other cards than the three
   (The new graphics engine). On the Mac, Cmd+Q quits without asking, the app menu reads "Quit xsg-gpu", and F11 does nothing after
   the system's own full screen (an audit's finding, not checked again).
5. Menus in other languages and mods with 3D models are being worked on; settings and saves of older releases were carried
   over from the v0.1.48 Linux release only (Never tested).
6. HDR never seen on an HDR screen (The new graphics engine).
7. The test player only: weaker than the play plan before cf2420's first fight, Tiamat and the street's two Gigas, helped with
   `one_hit` there (The story, played).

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
  on one NVIDIA card, never on AMD, Intel or Windows. Recorded again on 2026-12-25 (`rec7.sh`, eleven runs): nothing new; checked in the field room
  on the RTX 5090 and the Raphael (60 made ahead, none left out); in the agent's fast runs a draw can still meet an entry before the thread has made it
  (the last ones, `eg.parts_solid` in ev1010), which at real speed it would not. Recorded again on 2026-12-26 with glow, bounce light, fine edges,
  soft effects and the enhanced sky on (`.work/tools/steady/rec.sh`: the opening, field, fight, menu): eight were missing (the bounce light's, the glow's and the fine edges'),
  now in the list; a first start with those on (RTX 5090) meets none after the list is made in the field,
  a fight or the opening (`.work/shots/steady/stalls`), before it 12 to 15 in a room entered at once (the logos cover it at a real start). Photo mode (opened, moved, exposure, panel, a photo) and the large map
  (cf2560) recorded on 2026-12-26 (`rec2.sh`): four new, now in the list; a first start then meets none in either. Not recorded: HDR's passes (no HDR swapchain headless), the
  third-person camera and `frame_rate` other than 60 (no programs of their own; their states not recorded); the CRT filter draws into the swapchain,
  which the list cannot make up.
- A room's first pictures on the card (Raphael, 1280 x 800, 2026-12-25): the first two after a load take 6.5 ms against 5.1 to 5.5 later, the
  scene's end 0.5 to 0.7 of it; no card-side gap found. At the start of ev1140 (68 ms on Raphael, w1-scene's sampling in
  `.work/tools/scene/lean2/res`) the presenting thread waits on Granite's device lock, dropping its last picture (`destroy_image`), while the
  main thread holds that lock waiting for the card: not looked into. Not measured on the M1.
- Presets (ENGINE.md "Presets"): in motion only a walk, a turn and a slope in the square, a fight and a close-up looked at; the contact patch
  also up cf1850's ramp and cf2210's stairs and under a flying Wyrm in a fight (not a jump of the leader's);
  the first-start choice never run on Intel, on a card of its own under 4 GB, or on Windows.
- In the distance (ENGINE.md "Textures"): only the square and Kukai's street measured; hair edges and thin lines crawl in every preset at
  `resolution = 100` (only `resolution` over 100 smooths them; nothing else was tried).
- Feet on slopes and stairs: tried and dropped (2026-12-26); doing it well needs the step itself changed (where each foot lands, stride,
  timing). The trial and why: `.work/patches/tried/feet_trial.patch`, `.work/shots/feet/sheets`.
- Looked at as a player against `ps2` (2026-12-25, 1920x1080, defaults; pairs in `.work/shots/picture2/pairs`): rooms cf1040 1220 1430 1510 1720
  1822 2090 2230 2520 2730 2830 3150, scenes ev2300 2370 2420 2470 2540 and ev2021 2640 in parts. A light's texture thrown on a room (set 3, group 5)
  read no model-to-world matrix and fell outside its texture, so ev2420's shadow on the wall (from about 1000 vblanks in) was missing; fixed,
  and made as soft as the game's (ENGINE.md, the GS's texels). Then (2026-12-26, same way): ev2310 2390 2430 2500 2520 2630, after point 330
  rooms cf2420 2460 2500 2540 2720 2760 2800 2860 3020 3060 3100 3170 and scenes ev3200 3220 3240 3260 3281 3300 3320 3370 3400 3420 3460 3480
  3510 (`p3_unseen_*.jpg`, `p4_*.jpg`): all as the game's. Then the rest (2026-12-26): the other 38 rooms from cf2410 to cf3160
  (`p4_rooms_*.jpg`; cf3121 not reached, arriving there goes on to cf3080), the theater's scenes ev3020 to ev3190 (`p4_mid_*.jpg`) and ev3520
  to the credits at their start, middle and end (`p4_ev_*.jpg`): all as the game's; only animation moments differ. cf2420's yellow slab by
  robot 5 is drawn so by `ps2` too (`p4_robot5.jpg`). Not seen: the film shots inside ev3581 and ev3583.
- Fights against `ps2` as a set (2026-12-26, `.work/tools/picture2/bossfx.py` and `techfx.py`, sheets `.work/shots/picture2/p4_boss_*`,
  `p4_dense_*`, `p4_techs_*`): the test fights cf9003 9004 9005 9011 9012 9015 9021 to 9025, a picture every 6 vblanks, each new picture
  against the nearest `ps2` one; each member's first and last Tech with the same dice on both, and chaos's and Jr.'s A.G.W.S. weapons. No
  effect missing or drawn otherwise; where pictures differ, the fight took another turn (the two renderers start a fight a few vblanks apart).
  Sophie Peithos in the story's fight (from `.work/ending`'s pm_3170, `sophiefx.py`): the dark world with the pale party and the black ball
  with hard corners is drawn so by `ps2` too (`p4_sophie_sphere_pair.jpg`). Not seen: cf9014's fight (it did not start), KOS-MOS's A.G.W.S.
- What a strong card gets on a first start (`ultra`: 200 %, shadows 60, occlusion 50, enhanced skies and textures, the display's frame rate),
  where there is no `ps2` picture to hold it against (2026-12-26, `.work/tools/picture5/`, sheets `.work/shots/picture5/p5_*`): 45 rooms over
  the whole game each with everything on and with shadows, occlusion and the enhanced sky off in turn (`look5.py`; where a picture changed,
  three rounds of it, `ROUNDS=3`), 12 scenes with close faces at Ultra, the fights cf9003 9005 9012 9015 9021 9022 9024 9025 at Ultra against
  picture4's at the defaults, and the third-person camera in cf0060 0230 0560 0621 1210 1430 1720 2030 2420 3120 turned four ways and walked
  into walls (`cam5.py`). No shadow floats, stripes or is cut off, no halo round people or over fog, glow or text, effects as bright as
  without the additions, faces lit. What looked dimmed (cf0560's hologram, cf2860's wall, cf2410's trees) changes from round to round with
  each addition on or off: the game's own animation. Fixed: the sides pass (occlusion), the shadows' and the book's drew a part that reads a
  buffer the picture had not made yet, and xsg-gpu fell over (ev2021 where it goes to the U-TIC hall, ev3300 twice; `Issue` leaves such a
  draw out). Camera: pushed in to 0.8 to 1 m in corners of cf0560, cf0621, cf1720 and cf3120, her head large but no wall in the lens;
  cf3120's room has no ceiling and looking up over its walls shows black (`c2/cf3120.jpg`), the only one of the ten; not worth keeping the
  camera further off for. Not seen: Windows, other cards, rooms looked at from more than one spot.
- Settings changed while the game runs, at Ultra (2026-12-26, `.work/tools/picture6/`, sheets `.work/shots/picture6/p6_*`): in cf0060
  (`live6.py`) and in ev2021 (`scene6.sh`), render scale 50 -> 200, shadows and occlusion off and on, the window 1280x800 -> 3440x1440, the
  engine new -> ps2 -> new. No crash, nothing stale. Fixed: switched to `ps2`, the picture was black until the game heard of it (settings.ini
  is saved 600 ms after a change; ENGINE.md, first lines), and what the game sent meanwhile was dropped, so meshes and textures could be
  missing after switching back. `Issue` now takes every texture it reads through one test (a buffer not yet made or dropped by a new
  size, an image without its picture). Crash-only pass at Ultra over the Theater's 169 scenes not run at Ultra before, fast-forwarded (`crash6.sh`,
  `.work/shots/picture6/crash/done.txt`): all to their ends, xsg-gpu never fell over, no error line.
  Not seen: Windows, other cards. The Vulkan validation layer on cachy (2026-12-26, ENGINE.md Other graphics cards): nothing in ev1310, the field, a fight.
- Where a field room's set ends beside 4:3 (2026-12-26, `.work/tools/edges/`, `.work/shots/edges/`): black there and the set's cut edge
  fading into it (CAMERA.md). Before/after of the worst dozen and cf0060 `after2/before_after.jpg`; walks at 3440x1440, High, through cf0060
  and cf0100 (`walk/*.mp4`, `walk/*_strip.jpg`): the black and the fade stay on the set's edges, no shimmer. On the processor's own chip at
  Standard, 1920x1080 (`cost/`, `cost.sh`): nothing in a room outside the table of 63 (`SetEnds`, eg_next.cpp; cf0840), about 0.45 ms a
  picture in cf0100 and cf2410 with the side targets drawn only for it (depth and class, beside 4:3), 1.1 and 1.55 with all of them; the same
  picture to the bit (`cost/*_off_full_lean.jpg`). Soft effects under the lean pass (depth and class over the whole width): ev2021's torches
  at Standard, the same moments drawn full and lean (`engine_lean`), the same to the pixel where the soft effects change 750 to 830 pixels
  (`pair/soft_lean.jpg`). The table is from where she comes in; five larger rooms outside it walked at 21:9, 12 places each (`walkscan.py`,
  `further/sheet.jpg`): cf2210, cf0230 (on into cf0240), cf2560, cf2070, cf1710 (she stays on the lift) need nothing, cf2070's 0.4 % at one
  place is sky in a gap behind a crate. Third person in cf0060 and cf0110, 40 views each from five places (`third.py`, `third/a/*_sheet.jpg`):
  no sky through gaps of the set; cf0110 is the bridge, its stars are the window's, and cf0060's stars are only those seen through its
  windows into the cabins, whose own windows have them (SKY.md). Nothing to cure there; no table of closed rooms. A cutscene with its own
  framing, ev2401 (588) to ev2402 to cf0510 (`cut/ev2401/sheet.jpg`, `cutscene.py`): events are scenes of their own (`ev…`), the black is
  laid in none of them, so the two do not meet. Not seen: Windows, other cards.
- The motion target works (seen 2026-12-25 with `debug.engine_sides` and `engine_shot`: `shown-motion_*.raw`), but nothing reads it yet.
- Written but never seen working: the programs for point lights (sets 4 and 5, switched on by event scripts with `Chr.setPointLight*` and
  `Light.setGlobalPointLight*`; no scene that does so was found). The FBA bit of parts was seen at work in ev2020 (Ziggy's mark), not with drop shadows.
- HDR has never been seen on an HDR screen, only read back and tone-mapped (`debug.hdr_test`). To judge there: paper white against the desktop, whether lamps and spells glare, dark rooms against SDR, and that the Display rows come up when Windows or KDE switch HDR on. Not built or run on Windows; Wayland on NVIDIA not tried.
- HDR highlights: the game's own 2D over a lamp can be lifted with it; fog or a bright wall could be taken for a light. `resolution = exact` has none.
- Glow, bounce light and Fine edge smoothing (2026-12-25, ENGINE.md "Light", "Textures"): seen in cf2560, cf1210, ev1020 and a fight in cf9021, on Linux on the RTX 5090 only;
  not built or run on Windows or macOS (KosmicKrisp), costs not measured on a small card or the Steam Deck. No preset sets glow or
  bounce: both change the game's look. Glow from the margin's colour, as below, is missing at the picture's edge. No TAA (ENGINE.md).
- The margin covers the targets beside the colour, not the colour: what bleeds in from past the edge (a glow, the lamp at the upper edge above) still stops there.
- The classic renderer is gone (ENGINE.md, "What the classic renderer left behind"): built and run without it on Linux, built for Windows, not run
  there or on macOS; what the game filled only for it went too (`clean`), so `*.gpu` recordings older than that mark only set 0's strips as batches:
  the Mac's (MACOS.md) are to be made again; none are kept in `.work`.
- Other cards (ENGINE.md, Other graphics cards): NVIDIA, AMD's Raphael graphics (RADV) and lavapipe on Linux, Intel on Windows (t3box1). Not a Steam
  Deck, macOS (MoltenVK, KosmicKrisp), AMD or NVIDIA under Windows; the card check's fallback to the PS2 chip was seen only through `debug.card_basic`,
  not on a card that lacks a format.
- A full card (ENGINE.md, A full card; tried only by capping what we take, `debug.card_mb` 1024 and 600, on the RTX 5090): no crash, it lets go,
  turns down and says so. Not covered: the HDR canvas (`eg_hdr.cpp Canvas`) and the menu renderer, a real 2 to 4 GB card or the Steam Deck, Windows.
  Granite logs about eight lines for each allocation that fails while it turns down. At the start the card holds 412 MB when `auto` picks 2.0 against
  188 to 236 at a small scale (eleven window-sized targets against three): why is not known.
- lavapipe: the PS2 chip (`engine = ps2`) ends xsg-gpu with a crash in one of paraLLEl-GS's compute shaders in the opening, around vblank 1200. The white
  corners in the tutorial fight are Mesa's clipper (ENGINE.md, Other graphics cards); its patch was not built or offered to Mesa.
- A lost graphics card (STAGE9_GPU.md): only pretended (`debug.gpu_lost`), never a real driver reset; Linux only, Windows not run; the PS2 chip goes on
  after one in a room (seen once), with what the GS drew itself gone until drawn again.
- The window (2026-12-26, a hidden KWin, `.work/tools/window/`): minimising, alt-tab, F11, Alt+Enter, the window manager's own full screen,
  scales 1.25 to 2, a second output unplugged and back, a missing monitor at start, the compositor killed, SIGTERM, a full disk and a second start
  were seen on Linux (Wayland and Xwayland). Not tried: another refresh rate (the virtual outputs have only 60 Hz), the PC's real sleep (only both
  processes stopped and resumed), and anything on Windows or the Mac; there F11 after the Mac's green button and Cmd+Q want a look.
- A renderer ended from outside three times in a minute is taken for the new engine crashing: the PS2 chip draws, and the menu says the
  engine crashed (STAGE9_GPU.md). A Windows process frozen by a tool (Process Explorer's Suspend) when the window closes stays frozen.
- 32:9 (5120 x 1440, 2026-12-26, `.work/shots/wide2/`, `.work/tools/wide2/ultra.py`): the scene goes to 24:9 (`widescreen = auto`), black
  beside it; the title, main menu, ten rooms (cf0010 to cf3060), two test fights and ev3020 looked at once each, no scenery ending or popping
  in at 24:9's sides. Also once each: the three minigames, a save point's files, a shop and a film (4:3 in the middle), right after the
  A.G.W.S. title's machine was moved to the scene's side (`ui.scene`). The scene at the full 32:9 (a trial build, `auto`'s limit raised;
  `.work/shots/wide2/f_rooms/`, `f_fight/`): cf0010, cf0610, cf1450, cf2070, cf3060 and the boss test fight hold, nothing ends or pops in;
  cf1450's dark surroundings, already beside it at 24:9, take more of it, and the sides are stretched more by the perspective.
  Against it: the cutscenes were staged for 4:3 and some are already held back by walls and waiting actors at 21:9 (WIDEEV.md), and none
  were tried wider than 24:9. The limit stays.
  The drill once more on 2026-12-26 (`.work/tools/sound2/drill32.py`): the run at 24:9 in the middle, its hints centred, nothing wrong.

## The minigames (MINIGAMES.md)

Played to an end each on 2026-12-25 with the new engine and the modern UI, keyboard, pad and mouse: the A.G.W.S. Battle (won, lost, back to
its title; also at 3440 x 1440 with `hud_inset = 60`), Xenocard (won, a card pack given, left), the casino (coins bought, a prize taken, slot,
poker, nine reels, left), the drill (run, stopped, left; all five boxes drilled, the Drill Passport given). Fixed since: the
A.G.W.S. machines' blotchy shadows (new engine), the arms under the weapons' panel, Xenocard's menu back (to Exit, then out).
Looked through again on 2026-12-25 for a PS2 screen, a dead click or a PS2 key name left in the drill and the A.G.W.S. Battle: none
(the drill's run, stop and Yes/No at 1920 x 1080, the A.G.W.S. title, choice, arms, fight and pause).
Left over:

- The modern look of the casino and Xenocard: poker has its own screen (MINIGAMES.md, The casino's poker; a round played by keys at 1440 x 1080, 1920 x
  1080 and 3440 x 1440, one by clicks alone and one by pad, with a lost double-up and the coins running out, at 1920 x 1080; the
  hidden royal flush, of the first suit only as `PoChk9` has it, by a debug poke of the hand, paid out). The menu, both exchanges,
  the slot machine, the nine reels and the data viewer have theirs too (MINIGAMES.md, The casino's menu, exchanges and slot
  machine; by clicks at 1920 x 1080 and 3440 x 1440, by pad at 1440 x 1080 with the largest text size, won spins by a debug poke of
  the reels; 2026-12-25: the Double Score, Nine Reel and Time Bonus banners, the nine reels entered from a won Super 7 with its pay,
  stopped by pad and by clicks and left by Gets down, at 1920 x 1080 and 3440 x 1440, the data viewer at 1440 x 1080 and 1920 x
  1080 with an illustration viewed, a one-time prize taken off the list, a spin won with every coin bet, which `linepay_check`
  takes the line's mark and bet from while the pay still comes). Time Bonus (slot event 4) is set by nothing in `mini_g.c`, so it
  was shown by a poke only.
- Xenocard's table and deck building have their own screens (MINIGAMES.md, Xenocard's screens; an exhibition match
  and the deck editor at 1920 x 1080, the editor at 1440 x 1080 with the largest text size, the table at 3440 x 1440;
  the START menu, a won and a lost match's end, a 2P match's end, loading and saving a deck at 1920 x 1080). So have the
  card viewer, card packs (opened by clicks, also at 1440 x 1080), the help (also at 3440 x 1440), the tutorial and the
  choice of the match (an exhibition at 1920 x 1080, the tournament at 1440 x 1080 and 3440 x 1440). Whole exhibitions
  from the menu to the prize by clicks alone and by keys (the opponent's deck poked empty to win).
  Packs are not bought in the card game; they come as prizes and from the story's shops. The main menu too (by keys
  and clicks at 1920 x 1080, 3440 x 1440); the help opened inside a match (3440 x 1440); a 2P match past 1P's exchange
  into 2P's turn, answered by the second gamepad (1920 x 1080). Still the PS2's frames between screens (the fades and
  loads, a few frames each). Not seen: a hand strip of the opponent's cards, a card's HP after real damage (a poked
  one only). A 2P Battle played to its end on 2026-12-25 (decks of both picked, the second player's deck poked short, 1P on
  the keyboard and 2P on the second pad, "Player 1 wins", Continue, back to the menu and into a new 2P match, 1920 x 1080);
  not seen with two real pads in hand.

## macOS (MACOS.md)

- The renderer on the Mac in a real window, once (PACKAGING.md, "Mac app", step 5): the menu bar's name, Cmd-Q, Cmd-comma, full screen by
  the green button, Control-Command-F, Option-Return and F11, Retina sharpness, a Bluetooth pad, the key hints, how many Dock icons, the
  wheel's direction with natural scrolling; a ProMotion display, the pointer in the menus, sound.
- Pipelines made ahead on the Mac (ENGINE.md, "Pipelines ahead"): the list has what a card without blending set while drawing meets only from fight
  cf9012, jumped to (the M1 and `card_basic`); the opening, rooms, the menu, films, shadows and occlusion (`rec7.sh`'s runs) and `engine = ps2`
  were not recorded on such a card, so they still make their pipelines as they meet them there.
- The release workflow's macOS jobs (`macos-game`, `macos`): `macos-game` ran in a fresh container (`.work/tools/mac-game/ci/arch_job.sh`,
  2026-12-25) and its package went through the `macos` job's link and packaging steps on the Mac mini; neither ran on Actions.
- The game on the Mac (X32.md, "On the Mac"): seen in the field, played as the packaged app from New Game to cf0240 with
  five fights won, pause, quicksave, quit and Continue, a later room with the third-person camera and pictures between
  the game's steps, the opening film, saves both ways with Linux, the speed, the menus, the sound's level, VU1 in a
  battle effect and a cutscene close-up, the menu's restart. A fight's course varies from run to run on Linux as on the
  Mac (shown with the same presses on Linux), so no fight is repeated frame for frame. Not yet: the sound heard.
  As a player gets it (2026-12-25): the `macos-game` package from the container, linked and packed into the `.dmg` on the Mac, the app
  copied out of the opened image and run with a new home: New Game to the simulator (cf0230), quicksave, Quit to desktop, started
  again and Continue, at the same place with the same money, flags and party (`.work/shots/mac-game/mac3/journey`); 29 pieces of two minutes from w1-log's story saves, fights, films, the
  three minigames and later rooms (cf2070 twice, A Small Paradise, where the heap change was made on Windows): no crash, no wrong
  picture in the 16 looked at, the game 67 to 91 MB and the renderer 200 to 570 MB with no steady growth (`.work/tools/mac-game/mac3soak.sh`,
  `.work/shots/mac-game/soak`).
  One game kept up for 35 minutes (2026-12-26, the app, `.work/tools/mac-game/long.py`, `logs/long_mac.tsv`): 38 rounds of under a minute against
  the same process, uncapped (1.84 million vblanks, about 8.5 hours of game time), each a story save loaded in play, a walk, F5, the camp menu,
  two rooms, a fight and F9, a film and F9. No crash. The game 91 to 95 MB (94 from the sixth round on), 5 threads, 11 files; the renderer
  370 MB at first, then 535 to 595 (two rounds at 641 and 646 came back), 12 or 13 threads, 22 files; the engine's kept meshes, sets and images
  rise and fall with the room. Nothing grows without coming back. The `way_off` save (the Woglinde's end) loads into the Elsa's scenes, whose
  rounds ran over three minutes, the round after went on: they are not stuck (`wayoff.py`: read along with CIRCLE, ev1410 to ev1990 take 13
  minutes, ev1410 alone 6.5, and end at the story's save screen; TRIANGLE held through each, 20 seconds).
  On Linux (2026-12-26, cachy, RTX 5090, `.work/tools/steady/long.py`, `logs/long_linux*.tsv`), with shadows, occlusion, glow, bounce light, soft
  effects, fine edges, enhanced textures and sky and `frame_rate` 60 on: two hours of game time (444137 vblanks) in five such rounds, 174 s: the game
  122 to 124 MB, the renderer 536 to 552 MB, threads and files the same each round; and 454017 vblanks of fast jumps (`JUMP=1`: 132 jumps to rooms
  and films, a setting changed after each: render scale, shadows, occlusion, glow, bounce light, frame rate, antialiasing, textures, soft effects;
  `cheat.one_hit`, as a jump into ev1310 lands in its fight): the game 113 to 118 MB, the renderer 431 to 680 (at 200 %) and back to 445. No
  crash or error line in either. Then about 100 s each, uncapped, the same look at 1280 x 720 (2026-12-26, `.work/tools/steady/mini.py`, `theater.py --on`,
  `.work/shots/steady/mini`, `theater`; two at a time): the A.G.W.S. fight (five fights, 84235 vblanks), the casino (in the slot machine, no coins),
  Xenocard (menus, help and tutorial, no match), the drill (walking in the hall, 74316 vblanks), the Theater from ev1010 on (21 scenes to ev1150,
  87524 vblanks). No fault, fallback or memory line; the renderer 393 to 586 MB resident, on the card 535 to 1008 MB. Random presses reach no match or
  game: a real Xenocard match and a poker or slot round with coins were not part of it. Not run: a real-speed run of hours.
- The M1 on a first start's settings (2026-12-26; the Standard look over the defaults, 1920x1080 headless, at real speed,
  `.work/tools/mac-game/firstfps.sh`): a fight fought (battle_win) and the busy square (cf2560, standing) hold 60 vblanks and 30 game
  frames a second throughout; the card takes 5.8 to 8.6 ms a picture in the fight (longest 13.9, automatic resolution at 1.00 of the window) and
  7.6 in the square (longest 8.6, at 0.67), against 16.7. xsg-gpu's "over 20 ms" counts the wall time between vsyncs headless (also on the
  RTX 5090), not the card. Not measured: a real window and its presents, walking in the square, the desktop without its animated wallpaper.
- The `.app` (PACKAGING.md): seen headless, from a new owner's first start (setup screen, wrong and missing disc) to the
  title; not yet opened from the Finder in a window, so Gatekeeper's dialogs are written from Apple's documented
  behaviour, not seen.
- KosmicKrisp on a Mac where it cannot run: that MoltenVK takes over is believed, not seen.
- Speed on Apple's GPUs (MACOS.md, "Speed as a player has it"; ENGINE.md, "Less work for the card"): the parts that cannot need it
  are drawn without `discard` (the field 8.3 to 7.5 ms at 1080p, against 6.9 with none at all). Still with it: textures with an alpha
  test that never fails on their pixels (14 % of the field's triangles; the engine would have to know the texture has no holes), the
  figures whose bones may carry a batch out of view (12 %), batches that reach out of the clip volume (12 %); the side and depth
  shaders (`eg_side.frag`, `eg_depth.frag`) were not looked at. The opening's soft focus (about 5.5 render passes a picture, 10 ms
  on the M1 at 1080p) is not the depth and stencil it stores and loads: leaving them out where no later pass reads them changed
  nothing measurable (MACOS.md, "Speed as a player has it"); where those 10 ms go is open (its colour traffic is about 1.5).
  Parts with FBA still draw their alpha first by itself (`eg_scene.cpp` Add), as prims did before dual-source blending. A Pro or Max
  chip, which would afford High, gets Standard at a first start as the M1 does: not tried.

## Windows (WINDOWS.md)

What only Windows can show. On 2026-12-25 the release job's own zip (release.yml's Windows job run in a local
container, the 64-bit `xsg.exe`) ran on `t3box1` (Windows 11, Intel graphics; the screen locked, so no window was
seen and no frame time counts; `.work/tools/builds/t3box1-steps.md`, the tour). Seen there: a first start (the setup
screen, the disc dropped on it, the title), a room, a fight, a cutscene, a save and its load, the title's Quit (both
processes gone in 0.2 s, `settings.ini` and the pipeline cache written), the pipeline list (`eg_warm.cpp`: 60 made
ahead in 51 to 70 ms on its Intel graphics, none left out for the card; the 28 it counted then as "of shaders changed"
were made all the same, as named entries take the program by name: ENGINE.md, Pipelines ahead), New Game+, the randomizer, the enemy book (a
sheet in the cache's `book` while a fight is won), the music player, photo mode (its picture in `[game]
screenshot_dir`), text size 150, the modern title, Xenocard's new table, mods; settings, saves, mods and the cache
under a folder named `山田 Ünïcödé`; the quicksave and `settings.ini` held open by another process while they are
replaced (150 ms: the game waits and succeeds; 1 s: the save is refused and the old one kept). Not yet:

- Its HDR rows on a Windows HDR screen; the window seen at all (a run with
  the screen unlocked), closing it by its button, frame times on a quiet machine.
- The UTF-8 manifest (`port/packaging/windows/xsg.manifest`) under a real account whose name is outside the system
  code page (the test gave the game such folders, not such an account); that a `settings.ini` with a non-ASCII disc
  path from a build without the manifest only asks for the disc once more.
- Photo mode's and the screenshots' default folder, `Pictures\xsg`, and `Pictures` moved by OneDrive or by hand
  (`gpu/win_files.cpp`): not tried, as the test may not write into the owner's Pictures.
- A cache file held while it is replaced (only the save and `settings.ini` were). Tried for the pipeline cache: after its
  first save it did not grow (the list makes the pipelines ahead), so no later save or Quit replaced it in the test. An
  enemy sheet is written once and never replaced (`eg_book.cpp` skips an enemy that has one): nothing there to hold.
- The 32-bit `xsg32.exe` beyond its title and Quit.
- Achievements (ACHIEVEMENTS.md): the login, the set and an unlock ran against the stand-in, never a real login. The token
  is DPAPI-encrypted in both games now (`xsg.exe` through xsg-gpu), one file for both, a plain one from before taken once
  and rewritten, all seen on t3box1; a file of another Windows user (the login asked for) not tried.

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
- Test runs write only into their run folder (`wingame.py`: XDG folders and HOME of their own, pictures there too); on Windows
  `.work/tools/builds/t3box1/run.ps1` does the same (APPDATA, LOCALAPPDATA, TEMP, `XSG_WIN_SAVES` and `XSG_WIN_DATA` of
  each run's own; run on 2026-12-25).
- The two builds part on floats (X32.md, Status): to compare them, the 32-bit build would need SSE floats, which it gave up for
  misaligned Vector4s. A fight compares only from a seed set at the room's start; a test run that starts in lockstep from
  the first vblank would not need that.
- Windows x64 (the zip's `xsg.exe`, X32.md, On Windows): ran on t3box1's Intel card on 2026-12-25
  (`.work/tools/builds/t3box1-steps.md`); not yet: its frame times against the 32-bit build's and the graphics
  presets on a quiet machine, an NVIDIA or AMD card under Windows. A first start from the release job's own zip:
  seen (the Windows section above).
  Placeholders are merged two at a time, as Microsoft documents; more at once is untried.
- `x32 lower`: InitialExec TLS on ELF.

## Languages (TRANSLATING.md)

- German, French, Italian, Spanish and Brazilian Portuguese are complete (2026-12-25). Their translators' open points:
  the Help page names the sub-menu's "W-Item" and "A.G.W.S." while the fight's menu says "Act twice" and "Board the
  A.G.W.S." (help_text.h, ui/battle.cpp Menu), in English too; "Guard" and "Revive" share one entry between the
  command or item and the Help page's status kinds; in Spanish and Portuguese the Help's status names (Haste, Poison,
  Stop...) differ from older entries that keep the disc's names; French "Report" for "Carried over" may be too terse;
  a native speaker has read none of the five yet.
- Some texts still build a phrase from a word and a pattern: "%s or ally" (other targets than "One enemy"), Xenocard's
  "%s card" and "%s attack" around the disc's letters, the shop's ", %s equipped". Fine in German, maybe not everywhere.
- Game-side texts in fixed IPC fields are cut when a translation is longer (whole letters).
- The stat words follow the disc (`StatWord`, `pm_chars.c`): the disc's "Strength" is how it is told; a mod that
  translates the disc's stat names but not that one leaves the port's stat words English.
- "auto" on the Mac (CoreFoundation, opened at run time) is built only on Linux here: not run on a Mac yet.
- The "already running" box (`once.cpp`) and the stop boxes (`gpu_stop.cpp`) were not seen translated: they need a
  second game or a crash with a window. The Vulkan boxes neither (no machine without Vulkan).
- Seen in the pretend language: the 13 menu pages, the fight display, the first-start page, shops (buy, sell, shop17),
  the casino's hall and exchange, the mail, the pause box, the field's goal card, Xenocard's deck choice. Not yet: the
  slot machine and poker (no coins in the test room), a Xenocard match, the controller setup's steps (needs a pad).

## Accessibility and controls (MENU.md, Accessibility)

- `screen_shake` in cutscenes reaches the scene library's `Shake` and `VIBCamera_on` (what Earthquake, Shock, HDCamera and STCamera call);
  a script that moves its camera to and fro by itself keeps its shake. Seen at 0% in ev1120 only.
- `flashes` only in the new engine; the PS2 graphics chip draws them as they are. Seen softened in a cutscene (ev2450's white-out); no fight's
  attack was found with a full-screen flash, so none was looked at softened in a fight.
- Color-blind-safe marks: seen through simulated red-, green- and blue-weak eyes (`.work/tools/feel/cvd.py`) on the minimap and the radar in
  cf0381, a fight's cards and turns, the A.G.W.S. fight, poker, the casino's prizes (the lock on those too dear), the drill and a Xenocard match
  (2026-12-25). Not seen: the sign on an A.G.W.S. gun that runs low (no run fired one that far), the A.G.W.S.'s low armour's sign. Two enemies
  close together draw rings that overlap.
- Color-blind-safe signs added 2026-12-26 (`small2.patch`) and not seen through simulated eyes: the lock beside a minimap door the script
  holds shut and a locked ladder or lift, the warning sign by the A.G.W.S.'s low fuel, the
  sign and ring on a Xenocard deck of 5 or fewer (the nine-reels timer's sign was seen, at 1280x800).
- `[display] text_size` over 100 in the menus and the fight (2026-12-26): looked at once each at 1280x800 with 150 (the camp menu's pages
  also with 125): the title, New game, Settings, a shop, the fight, the dialogue and its log, the mail, the casino's menu and data viewer,
  the A.G.W.S. Battle, the drill, a Xenocard table; at 1920x1080 and 3440x1440 the camp menu and the fight. Then (`small2.patch`) the fight's
  results, the U.M.N.'s mail, Gnosis (empty), Keywords, Simulator and Plug-ins, a shop's equipment cards and A.G.W.S. repairs, poker and its
  payouts, the slot machine and the nine reels with their help, at 1280x800 with 150. Not seen grown: an Encyclopedia with Gnosis in it.
  The slots' pay table and a shop card's stats stay at the size their narrow column holds.
- The large pointer was made in a real window of a hidden KWin and swapped when the setting changed (its log line), but never seen on a screen:
  spectacle leaves the pointer out of that KWin's pictures.
- Skip by press, the centring button and rumble per motor were run through SDL's own virtual gamepad (`[debug] input_test` kind `pad`), not a
  real pad; rumble's effect on a motor was read from what SDL hands the pad, not felt.
- The native menus follow the bindings (MENU.md, Keys) since 2026-12-25; checked headless with odd bindings (confirm, back, the tabs and the
  extra actions all moved, keys and SDL's virtual pad) at the title's settings, the camp menu's Party, Items and Ether pages, a shop's Buy
  dialog, the battle screen's commands, the field's hints, and the minigames (2026-12-25, `.work/tools/hours/mini_odd.py`): the casino's menu,
  exchange, slot machine and poker, the A.G.W.S. Battle's title, choosing and fight, the drill, Xenocard's main menu (not its table). Not
  with a real pad. Short taps no longer get lost (STAGE10_INPUT.md, Short presses); not yet tried with a real pad and keyboard under a
  stalled picture, nor the A.G.W.S. fight's keys tapped (built the same way, not seen).
- Control profiles, combinations, modes, several bindings per row, the stick settings, the pad that plays and the port's own controls as
  bindings (STAGE10_INPUT.md §3, 2026-12-26): run headless with keys and the test pad (`.work/tools/controls/test*.py`,
  `.work/tools/lead/ctl.py`, `ctl_field.py`): making, copying, renaming, switching and deleting a profile, the question when a key is
  taken, a row back to its default, key and pad combinations in the field and on the page, swapped sticks. Not tried: a real pad (paddles,
  the touchpad, two pads with `device` = last or one chosen, input in the background), Windows and Mac builds. Walking now follows the
  stick exactly instead of in 16 directions (`look_at_player.c`), except where the game holds the stick itself. By the code
  (2026-12-26): ladders take hold by place and floor, not by facing, and are climbed per axis; pushing and doors go by the
  game's own checks. Walked in the game (2026-12-26, STAGE10_INPUT.md "Walking"): a ladder taken at 15 degrees is missed with the
  16 directions and taken with the exact stick; a ramp and doors at angles go the same both ways. Not walked: stairs (cf1850
  has no sloped floor; others not looked for), a ladder's top at a slant.
- Gamepads as the machine sees them (2026-12-26, `.work/tools/pads/`, STAGE10_INPUT.md "Real devices, no real pads"): 17 evdev
  descriptions and SDL's HIDAPI drivers (faked hidraw: DualSense, DualShock 4, Switch Pro, Joy-Con pair, Xbox by Bluetooth, Deck)
  through SDL in a sandbox, each found once with every control, rumble on and off, pulled and found again. In the game the pad
  played with was pulled while walking, in a fight, a film, a rebind, the Load dialog and a two-player Xenocard match: nothing stays
  held, the pause and its message where the game is played, a toast in menus, and play goes on with the keys, the same pad or
  another. Fixed: a rebind waiting for a pad button ends when its pad goes; a renderer that crashed no longer leaves a Sony or
  Xbox pad rumbling (the new one stops it, about half a second after); the pause card names Create on a DualSense; the Controls
  page shows a button the pad has (it showed Touchpad on Xbox, Switch and Deck pads). Under Steam only Steam's virtual pad is
  seen. View held with the D-pad does Current goal, Quick heal, quicksave and fast-forward on every pad (a hint says so once;
  View alone opens the system screen when let go); run on a faked Xbox Series and DualSense. The Deck's four back paddles
  are found (an old probe used the wrong names). Not done: a real pad; the Steam Controller; the Xbox Bluetooth descriptor
  path; a game killed outright still leaves a rumble on until the pad's own end (Sony and Deck: none; no pad's protocol
  lets a short renewed rumble end by itself, STAGE10_INPUT.md "Vibration"); two identical pads kept in their places
  (`g_slots`, code only).
- The game's own "Paused" card: in the field CROSS (B, X key) ends it as well as START since 2026-12-25; a paused cutscene or film still
  goes on only with START (TRIANGLE skips it), to keep a back press from ending a scene's pause by accident.
- A press just after a menu, a shop, the pause or a load is no longer lost (STAGE10_INPUT.md, 2026-12-26); the long stops
  after a load from the Saves page were the game paused by the load's own reset START, which is no longer kept.
- The mouse alone (2026-12-26, headless, `.work/tools/hours/mouse.py`: cf0130, cf0670): talking by a click on a person, a shop (buy with
  + and the wheel, sell, a right click leaves), the camp menu by a middle click, each tab by a click, an item used, an accessory taken
  off and put on, a Tech raised, a mail read, a save made, a right click out: all work. What a new player trips on:
  - Done since (2026-12-26, `hours4`): a click on a save point, a shop, an exit, a box, a door or a terminal walks there and
    uses it, a click on nothing does nothing (MOUSE.md); the hints at a page's foot are buttons with the mouse, the
    dialogue's marks the mouse's own; the Techs page names the way to Upgrades. A Med Kit on full HP did say so already
    ("Shion's HP is full."); items that only buzzed say why now.
  - Done since (2026-12-26, `hours5`): a box opened by a click (cf0740), a person talked to and click mode tried live;
    doors and terminals say "Open" / "Use" by the hand; the tab bars' keys are gone with the mouse; greyed battle rows
    say why. New Game to the first save by the mouse alone (the opening skipped by holding, the tutorial, the
    simulator fight, a save, a load, quit to title): the hand went to the keyboard for the battle tutorial's messages
    (now a click turns them) only; the skip prompt, Auto battle and New Game's controls named keys (now the mouse's).
    Open: fast-forward has a mouse button only in cutscenes (2026-12-26, beside Hold to skip, with Pause); the battle move cards still show key caps beside the clickable rows; doors and terminals still get no outline.
  - Looked at since (2026-12-26, `hours6`): the move cards keep their key caps with the mouse: with the names hidden a card is only its cap,
    and the Tech Attacks list names its combos by the same caps. The "Open" tag reads well at 1280x800 and 3440x1440; at the screen's right
    or bottom edge it goes to the hand's other side (not seen: no door came near an edge, at 21:9 the field is pillarboxed).
- The same stretch (New Game to the first save, a load, quit to title) by the pad alone and by the keyboard alone (2026-12-26, headless,
  SDL's virtual pad, `.work/tools/hours/solo.py`): nothing needed another device; the pad has no fast-forward unless one is bound
  (Settings, Controls; since `hours7` an extra button by default where the pad has one, MENU.md). Devices changed in the middle (pad,
  mouse, keyboard; `solo.py`, `mix_fight.py`) in the field, the camp menu, a fight
  and a talk: every press did one step, none twice, and the prompts followed at once, but a mouse moved after the pad kept the pad's
  prompts in the HUD until a click (fixed: a motion counts, menu.cpp `Event`) and the camp menu's tabs moved 3 px between the pad's
  shoulder and the Q cap (fixed, pcui.cpp `Header`). That the pointer goes at a pad press is in the code (menu.cpp `PadFrame`), not seen:
  the pictures leave the pointer out. In the harness the first test key after a load sometimes reaches the game a frame late; not seen
  with a real keyboard.
- `display.ui = original` (2026-12-26, `.work/tools/hours/classic_card.py`): a save at the test room's save point onto an empty memory card
  ("Save complete!", the folder and its three files written) and its load from the title ("Load complete!", back in cf1210) work. The
  list takes no press while it reads the card, and Up from No. 01 goes to a "No. 99 NOT USABLE" row, whose save fails (drawn by the game's
  own code; not compared with a PS2).

- Found playing an evening through (2026-12-26, `digplay`), and not done:
  - Reading aloud (MENU.md, Accessibility) was heard by nobody yet: on Windows (SAPI) and the Mac the packed game's
    voice spoke into memory (`speech_log = 2`), on Linux a stand-in speech-dispatcher logged it. Not read: the original PS2-style UI, where an
    A.G.W.S.'s marker goes; NVDA is not asked directly.
  - The on-screen keyboard (MENU.md, Accessibility) was run with SDL's test pad only, not a real one; its layout is
    US English, no letters with accents.
  - Scene autosave (spec/save.md §2): Windows and Mac not run.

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
- Played in one line from New Game (2026-12-26, headless, `.work/tools/hours/first.py`, its own saves): the title and New Game by the
  mouse, the tutorial fight and the ruins' three fights by keys (both at level 2, a Med Kit found), Drone SPX, the first save at
  cf0251's save point by the pad, the hangar's fight and Drone GX by the pad, the lab; then a Tech raised with T.Pts by the pad
  (right to Upgrades, A, Upgrade). The walking and the A.G.W.S. turns were the route's, not a player's. Nothing found wrong. The
  first shop is later (cf0390, Mission 3). On the Techs page nothing says that right goes to the Upgrades (A there is Assign).
- The test rooms `save` and `shop` by the mouse only and by SDL's pad only (2026-12-26, headless, an empty home,
  `.work/tools/upgrade/scripts/new_player.py`): a new save by one click and by one press, an accessory bought by clicks (the
  room gives 99 of each item), a Med Kit sold by the pad, both left again; Settings by the middle click's menu > System.
  Nothing found wrong. Not walked to a save point or a shop: the rooms open them.
- Since a START or TRIANGLE pressed in the fade into a room is kept (STAGE10_INPUT.md), one mashed to skip a scene that lands in
  that fade opens the pause or the camp menu, where it used to be dropped; a held TRIANGLE (the skip) does not. Not seen in play.
- The logos and the opening films of a New game, movies on, by keyboard and mouse (2026-12-26, headless on Linux, `.work/tools/mac-game/opening.py`,
  `.work/shots/mac-game/opening`): at the logos START goes to the title, TRIANGLE held and a left click do nothing (`logoclick.py`: with a
  click the pictures are those of the pointer only moved, the title at the same vblank; the black after one is the dark between the two logos). In the prologue movie and the opening movie a held TRIANGLE (F) or the left button
  held on Hold to skip skips to the next movie, then to ev1010, and in ev1010 to the field; START opens the pause card (Resume, Skip cutscene)
  and START again goes on; a click elsewhere only shows Hold to skip, and the film plays on. Not checked: START and a click inside ev1010,
  a real pad, a real window, the Mac.

## The first five minutes, and coming back (2026-12-26)

The setup screen as a new player meets it (`.work/tools/window/scen/s_setup.py`, `s_setup2.py`, `v_first.py`, sparse stand-ins
of the disc, headless and in a hidden KWin): a zip or 7z chosen, a 7z left packed next to the game, a download cut in either
layer, a folder that cannot be written, the disc's drive not connected, the disc moved away and put back. Each now says what
happened and what to do (SETUP.md, What counts as usable). Coming back: a kill of both processes is named on the title
(spec/save.md); settings of an older version keep what they do not know and are migrated (`u_oldcfg.py`). What stays:
- A modified disc (`[game] modified_disc`) with a settings file that cannot be written: Start can bring the screen back again
  and again, since the game learns of the modified disc only through settings.ini. Not seen; it needs both at once.
- A disc on a network share (`\\server\...`, `//server/...`) that is gone is not looked for again by itself.
- Not checked: the Windows message for a game started inside its zip file (on Windows), Restart's removal of the run mark
  on Windows (the game ends that xsg-gpu from outside), two versions side by side (they share settings and saves, and the
  lock on `settings.ini.lock` lets only one run), the Mac's menu bar and Dock by eye (PACKAGING.md, Mac app).

## Bugs
- The art cache (`~/.cache/xsg/art*.rgba`, the menus' and title's pictures, 0.2 to 14 MB each) has no limit (2026-12-25); the
  enhanced textures have one now (`[renderer] texture_cache`) and the book needs none (spec/book.md). Not looked at: whether the art's
  names change with the window's size, so that it grows with every size played at.
- A fight's sound area for an A.G.W.S. (spec/fights.md, The fight's areas): its bank and its three weapons' sounds are loaded into
  0x50000 and were not measured, since the weapons' sound names come from the script (`srs.c sefGetEffectName`).
- Third-person camera, a player trying to break it (`.work/tools/feel/brk.py`, `brk2.py`, 2026-12-25): no wall in the lens, no lost
  sight, no sudden turn. Turning at full speed into a wall or a pillar's edge no longer jolts it (cf1850, cf3010: 0; the doorway in
  cf0239 not run again), nor walking past a post with it high over her (cf1850), nor turned back while tilting up on cf0621's lift
  platform (`lift_ride.py`: 1.08 m before, now it comes in 0.2 m a frame and the turn waits for it). No jolt is left: `brk.py`'s
  0.35 m in cf1850 as the system screen closes is several frames of its easing out between two of its looks, and `lift_ride.py`'s
  0.28 m two game frames of its 0.15 m easing out between two looks (the frame counter went on by two frames there). Back from a fight and after the menu it goes on from where it was; walking against a chest-high crate after a
  fight (cf0239) it no longer drops (0). Black left as depth or night: cf1800 looking down beside the walkway (the pit below), cf0541 down
  past a railing, cf1040 up into a burning night. A lift that she rides in the field with this camera was not found in the game:
  cf0621's platforms stand still in the test room (nothing near them to press), and the story's lifts found from saves (cf0120's up to
  the bridge) are the game's own scripted rides with its own camera.
- Third-person camera, played as a player (`.work/tools/feel/play.py`, 2026-12-25: pad in cf0060, cf0241, cf1490, cf1850, cf2030, cf2210,
  cf3010, cf0510; keys and mouse in cf0241, cf1490, cf1850 and cf2210; enemies on, fights won): about two minutes in each, not longer (the
  run limit). The harness walks into glass (cf0060's people are behind it) and stops at railings and crates, so not every person or door
  was reached. A second round (`round.sh`, 2026-12-25), pad and keys with the mouse in each: cf0120, cf0520, cf0610, cf0830, cf1060,
  cf1210, cf1751, cf2450, cf2560, cf2760, cf3110 (corridors, Durandal's ring, a cabin, a night walkway, a station dock, a church hall,
  a street, a 2 m wide container); no wall in the picture, no jolt. Open: right after the player has turned it, it stays where it
  was put for 0.8 s (`behind`) or 1.5 s (`clear`) even when a wall holds it within 1 m: along cf0520's ring it looked over her head at
  1 m for about a second, at cf2760's start 0.6 to 1 m and 33 degrees down for a second, and in cf3110's container, she walking at it
  to its end door, 0.3 to 0.5 m (she faded) for one to two seconds while the harness turned it round slowly. Shortening those waits
  would also move it under a player who turned it there on purpose; not changed. cf3110 again turned as fast as a player does
  (`PLAY_FAST=1`: the stick all the way, the mouse 0.15 rad a frame): 0.5 m only while it turns round, under half a second with
  the mouse and about a second with the stick, then 1 to 1.7 m over her shoulder at the door, she in the picture; nearer than
  wanted all the time in a room 2.5 m wide, nothing to fix.
- Third-person camera, walking toward it where it backs onto a wall (`toward.py`, 2026-12-25; CAMERA.md): seen in cf0241's hangar
  against its shelves and in cf0510's small room, not again on the walkway at the top of cf0241's stairs (the harness now lands her on the
  floor below). Through doors with the stick held (`door.py`): three doors (cf0811, cf0870, cf0030), not a fourth in one leg (the third
  door of the way out comes after a fight). Not on Windows.
- Third-person camera, Kukai's night sky (`sky_night.cpp`, 2026-12-25): seen in cf2030, cf2070, cf2160, cf2210, at 16:9, 21:9 and 4:3,
  and with `engine = ps2`; not on Windows, not in a fight in those streets (the fight's own camera has no ball).
- New engine, longest pictures (`ENGINE.md`, Measured, 2026-12-25): what is left is the game's own work in one step. A room change (the game setting the
  room up on its thread: scripts, models, motions; reading and unpacking are under 1 % of it, and moving them to another thread would change what the scripts
  see when, so they stay), the start of a fight (the encounter's effect, drawn by the game: `grPutFT4`, `encEffObj`; 12 and 16 ms late in two steps at
  3440 x 1440, the card under 0.7 ms a picture), loading a large effect. The camp menu's first snapshot with 544 items is 4 to 6 ms, most of it the game's own
  checks per item (who may equip it). Entering cf1210 the picture waited 2.5 and 7.5 ms for the 256 x 256 star sky (20 to 23 ms to make on its thread,
  with a second game running).
- Longest pictures, waits, doing nothing on other cards (`ENGINE.md`, Measured, 2026-12-25): not run were the same Ether cast twice (the second
  cast was another one: KOS-MOS has no Medica), a fight won (the route's at cf0820 is lost), a fight on the RTX 5090 without the sampler, a film's
  second visit. On Windows (t3box1, 2026-12-25, `tour-fightback`, `tour-away-quit`) the CD thread's files in one turn (into a fight and back),
  the window in the background and back, and the pause screen's Quit to desktop were seen working, with no times (a busy machine). On the Raphael a
  fight holds 30 on the first start's settings (`ENGINE.md`, A weak card), and 60 with `frame_rate` 60 (a picture every 16.67 ms, 11 of 6848 uneven,
  2026-12-26); not run: the same with a window (headless only), on Windows or the Deck, and the Standard look's other rooms with the 11 ms. At `resolution = exact`, `native_scale = 2` and 60
  a second its fight still misses its pace. A mod's file is still read 64 KB a turn (`xgl_cd.c`, the sceRead way).
- A weak chip (`ENGINE.md`, Where a picture's time goes on a weak chip; the Raphael, 2026-12-25): the next costs that may do nothing for the
  picture, not cut: in a film the game's other buffers made the window's size at each picture's end and back to the scene's at the
  next (`Settle`, eg_prim.cpp; 4.6 million pixels through the filter a picture in ev2021 at 1080p, about 1.7 ms of its 12.6): leaving them at the
  scene's size until a later phase needs them would also leave out the blur of that round trip, so the picture would change where the game reads
  them again. Not measured: the window's present and the menu drawn over it (headless only; a private X server offers no Vulkan present on the
  Raphael), Windows, the Deck, and the menu's cut in a real window (the backdrop and the first picture after it were seen headless only).
  The steps a menu covers were checked over nine places (`ENGINE.md`, Nothing drawn under a native menu), not after a boss fight that goes
  into an event (the test room's boss did not reach its results within a run), nor an item or mail that starts an event.
- Between the steps at 144 (`ENGINE.md`, Time; RTX 5090, the Ultra look, 2026-12-26, `.work/tools/scene/scene6/`): an effect's sprites now go
  sprite by sprite, but those new in a step or gone from it still come and go at the steps (Medica: 5.0 % of the picture moves only with a new
  step). The menu's motion and soft effects in a real window, and soft effects on Windows, not seen (six late fights' effects soft and not, headless,
  2026-12-26). The late pictures of the walk (12 of 824 past 30 ms, alone) came one at a time, and looked at again not with its two room loads
  (those had no gap over 25 ms; a 53.9 ms one had the main thread 38 ms in one GIF message, with six other games on the machine): left as they
  are. Lift doors, an A.G.W.S. fight and cf2790's ring move between the steps (ENGINE.md, Time). Not seen: an A.G.W.S. walking in the field, the
  third-person camera riding a lift (cf0120's ride has the game's camera), a window's tearing (headless).
- xsg-gpu's memory (`ENGINE.md`, Measured): 340 to 346 MB over 600 s uncapped through the eight rooms; its own memory still grows 1 to 2 MB a minute
  uncapped, less each round. Eight hours of play not run. `malloc_trim` after a while gave back 10 MB for 0.2 to 0.9 ms: not done.
- Pacing: fights have no forecast of their cameras (`eg_next.cpp Views` only knows the field's and cutscenes'), so a step is shown 37 ms after its pad
  was read there, 4 to 5 ms walking. The display's own queue (fifo, a fixed rate on a display a little slower than it) not measured: headless runs only.
- New engine, ev1310 from the Theater, headless at 1920 x 1080 with seven other runs: 15 s in, parts of the room are still black, more or fewer from run to run.
  Not seen again in eight runs with fewer cores (`spec/WIDEEV.md`, sixth round), nor in twelve on 2026-12-26 (`engine_drops` with its new count of texels no
  upload wrote, `engine_nap` up to 200 ms, the validation layer). The one fault found that draws this is a texture image the card had no room for, kept
  empty to the scene's end; that is fixed (ENGINE.md, Tests: `engine_fail`). Whether it was ev1310's is not known: eight runs at once were not tried again.
- The mouse's paths (MOUSE.md, field_path.c; planned in every room by `.work/tools/path/allrooms.c`): one way of 73303 missed,
  cf2070's mesh part 3 lays two planks over each other at (1.5, 7.2, 9.5): from there she walks straight or toward the street below
  only part way. Not checked: Windows; a way of more than 32 points (GNK11 and GNK12's tower ramps) with the game.
- PS2 addresses kept as numbers ([DATA.md](DATA.md)): the casino screen itself after a load not reached in test room `casino`
  (its coins were right in memory).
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
step back over the line that asks, or out of cf0580's east door where she comes in. No fault of the game on the way.
The damaged Elsa (legs `elsa_shop` to `elsa_hold`): 20 Med Kits and 10 Revives from cf0670's shop (1,000 of 4,330 G), its lift down to
cf0680, where the Gnosis come in (cf0681) and shut the bulkheads; the ladder in its NE corner down to cf0690 (Ziggy and MOMO's cf0701
on the way, to cf0700, and back), cf0720, cf0730 and their Gnosis (about a dozen fights, all won, nobody needing a heal after), to
cf0740. Its fight (BOSS005, 1,800 HP) hits the same in the port and the frozen original from `elsa_hold`'s save (blow to all 249 against
250 on average, crits 3 of 13 and 4 of 37) and is lost in both at those levels. A player levels first: five legs `elsa_train` to
`elsa_train5` fight cf0730's Gnosis (placed again each time it is entered), then `.work/tools/log/spend_save.py elsa_train5` spends the
points and fills HP and EP as a player does. The auto battle then won it at `battle_speed = fastest`, which keeps the leg inside a
run's 120 s. `elsa_tour`: cf0530's revolving door turns on CIRCLE in
front of its glass (walking into it does not, in the original either), the tour to Shion's cabin (ev2310), and the scenes play on through
cf9013's fight to the U-TIC battleship (cf1780, point 151). At 143 the Progress page counts 25 finds lost for good (the Elsa's 24 and the
Woglinde's n 1). The battleship (`ship_in`, `ship_card`, `ship_door3`, all at the fastest pace): cf1040's two traps cross Jr. into a fight
on every crossing until their boxes are shot (map units 37 and 38; 38 reached by the middle corridor), the shutter's switch and Door No. 4's
console; Card No. 3 in cf1010; Door No. 3's reader and switch in the hub cf1050; cf1030's terminal
and its fight (UTRO005). Its end (152) plays ev2380 to ev2402 to the Elsa at the Dock Colony (cf0510, point 158, "Find the commander";
chaos 13, KOS-MOS 12, Shion 12, Ziggy 13, MOMO 11, Jr. 12; 22 Med Kits, 6 Med Kit S, 10 Revives, no Ether Pack, 4,770 G). No fault of the
game on the way. Open: the scenes from 152 to 158 have no field moment, so the save for the next part is `ship_door3` at 158.

From the battleship to the Durandal has its own legs too (`tools/agent/route_hunt.py`, the same machinery, from a card save at point
151 in cf1100, `hunt_start`; `python3 port/tools/agent/route_hunt.py LEG`, or `--from LEG`). Played and checked with the auto battle,
no cheats: cf1030's A.G.W.S. fight (`hunt_agws`, 152), the Dock Colony (`hunt_colony`, 159 to 162), the departure (`hunt_depart`, 164),
into the Cathedral Ship (`hunt_cathedral`, 171), its lift down to cf1440 and the bridge into cf1450 (`hunt_down`, `hunt_bridge`),
training to the plan's level (`hunt_train1` to `hunt_train16`), the store's way to ev2520 (`hunt_center`, 173), cf1490's six
safeties shot and its lift (`hunt_unlock`), cf1510 (`hunt_lift`): the corridor, the ring's three fights, the inner lift down and
the button that turns the door's wheel (8019), and the door, ev2540 (175) and cf9014's fight (`hunt_boss`), to the story's save
screen at the part's end in ev2640, where the leg saves. The route shops as `tools/agent/play_plan.py` says: the Dock Colony's
gear and a full bag (10 Revives, 40 Ether Packs, 40 Med Kits) in cf1240, the bag again at cf1450's counter. After each fight it heals
(Ethers, then items, again while EP is left) and spends the points the fights gave (`tools/agent/follow.py`: the plan's SPEND,
then `grow.py`); before the boss it puts on the plan's party and gear (an accessory in the slot that costs least, not over the
clothing: Stylish Armor's VIT 18). The Cathedral Ship's Gnosis win about one fight in three against a party of 12 to 15, so its legs
take a lost fight again up to six times; cf9014 three times. Training crosses cf1440 and back by recorded waypoints
(`CF1440_EAST`: nav's own plans there stuck one walk in three) and out to cf1430 and in again, saving after each round; the boss's
line itself fights once two of it are at 18 (a member in reserve gets 3/4 of a share, ov01 calc.c, and MOMO stayed two levels
behind). Fourteen legs took Shion, chaos and MOMO from 12, 14 and 12 to 19, 20 and 18 without a lost fight; at the door Shion 20,
chaos 21, MOMO 19, and cf9014 was won three times of three (9,000 EXP; nobody fell, no Revive used), 2026-12-25. Legs over the
120 s a test may take say so in their checks (`seconds`: training 330, `hunt_lift` and `hunt_boss` 200), and route_hunt.py takes
that limit for the leg's run.

The Gargoyle to ev3000 (`tools/agent/route_ship.py`, from `hunt_lift`'s save; `python3 port/tools/agent/route_ship.py ship_boss`):
helped with `cheat.one_hit` for cf9014, then ev2560 to ev2640 (176 to 196) with no field between them, to the story's save screen at
the part's end, a save that plays ev3000 (197) when loaded: route_middle's `m_durandal` passes from it (`.work/route/ship_197.xsgsave`,
2026-12-25). Watched whole as well, the films on (`.work/tools/ending/ship_watch.py`): 2055, 2056A, 2057, 2058A and ev2561's clips
play, no black picture past a fade, no error in the log, no fault of the game. With the films off (test runs) ev2561 lasts 24 frames
and shows its map's floor from too close: the clips are that scene.

The end, from the Dock Colony (373) to the ending's clear save (`tools/agent/route_end.py`, 43 legs with towers 2 and 3,
Segment Address 12 and cf2830's hidden room, saves `.work/route/end_<leg>.xsgsave`;
`python3 port/tools/agent/route_end.py LEG`): helped with `cheat.one_hit` from the Song of Nephilim's hall on but for the
Elsa and the Merkabah's boarding (written in each leg's checks),
played with the owner's settings (third-person camera, films on). Each leg played once from the stored saves (2026-12-25):
all pass, on Linux, 64-bit build.

The middle has its own legs (`tools/agent/route_middle.py`, the same machinery; `python3 port/tools/agent/route_middle.py LEG`), from
a card save at ev3000 (point 197, `m_start`). Played and checked: the Durandal (`m_durandal`, point 303), its train to the Park
(`m_park`, ev3020, 304), Shion's room and the Kukai family (`m_room`, ev3030 to ev3050, 310), the Dock's shuttle to the Kukai
Foundation (`m_kukai`, ev3060 to ev3062, cf2020, 314, "The Kukai Foundation"). No fault of the game on the way. What the script needs:
the train and the shuttle ride with `skip_events` off (their scripts count frames, cut short they leave Shion in the train's door or on
the shuttle's stairs); the escalators steered by hand (the planner takes the one going the other way); a menu answered only once it
takes the pad (state 14 in `twsys_init.c`, not while it fades in). From the test player's own save at point 197 (w1-minimap's
`ship_197.xsgsave`, made with `one_hit` for the Gargoyle; `XSG_ROUTE_DIR` set to a folder of its own with it as `m_start`) the legs
pass as far as `m_street` (2026-12-26); `m_memories` loses cf2420's first fight in 5 s. That party comes to the Encephalon at 15 and
16 (Ziggy, MOMO, Jr.), where the card save's comes at about 20 and the play plan has 21 and no less than 20: open, five levels of
training between 197 and the dive (play_plan.TRAIN).

Then the second chapter, played and checked the same way: the night at the Foundation's hotel (`m_hotel`, cf2050, flag 7123 to 2;
before it the party will not board the Elsa), back to the Elsa at the Durandal's Dock and aboard (`m_elsa`, ev3080 to ev3140, the
soldiers' fight, cf1751, 326, "The dive"), Shion's gun from cf1881 (`m_gun`), the corridor's four fights to the station (`m_station`,
cf1841) and the train to the Dock (`m_dock`), over
the ledge onto the Elsa's roof and down inside (`m_aboard`, cf0621), her two lifts to the dive (`m_dive`, ev3160 to ev3190, the
Encephalon cf2420, 330, "Where are we?"). No fault of the game on the way. What the script needs: Matthews by the gangway asks about
the Dock Colony to whoever presses near him (passed on the gangway's far side); the attacked Dock's ledge is reached by two ladders the
planner does not know; a lift's line in cf0621 asks again at every second crossing, so she leaves a lift with the stick held, not
with the walker's first probing steps. That asking is the game's own: the touch lines fire on every new entry
(`Check_Locater` in `call_java_method.c`, the same as the original build's) and the room's script answers each one. The longest
leg is `m_station`, about 80 s, nearly all of it in its fights.

Then the Encephalon, played and checked: the burning street (`m_street`, cf2420, its robots), ev3200 and ev3210 into the memories
(`m_memories`, cf2560, 333, "Memories"), north to the manhole yard (`m_manholes`, cf2470), across it and down the manhole (`m_yard`,
`m_manhole`, cf2480), the sewer's button (`m_button`, flag 8064), round through cf2430 (8071, the party changes), cf2520 and cf2530
(`m_round`, `m_cf2540`) and cf2540's planks back into the sewer's channel (`m_channel`), up its ladder 2 (`m_ladder`, ev3220, cf2490,
334). Fixed on the way: the auto battle crashed on an enemy with no plain attack (cf2480's GUNO008, technique 0: `dataTecGet` gives
nothing), and hit enemies whose every blow heals them (the GUNO008 again, the unit flag `calcSpec` reverses with); it leaves those
alone now (`auto_fight.c expect`). What the script needs: the robots see her at a few metres all round and catch her whatever she
does (the original build's `enemy_1.c` is the same), so every room is fought through; cf2480 is three floors that do not meet,
joined by ladders and the loop through four rooms, which the planner knows nothing of (`.work/tools/middle/meshmap.py` draws a
room's floor pieces, doors and kick lines); cf2530's way down is a ramp 0.6 m wide, cf2540's planks are walked corner to corner.
The legs buy 40 Med Kits and 15 Revives at the hotel's shop before the dive (`m_hotel`: npc1 behind the counter, shop 9; 1,700 of 7,040
G; cf0621's shop robot sells only weapons) and play the whole sewer and the Encephalon without `one_hit` (2026-12-26, one chain
from `m_hotel` to `m_deeper`). That holds only with the points the fights give spent before each leg (`spend_points`, grow.py):
without them cf2540's robots beat the fully healed party. The fights run at the game's fastest battle speed (`game.battle_speed`, a
player's setting that only speeds up what is watched); a fight still takes 15 to 35 s with the heal after, so legs are split where
three fights would pass the runner's 120 s (`m_cf2430`, `m_planks`, `m_cf2500`). `m_round` took 114 s once: split it too if it times
out. A save point only saves, in the original too (its script calls the save menu alone); the only healing on the way is a script's
`charAllRecovery`, in the Encephalon cf2450's man, after the sewer. Open: the play plan's spending (`play_plan.spend`, the techs'
speed and wait steps, the Ethers it names) in place of grow.py's own order, once w1-play's spending code is in. No fault of the game
on the way.

Then the rest of the Encephalon and back to the Foundation, played and checked: along the fallen log through the forest (`m_forest`,
`m_log`, cf2500, cf2510), the winch shot down for the bridge (`m_winch`, 8060), over it (`m_bridge`, ev3230, ev3240, cf2410, 336),
`m_deeper` (ev3250, cf2450, 337), the door and the fight in cf9021 (`m_door`, ev3260 to ev3311, cf1870, 346, "Back to the
Foundation"; `one_hit` for Tiamat only: lost three times in three by a front line of Shion 21, Jr. 20 and chaos 22, where the play
plan has 25 and no less than 22; with `one_hit` won one in three, 2026-12-25, so open: training up to the play plan's levels before it, or
the play plan's spending), the shuttle back
(`m_shuttle`, cf2160), Allen in the hotel's street (`m_allen`, ev3320, ev3350, cf1712, 360, "The Gnosis attack"), the lift, train
and shuttle back over into the street under attack (`m_attack`, cf2170). Then 360's residents (flag 7092 counts them to 13), without
`one_hit` (points spent, fastest battle speed; its Gnosis come back when a room is entered again, as far as one probe shows): cf2190's
man in the safe (`m_safe`: the robot by it, the
code 1028), the shutter button on cf2180's ledge by way of cf2200 (`m_shutter`), round to cf2180's ground for the man on the crates
(`m_crates`, three shots at the stack's bottom) and the one among the cut-outs (`m_cutouts`). What the script needs: cf2170, cf2180
and cf2210 have two to four collision floors that a crank, a button or a ladder switches between (`Chr.setID`); `nav.floor_mesh`
now gives only the one she walks on, it merged them and sent her at walls. A room loaded again has its shot crates back where
they stood, so a leg must not end (and save) by them: she would be inside them. cf2170's shopkeeper stands by the entrance till
all 13 are out; the walker presses CIRCLE when blocked, so it is passed by the stick. No fault of the game on the way.

Then the rest of the attack and MOMO, played and checked: cf2210's man on the statue (`m_statue`, the statue shot down), cf2170's top
landing by cf2190, cf2200 and its ladder (`m_roofs`), the caged man (`m_cage`: kick 3 at the fire escape's foot opens his cage, 7122),
the street's two Gigas (`m_boss`, 8107; `one_hit` for them only: lost three times in three by Shion, Jr. and chaos at 22 to 24, where
the play plan has 29 and no less than 27), the square's line back to the Dock (`m_square`, ev3368, cf1805, 361, 362, "Where is
MOMO?"), the shuttle to the spaceport for the talk that opens the Dock's lift (`m_talk`, cf2160 kick 1, 3163) and the lift up to
cf1845, whose way on runs the events to the Durandal (`m_momo`, ev3380 to ev3460, cf1712, 373, "After MOMO"). What the script needs:
cf2170's landing does not meet the fire escape in the planner's floor, and planned steps overshoot its stairs (she drops to the
street), so that part goes by the stick; the lift's arrival in cf1845 walks her out of the cabin in timed steps (with the events
skipped she stays in it and its line asks to go down again). No fault of the game on the way.

The seven residents in the burning buildings, played (2026-12-26, legs `m_counter` to `m_rest`, nothing set by its flag; each
resident's flag, then the count 7092): cf2230's woman at the counter (7117), up its ladder to cf2210's walkway and the child (7115),
round through the bakery (cf2220's doors 5 and 2: cf2210's south ring is cut at x -3), cf2240's Mina and Johnny behind two boxes
(7120), its King and the shelf button (7119, 6047: the button lets out the Larva Dolls first, then CIRCLE and the first choice),
behind the shelf (a door 0.24 m wide) up to the cat on cf2210's strip (7114), back to cf2230's woman behind the bars (7116), cf2210's
stairs button (kick 1, 6045: on the balcony's west half, reached by the stairs from the south-east ring while they slope), its turned
stairs to door 9 and cf2220's baker (7118), cf2220's slide down to the street (count 13). What the data says about cf2210's upper
floors (ST2210, its floor sets by `Chr.setID`): doors 7 to 10 are always open and fire on CIRCLE, not by walking in; door 9's strip
is reached only over the stairs flat at 7.2 (6045); the burning debris before door 6 (`Atari3`, `Atari4`) stays, she goes round it;
the balcony with ladder 0 hangs at 3.6 under the south-east ring, ladder 0 raised (6044 0) joins it to the ring at 7.2 and both its
ends are left sideways (to the right), not at its foot; the walkway (P1) is reached only by cf2230's ladder. What the script needs:
a walk_to that probes the stick on a ladder's strip takes hold of the ladder (`Ready_Ladder`), so those walks use one stick map
learned away from it; cf2240's fixed camera turns the walker's steering into circles, so that room goes by the stick; the fires
there (`Atari2`) close the short way north and the loop is walked round. No fault of the game on the way.

The menu that did not open at a leg's end (`m_talk`, `m_square`) was a scene's sound stream left open; fixed 2026-12-25
(STAGE10_SOUND.md §4, The end). A kept press that is not taken says why in the log; `route.end_leg` waits up to 10 s for the disc.

The last pass over the whole story: `python3 port/tools/agent/route_all.py --all` plays every leg of route.py, route_hunt.py,
route_ship.py, route_middle.py and route_end.py (once they are in; until then `.work/tools/ending/route_ending.py`), each from the
save the leg before it left in an earlier pass (or its checks' "from"), six at a time (`-j`), each in a folder of its own under
`.work/route_all/` with a copy of its start save; a failed leg is played once more, and the end lists the failures (step, message,
picture), the legs that passed the second time, the disc races and the log faults. Not played: a file's start (a card save, or one
`legs.py` made: `start`, `n2`). Open: the whole pass, on the last build; ten legs were tried.
The first whole pass (2026-12-25, `.work/route_all/pass1`, 164 legs) failed six; four were the test player and are fixed
(`pass1`): m_start and ship_start are always the card's and hunt_lift's saves (one written over at point 334 had started
m_durandal in cf2510; ship_boss starts from hunt_lift by its "from"); a kick line of the touch kind asks only when she walks
into it (Check_Locater), so after a fight that puts her back inside cf2480's button line she steps off and on again
(`route_middle.press_kick`); route_end's `step_on` takes her being past the line as there (cf3170's ending scene starts
without a window). hunt_train1 and hunt_boss are route_hunt.py's: with the new chain in `.work/route` (the full bag and
training; the saves before it in `.work/route/old_hunt_20261225`) a sample of its legs passed in route_all (2026-12-25,
`.work/route_all/hunt2`, `hunt2c`: hunt_bridge, hunt_train1 and 16, hunt_center, hunt_unlock, hunt_lift, hunt_boss), each in
its own time; hunt_bridge only once it crossed cf1440 by the recorded waypoints from the one nearest her that nav reaches.

## Never tested

- The thread checker (TSan) on xsg-gpu (2026-12-25): it stops in NVIDIA's driver while it makes the Vulkan device, before the
  renderer's threads start (STAGE11_UB.md section 6); wanted: a run with Mesa's lavapipe, e.g. in a container. The game cannot run
  under ASan at all (its PS2 memory lies where 32-bit ASan keeps its own); it ran under UBSan with the renderer under ASan, a minute
  each in a field, a battle and the menu. Not an hour of play, not the cutscenes, minigames or shops.
- Files from others not given damaged copies (2026-12-25): the mods' tables (`mods_tables.c`) and `mod.ini` were only read in the
  code (bounded: fixed lines, checked ids and offsets); of `mods_text.c`, its `.po` reader was read in the code, the disc files it
  unpacks and patches with a mod's texts not at all. The control profiles are read through `fuzz_settings`, not through
  `xsg_input.cpp`'s own parsing of them (std containers).
- Upgrading from an older release (`MENU.md`, Coming from v0.1.48 and before; 2026-12-26): only the v0.1.48 Linux release, run
  headless in a home of its own (`.work/tools/upgrade/scripts/`), then today's 64-bit game on Linux. Not the Windows or Mac
  releases, not v0.1.46 or before, not texture packs or desktop shortcuts an old release made. v0.1.46's settings.ini was
  made by hand from its table, not by its build. A memory card folder written by today's build: v0.1.48 lists its save
  (time, money, party) on its save screen, not loaded there; today's build imports it into the PC saves and loads it.
- A save or settings.ini killed in the middle of its write, or on a full disk (2026-12-26, Linux, 64-bit game): killed for real
  before each of its file calls (a preloaded library counting open, write, fsync, rename; `.work/tools/upgrade/scripts/fault.c`,
  `kill_save.py`), the quicksave over an earlier one and xsg-gpu's settings.ini; then out of space from a call on (ENOSPC, a
  short write first). The quicksave or its `.bak` loaded after every kill; on a full disk the player was told and both files
  stayed. settings.ini stayed whole every time. Not on Windows (rename over a file held by a virus scanner: tried for about
  a second, `win_files.cpp`, `pm_save.c` fs_move), not a real power cut (only a process killed; the disk's cache was not
  dropped). The classic UI's memory card folder (`memcard.c`, `spec/save.md`): the save screen over an earlier save
  (v0.1.48's card), killed before each of its 31 file calls on a fresh copy of that card, then run again on what each kill
  left; out of space from the icon.sys, icon and data writes; out of space at the data write, then room again and a
  second save in the same session (`ks_card.py`). The old save or the new one was listed and readable every time, and
  on a full disk the game said "Save failed." and listed the old one. Not seen: a load from the classic Load screen
  after each kill (only its list, which reads the data), a kill after icon.sys but before the data with a different
  place name (the list would show the new name over the old data until the next save).
- The save and settings writes on Windows, read in the code only (2026-12-26). To look at on a real machine: a save and a
  Settings change while Defender scans the folder (the rename is tried for about a second, then the save says it failed
  and settings.ini is tried again 5 s later); a user name with letters outside ASCII (`_wfopen`, `_wgetenv`); an old
  release's card in `%LOCALAPPDATA%\xsg\mc0` listed by Load; settings.ini written with CRLF line ends and read back; a
  full disk's message; Saved Games moved to OneDrive (files only in the cloud). The memory card folder's writes
  (`memcard.c`: `_commit`, `MoveFileExA` with narrow paths, tried for about a second) were not even compiled for
  Windows: a classic save over an earlier one while Defender scans `%LOCALAPPDATA%\xsg\mc0`, and a user name outside
  ASCII.
- Hours 6 to 40 had nine short sessions (`spec/PLAY8.md` 0b), not a play from end to end.  From the Dock Colony (point 373) to the
  ending's save screen played in legs (0c, with tower 1's weight lift; towers 2 and 3 as a walkthrough has them, `towers3`).
  The Song of Nephilim's optional finds too: Segment Address 12 into cf2810 and its W Hammer Rod (`end_tw_sa12`,
  `end_tw_sa12b`), cf2830's hidden room with Decoder 17 (`end_tw_3h`).
  Towers 2 and 3 were played on Linux only, 64-bit build.
  The wait for an effect's script before its buffer is refilled (PLAY8 0c, `albedo`): not run on Windows.
  The camera guards for a part with no area (0c) not on Windows.
- An exact load into a room that changed since the save (`spec/save.md` §7, `pm_resume.c`; 2026-12-26): seen in cf2180, cf2830,
  cf2790, cf2820 and the hall on Linux, the 64-bit game and once the 32-bit one; on Windows (t3box1, 2026-12-25) only cf2180: the
  32-bit game's quicksave there, loaded by `xsg.exe`, moved her 2.00 m clear of the crates with its line.  Not met in play: a lift left
  elsewhere than the room puts it (cf2820's goes back where 8053 says), so "a floor of another storey" is reasoned, not seen.
  Not done: a tool over every room with units that come back.
- The area map's lifts and doors and the walk-mesh parts (`MENU.md`, The area map; 2026-12-26): the Map page of each of the 13
  places with a room of more than one part or a new door, every room known (`.work/tools/ending/mapsheet.py`), and the minimap
  on two parts each of cf2180, cf2790 and cf1440, on Linux, 64-bit game; not on Windows or in the 32-bit game. cf3080's way to
  cf3120 (a lock taken off, then a ride) is a door at its landing, mid-floor: neither door nor lift says what it is.
- Shopkeepers' shop marks (`MENU.md`, The minimap and The area map; 2026-12-26): seen on the Map page and the minimap in cf2050,
  cf1240 and cf2170 (its keeper at either place, flag 7092 set by hand), on Linux, 64-bit game; not on Windows or in the 32-bit
  game. Every script makes its keeper on entry (read, 2026-12-26), so there is no room without its keeper to see; a keeper a
  script walks elsewhere was not seen.
- Albedo and Sophie Peithos without `one_hit` (0c): neither fight ends within a run's 120 s (Albedo at 3269 of 7400, Sophie at
  12 365 of 16 000, the party up); the auto battle defends and heals more than it attacks.
- ev3000 in widescreen (a film; the scene after it was seen from the Theater only with films off); the late cutscenes only at a picture every 2 s. The new engine's framing
  and alarm (`CAMERA.md`) only at 21:9 and 16:9 (1720x720, 1280x720), not at 3440x1440 itself or on Windows; ev2131's tint.
- What is not a field room at 3440x1440 (spec/WIDEEV.md, wide2): one look each at a fight's opening, the results screen, a film, the
  credits and Game Over; motion not looked at. Game Over's sides now take its picture's 1,0,2 (hands, 2026-12-26, modern
  interface only): not seen on a real screen, at 1440x1080 or on Windows.
  The nine stage rooms the edge scan could not enter were jumped into out of the story, so not at their scene's moment.
- The command list's "R. Arm"/"L. Shoulder" and "12 Ammo" (hands, 2026-12-26, `MENU.md`): KOS-MOS's F-GSHOT row on foot not seen on
  screen (the tutorial in `battle_kosmos` holds her turn), only believed by the shared code; not seen at 1440x1080 or on Windows.
- The films (`STAGE8_MOVIES.md`, 2026-12-25) at 120 and 144 Hz on a real display: headless runs show one picture per game step, so how their
  pictures fall on those refreshes (2 each at 120, 2 and 3 in turn at 144) is reasoned, not seen; nor sound on a real device.
- A film's start held 8 vblanks for its sound (STAGE8_MOVIES.md, The start; 2026-12-26) was recorded with SDL's disk driver for ev2100
  and ev3370 only, not heard on a real device or on Windows.
- The fight music's clicks (STAGE10_SOUND.md §3, a wave bank overwritten while it went over; fixed 2026-12-26) were looked for after
  the fix in the battle_win fight (twice, and once for 55 s), the battle_boss test fight with the auto battle (55 s, as the
  original build) and the A.G.W.S. Battle (`.work/tools/time/agws.py win`, 97 s: one jump, the game keying an effect on again on its voice while
  it still sounds, which restarts it from 0 on a PS2 as well); not in story fights.
- Disc races (`DISC_RACES.md`, `[debug] disc_race`, on in every agent run since 2026-12-26): no third one found in the fights,
  rooms and menus it was run over, leaving an A.G.W.S. or a transformation (forced in a test build: no fight at hand has one).
  At a PS2's pace only, a fight's map lands while the room's textures are drawn for 2 more vblanks; not looked at on a
  picture. Run over the story's A.G.W.S. fight (cf1030, route leg `ship_door3`, `.work/tools/wide2/cf1030.py`; 2026-12-26) five
  times, by the auto battle and by the menus, fastest and normal pace: no race. On Windows (t3box1, 2026-12-25) only once, at
  `disc_race = 1` through a room change (cf1210 to the test fight cf9011, another map) and that fight: no race. Its script check has not been seen to hit. The
  read queue no longer loses files past 31 (seen with the ring cut to 3 in a test build, not with a real 32nd).
- The Log (`spec/log.md`): the goals after MOMO's cell on the Pleroma (point 107), seen only in a few saves; their words checked against
  the room scripts, not in play. 141 to 158 seen in the route's saves; 175 to 197 and 334 to 373 have no route save yet. Not seen: goal 141's
  warning in cf0680 (only in cf0730/0740), 146's and 171's page hints, 326's step, the goal flag of 158's step on the Elsa's map.
- G-Sync / VRR in a real window: only a VRR display shows it. Look at `[display] frame_rate = display` in full screen, the
  `frame rate:` lines in the log (pictures drawn between the game's, spacing), and on KDE whether KWin turns VRR on for the
  game's window (Display Configuration: Adaptive sync "Automatic" or "Always").
- The modern title (MENU.md, The title): its menu with the mouse (a test can't move the HUD's pointer); the first start's fade from the bicubic
  picture to the upscaled one, seen only in the log; the upscaler's time on Windows; a disc other than the US one (its copyright lines stay the
  upscaler's). The way into New game and Load is the 0.16 s fade every page opens with: looked at, nothing jumps, but not changed.
- `[display] text_size` at 150 in a shop's A.G.W.S. parts (Buy, Sell, a mail set as prose and the U.M.N. talk were looked at, at 1920x1080;
  the repairs' rows keep their size).
- The fights (`spec/fights.md` has what was played and how it ended): Mintia (cf2180, cf2041, story 361) on the original
  difficulty is held by the auto battle but not beaten (290 s, her at 3315 of 7777); whether a player there has a fair chance
  is not settled. Not seen in a fight: MOMO's Sheep Beam cast by the auto battle.
- The crash screen (MENU.md, When the game stops): seen headless only; its buttons, Escape and "Open the report's folder" not
  clicked in a window. A fault of `xsg32.exe` (32-bit Windows) not planted: its report and screen are reasoned from the
  shared code. On Windows (t3box1, 2026-12-25, `xsg.exe`, headless) at `text_size = 150` under a home folder of 65 letters,
  some outside the code page: the report names "64-bit, Windows" and the build, and the screen cuts the path in the middle,
  its start and file name kept.
- gamescope (the Steam Deck's Gaming Mode, 1280x800): not on cachy; in a container of its own (3.17.4) its headless backend
  stops at "physical device has no primary node": it wants the iGPU's card node too, which the desktop's KWin uses, so
  it was not passed in. A Deck or a machine without a desktop session is needed.
- The message box when the renderer cannot start or come back (MENU.md, When the game stops): seen on Linux in a hidden
  KWin through Xwayland (SDL's X11 box, and kdialog's when xsg-gpu is missing), and on Windows 11 on a locked screen,
  read through the window's text (MessageBox from `xsg.exe` and `xsg32.exe`). Not seen: zenity and notify-send as the
  game's own box (zenity is not on cachy; a notification would reach the desktop), a Wayland session without Xwayland
  (SDL then needs zenity), gamescope, a Mac. The no-Vulkan case was made with `VK_DRIVER_FILES` pointing nowhere on
  Linux and with a `vulkan-1.dll` that is no library beside xsg-gpu on Windows, not on a PC without a driver or with
  too old a card.

## Features

- Cutscene shape (CAMERA.md "Cutscene shape", 2026-12-26): a fight that starts straight from a cutscene not seen (the swirl reads the
  screen copy at the shape's width); the Theater's first picture and a paused scene are 4:3 with every shape (as with `game`: 2D-only
  pictures are narrowed like films); Windows and macOS not run.
- Monitor (MENU.md "The monitor", 2026-12-26): seen only in `kwin_wayland --virtual` with two outputs (Wayland and its Xwayland); not on
  Windows, macOS, GNOME or Sway, nor with real monitors, whose names may differ between SDL's Wayland and X11 drivers more than KWin's
  virtual ones; a display unplugged while the game runs not tried (the event places the window again, read only).
- Fast-forward's sound (STAGE10_SOUND.md §4, `[game] turbo_sound`; 2026-12-26): measured by numbers in ev1010 (`.work/tools/ffsound/ff.py`)
  and in a movie (ev3370: in step at 3x and after it), not heard by ear, not on Windows; `always` run in ev1010, not in the field or a fight. Sequenced music
  in a scene above 4x falls behind its picture. The output device (`[audio] device`) seen only with SDL's disk driver (a named one that is not there: the default plays);
  unplugging a real device, and `[audio] latency` low and high on a real one, not tried.
- Disc images and PS2 saves (SETUP.md "Disc image kinds", "Which discs"; spec/save.md 4): not run on Windows (the
  Windows cross build compiles them, 2026-12-25); none of
  the kinds tried against images made by the real tools (chdman `createcd`, maxcso, a ZSO tool), only against those
  `.work/tools/discs/mkdisc.c` makes; an exported card not yet written back to a real PS2 and loaded there; `.max`,
  `.psv`, `.sps` and `.xps` not tried against files the real tools made.  Not done: the Japanese release, and
  "Voices from another disc" (an undub as a setting), until a Japanese disc can be checked against (SETUP.md).

- RetroAchievements (`ACHIEVEMENTS.md`, built, off by default, tested against a stand-in only): the pauses for the randomizer and New Game+
  not run (cheats and difficulty were), nor the "(paused: ...)" line seen; the owner's first login and its work list
  (`achievements_addresses.txt`); pointers in what the set reads; the comparison with PCSX2; the Windows build (compiles, not run on Windows yet); the client's
  name and its registration with RAdmin.
- Mods (MODS.md): Chinese, Japanese and Korean fonts. Models (`xsg_models.py`, and the game's own `mods_glb.c` for a
  `.glb` in `models/`): no animations to or from glTF; shape keys only on the parts that have shapes on the disc (no new ones), and Blender
  drops Momo's face's colour shapes (no colour shape keys); seven
  models that keep pictures in their `.lex` are refused; on `engine = ps2` a new picture takes 32 bits a pixel in the
  512 KB texture area, so a repainted big picture of a full model is drawn smaller (the new engine draws it at its own
  size, up to 4096). 1310 of the 1317 models of the disc go out and back (2026-12-25); the game's converter writes the
  same bytes as the tool for all 1317 (also painted and enlarged, 2026-12-26), and a minute of damaged `.glb` under the
  address checker found nothing; the game making a `.glb` (its thread, the cache, the notes, the full-size picture) is
  seen on Linux only, not run on Windows or a Mac;
  seen in the game: the field room with a changed room part and prop, the cf9011 battle with KOS-MOS from a rebuilt
  pack, ev1010 with a changed close-up Shion talking; Blender keeping `_XSG_COLOR` not tried; the port's own memory
  for big models (`xsg_map_at`) and a mod's map in a scene's bundle not run on Windows or a Mac. The names from
  `names.po` reach only the modern interface's pages and the battle display, not the PS2's own screens and windows;
  the meaning of most of the tables' byte columns (`x0B`) is not known.
- Replaced faces (MODS.md "Faces and bodies", 2026-12-28): seen on Shion (`shion_face` on `shion4` in the field, `shion_h_face` on
  `shion4_h` in ev1010's talk; the body replaced and not; both engines); the other characters' pairs are checked by their numbers only
  (178 pairs, no picture of a face lies on one a body reads). Virgil's close-up faces have room for 11 new pictures, KOS-MOS's for 43. The memory
  for big models (128 MB) is never given back: two or three characters as fine as 150,000 triangles, with faces and close-ups, fill it.
  The 128 MB are taken on Linux (64-bit) only so far, not tried on Windows, a Mac or the 32-bit builds.
- Normals, metal and roughness of mods (MODS_TEXTURES.md, ENGINE.md "Textures", 2026-12-28): seen in the field room with a test Shion (strong maps on all
  her pictures, new and kept ones; `.work/shots/modmaps/pair_field.png`); not run on Windows or a Mac, nor with a real baked model, a DDS map or in a fight.
  Open: glTF's tangents are not carried (the `.lex` has no place; a cotangent frame stands in, which may differ a little from Blender's MikkTSpace on
  stretched pictures); BC5 for normal maps is not read; parts whose light is painted in (rooms) take the normals on the side targets only; surface
  detail lays its relief over a map's; emission maps are not read.
- Hair, skin, cloth and eyes of mods (ENGINE.md "Textures", 2026-12-28): seen in the field room and a talking scene with a made-up test Shion, with
  temporal smoothing, fast and none, and running; not with a finished model, in a fight, or on Windows or a Mac. Open: a figure's shadow on itself comes from one light only;
  figures throw none on each other, and more than four in a picture throw none on themselves; the iris under the cornea is
  built but not seen; tights seen from afar only; the cost is measured on an RTX 5090 only, not on a weak card; the setting's name and help are not translated.
- A mod's film of another size than 512x448 (STAGE8_MOVIES.md, Film sizes, 2026-12-26): it is fitted into the game's 512x448, so more
  gains nothing on screen yet. At its own size it needs a way past the GS (the picture to the renderer as a texture of its own), and
  above 1920x1080 a decoder on more than one thread (3840x2160: 41 ms a picture on one core). Seen in the game at 1280x720 only; not on a
  Steam Deck.
- Mods' sounds as WAV and films (MODS.md, Sound, music, voices and films; 2026-12-25): checked in the silent recording,
  not heard: a voice stream (s191000), an effect (REGIST.SWD 18, made smaller to fit), a piece as one looped WAV (the
  field's ENV_KOU01, from its scene's archive), films from `xsg_film.py` (shorter, 40 s against 27 s, 23 MB against
  20 MB, 16:9 with bars). Not checked: a `.vdm`, a file of several banks (`yamamoto/snd/sed/*.bin`), a voice line with
  lips, a piece's WAV through a fight (its fade and pause), a fourth piece
  replacing one, anything on Windows. A piece's WAV is not panned by the piece.
- Difficulty, cheats, auto battle (MENU.md "Difficulty, cheats, auto battle"): the auto battle does not guard, steal or
  analyse, and does not hold its Boosts back for a burst before an enemy heals; its A.G.W.S., move and Ether rules are
  seen only in cf0740, cf2170, cf3130 and the test rooms. Its helper and "cannot be hurt" aims (2026-12-25) are not yet
  seen in a fight that has either (Sophie's Jaldabaoth). A Revive on an ally the next blow fells again is still cast. Not seen: `no_encounters` on a map with enemies (cf0381 is no use, a barrier is in the way).
  The cheats of 2026-12-25 (`no_damage`, `no_ailments`, `keep_items`, `keep_ep`, `boost`, `drops`, the reward rates, the values to edit)
  are seen in cf9002, cf9011, cf0820, in the fights that may be lost (cf9006, cf9012) and in the native menu. Not seen: an enemy paying
  EP with `keep_ep` on (none of those has EP), a tech attack's EP, Stop, and the classic interface's item and Ether menus.
- The Log: Hammer's trades and flag 8108 are not in the room scripts (`spec/log.md`); every errand played (`spec/log.md`, "Played"), but Luty's handing over, the robot's arms for the junk and the leaders for Great Joe and Mintia were set by hand, and Luty's seed in the simulator (cf1469) not walked to; emails: the first answer of mails 2 and 6 played, their second answers and the later mails of mails 29 and 30 (cf0560) not.
- Minimap: where a room has no area door of its own the exits are still guessed from the scripts' triggers at dead ends; people with something new to say are left out (their talk counters live in the script objects and are reset on every entry, so nothing says which talk is new); not tried on Windows.
- Area map: a shut door gives its reason only after the party stood in that room (the story, its Segment Address, a key item, the other side, or "shut when last seen"); a switch that opens a door elsewhere is not named (cf0851's terminal, flag 8002, is the one found); 131 of the 163 doors only scripts open say only "the story" (`.work/tools/digreports/doorwhy.py --survey`), cf0160's armory doors among them, as their script takes any of five keys; a Segment Address is still marked on the room that holds its prize as well; most rooms have no name of their own (only the save rooms are named in `savemap.bin`); a few rooms of the places other than the Elsa still touch their neighbours by a corridor's length where both rooms model the same corridor (`.work/tools/map3/gen_map.py --overlaps`: ELS02 and ELS03, GNK02 and GNK21, UTA01 and UTA17 the most); not tried on Windows. Seen on every place and level at 1920x1080 (2026-12-26, `.work/tools/map3/every.py`), left: in DYU10 (the Durandal's second level from the hangar) a thin walkway of the room crosses its own hall; door marks stand off the floor where an exit's strip lies past the room's ground (ELS06B, Kukai, the Song of Nephilim); some levels hold rooms joined only by lifts far apart (the Encephalon, the Song of Nephilim, the Cathedral Ship, the Proto Merkabah); EVE02 (cf1891) is a stage where the menu does not open, its map not seen.
- Area map: the rooms behind Segment Addresses 7 and 1 (cf0200, cf2140) seen on the Map by their doors (2026-12-26, `.work/shots/side/islands*_*.png`); those of 17 and 6 (cf3100, cf3110) only in the generator's drawings. Not compared with the original.
- What a walkthrough lists (2026-12-26, `spec/log.md`, MENU.md): Tony's map (errand until 125) seen in the Log's warning at point 124; finds, a side goal and an email at once never come in the game's data, so that warning was seen with the side goal written in by hand (`.work/tools/guide/look.py` ERRAND); the Map card's names and decoders seen in the facility only. A shop's stock on the Map's card seen for shops 1 (the Woglinde's hangar, point 23), 2 (the Elsa's plate, 1280x800 at text 100 and 150), the U.M.N. port's and the Elsa's A.G.W.S. shop at point 391, and shop 6 with and without the equipment stolen; not in a randomized game. Xenocard packs: the shops' (every shop from 115, spec/shop.md) are in a shop's stock on the card; where else packs come from is not listed on its own. Not given at all: cameo talks (no flag records them).
- Map, Progress and Log made readable for a new player (2026-12-25, `.work/shots/log/readable/sheet_*.png`, `s4*`): seen at 1920x1080, 1280x800, 1440x1080 and 3440x1440, the pad by the menu's test presses only, not with a real one; the gold ring on the way under the pointer not seen clearly in a picture (the numbers were).
- New Game+ (`spec/newgameplus.md`): `tools/agent/route.py` starts a plain new game through the new screen; started from the port's own
  clear save (keep 0, 127, 96: what is kept matches the page, `spec/PLAY8.md` 0c) but not played past ev1010; the fights of its section 7 were read, not played with a strong party; only the enemy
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
- Inspector (MENU.md "Looking inside", the ` key): the scripts' method names are gone from the game's data, so a method
  shows as its number in the class (`#N`) where it has no name, and a thread whose object was never called directly shows
  its class alone; the line or offset is known only while a call waits; sounds the game takes from an archive show
  "file not known"; 330 room changes with it open went well at 1440x1080 (2026-12-26), 3440x1440 not looked at; its key and
  the pad's View with LB and RB checked with synthetic events, not with a real pad; the copy key by the menu's test press
  only; not tried on Windows. Its Lines are drawn through walls and people, by the game's camera only (not in photo mode,
  nor with the third-person camera's picture between the game's steps), and only where the
  minimap has its plan (the modern interface, the leader the player's to walk).
- Photo mode's Game row (going on, one-third speed): seen in cf1210 (the people move under a free camera, the vblank
  50 ms); not in a fight or a cutscene, not on Windows; at a third of the speed the sound driver keeps its own time, so
  music and voices do not slow down.
