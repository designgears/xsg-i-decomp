# Playing the whole game with the owner's settings

## 0c. The end in one piece (2026-12-25, hand-ins `ending`, `ending2`, `towers` and `towers3`)

Played in legs, each going on from the save the one before made (`.work/tools/ending/route_ending.py LEG`; saves, log and
pictures in `.work/ending`; free walks with the explorer: `.work/tools/ending/legs.py`).  Events skipped, fights by the auto
battle, `one_hit` from the hall on (written down per leg).  The legs are now `tools/agent/route_end.py` (hand-in `end1`, on
route.py's machinery, saves `.work/route/end_<leg>.xsgsave`; `python3 port/tools/agent/route_end.py` lists them), each played
once more from those saves on 2026-12-25: all pass.  What had to change was the harness's: the Elsa's Captain is npc1 (the
helmsman answered first before), cf2860's event 375 is its trigger 2 (`entered(1)`), films (on in the owner's settings) are
skipped with TRIANGLE held and a film after a film is not the field, cf3040's ladder is taken hold of a moment after the
walker gives up, and `nav.ladder` going down now pushes at the ladder from its top strip (from the far side she stood still
on it).

**The Song of Nephilim (points 373 to 389): plays through.**  Card save 9 in the Dock Colony port
(cf1210) -> Matthews' "back to the Durandal?" Yes -> the Durandal's dock (cf1802) -> the Elsa (cf0521, bridge cf0511) -> the
Captain, "Go to the Song of Nephilim" (374) -> the hangar cf2860 (ev3470, 375) -> the hall cf2870 -> tower 1 (below) -> the middle door
with MOMO out of the line (event 10, 376, ev3472) -> the fight in cf9022 -> ev3480 -> cf2710 -> the talk (383, ev3503) -> cf9023
-> ev3504 -> cf2711 -> ev3510 -> the Durandal (cf1713, 389).  The Log's goal is right at each point ("The Song of Nephilim",
then "The Proto Merkabah").
- **Tower 1, the weight lift (legs `tw_hall` to `tw_down`), played by hand:** the hall's trigger 2 -> cf2720, a lift with ten
  crates on it.  Each one the Vaporizer destroys takes its weight off (map unit id: weight, ST2720 `broken`/`hantei`:
  14:1 15:2 16:1 33:1 34:2 43:4 44:2 46:1 47:1 45:3); with a multiple of 3 off a light comes on, and the console (event 0, CIRCLE
  before it) sends the lift to y = -8 + (off + 3) / 3 * 10.  6 off (43, 15) -> y 22 -> cf2740 -> the hall's floor 18, tower 1's
  button (event 0, "There's a button. Press it?", 8055: bridge h1, on the minimap at once) -> back in cf2740, its drop (trigger 3)
  onto the lift, where the crates are back -> 15 off -> y 52 -> cf2770 -> its trigger 3 onto the hall's middle bridge (y 40) ->
  the middle elevator (event 4, no condition) down to y 0 -> the door.  Only cf2720 has a weight lift.  Towers 2 (cf2790 to
  cf2810, switches 8050 to 8052, the hall's elevator ele1 and button 8056) and 3 (cf2820 to cf2840, 8053, 8054, button 8057)
  are not on the way to the door; tower 2 was entered, tower 3 not (below).
- **Tower 2, entered (`.work/tools/ending/side.py`, save `tw_2a`):** the hall's floors are islands joined only by rooms: from
  the middle bridge cf2770's trigger 2 -> the hall at y 40 east (entry 4) -> trigger 5 -> cf2790's top (y 30), the ring with a
  save point and a console.  The console's button ("Yes") lowers the ring around the console (`wa`, map unit 143) from y 30 to
  y 0 in 360 ticks and sets 8050; asked again, it raises it.  She stays on the console's platform (y 29), which is not part of
  the ring: `player.setID(2)` gives her the room's walk-mesh part 2, where the ring joins the bottom's floor and the top keeps
  only the spoke from the console to door 4 (trigger 4, to cf2870).  Seen on both builds (`.work/tools/ending/ring_check.py`,
  `.work/shots/ending/ring_descent_ours7.png`): the ring goes down, and she walks the spoke out to cf2870.  An earlier "boxed
  in" was the harness': `nav` planned over all of a room's walk-mesh parts merged; it now takes only hers (`data_header`, as
  `Get_Height` does).  Every function on the way (the unit's peer, `setTranslate`, `MAP_updateUnitPartsSequence`, `setID`,
  `UnduCheck`) is C that builds the PS2's own bytes.  cf2790's trigger 1 -> cf2800, the stairs round the shaft: its floors
  are pieces joined only by ladders, the top's west end -0- the y-20 east walk -3- y 10 -4- y 0 (ladder 2 joins y 10 to a
  y-20 piece of its own with trigger 4).  `nav.ladder` takes each (it had only met a soldier on the way to ladder 0, a fight);
  cf2800's trigger 5 -> cf2790's bottom (legs `tw_2b` to `tw_2d` in `.work/tools/ending/side.py`).  There, with the ring up,
  the outer floor does not reach the middle, where the bottom's button and the two breakables (units 81, 248: 8051, 8052)
  that hide the boss are: the ring must be down first.  Down, the top keeps only the console's spoke to door 4 -> the hall's
  west bridge (y 40), whose other door (8) is tower 3's cf2820.  Tower 3: cf2820 (a turning lift, 8053) -> trigger 2 ->
  cf2830 at y 18, a ledge with only its way back; the room is a puzzle of box stacks (units 10, 27 to 31 right, 86 to 91 left:
  three or six gone move the walls tA to tD and her walk-mesh part) and a drop (box 14, unit 109 on another ledge, then
  event 0's "Yes").  cf2820's trigger 3 -> the hall's entry 12, an island with only that door (the hall's lifts not tried).
  Both towers were then played through (next item).
