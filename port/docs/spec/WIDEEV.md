# Cutscenes in widescreen: survey, stopped before the end (2026-12-24)

No port file was changed. Sheets in `.work/shots/wideev/` (`gaps_1..3.jpg` worst first, `fx_held_1/2.jpg`, `fx_ghost.jpg`; `draft_*` are raw and have
false finds in them). Magenta in them is what nothing was drawn on (test build `.work/out-holes`, not for playing); in a real build it is black.

**Repaired since (2026-12-25, build `.work/out-side1`)**: ev2561, the council's hall (ev2010, ev2021, ev2101), ev2300, ev1080: `side_before_after.jpg`. The hall's gap was
not a missing wall, as said below: its stars are whole, but large triangles at the side are dropped. The rest of the list is as it was.

**Looked at again with `renderer.engine = new` (2026-12-25, pictures in `.work/shots/wide/`)**. The new engine keeps triangles beside 4:3 that the VU would drop
(`CAMERA.md`), which cured ev2160. ev2390, ev2120, ev3033 and the beach are clean. The double images of section 2 are gone, and so are the fades at the start of ev1140 and ev2402.
Still open:
- ev2401 (the hangar's back wall ends top right), ev2090 (nothing behind the open door), ev2450 (thin strip at the far right, 21:9 only), ev3090 (stars missing on
  part of the right), ev1430 3620 (thin strip). The Gnosis (ev2470, ev2500, ev2520) is recorded but not judged (judged in the fourth round).
- The council's hall (ev2021 3502, 3554, 5236; ev2101 11828) and ev3391 (4262-4282) show a black wedge that only the new engine draws, ev3391's well into
  the 4:3 picture. In the hall, hiding the pillar `hashira_original09` clears it. What was ruled out: `.work/tools/wide/NOTES.md`.
- The red alarm of ev2042 ends at 16:9 (a 21:9 matter). The ends of ev2041 and ev3140, ev2020's see-through figure and ev2131's tint were not caught.

**Second round with `renderer.engine = new` (2026-12-25, `.work/shots/wide/`, how in `CAMERA.md`)**:
- The black wedge is gone: the game's projected shadow is now kept inside its marks (DATE). `date1_sheet.jpg`, `date1_b.jpg`.
- ev2401 (from the start to about 720) and ev2090 (5768 to 6310) are framed at about 3:2, black beside them: their rooms end there. ev2450 (1082 to 4384),
  ev3090 682 and ev1430 3604 looked clean in the pictures taken. `wide2_sheet.jpg` (before left, after right; with ev2042).
- The red alarm of ev2042 covers the whole width. The closing fades of ev2041 and ev3140 cover the whole width at 21:9.
- ev2160 around 610: the brown see-through pane at the top ends in a straight edge at 4:3 and with the classic renderer too; it is the window as made (`b2_2160.jpg`).
- Not looked at again: the Gnosis, ev2131's tint. ev2020's see-through figure: see the fifth round.

**Third round (2026-12-25, `.work/shots/wide/`)**: the wedge was still in most of the hall's close shots (ev2021 3800 on, ev2042 1630 and 2040):
the shadow without DATE read past its work buffer's clamp (`CAMERA.md`). `w3_fix.jpg`. Scenes with that shadow (found by a test build): ev2020,
ev2021, ev2042, ev2043, ev2101, ev2131, ev3391; all of them looked at, a picture every 200 vblanks (`sheets3/`, after the last fix `sheets4/`).
- ev3391 3432: the floor beside 4:3 came in front of a close-up's face (depth of triangles kept beside 4:3); repaired.
- ev3391 1500: a black wedge on the box beside Momo, at 4:3 too: the far edge of the shadow's clamp (`CAMERA.md`); repaired (shadows2).
- ev2020 200 to 400, a space shot: beside 4:3 the new engine shows its own sky (a purple glow, few stars) where the classic renderer goes on
  with the game's star field (`r4c/ev2020/00204.jpg` against `r5/ev2020/00204.jpg`). Repaired in the fourth round.
- ev2021 1012 (dark corner at the left) and ev2043 410 (a panel the red light does not reach) are the same with the classic renderer.
- The 44 late scenes: about 25 of them are short links that go on within one or two seconds. ev3000 does not start from the test jump. ev3503,
  ev3250, ev3470 and ev3230, picked out by the gap finder, are dark scenery. On the sheets (a picture every 2 s) nothing is missing and no picture is black that should not be.

