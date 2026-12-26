# Saves (PM_PAGE_SAVE)

Files: `port/runtime/pcmenu/pm_save.h` (file format, snapshot, ops, functions for the lead), `pm_save.c`,
`port/tools/agent/tests/test_pm_save.py`.

**State of checking.** Run in the real game on Windows, headless (`.work/tools/save2.py` to `save11.py`, helpers in
`save_lib.py`); the results are in the report of 2026-12-24. Compared before and after a load: scene, position, direction, money,
all story flags, the party's records and order, items and equipment. Not run: Linux, a real disk that is slow or full, and the
system's file dialogs and "Open folder", which a headless run cannot open.

## 1. What a PS2 save is

0x163B0 bytes = `SaveData` (file.c:66-172, 563-607; game.c:677-826). Offsets used:

| offset | what |
|---|---|
| 0x00 / 0x08 | version, must be 3 / checksum: sum of `byte * index + 0x7CA`, its own 8 bytes as 0 (file.c:149) |
| 0x10 / 0x14 | times saved / times saved on map 10 (ending) |
| 0x60 / 0x68 | clock when saved / play time (a date: day 1 = 0 days; capped at 99:59:59, party.c:690) |
| 0x74, 0x10000 bytes | all story flags (xgl_flags.c) |
| 0x10078 | party state: friends, attack slots, leader, techs, skills |
| 0x10200 / 0x10230 / 0x10240 | scene id / player position / rotation |
| 0x10250 / 0x10252 | map number / part 1..3 (scenario from 0, 101, 301) |
| 0x10254, 0x1025C, 0x10304 | menu data, U.M.N. work, mail |
| 0x10404 | 33 x 0x180 character records (`orgData`), then 16 x 0xA8 (`plChaData`), the five item boxes, money at 0x15088 |
| 0x15390, 0x1000 bytes | the picture, a 128 x 112 JPEG |
| 0x16390.. | return point of a U.M.N. / EVS visit (scene, position) |

Saving (file.c:563): `GameStateSave()` first copied the player's position to `GameLoopState+0x200` (game.c:2475), then
`FileSaveDataPush` = `GamePushSaveDataUser` + picture + map + part + count + play time + clock + checksum.

Loading (file.c:3281, title.c:665-672, game.c:2668-2694): SaveData is replaced; `FileVersionCheck` is **empty** in the
US version (file.c:109), so there is no upgrade step; `Title()` sets `kindDetail` (GameLoopState+0x0E) to 1; `Game()`
then runs `GamePopSaveDataUser`, enters the scene like any scene change and puts the player at the saved position.
U.M.N. data needs nothing extra, it lives in SaveData.

List rules kept: version other than 3 or bad checksum = "Corrupt data" (file.c:213); clear data (map 10) can be listed
and written over but not loaded (file.c:2882).

Fixed on the way: the PS2 counted the time on the load screen as play time (the clock starts in `TitleGameInit`); a load
now restarts it (`PartyTimePauseEnd`).

## 2. When can a save be made?

A save holds **scene, position, rotation, flags, party, items**. It does not hold: which door the room was entered by, the
camera, script variables, enemies, broken objects, moving lifts, open windows, running events, battle or minigame state.
On load the room is set up from scratch from the flags.

**So any quiet moment of free walking can be saved and loaded.** Reasons, with confidence:

- *Everything that outlives a room change is in SaveData (about 95 %).* Walking through any door discards the script
  VM, actors, map objects and camera (`jump_sub`, runtime.c:346: `InitCfSystem`, `SCRIPT_reset`, `GameResourceLoad`),
  and a load goes through the same function. In all 386 field scripts: `setEventTimer` and `getRegister` are never used,
  so there is no hidden timer or register to lose.
- *Loading at the door the room was entered by is the same as walking out and in again (about 95 %).* The entrance number
  (GameLoopState+0x52) is what `getEntrance()` returns; 385 scripts read it, all in `init`, nearly all only to place the
  player.