- **Towers 2 and 3 played as a published walkthrough has them (hand-in `towers3`, legs `tw_2t` to `tw_3g` in
  `.work/tools/ending/side.py`, `one_hit` on, events skipped):** cf2800's ladders 2 and 4 down, cf2790's bottom by its middle
  door, the bottom's button (locator 0): the ring down (8050).  There the button's spoke is a piece of its own; the two cells
  are reached through cf2800's lower-right door (unit 248, joined to the middle's right half) and lower-left door (unit 81, the
  left half): both gone, the boss film; crossing event 3 (a line at z 8) starts the fight, won (8092).  cf2790's trigger 11
  -> the hall's floor 18 south: button 8056 (bridge h2), then the lift pad (event 2, a square: it asks "Operate the elevator?"
  as she steps on it, no button) to y 40 (8058) -> door 8 -> cf2820 -> cf2830.  cf2830: one shot takes a stack's lowest box,
  the rest falls one down, so three gone put the plank on top at y 6 and six at y 0, the walkthrough's bridges.  Ladder 2 to
  y 6, the right stack's top three (the barrel by them broken), ladder 2 down, its other three (plank at y 0, joined to the
  middle) -> the south stairs out and back in (the boxes are back) -> ladder 1 to y 6, the left stack's top three, across,
  ladder 0 down -> trigger 2 -> cf2840.  cf2840 (the music room): again a shot takes a pillar's lowest segment; 1 of the
  right pillar (x 4, green), 3 of the left (x -4, blue), 4 of the back (z -9, red) open the door (`hantei`'s counts, 8054)
  -> trigger 2 -> the hall's west path (y 18): button 8057 (bridge h3) -> trigger 9 -> cf2820's foot, its lift (8053) to y 30
  -> trigger 3 -> the hall at y 40 by h3 -> the middle elevator (event 4, a square that asks) down -> event 10 (CIRCLE: from
  0.7 off its line it works, from 1.0 not) with MOMO not in the line -> 376 -> a film, ev3471, the fight in cf9022, ev3480
  -> cf2710 (point 382).  Seen: every room, both fights, each lift and door the walkthrough names.  No game fault on the way;
  what went wrong was the harness's: the walker presses CIRCLE when held up, which takes a pad's "Yes" (the lift rode twice);
  a shooter that counted by unit id broke too many segments; a save on a lift or in cf2830 loads with her at the lift's foot
  or inside a box that is back (the room keeps its boxes only while she is in it; only save-anywhere can make such a save),
  so those rooms are played door to door in one leg.  Segment Address 12 (cf2790 y 20, leg `end_tw_sa12`, hand-in `end1`):
  its door (event 1) is found (3212), then with Decoder 12 held (3232, from earlier in the game) decoded (3292), opens to
  CIRCLE, and trigger 7 leads into cf2810.  cf2810 (leg `end_tw_sa12b`, hand-in `end2`) is one small room: its box at
  (0, 0, -5) holds the W Hammer Rod (3252); out by trigger 1.  cf2830's hidden room (leg `end_tw_3h`, `end2`, door to door
  from `end_tw_3b`'s end): tw_3c's way to the third section, up ladder 0 to the west bridge at y 18, its barrel (126) and
  box 14 (unit 109, sets `rakka`, a variable for this visit only); then the hole beside it (event 0, needs y >= 15 and
  `rakka`) asks "Jump down?", and Yes drops her into the room at y 12; its chest (unit 28677) is Decoder 17 (3237); box 13
  (unit 108) opens ladder 1's top (8100; before it "something above" stops her going up) and calls box 13's enemy; down
  ladder 1, out by the stairs.  No game fault on the way.  Not looked for: the Field Ring from cf2830's barrel in the items.
- **A room part with no camera area:** besides `GetNearestCenter`, `CameraType0` (`src/main/game_camera.c`) walked the walk
  mesh's answer for a missing area; both keep what they have now.  The other callers of `UnduDataGetHeader` (camera, map, sound,
  fog, event lines, light, enemies, free camera) test the header or hand it to `UnduCheck`, which takes NULL.  Of the ~200 rooms
  played, only cf2720 (the weight lift) has a part with no area; the drops from cf2740 and cf2770 onto it play.