**Fourth round (wide4, 2026-12-25, 21:9 at 1720x720, `.work/shots/wide/sheets5/`)**:
- ev2020 0 to 1124: the game's stars across the whole width (`ev2020_w4a.jpg`). Its star field is a sky of a few huge pieces that overlap; keeping
  their triangles beside 4:3 had let a hidden piece come out there. Skies now leave that out (`CAMERA.md`).
- Fights: the white flash (a textured cover 632 pixels wide) and the swirl into a fight (a 4:3 picture between black bands) cover the whole
  width now (`flash_fix.jpg`, `.work/shots/wide/f7/cf0820/00080.jpg`, before `swirl_n.jpg`). Ether effects, a boss's own cameras, techs,
  A.G.W.S., the win pose and the result screen were clean (`f2fx_*`, `f7boss_1`, `f7win_2`, `f4t_1`).
- Rooms (`r1.jpg`, `r2.jpg`): cf2020, cf2210, cf2130, cf0810, cf1040, cf1490, cf3010, cf3070, cf3100, cf3150, cf0520, cf2160 fill the width. Only at the right
  end of cf2210's street the model ends inside 16:9 (`.work/shots/wide/r1/cf2210_1.jpg`); not framed, the camera follows the player there.
  Filled since (sides2): the free camera's walls over the gates are drawn there beside 4:3 alone (`CAMERA.md`, flag 32).
- The Gnosis (ev2470): dark on dark, with black void inside 4:3 too; the ground goes to the edges. As made. ev2500 and ev2520: see the fifth round.

**Fifth round (missing, 2026-12-25, new engine against classic, `.work/shots/missing/`)**:
- ev2020's see-through figure (2444 to 2810) is drawn by the new engine too since 2026-12-25 (`.work/shots/missing/ev2020_fixed_pair.jpg`,
  classic above). Ziggy is drawn only into the alpha: a pass that writes alpha alone, then one blended by its own alpha 0 with FBA,
  whose top bit keeps the mark. A screen copy, warped, and a green tint are laid over it with DATE. The engine dropped FBA where the
  card's blend reads that alpha, so the mark was gone (now a draw of the alpha alone goes first: `Add` in `eg_scene.cpp`). And a DATE
  prim whose alpha goes by itself turned the stencil bit over before its colour was drawn (`DrawPrim` in `eg_prim.cpp`).
- ev2640 (the bridge, 1036 to 1370): the near floor was black in the new engine. Set 3's projected shadow (program 0x14d8, the picture
  times its alpha) reads a 64 x 64 texture at 0x3800 that the game uploads anew in each picture over the room's own; the engine took the
  room's (alpha 3 of 128 almost everywhere). Such a part now takes what lies there when it comes (`Uploaded` in `eg_scene.cpp`);
  `.work/shots/missing/ev2640_fixed_pair.jpg`, classic above.
- Left out by the new engine (`debug.engine_drops`, ENGINE.md "Tests"): nothing, in 181 cutscenes run uncapped, the 186 field rooms walked
  and six test fights. ev1410, ev2000, ev2310, ev3000 and ev3583 did not start from the test jump (see the sixth round); ev1400, ev1990 and ev2640 were cut at 110 s.