- *Loading at the exact position works almost everywhere (about 85-90 %).* That is what the PS2 does, but only at save
  points, where the rooms were tested. The PS2 loads with entrance 0. Known risks:
  - **Lifts**: 31 scenes have one (`initElevator`), back at its starting height after a load. One could be left where it
    does not reach. Such saves default to the entrance.
  - Rooms that differ by entrance (ST1450, ST2500, ST2510, ST2790, ST2870 and their ..9 twins). ST2790 with entrance 5
    clears flag 8050, which moves a platform: hence an exact load must **not** restore the entrance number.
  - Destroyed objects and shutters return; the player could stand in one, and her walk step takes back every step that
    ends in a map unit (`look_at_player.c`), so she would never get out. Checked on every exact load of a save made away
    from a save point (next paragraph).
  - **Figures made only on a first visit.** A room's setup can make people only while a flag is clear that an event of the
    same visit sets; loaded after it, the room has no such figures and a later event of the visit still calls them. The PS2
    read and wrote its low memory there unseen; here the VM has a net (`init_vm.c`, PORT_HOST): a field read on no object
    gives 0, a write is dropped, a native of the figure classes (Chr, Unit, Effect, Window, Menu) is skipped and returns 0,
    one `[vm]` log line per place. Camera's natives and the rest run as before (Camera's are called on no camera all the
    time). Where the event would play to an empty stage and the room cannot be left before it, the save is refused from the
    flag on until the room is left: "You can save again after leaving this room." (`pm_visit.c`, a table of room and flag;
    today cf2020, the Kukai Foundation's café, flag 7123). `.work/tools/middle/noactor_scan.py` lists the rooms of this
    kind; the others reach the same state when the room is left and entered again, so the PS2 ran those calls too.
  - **A room set up as if entered another way.** cf1510, the Cathedral Ship's lift shaft: the lift up from cf1490 (whose
    setup clears flag 8017) sets 8017 on arrival, and a room set up with it set takes the player for one back from cf1520
    below and puts its inner lift at the bottom, out of reach of the top level. A save made up there (above height 100)
    loads with 8017 cleared (`pm_visit.c` `pm_visit_loaded`, called by `pm_save.c` `apply` on the image before the room
    is set up): the room plays her arrival by the lift from cf1490 again, at the foot of the corridor. Found by the
    route, 2026-12-25.

`pm_save_safe()` refuses, in this order: title; battle (kind 5, or one pending at +0x1C); event (kind not 2, event flag,
scene not cfNNNN); menu / minigame flag 0x04000000; the drill rooms cf0140 and cf0160; maps 0..10; room loading or
leaving (0x90000000, `jthreadResetFunc`, CD busy, first 10 frames); what keeps the camp menu shut (game.c:2218: flags
0x238000, 0x100000, talk lock, scene-change timer, window open, status), plus talk flags 0x3000; ladder or being caught
(`enepc+0x3830`); a position that is no number or below the world. A disc swap cannot occur: the US disc is dual-layer and
`GameDiskChange` returns at once (game_disk_change.c:114). Not sure: whether 0x1000 / 0x2000 ever stay set in quiet play;
if so, autosaves would be refused too often, never made wrongly.

What each kind does: **manual** at a save point = the PS2's, exact. Story-break and ending saves (game_over.c:217, :391)
keep the position fields alone, as the PS2 does: they resume in an event. **Autosave** resumes at the entrance.
**Quicksave** resumes at the exact position, in a lift room at the entrance; both can be loaded either way.