- **Crash, cured:** in cf2740, walking down to its drop after a fight, signal 11 at address 4: `GetNearestCenter`
  (`src/main/game_camera.c`) read a camera area the spot does not have (NULL; the PS2 read its kernel's low memory there).  It
  keeps the centre it has now.
- A save made on the hall's floor 0 (the door's) loads with the middle elevator back at y 40 (ST2870 init) and her not free:
  only save-anywhere can make one; the leg rides down and goes through the door in one go.
- **Crash, cured:** in the hangar with the third-person camera, signal 11 at vblank ~1400.  The x32 heap gave every block of
  59 441 to 65 520 bytes from its largest class (59 456): the minimap's read of `MC_UTA09.id` (61 456 bytes) ran over the
  camera's wall table (64 236) next to it.  Cured in `port/x32/host/host_heap.c` (such blocks are page runs now).

**The Proto Merkabah (points 390 to 399): plays through** (legs `pm_board` to `pm_end`, `one_hit` on): the gangway (cf3030) ->
cf3040's platforms -> cf3050 -> cf3080's east half (the soldiers) -> cf3050's stairs -> cf3120 -> cf3060 -> cf3080's west half,
the switch (3089, the bulkhead down) -> cf3120's north door -> cf3130, "Would you like to jump down?" (3150), the pit's fight,
its ladder -> cf3140 (the talk 3140, "Remove the lock?" 3086) -> cf3010 -> cf3150, MOMO (ev3550, 391) -> the elevator (cf3020)
-> cf3021's four guards (3144 1 to 3, 3149) -> the shaft's bottom -> cf3160 -> cf3170 -> ev3560 -> Albedo (cf9024) -> Sophie
Peithos (cf9025) -> ev3562 -> ev3580 -> the credits (ev3581) -> ev3583 -> "TO BE CONTINUED" (cf9998) -> the story's save screen
("You have finished the story."), saved.  Each fight and the last scenes had a few pictures with the owner's look (new engine,
third person, 16:9; the films 4:3 between bars, as made): `.work/shots/ending/end_sheet3.png`.  No game fault on the way.
- How the rooms hang together, which the map does not show: cf3070, cf3080 and cf3090 are each two rooms, the east half on cf3050's
  stairs, the west half on cf3060's; cf3120 joins the two shafts.  The stairs are switchbacks (landings every 5 m).  Doors of
  type 4 open only with CIRCLE before them (cf3080 to cf3050, cf3120's north door).  At the pit ladder's top a sideways push steps
  her off.  cf3020's elevator line lies in a console (CIRCLE).
- Not played (optional): cf3070's Realian data (3141), cf3090's monitoring room (3143, Segment Address 17, the shutter's
  switch 3085), cf3140's Segment Address 6 (3206).  The Log's goal stays "The Proto Merkabah" all the way (not compared with
  the original).

**The last two fights without `one_hit`** (`.work/tools/ending/fights.py`, from `pm_3170`, the owner's party at levels 37 to
40, Original difficulty, the game's own auto battle, battle speed normal): each run ends after 120 s, before the fight does.
Albedo (7400 HP) was at 3269 after ~29 000 vblanks, the party up (Shion down once); Sophie Peithos (16 000) at 12 365, her HP
still while her Jaldabaoth (1200 each) are up.  At ~170 HP per 1000 vblanks that is ~50 000 and ~80 000 vblanks, both
likely won.  Every phase seen looked right (models, effects, HUD, the Tech menu; pictures `.work/shots/ending/albedo_sheet2.png`,
`sophie_sheet1.png`); one of Sophie's attacks is a big dark sphere with the party seen through it, not compared with the PS2.
The auto battle's turns lean on Defend, Recover and items (Shion: 7 items in one run), few attacks.
- **Crash, cured (hand-in `albedo`):** with `battle_speed = fastest`, 2 of 4 runs ended at Albedo's attack tid 538 with "call
  through a bad function pointer 0x3f800000" in `scParseScript` (`src/main/sc_get.c`, `_scFuncHandler[cmd]`).  A fight loads
  each attack's effect into one buffer (the battle image, mapper 14; `svFileLoadScript`) as soon as the effect before it is
  done (`sefIsFinishEffect2`: its schedulers).  The task of that effect's script which waited for them (Albedo's 2152, wait
  kind "effect", at pc 12) reads its last commands one tick later.  The PS2's disc took frames to fill the buffer; the port's
  read is done at the CD thread's next turn (`runtime/disc.c`), which can come first, and the task reads the new file as its
  script: for tid 538's effect (2425) a command past the table, for the others any command.  Traced: in a run at fastest a
  buffer was refilled under a waiting task once (with the fix, none in 47 refills).  Now the load also waits for the old effect's script tasks
  (`scEffectScriptRunning`, through the game's own load queue, so the fight waits as it does for the effect; a task still
  there after 120 ticks is ended, never seen).  The same can happen at normal speed: the order of the CD thread and the game's
  step does not depend on the speed.  Every attack of every fight whose effect is not already loaded goes this way (the
  effects of cf files load into buffers of their own, blocking).  Proof: `.work/tools/ending/proof538.sh` (three fights at
  once): 16 runs at fastest, 10 tid 538s, no crash, the 120-tick end never reached (`.work/ending/proof538/`); Sophie Peithos
  at fastest (her own effects, tids 491 and 499) once, no crash.  The auto battle lost Albedo twice in those 16 (a tid 535 with
  three criticals; a wipe).

**New Game+ from the story's save (`pm_end`):** `.work/tools/ending/ng_check.py` starts it with keep 0, 127 and 96; each reaches
ev1010.  Keep 0: all the disc's.  Keep 127: levels 39, 39, 40, 37, 37, 37, growth, items, money (11 027), cards and records,
the A.G.W.S. but their HP/EP (filled at the first field frame); of the Segment Addresses taken, 22 and 26 (mask 0x0220 of the
save's 0x02a3), as the page says (the story's 17, 18 and 24 are not kept).  Keep 96: cards and records only.  Pictures `.work/shots/ending/ng_keep*_ev1010.png`.

## 0b. The ending, the defeat screen, hours 6 to 40 (2026-12-25, on Linux with the owner's settings: engine new, camera free, frame rate display)

**The ending: works.**  Save 13 of the card, then `--go ev3560 --strong` (every fight helped through memory), with every event and film played:
Albedo won, Sophie Peithos won, ev3562, ev3580, the credits film ev3581 (about 24 000 vblanks) to its end, "TO BE CONTINUED", then the
save screen opens by itself ("You have finished the story. Clear data keeps a record of your playthrough."), New save: 40 -> 41,
then the title.  Loading that save is refused with "Clear data: made after the ending, it cannot be continued." That is intended: the PS2
keeps it for Episode II.  Script: `.work/tools/late/ending.py`.  Pictures: `.work/shots/late/late_end2_*`.
- **Fault, new engine only:** in the credits film there is a line the full height of the picture at the film's right edge (x 1118 of 1280:
  grey 206 where the film is black, 220 where its neighbours are 150), and a fainter one at its left (x 160: 80 against 17).  Other
  films show the same column dark (3 against 30 to 60).  With `renderer.engine = old` neither line appears (same run, `late_endold_*`).  Repaired on 2026-12-25 (`ENGINE.md`, How a picture comes about).
