# Disc races: reads that land over memory still in use

The PS2's drive took frames for a file: about 130 ms to seek and 4 MB/s after that. The port's reads land as soon as they
are asked for (`runtime/disc.c`), and the CD thread takes the next queued file in the same turn (`xsg_cd_more`, ENGINE.md).
Where the game starts a read into a buffer whose old contents something still uses, the slow drive hid it and the port
shows it. Two were found one by one:

| hand-in | the read | over what | fixed by |
|---|---|---|---|
| `sound3` | a fight's effect sound banks (`so.bin`, `km.bin`, `dataFileLoadNB`) | the fight music's wave bank, still going over to the sound chip in 64 KiB pieces | `SsdAddWaveData` sends the whole bank before it returns (STAGE10_SOUND.md §3) |
| `albedo` | the next attack's effect (`svFileLoadScript`, battle image 14) | the old effect's script, whose task still had its last commands to run | the load also waits for that script's tasks (`scEffectScriptRunning`, spec/PLAY8.md) |

## Every read that does not stop the game

All of them go through `xglCdReadFilePart` (`src/main/xgl_cd.c`) with mode bit 1. The full list of call sites is in
`.work/tools/sound2/race_reads.md`. They fall into these groups:

| group | what it reads, and where to | who may still read that memory | what the game waits for before it reads |
|---|---|---|---|
| fight setup (ov01 `dataFileLoadNB`: `entryPhase*`, `scenarioBatExecPhase*`) | units' models, textures, motions, weapons, sound banks, the music, the map, into the fight's slots | the sound chip's upload of a bank (sound3), a unit still drawn, a motion still played | each phase waits for its own reads only (`dataCdSync() <= D_00A5A214`, the count when it began); the reads of the phases before it may still be going |
| a unit joins or changes during a fight (`unitLoad`, `unitCmdUnitChange`, `unitCmdReadWait`) | the unit's files, its sound effects | the unit it replaces | `dataCdSync()` |
| a transformation (`specHensinProc`) | a new map, a film | the old map, still drawn until the film covers it | `dataCdSync()` |
| an attack's effect (`svFileLoadScript`) | the effect into the battle image (mapper 14) | the old effect's schedulers and script tasks (albedo) | `sefIsFinishEffect2`, and now `scEffectScriptRunning` |
| weapon and combo effects (`sresLoadBattleData`) | `_srsMemRes` weapon and combo slots | a weapon effect still playing | the load queue's own count |
| menus (`MenuLoadFile`: window textures, models, the shop, the file screen, map texts) | the menu's buffers | the menu drawn from the last contents | `MenuLoadSync()` (`MenuLoadCount`, counted from when a read starts, not from when it is queued) |
| the font (`MenuFontLoad(1, 1)`, `xglFontLoad(1, 1)` at the title) | the font buffer `FS` | text drawn with the font before | `MenuLoadSync()`; the title waits on its own |
| the next scene, read ahead at a save point (`GameResourcePreLoad`) | the scene's text and archive, at the top of main memory | nothing of the scene in play | read before the scene changes |
| the A.G.W.S. Battle minigame (ov12 `_JobLoad`) | the robots' files, one after the other | the robot shown before | `_ReadCallback` |

Films and streamed sounds read into rings of their own (`sceCdSt*`), not into the game's buffers, and are not in this list.
Blocking reads stop the game until they are in, so they can only race with what goes on without it: the sound chip's
uploads and the renderer.

## The check: `[debug] disc_race`

`port/runtime/disc_race.c`, off by default (nothing of it runs then). With `1`, every read is compared, when it lands, with
what still uses the memory it lands in, and one `[race]` line is logged for each hit:

* **a wave bank not yet sent to the sound chip** (`RssdWork`'s upload, `src/main/ssd_1.c xsg_ssd_sending`);
* **a script task still running** whose program counter lies in it (`src/main/sc_get.c xsg_sc_tasks_in`);
* **pages drawn in the last 4 vblanks**, by meshes and texture sets of the new engine (`eg_game.cpp`) and by DMA data
  (`gs_bridge.cpp Deliver`);
* **drawn again after it landed**: the same object (address, size and kind) drawn from it just before the read and again
  in the 30 vblanks after it, with the read having changed its bytes: the old picture still in use.

  These two count for queued reads only. A blocking read stops the game, which drew the old contents just before it and
  draws what it read just after it by design: a room's files over the last room's, the same object in a new room on the
  same map (whose bytes the game had changed after the first load).
* **the read queue full**: see below; the line says where a PS2 would have lost the files.

With `2`, a queued read also lands only after the time a PS2's drive would take (8 vblanks and 4 MB/s, one file at a
time); blocking reads stay immediate. What changes between `1` and `2` is suspect.