**Scene autosave** (`[game] autosave_scenes`, on by default since 2026-12-26; modern menus, not in the Theater or at the title):
every jump into an event (`jump_sub`, an id `0x1NNNNNNN`) saves to `scene.xsgsave`, made as a story-break save is
(`PM_SAVE_CTX_BREAK`, the event id in the image) and marked `PM_SAVEF_SCENE` ("Scene start" in the list). It keeps the
room's entrance as well, which a load puts back, and the map (`SV_MAP`): the load's own jump calls `MapChange2` with the
saved map (`pm_save_scene_jumped`); without it the saves made after the load held the map from before it. A load starts that
scene again from its first line, so a run of cutscenes 10 to 40 minutes long with no field moment between them (ev2380
to ev2402 on the Elsa) can be left and taken up again. The state is taken at the jump; its picture 90 vblanks later,
after the fade (`pm_core.c`, `scene_take`); the writer gives the picture up if anything waits for it or after 3 s, and
the next jump ends the job first. No toast. A scene that goes on with the room's music (destination flag 0x10000) keeps
the music's file names in the header (`PmSaveMusic`), and a load starts them again (`pm_scene_music.c`). After a scene
save the room's autosave no longer waits out its minute: Continue is then the field the scene ended in.

Checked before it was turned on (`.work/tools/digplay2/`, 2026-12-26):
- Every event of the story (181), each jumped into and played to the next scene, then its scene save loaded and played
  again (`scenecheck.py`, `[debug] scene_probe`): the save images at the next scene are the same byte for byte
  (flags, party, place, items, characters, money), and the load's own save equals the one loaded. Not equal at first:
  the map (fixed above). Two events lead on by play, not by the save: ev2540 (a roaming enemy, a fight or not) and
  ev3470 (to cf2860 in both runs). The last scenes before the clear data load and go on (ev3562 to ev3580).
- Reached from a fight (cf9004, then ev1381; `--after`): the same at the next scene. Music: ev1902 to cf0411 keeps
  VOK3, and so does its load.
- Half a second into a scene (`edge.py`): a load of another scene save starts that one and writes its own; SIGTERM ends
  the game at once with the scene save whole; SIGKILL leaves the one before, whole. A new game loads each.
- The game's thread waits 0.02 to 0.04 ms for a scene save (the log's "the game waited"); the writer takes 7 to 175 ms.
  Frame times over the first 3 s of six scene starts, off and on: `hitch.py`.
- After a short scene into the field the room's autosave follows 36 vblanks after the player can move (`follow.py`,
  ev1220 to cf0320).
Not run live: a scene started from a minigame, a shop, the U.M.N. or an A.G.W.S. fight, New Game+, and Windows and Mac.
The Theater and the title are refused in `scene_save`; a Theater jump never reaches it (`xsg_theater_jump`).

Manual saves can be made from the menu wherever a quicksave can (`[game] save_anywhere = 1`, the default); 0 limits
them to save points, as on the PS2.

## 3. Files

Layout, names and header: top of `pm_save.h`. The header and image have CRC-32s; the image keeps its own checksum.

The header also carries what the port keeps beside the PS2 state: the map's trail (`trail`) and the enemy book (`book`,
`spec/book.md`). A save from before one of them has zeros there, and that part starts empty when it is loaded.

- Writing: `X.tmp`, flushed to the disk, old file renamed to `X.bak`, `X.tmp` renamed to `X`. If the game dies between the
  two renames only the `.bak` exists: it is listed, marked, and used.
- Damaged: reported in the list and the log, its `.bak` is shown and loaded, the file is not touched. Written over, it is
  kept as `X.damaged` and does not replace the good `.bak`.
- Autosaves (`auto-1..N`) have no `.bak`: the others are the backups. A rename leaves the `.bak` alone.
- An end with no end of its own (a crash of both processes, a kill, a power cut): xsg-gpu keeps `settings.ini.running`
  while it runs (`bye.cpp Mark`, removed by an end the player asked for: Quit, the close button, Restart). Found at the
  next start, the title says "The game did not close properly last time. Continue goes on from your newest save, from
  Today 20:10." (the newest loadable save's time; without one only the first sentence) at the foot of the screen, until
  the title has been seen for a second (`ui/title.cpp Unclean`; `.work/tools/window/scen/t_unclean.py`). An older
  version run in between leaves the file, so the next start says it once without a cause.
- `round` in the header: 0 for a first game, 2, 3, ... for a New Game+ (`spec/newgameplus.md`); the list shows
  "New Game+ N". While a New Game+ is played, writing over a clear data is refused.