- The player program's "the camera knows no room" in cf9998 ("TO BE CONTINUED") is a false alarm: there is no room there.

**The defeat screen: works**, by keys and by the mouse (through the renderer's MOVE / CLICK hook; `.work/tools/late/defeat.py`, the Albedo
fight lost through memory).  Hovering only lights a row; a click chooses one; a click on the chosen row is OK.  Try again: the same fight
starts again.  Load game: the load screen opens, and Back returns to the defeat screen.  Quit to title: the title.  By keys: DOWN to Load game,
CIRCLE, a save, OK: the game is back in cf3020 and she walks.  Not tried: "Change equipment first", or a real pointer in a window.

**Hours 6 to 40: nine short sessions with no crash, no freeze, nobody stuck, no broken text and no error in the log.**  60 game minutes each
(30 for the first two), 3 to 8 minutes of real time (`.work/tools/late/lane.sh`):

| save | where | scenes |
|---|---|---|
| 21 | Woglinde wreck, A.G.W.S. fight, cf1040 | 8 |
| 5 | cf1490 Song of Nephilim, Oudogogue (lost once, then went on) | 7 |
| 15 | U-TIC battleship, Elsa, Durandal | 35 |
| 28 | Kukai Foundation, Durandal, Elsa, cf2450 | 46 |
| 9 | Durandal, Kukai (beach, streets, simulator) | 24 |
| 11 | Elsa, ev3160 to ev3210, Kasa | 23 |
| 32 | cf0520, Elsa, ev2100 to ev2131 | 20 |
| 20 | ev3000 to ev3050, the Durandal, Elsa | 37 |