The test driver (`port/tools/agent/wingame.py`) starts every run with `1` unless the run sets it: each `[race]` line is
written to the run's stderr when it comes and again at the end, where the first is repeated with the run's folder. Unlike
the PS2 graphics chip's fallback it does not end the run: a line can be a PS2-pace effect (below) or a fault worth a look,
and the run's own checks should still finish. Its cost in a fight, measured with a timer around both calls: about 1000
`xsg_race_drawn` calls per vblank, 25 to 33 ms of one core per 10 s (0.3 %, half of it the timer itself), the landings a
few milliseconds a run; 80 KB of tables. Off, it is a load and a branch per mesh, texture set and DMA packet.

## The read queue

The CD thread's ring holds 31 waiting files; on a PS2 a 32nd made it look empty and all of them were never read, and
whoever waited for them waited forever. At a PS2's pace (`2`) the deepest it was seen is 16: an A.G.W.S. coming into
Albedo's fight (cf9024) puts its model, textures, motions and sounds in at once; a fight's start puts 5. A mod with bigger
units, or more of them at once, could fill it, so in the port a file past 31 waits in a list of 96 of its own
(`xgl_cd.c cd_spill`) and goes into the ring as it drains, in order; `xglCdReadCancel` empties both. Only past 127
waiting is a file lost, with a `[cd]` line. Tried with the ring cut to 3 for a test build: the battle_boss fight put 3 files
in the list and read them all in order.

## What it found (2026-12-26)

With both fixes taken out for a test build, `1` logged sound3 at once in every fight: in the battle_win fight `so.bin` and
`km.bin` over 923 072 and 792 000 bytes of BATTLE2.SWD still to go, and in Albedo's fight (cf9024, from the story's save
`pm_3170`, battle speed fastest, twice) `km.bin` and `cs.bin` the same way. Albedo's own race did not come up in five of his
fights at fastest without its fix (it took about one in a run before): no effect script was running at any landing. So
the script check has not been seen to hit; it reads a task's commands where `scGetCmdScript` does (its data table plus
twice the program counter).

With the fixes, nothing was logged in: the battle_win fight, ev1030 and the field after it (cf0251), in both modes; the
battle_boss test fight with the auto battle; Albedo's fight at fastest in both modes (49 and 38 attacks); the Simeon test
fight (cf9022) with Shion and chaos boarding their A.G.W.S. and using its weapons; the camp menu opened just after a room
change (the `menu` room); two room changes in a row (the field test room, then cf0210); the A.G.W.S. Battle. Between `1`
and `2` only the timing changed there (ev1030 came 40 vblanks later). Before they counted queued reads only, the drawing
checks hit only blocking reads.

Leaving an A.G.W.S. again (Shion and chaos, Simeon test fight, both modes): nothing. A transformation: no fight in the
saves at hand has one (techs 0x254 and 0x257, only MOMO's, films `momo_a`/`momo_b`), so a test build sent MOMO's turn in
the Simeon test fight through `specHensinProc`: out, the film (its decoder works in the map's memory, which is why the
map is read again after it; the film ended at once in these runs), the map read with the map and units hidden, the wait
for it, back. Nothing in either mode; at a PS2's pace it waited about 40 frames for the map, as it should.

At a PS2's pace (`2`) only, a fight's map (`map040.bin`, `map051.bin`, `map007.bin`) lands over the room's map while the
room's textures are still drawn, for 2 vblanks: in the battle_boss and Simeon test fights and in Albedo's fight at normal
speed (not at fastest). With `1` it never came up, so the port as played does not show it; a PS2 would
draw the last 2 frames of the change to the fight from a half-read map, under the change's own effect. Not looked at on a
picture.

Not checked: the story's A.G.W.S. fight in cf1030 (the room was reached from `hunt_agws` but its fight did not start in a
run's time), motions still played (the game reads them itself, nothing marks them), and Windows.