- Deleting moves to `deleted/`. Nothing in this code erases a save; only its own `.tmp` files are removed.
- A save is made in two steps. The game's thread copies its state (`image_make`); a thread of its own (`write_job`) makes the
  PS2 picture and the checksums, writes the file, flushes it and renames it. An autosave or a quicksave does not wait: the game
  runs on, and `pm_save_ended` tells the field loop when the file is on the disk (that is when "Quicksaved." shows). A save
  from a menu waits, the game stands still there anyway. One save at a time; `job_end` is the only place where the writer's
  result enters the list, and everything else that writes to the folder calls it first. A menu does not wait for a save of
  the field's to open: the list is read as the folder is (`scan`), the menu's loop takes the save in when it is written and
  shows the list again, and the save page's commands wait a vblank at a time until it is (`run_cmds`).
- The picture of a field save comes later too: xsg-gpu copies it on the GPU and hands it over at a vsync that finds it done
  (`GPU_THUMB_LATER`, `GpuPic` at the end of the menu's shared block); the writer waits for it, up to a second.
- The list reads each file's header and save image, not its picture; the UI reads the pictures it shows (`art.cpp`
  `SavePicture`, a worker thread, let go three seconds after they were last on the screen).
- `scan()` reads only files whose time or size changed; `publish` does no file access.

## 4. Import and export

- First `pm_save_open()` of a run: everything in the port's card folder (`game.memcard_dir`, else `mc0`; or the card
  image it names) not imported before. `imported.txt` remembers each by checksum, so a deleted import stays deleted, and new files there are found.