The only findings: black sky above the camera in Kukai (cf2030 looking up, cf2160 out of a door at the sea at night, cf2210 again).
This may be intended; it is for the camera's rooms.  Also known: cf1751 (25 %).  Session 32: in cf0550 at (-6.42, 0, 17.0),
yaw -2.10, the camera stayed at her head (0.43 of 3.20 m) for over 4 s (`.work/play/late_32/wrong_001_*`).  Until today the player program read no log on Linux, because the game writes `stdout.txt`
there, not `xsg.log` (fixed in wingame.py).  So sessions 21, 5 and 15 had no log check.

## 0a. Where it stands (2026-12-24, 23:58; paused on the owner's word)

**Broken for a player, and cured:** cf1059, U-TIC battleship through the E.V.S.: the slot for the U-TIC Card left "Use the U-TIC Card?" on the screen for good, no Yes or No (seen on
out-fast2, `.work/p8/x11_before_stuck.png`).  The game's own script leaves `/[waitkey(64)]/[close()]` off that text; the first visit (st1050) has it.  Of 1406 waits for a window in all
386 scene scripts it is the only one.  Cure: `src/main/window.c` EndCardQuestion, `#ifdef PORT_HOST`, scene 1059 only; ps2same.py 0 differ.  Shared build **`.work/out-fast3`**: question,
Yes, the door opens, he walks through to cf1119, with pages that turn by themselves; No (on the private build with the same file) leaves it shut and him free.