- Picture pairs, classic and new, of 107 scenes at 30, 50 and 70 % of their length (`p1`, the new ones again with the engine as handed in:
  `p2`, `diffs.txt` and `worst_*.jpg`): the pairs that differ most differ in time (ev2131, ev3380, ev2160, ev3180, ev1141, ev1100: another
  cut or another step of a walk; ev2370's soldiers run a step apart) or are ev1400's save screen (classic stretches the save's picture over a
  blurred backdrop, the new engine shows it at 4:3 with black bars). Only ev2640 changed between p1 and p2 (8.3 to 2.8).
- ev2500 and ev2520 at six moments each (`g5_ev2500.jpg`, `g5_ev2520.jpg`): alike; at ev2500 1008 the new engine has wall beside 4:3
  where classic is black.

**Sixth round (scenes, 2026-12-25, new engine, `.work/shots/scenes/`, from the Theater: `.work/tools/scenes/theater.py`)**:
- The save screen at a story break (`Intermission`, `save N` in the scene's file: ev1410, ev2000, ev2310, ev3000) is drawn over a still the game
  puts into the 4:3 frame alone. The menu's backdrop and the save's thumbnail now take that middle (`ENGINE.md`, `still_sides.h`): the backdrop
  blurred over the whole window as with the classic renderer, the thumbnail undistorted with its blur beside it (`ev1400_save_before_after.jpg`,
  before above).
- ev1410, ev2000, ev2310 and ev3000 open that save screen before they load, and the test jump waited for them behind it (`evshots.py` now
  goes on without saving). In the story they come after it; the Theater leaves it out. ev1410, ev2000 and ev2310 played from the Theater
  (`t1/`). ev3000 (`mpeg2 3000`) and ev3583 (`mpeg2 3058D`, the end: on to cf9998 after 64 vblanks) are films, which the engine does not draw;
  with films off they start and go on.
- ev1310's black parts 15 s in: not seen in eight runs from the Theater at 1920 x 1080 (`b1` to `b9`): with the test settings and the game's own,
  at 60 pictures and uncapped, on all cores, on two (`--cpus 0-1`) and on one. The wide shot of the hangar (1358 to 2006) whole each time.
- Watched to the end from the Theater, alternately 1720 x 720 and 1920 x 1080, display frame rate on, a picture every 30 vblanks
  (`.work/tools/scenes/watch.sh`; sheets `w1/`, `w2/`): ev1200, 2141, 2430, 2540, 3040, 3130, 3210, 3230, 3240, 3250, 3270, 3290, 3300, 3310,
  3320, 3380, 3410, 3470, 3503, 3510, 3550; ev3220, 3260, 3281, 3350, 3370, 3390, 3400, 3420, 3450, 3460, 3480, 3520, 3543 and 3560 are short
  links or films. No popping, no jumps at cuts, no missing effects, no wrong faces, no black edges; subtitles with their lines. As made:
  ev3250's white picture at 3068 (a white fade into the flashback, its shot faint under the white), ev3470's black middle at 3500 (a deep
  shaft), ev3210's dark 2300 to 2434 and ev3300's grey 868 to 1000 (fades). Headless runs show no pictures in between, so the display frame
  rate itself is not in these.

**Seventh round (films, 2026-12-25, new engine, `.work/shots/films/`, from the Theater with films on: `.work/tools/films/sweep.sh`)**: all
115 scenes of the Theater's list (`sweep_all.txt`), alternately 1720 x 720 and 1920 x 1080, a picture every 30 vblanks (sheets `sw1/` to `sw4/`,
`sw7/`; `sw5/` and `sw6/` ran on the PS2 chip and do not count); ev1010, 1070, 1150, 1440, 2290 and 3020 went on past 105 s in `sw8/`. The
decoder complained nowhere; the films stand 4:3 between black bars, subtitles with their lines (`STAGE8_MOVIES.md`). Wrong and repaired:
- ev2072's two films (290 to 754, 1922 to 2486) are laid over the cockpit, which the game goes on drawing; beside 4:3 the cockpit showed.
  Black there now (`ENGINE.md`; `fc1/ev2072/00604.jpg`); at 21:9 the cockpit's glows drawn over the film showed blue at the far left,
  cut at 4:3 now (`fc3/` before, `fc4/` after, 2026-12-26). `.work/tools/films/sides.py` finds no other scene showing beside a film.
- ev2561's and ev2420's memories: see section 2.

**Field rooms, sides a flat colour (sides, 2026-12-25, `.work/shots/sides/`)**: in cf0351 (Virgil's talk) and cf0390 (at the hangar's desk) the
sides beyond 4:3 were a pale flat colour or a grey veil, cut straight at 4:3. It was the room's own wall the game's camera looks in through: the VU
drops its triangles, the new engine kept them beside 4:3. Now a triangle that is also seen in 4:3 is dropped beside it too (`CAMERA.md`). Before
and after: `d4walk/walk_05.png` and `d4fix/walk_03.png` (16:9), `d4fix_uw/walk_03.png` (21:9), `d4fix_43/walk_03.png` (4:3, as before);
`.work/route/shots/fail_1798201091.png` and `v390l/cf0390_w01.png`. ev2160's tunnel and ev3391's close-up stay as they were (`ev/fix/`).
All 361 field rooms that can be walked into, one picture each at 16:9 from where she comes in (`fix/scan.txt`, `fix_low_sheet.png`): none
with a flat side; the plainest are dark rooms with plain walls. The Command Center's teal veil (`fail_1798200694.png`, in the event after the
`lure` leg) is the same fault: seen again with the old rule and gone with the new one (`cc_before_after.png`, `leg_old`, `leg_fix`).