- `PM_SAVE_IMPORT`: card images with or without ECC, `.psu`, `.max`, `.psv` / `.sps` / `.xps`, a PCSX2 folder card, a bare
  save file, a `.xsgsave`, or a folder of them; with no path, `mc0` and `<save dir>/import`. Originals are only read. Only
  US saves (`BASLUS-20469`).
  - What decides is the content, not the extension: every raw card dump (`.ps2`, `.mcd`, `.mc2`, `.bin`, `.vmc`, `.vme`
    from PCSX2, OPL, other emulators and card tools) starts with the card's superblock and was read before these were
    added.
  - `.max` (Action Replay Max): a header, then the folder's files packed with LZARI (H. Okumura's LZSS with arithmetic
    coding; `ps2_card.c` decodes it).
  - `.psv` (a PS3's export of a PS2 save), `.sps` (SharkPort) and `.xps` (X-Port) keep the save's files as they are
    behind headers of their own: a file naming `BASLUS-20469` is searched for a block with the game's save version (3)
    and a checksum that matches, the test the PS2 game makes itself (`import_found`).
  - `.cbs` (CodeBreaker) is not read: its data is encrypted (RC4) with the tool's own key.
- `PM_SAVE_EXPORT_CARD` writes every save that reads, newest first, numbered from file 1, onto `export/saves.ps2`: a
  freshly formatted 8 MB card with ECC as PCSX2 keeps it and a card tool writes back to a PS2 (`ps2_card.c
  ps2_card_build`: superblock 1.2.0.0, FAT through one indirect cluster at 8, files from cluster 41, blocks 1022 and
  1023 spare).  A card holds 49 saves (163 clusters each: the save, `icon.sys`, the icon); more go to `saves-2.ps2`
  and on.  The Saves page asks "This save, as a .psu file" or "All saves, as a memory card (.ps2)".
- `game.memcard_dir` naming a card image: `memcard.c` reads it into memory and answers the game's card calls from it
  (`ps2_card_find` / `_list` / `_read`); writes, new folders and deletes get libmc's "no permission" (-5).
- The card folder (`mc0`, the classic interface's saves) is written so that a crash, a power cut or a full disk leaves
  the old save or the new one (`memcard.c`, 2026-12-26). The game's save (`xgl_mc.c create_sub2`) deletes the save's
  data, then writes `icon.sys`, the icon and the data, each opened, written in one go and closed. Here a file opened
  for writing is a copy beside it, `NAME.xsgtmp` (of the old file's contents unless opened with SCE_TRUNC), every
  write is synced to the disk, and `sceMcClose` renames it over `NAME` (Windows: `MoveFileEx`, tried for about a
  second while a virus scanner holds the file). A deleted file becomes `NAME.xsgold` and goes once its new one is
  whole. A failed write or close answers the card's own error (-3 for a full disk, else -4), drops the copy and brings
  back what was deleted in that folder, so the game says the save failed and the old one is still listed. The game
  does not look at the last close's answer, so the write itself carries the error; it leaves a file whose write failed
  open, so that file is let go at once (a later save in the same session would otherwise wait on it on Windows). The
  PS2 save screen never looked at the data write's answer and said "Save complete!" with the new save in its list:
  `file.c` (`FILE_STATE_SAVE_WRITE`) now says "Save failed.", as its folder step does. Neither name shows in
  `sceMcGetDir`. At start a `.xsgtmp` goes, and a `.xsgold` comes back if its file is missing, else goes. A folder
  deleted whole takes them with it. A save killed after `icon.sys` was replaced but before the data was can show the
  new place name over the old data until it is saved again.
- Times from PS2 cards are converted from Japanese time (the console's clock runs on it). `mc0` has local time.
- Pictures of imported saves are decoded once by the game's `xglJpegDecode` and stored as RGB: the UI only sees RGB. That decoder trusts
  its input (table lengths, codes, runs of zeros, the end), so only a picture the game itself could have written is given to it
  (`pm_thumb.c`): the game's header with only the density, quality tables and frame size its own, 128 x 112 in 4:4:4, and data that
  decodes with the header's tables to exactly the picture's blocks before the end marker. Any other is left black; the save is imported
  as before. `port/tests/fuzz/fuzz_save.c` gives the decoder damaged pictures with and without that check.
- `PM_SAVE_EXPORT` writes a `.psu` with the game's own icon files. A save made in the field has a map the PS2 list does not
  know: the PS2 shows its first name, "Woglinde Lab", but loads it.
- Checked 2026-12-25 (`.work/tools/discs/`): a card of 40 saves (`cardtest build`) and the Saves page's export of 9 read
  back by a second reader written apart from the port's (`ps2card.py`: every page's ECC, the FAT's chains, the
  directories, each file against its source); the classic interface (`display.ui = original`, `memcard_dir` = the
  exported card) lists the card's saves at a save point with their pictures, places and parties (`savecard.py
  classic`); a `.max` (made by `maxpack.c`, an LZARI encoder after Okumura's), a `.psv` built the way a PS3 lays one out
  and the exported card import through `PM_SAVE_IMPORT` (`savecard.py import`).  Not tried: a real PS2 with the card
  written back (the ECC follows the card's Hamming code as card tools compute it), `.max`, `.psv`, `.sps` and `.xps`
  files made by the real tools.

## 5. What was left out

Slots 1-99, device choice, format, free space, the progress gauge, "file" numbers (kept only for imports), the camera.
Save count is raised only by manual saves. `xglMcSetMapName` (icon title) is not called.

## 6. PS2 screens and prompts to remove

| where | what | instead |
|---|---|---|
| logo.c:317 `hdd_check()`, :319 `mc_check()` | boot checks: hard disk, card, space, "continue without saving?" (logo.c:86-302) | drop both; :321 and `Logo()` stay |
| title.c:393-402 | asks both cards and the HDD, waits for them | drop |
| title.c:403-416 | cursor on Continue if a save exists | `newest_id != 0` |
| title.c:417-437, :511, :520, :673-678 | HDD install / uninstall row, `TitleHddInstall` (all of title_hdd_install.c) | `hdd = -1` |
| title.c:667 `MenuFileMain(1)` | load screen | the native one, section 7 |
| game.c:2476 `MenuFileMain(0)` | save point | native; keep `GameStateSave()` at :2475 |
| game_over.c:210-237, :217 | "Save?" / "Quit?" after the ending | native prompt, context BREAK |
| game_over.c:384-400, :391 | "Save?" at a story break (`Intermission`: ev1410, ev2000, ev2310, ev3000) | the same |
| file.c:2454-3509 | device choice, format, errors, cancel questions, insert card | gone with `MenuFileMain` |
| res_get_path.c:1409 `GameDiskChange` (scenes ev2000, ev2310 name discs 2, 3) | "insert disc N" | already returns at once |
| menu_system.c:748, :802; party.c:82; game.c:825 | Game Options' HDD row, HDD activation | `xglHddMount()` reports none; hide the row |
| rooms.c:204 | test room `save` calls `MenuFileMain(0)` | native |

After `MenuFileMain` the PS2 reloaded fonts, window art and the player (file.c:3755-3761) because its buffers at 0x01000000
had overwritten them. The native page uses its own memory: none of that is needed.

## 7. How it is wired

| where | what |
|---|---|
| `file.c` MenuFileMain | `xsg_pm_file(mode)`: 0 a save point or an EVS terminal, 1 the title, 2 a story break or the ending, 3 the end of a lost game |
| `title.c` Title | the cursor starts on Continue when there is a save that can be loaded; without one the row is "Import a save" and opens the same screen; a load asked for during the game starts at once |
| `game.c` Game | `xsg_pm_field_tick`, every turn of the field loop: the room's entrance, autosaves, F5 / F9, "Quicksaved." |
| `kernel.c` xsg_vblank | `xsg_pm_vblank`: F5 / F9 where that loop does not turn (a battle, a movie, a room change, the title) |
| `gpu_client.cpp` CheckChild | `pm_save_finish`: a save being written is finished before the process ends |
| `port/gpu/pcui/page_save.cpp` | the page; `SaveDrop` for files dropped on the window |

**Loading during the game** goes through the game's own soft reset (`xsg_pm_ask_title`, `pm_system.c`): the field, events, movies
and battles each know that chord, so F9 works in all of them. The save waits in `g_pending`, `Title()` starts it without
drawing. Mini-games do not know the chord: there F9 is refused. A load that is not reached within 40 seconds is dropped.

**An exact load** puts back the direction too. The PS2 saves it but only restores the position; the player looked the way
the room's script sets for entrance 0.

**Where an exact load puts her when the room has changed** (`pm_resume.c`, saves with `PM_SAVEF_FIELD`: save points
stay exact as on the PS2). Once the room is quiet (free walking, `SCRIPT_getCfTime` 10 or more, no event: its script has
set its units, lifts and her walk-mesh part), the saved place is looked at once with the game's own tests: in a solid map
unit with her radius (`HitCheckMapUnit`), and a floor of her walk-mesh part within half a metre of the saved height
(`Get_Height`; a lift's floor or a door's or a script's trigger counts as none). If both are fine nothing is done. If not,
she is put at the nearest free spot within 3 m (rings of 0.25 m) that has floor all the way from the saved place, no step
over 0.3 m (not through a wall or across a gap), and free floor of the same height on three sides at least; "The room has
changed since the save: you were moved a step." Else at the entrance the room was entered by (`entry_pos`, `entry_rot`):
"... you are at its entrance."; with none recorded she is left as she is. A room the save keeps nothing of (boxes that
stay down only while she is in it, cf2830) is not put back: she can go on, and the puzzle is played again. Seen on the
64-bit and the 32-bit game (`.work/tools/ending/stuck.py`): cf2180 where a crate stack stood (moved 2 m clear of it),
cf2830 on the plank where shot boxes stood (no floor near but over the drop: the entrance), and unchanged: beside
cf2830's boxes, on cf2790's lowered ring and by its button, on cf2820's lift at the top (the room puts it back up from
8053), the hall at y 18, a quicksave loaded from the pause page, an autosave either way.

**"Current game"** in the list is the save that was loaded, or written by hand, last (`last_id`).

Sounds 0x19 (saved) and 0x1A (loaded) are played here, as on the PS2; the UI should not add its own for these ops.