**Small things, not changed**
- Looking up as far as it goes there is black instead of a ceiling: cf0820 (31 %), cf1751 (27 %), cf3070 (28 %), perhaps cf2210 (31 %, may be night sky).  Done 2026-12-25: those rooms have
  no ceiling, hidden or not (cf2210: night sky); the camera no longer tilts up further than where more is empty than looking straight on.  Walking with it held up: cf3070 14 % at worst, cf1751 10 %.
- The menu waits for an autosave that is being written (`pm_save.c` job_end, by design): 119 saves, median 24 ms, once 1.06 s on a busy PC.
- After a trap in the field the PS2's lettering "FIELD / SLOW, BATTLE / CRITICAL" stands over the new battle display (`.work/p8/trap.png`).

**Looked at, not broken**
- Beach cf2020: quicksave and autosave made there, loaded "where it was made" and "at the room entrance"; the quicksave also from the title of a new process: she walks, leaves, walks on.
- cf0810 platform, cf0820, cf0120, cf0324, cf2210: my player program (its teleport broke the walking, crates not shot, a shutter shut by itself), not the game.
- A.G.W.S. Battle, Xenocard, casino (slot machine, poker), started by their passports: start, play, end, and give the field back.  Drill: starts, plays, ends; the hall's EXIT sign asks and leads back to where the passport was used (x_20).
- Pauses over 0.25 s: mostly the busy PC (89 to 100 % at 13 of 14 in one session, our processes idle).
- 12 sessions of 35 to 41 minutes, one of 30, two shorter: no crash, no freeze of the program, no growing memory.
- The film after cf2130's Launch Pad (save 7, ev3368) with `engine = new` (2026-12-25): the film from the second vblank of its first picture on, no
  "[fx] ... cannot be drawn" (`.work/shots/bugs/ffilm_new_sheet.png`).  Not looked at again with the other renderers.

**Not reached**
- **The credits and the clear save.**  Jumped from save 13 to ev3560: Albedo won, the last fight (Sophie Peithos) lost, then on in the last dungeon (cf3010 to cf3150) until the time was up.
- Sessions from saves 21, 15, 5, 20, 11, 28, 9, 13 and the rest of 32: 12 to 39 hours into the game are thinly played (only 38, 7 and the run above).

The queue as it was: `.work/p8/todo_paused`.  Notes: `.work/p8/notes.md`.

---

## 0. The slow motion is cured: build `.work/out-fast2` (2026-12-24, 20:30)

Ready for the owner.  Not `out-fast1`: there the camera rose too late when she backs to a wall.

**Real 60 a second, `frame_rate = display`, CPU ms a vblank of the game's thread** (`.work/p9/fin.txt`, pictures `fast2_four.jpg`)

| room | pace | stands | turns | runs | worst |
|---|---|---|---|---|---|
| cf0010 | 60.0 (was 18) | 2.3 | 3.6 | 3.6 | 4.8 |
| cf1490 | 60.0 | 1.5 | 1.8 | 1.6 | 2.3 |
| cf0520 | 60.0 | 2.5 | 2.6 | 2.9 | 3.4 |
| cf0230 | 60.1 | 2.9 | 2.6 | 2.6 (very short: a fight began) | 3.4 |