**cf2210's black end (sides2, 2026-12-25, `.work/shots/sides/tour/`)**: cf2210 is map 1319, so the free camera's pieces of cf2070 (map 1306,
the same set) never came to it. It has them now, and those marked 32 (the walls over the gates, the gates' far side) are also drawn with the
game's camera, beside 4:3 alone, while the picture is wider and the new engine draws. At 16:9 and 21:9 the right end is a brick wall instead
of black (`cf2210_169_before_after.png`, `cf2210_219_before_after.png`; before above). The 4:3 part of the arrival picture is the same to
the pixel at both widths (`b169`/`f169`, `b219`/`f219`); the pictures after walking differ inside 4:3 only where a monster and its minimap
mark had moved (the arrival frame differs by one between runs). Beside 4:3 the wall now also covers a lit strip of pavement that floated in
the black at 21:9. The free camera in cf2210 shows the canal's other bank as in cf2070 (`free_cf2210_1.png`, without the pieces left).

**Field rooms from all over their ground (sides2, 2026-12-25, `.work/shots/sides/scan2/`)**: every field room at 21:9 from 3 to 6 places spread
over the ground the minimap reads (triggers left out), 1506 pictures (`all/`, `all/scan.txt`; tools `.work/tools/sides/roomscan.py`,
`scan2.sh`, `triage.py`). Sorted by how much the side steps in colour at the 4:3 edge against just inside (`edgestep.py`: the Command Center's
veil and cf0351's flat colour 1.07 and 1.22, repaired 0.00), by black, flat and straight cuts beside 4:3 (`triage_*.jpg`). No picture steps
above 0.13 and those are ordinary rooms. Black beside 4:3 is where the room ends or is open (cf0381, cf0840, cf0850, cf0860, cf1410, cf1450,
cf2440, cf2520, cf2530, cf2860, cf3030, cf3120 and their copies), dark inside 4:3 too and not cut at the edge: as made. Not scanned: cf0322,
cf0681, cf0682, cf0691, cf0701, cf0831, cf0852, cf1891, cf3121 (not walking on arrival), cf2720, cf2729, cf2810, cf2819 (no ground of the
usual kind). Seen since by their own arrival (looks, 2026-12-25, `.work/tools/looks/thirteen.sh`): the nine through their scripts until they go on to
the next room (`.work/shots/sides/ev/r13/`, 143 pictures), the four on arrival and after walking (`.work/shots/sides/tour/r13/`). All whole beside 4:3;
what `sideflags.py` flags there is a plain white wall (cf0322) or a dark room (cf0681), the same inside 4:3.

**Where the set ends (edges, 2026-12-26, `.work/shots/edges/`)**: every field room once where she comes in, at 21:9 by the game's camera,
measured by the side targets rather than by colour (`.work/tools/edges/scan.py`: the share beside 4:3 that no surface of the set covers, the
sky or nothing; `all/scan.txt`, `worst.py`). Of 352 rooms 11 show sky inside 4:3 (open rooms); 45 (23 sets) have uncovered sides, 26 of them at
16:9 too: mostly black nothing (cf2550's house, the forest cf2500/2510/2410, cf0100, cf0260, cf0860), in the Woglinde's corridors (cf0060,
cf0110) the cabins' stars. Since then that is black and the set's cut edge fades into it (CAMERA.md, "Where a field room's set ends").
The other nine of the 361 the scan could not stay in: each is a stage for a scene, whose script plays on arrival and goes on to another
room (cf0322 to cf0324, cf0681 to cf0680, cf0682 to cf0720, cf0691 to cf0690, cf0701 to cf0700, cf0831 to cf0840, cf0852 to cf0860,
cf1891 to cf0541, cf3121 to cf3080). The story brings the player there only inside a scene (an event or a neighbour's `KickEvent` or
`entered()`, several behind flags), never on foot. Jumped into from the test room at 3440x1440 (wide2, 2026-12-26,
`.work/shots/wide2/stage1_*.jpg`, `stage2_a.jpg`; `.work/tools/wide2/stage.py`), 60, 250 and 500 vblanks after: the set covers both sides
in all nine, no edge at 4:3, nothing stretched. Out of the story's state, so the scene's own moment there was not seen.

**What is not a field room, at 3440x1440 (wide2, 2026-12-26, `.work/shots/wide2/`)**: the sides only, one look each. A fight's opening,
the field encounter and the story's cf1030 (`c3_open2.jpg`): the picture breaking into bands and the fight's first shots fill the width,
no edge at 4:3. The results screen: centred, over the blurred fight to both edges. A film (ev1000, `.work/shots/films/w2film/`) and the
credits (ev3583, `.work/shots/films/w2cred/`): 4:3 at x 760 to 2680 between black, no line at their edges (the one PLAY8 had is gone).
Game Over (`over3_sheet.jpg`, `.work/tools/wide2/gameover.py --hp 0`, the test fight): its picture is 4:3, RGB 1,0,2 against the
sides' 0,0,0, so an edge at 4:3 that a dark room on a bright screen may show. Fixed in hands: the sides take a column 8 px
inside the picture (`HudLogo` 2, `MENU.md`), 1,0,2 at both seams at 3440x1440 (`over_seam_x40.jpg`).

**The Elsa at her berth (sides3, 2026-12-25, `.work/shots/sides3/`)**: in the dock colony (cf1210, cf1211 and the test room cf9051, map 1600
MC_KOU01) a blue-and-white hull with bright floor-like panels shows at the right beside 4:3, at 16:9 and more at 21:9. It is not a piece of
another set: hiding every block of the room leaves it, hiding the figures takes it away. It is the Elsa, docked: cf1210's script places
her as a figure (`ELSA = new xeno.Chr(); ELSA.init(20482, ...)`, at 45, -5, 33, turned 180 degrees), and cf9051 is the docking scene that
leads there. The free camera turned right from the arrival shows her whole beside the walkway, "ELSA VON BRABANT" on her side
(`free/cf1210_a_sheet.png`); the original's 4:3 camera only never turns that far. She stays: do not hide her.
`room/cf1210.png` (PS2 4:3, 16:9, 21:9), `hunt/cf9051/02.png` (the room's blocks all hidden, the Elsa left).

**All rooms by eye (sides3)**: sides2's first place of each of the 348 rooms at 21:9 on contact sheets (`.work/shots/sides3/sheets/s_*.jpg`),
every place of the story's towns and ships (Elsa, the dock colony, the Durandal, Kukai: `hub_*.jpg`) and the 18 places whose sides are darkest
against a lit middle (`dark_00.jpg`), looked at for other sets' pieces, outsides, backs of walls, floors in the void and floating pieces.
Nothing foreign beyond the Elsa. Black beside 4:3 where the room ends, as listed above, also in the forest (cf2490, cf2500, cf2510 and
copies: black inside 4:3 too) and cf0840's upper right (the room's model ends 4 m past her, at its east wall, `dump/c840_cf0840_top.png`).
cf1860's teal veil is a glass wall of the set, seen inside 4:3 from other places. cf0130, cf0390, cf0399 are black at sides2's first place
only; their arrivals are whole (`sheets/cand_00.jpg`). cf0840, cf0851 and cf0860 drawn 16:9 wide between bars at 21:9 is the test harness's
`display.widescreen = 1` (up to 16:9); with `auto`, the default, they fill 21:9.

**Cutscenes (sides2)**: w1-wide's pictures (`.work/shots/wide/`) cover 72 cutscenes at 21:9 and five at 16:9; with the picture growing
sideways 16:9 is the middle of 21:9. Flagged the same way, the worst again with this build (`.work/shots/sides/ev/re/`): ev2090 is whole now;
ev2401 (framed narrower, the room ends), ev2520 (dark on dark), ev2041 and ev2060 (dark walls going on) are as listed above.

## How far it got

137 of 181 scenes, a picture every second, at 21:9 (1720x720, half of 3440x1440); 16:9 is worked out from the same pictures, not played.

- **Not looked at (44)**: ev3000 (never started), ev3210 to ev3310 (ev3210, 3220, 3230, 3240, 3250, 3260, 3270, 3281, 3290, 3300, 3310), and everything from ev3311 on.
- **Only by the gap finder, not by eye**: ev1200, ev2141, ev2400, ev2430, ev2540, ev2630, ev3040, ev3060, ev3062, ev3130, ev3180, ev3190, ev3200. Of these the ones
  recorded last (ev2630 and on) were not searched for effects or figures either.
- Runs start from a test jump: the party is not the story's, so somebody may be missing or be there too many.

## 1. The scenery ends: 386 s in 28 scenes, 195 s of it at 16:9 too

Seconds with a gap beside something lit. The full list with frames: `wideev/gaps_final.txt`. My order:

| scene | frames | s at 21:9 | s at 16:9 | what is seen |
|---|---|---|---|---|
| ev2561 | 1122-3988, 5290-7072, 7558-8878 | 96 | 56 | the white beach: black corner at the right, up to 30 % of the bands; the last stretch only a hairline at the horizon |
| ev2010, ev2101, ev2021 | 2010: 5878 to 16758; 2101: 2404 to 11034; 2021: 3584, 4672-5326 | 89 | 15 | the council's round hall: a piece of wall is missing beside the screen |
| ev3033 | 796, 1914-3458 | 17 | 4 | the park: the night sky ends at the left |
| ev2450 | 1086-1272, 3992-4550 | 14 | 0 | the mountain: its picture ends |
| ev2401 | 62-642 | 10 | 10 | the hangar |
| ev2090 | 5808-6138 | 6 | 6 | the kitchen: nothing behind the open door |
| ev2020, ev2160, ev3090, ev1430 | 842; 1340, 2010; 694; 3660 | 24 | 9 | short, clear gaps |
| ev2470, ev2500, ev2520 | inside the Gnosis | 90 | 75 | large areas, but dark against dark: much less to be seen than the numbers say |
| ev2390 and 12 more | | 40 | 20 | 1 to 4 s each, or small, or dark (ev2390 11 s, ev2120 10 s) |

## 2. Effects that stop where 4:3 ends (looked at again with out-held5: all still there)

- **Double images** (`fx_ghost.jpg`): ev2043 (1460), ev2060 (2532), ev2402 (828) and by its look ev2370 (1660). What should be out of focus in the foreground is there
  twice, shifted, also INSIDE the 4:3 picture and at 16:9. With `renderer.native = 0` the first three are clean. So it is a fault of the HD renderer,
  more visible than most gaps.
- **Fades that cover only the middle**: first picture of ev1140, ev2042 and ev2402 (that one not looked at again), last one of ev2041 and ev3140: bright bands beside a dark middle,
  seen in one picture each, so at most about a second.
- **The red alarm light** of ev2042 (1006 on, about 19 s): stops just outside 16:9, so it is a 21:9 matter.
- **The see-through figure** of ev2020 / ev2021 and the engine's glow behind it, and a tint in ev2131 (11984): cut off at the 4:3 edge.
- ev2561 and ev2420 (1652) show memories as a 4:3 picture in the middle of the scene; beside it the bare scene showed. Its edge darkens
  into black there now (films, 2026-12-25, `CAMERA.md`; `.work/shots/films/fb10/ev2561/03166.jpg`, `fb11/ev2420/01646.jpg`).

## 3. Figures

In 161 shots somebody is drawn outside 4:3 who is not in it during that shot. On the sheets nearly all of them simply belong there. Switched on or off in plain sight:

- ev2300: chaos goes at 208, the captain appears at 296, Tony goes at 476 (16:9 too).
- ev1080: a soldier appears at 388, at the right edge.
- ev2500 at 568: four tiny figures in the dark, hardly to be seen.

Sampled every 10 or 20 vblanks: shorter flickers are not found.

## What could cure it

| kind | cure | work |
|---|---|---|
| scenery ends | extend it from its own edge, as with the domes; about nine places, and the council hall alone cures three scenes | the two rooms cf2110 / cf3150 took me 10 to 15 minutes each with a free test slot; so 1.5 to 2 hours for all, half an hour for the first two rows |
| figures | hide them until the camera has cut: a short list of scene, figure, frame | small, two scenes |
| effects | in `port/gpu/native_fx.*`, which I was to stay out of; the cause of the double images is not known to me | no estimate |
| narrower picture for a shot | cures anything, but the width would change at a cut; nothing there does that for one shot today | no estimate; only for what is left over |

I would do: the double images first, then ev2561 and the council hall, then ev2300. Leave the rest.

## The nine rooms with an empty view

She was put on the spot, and the mouse turned the camera both ways as far as it goes. Pictures: `.work/shots/rooms/nine/nine_1.jpg`, `nine_2.jpg`
(left: as near as it gets, right: the emptiest on the way).

- **Yes: cf2150** (to within 4 degrees, two thirds of the picture empty).
- **No: cf0660, cf1060, cf1830, cf2090, cf2450, cf3020, cf3100, cf3110**: the camera stops 89 to 142 degrees before it.
- cf0660 and cf3020 are still up to 42 and 64 % empty in directions it does allow.
- Not checked: whether she can walk to these spots at all.