**All rooms** (`costsum.py cost`, build p9d, before the signs and the last change of the wait): 186 of 187 maps, cf1891 cannot be entered.
Average of the first 182: 2.2 / 2.2 / 2.3.  All hold 60 (cf0160 once 52.3, then 60.0 twice).  8 ms holds inside every room; the moments over it are doors
and events that begin.  4 ms on average is missed in about a dozen rooms, by 1.4 ms at most: cf2210 5.4, cf2510 5.0, cf0030 5.0, cf2500 4.5,
cf2450 4.4, cf0010 4.2 (build p9e, one of standing / turning / running).  The same rooms with the fixed camera: 1.7 to 3.7.  What is left is drawing (the VIF and VU1
code), not the camera's questions.

**The same to the bit**
- Every sweep and ray asked of the old and the new code side by side in the game: 186 maps, 3.4 million sweeps, 4.2 million rays, 0 differences.
- The same presses in out-play9 and in the new code, xsg_freecam_info and HudLook: the camera itself never differs.  One exception, in
  rooms with open sides: cells of HudLook.reach by up to 4 last places (0.001 mm); the compiler puts reach() into place(), and x87 rounds
  there by what is around it.
- out-play9 differs from itself when a room begins one vblank later (her breath): compare only runs with the same `xsg_room_frame`.

**The height that jumped** had two causes:
- her breath: the highest joint moves by millimetres, and the ball grazes an edge at one time and passes it at the next (`tall`);
- the signs of save points and shops: with every turn they pushed the camera away, to 5 cm from her head (`Turns`).  They no longer stop it.

| place | before | now |
|---|---|---|
| cf0180 (two pitches), cf2110 | 1, 5, 2 | 0, 0, 0 (camscan.py, out-fast2) |
| cf0370 save point | 135 | 0 |
| cf0520 shop | 127 | 0 |
| cf0050, cf0230, cf0520 | 11, 6, 3 | 0, 0, 0 |

A scan of 50 places near walls in 17 rooms found jumps at the two signs only, before they were dealt with.  Backing to a wall: as high and as soon as in
out-play9 (14 places in 4 rooms).  finalcheck.py (build p9e, before the last change of the wait): 186 rooms, 1855 views each, empty over 2 % 94 -> 96,
over 15 % 33 -> 34, flicker the same in sum.

**Open: a hitch at some doors.**  When a room is entered `freecam_patch.cpp xsg_patch_build` takes 111 ms in cf1430, 56 in cf1440, 42 in cf2800, 14
in cf1210: it decodes the room's blocks anew for every piece and every repeat of it.  Everything else about reading a room: 12 to 21 ms.  Cure: decode
a block once, leave out pieces whose box it does not touch.  Not begun, not my file.

**Done 2026-12-25.**  It is so now, with the same bytes as before in 75 of the 79 patched rooms compared (the other four not reached): cf1430 1.7 ms instead of 80,
cf1800 11 instead of 330.  The rest of reading a room is spread over the next two frames, 7 and 3 ms at most; those three frames are under the cross-fade
from the last room, with the game's camera.  Climbing down a ladder tried too (cf0230, cf2480): goes, and the camera stays at her back.

**Changed:** `port/runtime/freecam.c`, `freecam.h`, `freecam_walls.cpp`, two paragraphs in `port/docs/CAMERA.md`; for the player `port/tools/agent/{playthrough,nav,procstat}.py`
(tests/test_playthrough.py passes).  `src/` untouched, ps2same.py: 0 differ.

**Next:** the long sessions, on out-fast2.  Nothing of them has been played yet.

---
# Playing the whole game with the owner's settings (out-play8)

## 1. SERIOUS: the third-person camera makes the game run in slow motion (cf0010: a third of its speed)

Not a freeze: everything goes on, but too slowly. Save 22 (cf0010, MC_VOK01), `game.fps_limit = 60`, owner's settings:

| camera | standing |
|---|---|
| fixed | 60.0 vblanks a second (also turning and running) |
| free | **18.3 vblanks a second** (turning and running with it: not measured, the run was cut off) |

Raw output: `.work/p8/pace_22.txt`, `.work/runs/pace_11160/xsg.log` (and a first run that shows the same, `pace_10848`).

It is computing time of the game process, on one thread. A vblank has 16.7 ms; measured uncapped, CPU ms a vblank while she
stands / runs / turns, `frame_rate = 120` (`.work/p8/cost_a.txt`, `cost_b.txt`):

| save | room | fixed, runs | free, stands / runs / turns |
|---|---|---|---|
| 5 | cf1490 MC_GNU09 | 1.4 | 14.3 / **21.5** / **25.3** |
| 36 | cf0520 MC_ELS02 | 2.3 | **20.6** / **17.2** / **17.8** |
| 38 | cf0521 MC_ELS02 | 2.5 | **18.6** / 8.8 / 4.2 |
| 32, 34 | cf0520 MC_ELS02 | 2.1 | 15.8 / 14.5 / 13.9 |
| 9 | cf1210 MC_KOU01 | 4.0 | 12.0 / 13.1 / 13.0 |
| 26, 24, 7, 13, 28, 17, 15 | the others | 1.0 to 2.6 | 6.4 to 12.2 |

Bold: more than a vblank has, so slower than it should be. Save 21 (ev2310) is a cutscene, the camera is not on there.

How sure: test games run at idle priority on four logical processors, the owner's does not. The fixed camera keeps 60 under
the same conditions, so that is not the cause, but his own figure may be somewhat better. Not measured on his game.

### Cause

The wall sweeps of the camera (`port/runtime/freecam_walls.cpp`: `Sweep::Hit` line 113, `Tree` 148). cf0010, CPU ms a vblank
(`.work/p8/cost_22_prof.txt`):

| | stands | runs | turns |
|---|---|---|---|
| camera free, `display.frame_rate = original` | 14.6 | 14.8 | 13.0 |
| camera free, `display.frame_rate = 120` | 39.0 | 38.5 | 41.3 |

With 120, 85 % of the thread's time is in `Hit`, `Edge` and `sqrtf`. Two things add up:

1. `freecam.c publish` (486, called at 611) fills the table for the pictures in between, 13 x 5 directions, every time the
   camera runs. Each is a whole `place()` (325): two sweeps, up to four where the room is open. This is the 24 ms between
   the two rows. The first of the two sweeps, up over her head, is the same for all 65.
2. Without that the camera still takes most of a vblank here: `measure` (363) looks in up to 4 directions with 45 rays each,
   `tilt` (434) and `feel` (291) come on top. A ray of `nothing` (308) only asks whether anything is there at all, but looks
   for the nearest wall over 1000 m.

### What I would do (not begun)

All in `freecam.c` and `freecam_walls.cpp`, with the same results to the bit, which can be checked by playing the same
presses with both builds and comparing `xsg_freecam_info` and `HudLook.reach`:
- the sweep over her head once for the whole table;
- `nothing`: stop at the first thing hit; `Tree`: the nearer box first; a triangle's own box before `Hit`.
If that is not enough, fill the table a part at a time (that does change what the pictures in between see).

Until then: `display.frame_rate = original` brings cf0010 to about 15 ms, just inside a vblank. Not tried at 60, and the other
slow rooms not measured that way.

## State of the job

Interrupted three times by restarts of the T3 server; hardly any of the playing is done.
- Played: save 22 only, 6 minutes of game time (cf0010, cf0239, cf0249, cf0269), 3 battles, 2 of them won when the time was
  up. No crash, no freeze, no other finding.
- Not begun: all other saves, a new game, the ending with credits and clear save, the minigames.
- `playthrough.py --free` now plays with the owner's settings: walks by the third-person camera, turns it now and then, lets pages
  turn by themselves, writes slow steps to `gaps.jsonl`, checks that the camera is not at her head or looking at nothing.
  Changed: `port/tools/agent/{playthrough,nav,procstat}.py`. `tests/test_playthrough.py` has NOT been run since.
- Its finding "it stood still 10.1 s" is misleading: that is this slow motion summed up over 238 vblanks, not one gap. To be
  corrected.
