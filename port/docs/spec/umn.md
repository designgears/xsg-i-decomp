# The U.M.N. (`pm_umn.h` / `pm_umn.c`)

PS2: `src/ov02/` (`tsk_umn_object_task_main.c` `UmnMain` / `UmnMain2`, `task_umn_top_win.c`, `tsk_umn_mail_pas.c`,
`umn_event_text_symbol_check.c` = mail rules and tables, `umn_guno_data_base_get.c`, `tya_uml.c`,
`tsk_umn_plugin_pas.c`, `tsk_umn_simulation_pas.c`), called from `src/main/window_tex_load.c`.

**How this was checked.** Seen running (2026-12-24): `test_pm_umn.py` passes, `test(g)` and `test_area(g)`; the page is
`port/gpu/pcui/page_umn.cpp`, its typesetting and pictures `umn_doc.cpp`. Room `mail` (`rooms.c`) opens the story's mail box.

Found by running it:
- Every one of the disc's mails is `fixed`; no keyword is.
- Weakness bits 8 and 9 ("Ar", "Cu") are on none of the 29 units, and none of them carries money.
- An attachment saved from the list, unread, at 99 of the item was lost without a word (as on the PS2). `attach_lost` is there for
  unread mails too now, and the page asks first.
- `unread` leaves out Shion's own replies: nobody has to read those. The scripts' own count (`runtime.c:1054`) is untouched.
- New op `PM_UMN_PEEK`: a read mail's text without opening it, for looking through the box.
- `PM_UMN_READ` answers with a sentence about what the first reading did (`msg`).

## Overlay 2, and why nothing is switched

- All overlays are linked into the host executable and their data is filled from the disc at start-up
  (`datafill.c`, then `xsg_overlay_init()`, `host_main.c:385-392`). Data of an inactive overlay stays as it is.
- `xsg_overlay_activate(id)` does two things: it copies that overlay's `.data` back to its first state and clears its
  `.bss` (`overlay.c:80-100`), and it decides which overlay a bare PS2 address `func_00A.....` means (`xsg_ps2_func`).
- `link_xsg.py` makes an overlay's symbol local only when main or another overlay has the same name (step 4). None of
  the names used here clash; all are global in the current `xsg.sym`.
- So ov02's functions and tables can be used **by name** with overlay 1 active. A switch to 2 and back, as the PS2 does,
  would reset overlay 1's data for nothing.

`pm_umn.c` reads the disc files itself and takes from ov02 only
- constant tables: `kosmos_special_tbl`, `event_end_mail`, `ListText`, `UmnSimulationScriptNoTbl`, `idx_7`;
- `UmnMailEventCheck`, `UmnEventEndMailCheck`, `UmnMailCompulsionDownLoadCheck`, `UmnMailAttachGet`,
  `UmnMailAttachSet`, which touch only such tables, `SaveData` and the inventory.

It never calls an ov02 function that uses `UmnWork`, tasks, windows or `Umn...Buf` pointers.

## Files (all through `xglCdReadFile`, not packed)

| File | Loaded by | Format |
|---|---|---|
| `data\umn\header.lst` | `UmnMailHeaderCreate`, `umn_event_text_symbol_check.c:447` | records `{int size, int id, 0x60 header, "Subject: ...\0Sender: ...\0"}`, next at `size + 4`, size 0 ends |
| `data\umn\dbheader.lst` | `dbheader_load`, `tya_uml.c:618` | the same, ids 9000.., texts name and a rule |
| `data\umn\db_fileno.txt` | `dbfileno_load`, `tya_uml.c:569` | keyword ids in list order; a line starting `-` ends an index letter |
| `data\umn\NNNN.uml` | `tyaUmlDispLoad`, `tya_uml.c:139` | the 0x60 header, the text, up to 8 JPEGs |
| `data\umn\eventNN.txt` | `UmnEventTextMake`, `umn_event_text_symbol_check.c:155` | talks: `<speech> <char> <mot> <msg> <memo>` |
| `data\endou\umn\histree.bin` | `UmnHistoryTreeLoad`, `:320` | 128 x 4 signed bytes: the up to 3 mails that can follow, -1 |
| `data\endou\umn\umntxt.bin` | `UmnTextLoad`, `:529` | 6 plug-ins of 0x80 bytes: name[0x20], description[0x60] |

The 0x60 header: 0 "UML", 4 background rgba, 8 three reply mails, 11 attachment (1-based index of `umn_attach_tbl`), 12 u16
(mail: answer before this scenario number; keyword: the story bit that finds it), 14 shop discount (bits 5-7 which, 0-1
levels - 1), 16 int the cost of an answer, 0x20 eight images `{int offset, u16 x, u16 y}`; image 0 is a tile for the background.

The five lists are read once, at the first `pm_umn_open()` (60 KB). One text at a time is kept (at most 154 KB).

## Lock (`locked`)

`TopMenu()`, `menu_top_command_check.c:311-324`: scenario 144..152, scenario 1, or Shion not available
(`PartyFriendLockCheck(3, 1)`; **party id 3 is Shion**, the comment in `pm.h` is wrong: 1 chaos, 2 KOS-MOS, 3 Shion, 5 Ziggy,
6 MOMO, 7 Jr.). The story's own way in (`UmnMailMain`) ignores the lock.

Inside (`task_umn_top_win.c:452-460`): Mail always; Database with plug-in bit 1; Simulator with bit 3; Plug-in list always.
Plug-in bits: `SaveData + 0x102E2`. Bit 0 (mail) is set in a new game (`party.c:110`).

## Mail

Save: the box, 128 signed bytes at `0x1025C`, oldest first, -1 free; two bytes per mail at `0x10304`:

| Byte 0 | | Byte 1 | |
|---|---|---|---|
| 1 | received | 0x7F | the attachment's number, once read or saved |
| 2 | read | 0x80 | attachment saved |
| 4 | talk held | | |
| 8 | sent by Shion | | |
| 0x30 | answer 1..3 | | |

New games start with mails 78, 79, 80 in the box (`party.c:103-108`; their "received" bit is cleared again right after,
so the box is what counts, not the bit). Everything else is delivered by scripts (`mailFlag`, `runtime.c:1007`) or here.

| | Rule | Source (`tsk_umn_mail_pas.c` unless named) |
|---|---|---|
| Order | newest first. There is no date anywhere in the data | 1853-1859 |
| Unread | bit 2 clear; the scripts count it the same way | `runtime.c:1054-1063` |
| First reading | shop discount `SaveData[0x102DC + n] += level` (5 bytes, 10 % each, at most 50 %, `menu_1.c:695`); KOS-MOS techs | 2131-2142 |
| Every reading | bit 2; byte 1 gets the attachment's number; thirteen mails save their attachment by themselves, once | 2145-2160 |
| Attachment | from the list, read or not; once. An item at 99 is lost all the same (`dataBoxInc`) | 2044-2050, 2083, 2287-2292 |
| Can answer | not sent by Shion, has replies, not answered, `deadline > scenario`, its talk held | 2127, 2148-2153 |
| Answer | needs money `>=` cost; bits 4-5 = choice + 1; the reply gets bits 1 and 8 and goes into the box; money minus cost | 2200-2204, 2219, 2264-2273 |
| Talk | 18 mails: leaving one for the first time starts a talk with her A.I. (`eventNN.txt`, NN = place in `event_tbl` + 1), then the mail is shown again | 2165-2173, 2306-2313 |
| Mail 29 | its talk delivers mail 30 | `umn_event_text_symbol_check.c:299` |
| Mail 30 | cannot be left before it is answered | 2174-2181 |
| History | first id 0..80 whose followers, at any distance, include the mail; from there always the first received follower | 1776-1829 |
| Words in code | `@( @)` readable with plug-in 4, `@< @>` with 4 and 5 (mail 61 only) | `tya_uml.c:183-196` |

**What comes of an answer is not decided here**: scripts read the choice later (`mailFlag` 3) and deliver the next mail.

From the disc:

- Costs: 12: 500 before scenario 29; 25: 1000 before 126; 34: 2000 before 159; 49: 6000 before 304. Free answers: 2 before 23,
  6 before 35, 30 and 61 before 500.
- Attachments (mail: what): 9 Database plug-in\*, 11 Sprinkle, 17 EVS plug-in\*, 18 Med Kit S x5, 19 Ether Pack S x5, 20 Revive x5,
  38 4,000\*, 39 6,000\*, 40 Speed Stim DX x2, 44 and 60 F-BSHOT, 45 4,000\*, 46 8,000\*, 47 Code Disarm Key, 53 72,000\*, 54 48,000\*,
  55 24,000\*, 57 60,000\*, 58 40,000\*, 59 Code Disarm Support, 66 F-RSHOT, 68 100,000\*, 71 F-SCYTHE, 77 200,000\*.
  \* saves itself.
- Discounts: 18, 19, 20: slot 0; 38: slot 2; 45, 47: slot 3. One level each.
- KOS-MOS techs: 41 R-DRILL, 66 X-BUSTER, 70 S-CHAIN and R-HAMMER, 74 R-DRAGON.

## Database

- **Gnosis** (`umn_guno_data_base_get.c:1282-1295`): units 0x22..0x3E whose "met" bit is set (`UmnDataBaseMonsterCheck`). Set when one
  is **defeated** (`battle_init.c:1886-1893`, not for 0x22 and 0x24, so these two never appear); Goblin,
  Manticore and Sky Fish each have two units, and only Manticore's can both be listed.
- **Analysis**: only with the "analysed" bit, which the Analyze ability sets in battle (`battle_init.c:4346`). HP, T/E/S.Pts, Exp,
  money, item, rare item, weaknesses: `UmnInterface()` 813-855 copies them for overlay 2; here they are read directly.
  Before it the PC page keeps the same layout with "?" in every place (figures, weaknesses, drops) under a note on Analyze, so
  the player sees what an analysis will tell, as a bestiary does.
- The PS2 lists no text about a Gnosis: just the name, the turning model and the analysis.
- **Keywords**: 245, in the file's order under 25 index letters. One is found when its story bit is set
  (`tya_uml.c:481-499`); otherwise the PS2 list has an empty line in its place.

## Simulator (area revisit)

`tsk_umn_simulation_pas.c:429-445, 462-469, 484`. The PS2 lists areas anywhere, but one can be entered only at an E.V.S. point
(`GameLoopState.flags & 0x400000`, `game.c:1714-1722`).

| Index | Area | From scenario | `UmnSimulationNo` | scene, entrance |
|---|---|---|---|---|
| 0 | KOS-MOS Simulator | 115 | 0x300EF | 239, 3 |
| 1 | Woglinde | 115 | 0x40149 | 329, 4 |
| 2 | Pleroma | 115 | 0x10333 | 819, 1 |
| 3 | U-TIC Battleship | 162 | 0x10419 | 1049, 1 |
| 4 | Cathedral Ship | 301 | 0x1058B | 1419, 1 |
| 5 | Encephalon | 345 | 0x1097D | 2429, 1 |
| 6 | Song of Nephilim | 388 | 0x10B35 | 2869, 1 |

## Plug-ins and mini-games

The plug-in page is a list with descriptions (`tsk_umn_plugin_pas.c:505`); it starts nothing. **The U.M.N. never sets `mini_game_no`.**
Mini-games come from the passports among the key items (`MenuItem()` returns 12..15, `menu_item.c:2776`; `PM_ITEMS_USE_KEY`).

## Leaving the menu

`UmnSimulationNo` is the only global. `PM_UMN_SIMULATE` sets it; `pm_umn_open()` clears it, as `UmnInit()` does (142).
1. `MainMenu()` leaves its loop when it is set (`window_tex_load.c:662`), with `mini_game_no == 0`.
2. `GameModeCfMain` (`game.c:2246-2261`), still with it set: saves scene and position in `user_word` / `user_longs`, for the way back, and
   calls `jumpCF(low 16 bits, high 16 bits)`.
3. It must still be set when `GameCFSoundMenuReload()` runs, if that is called at all: it then does not restart the old scene's
   music (`game.c:222`).

`pm_core.c` as it is now (stops on `UmnSimulationNo`, returns 0) does that.

## The story's way in: `UmnMailMain`

34 scene scripts call `mailExec` (`runtime.c:1074`), which runs `UmnMain2(n)` with overlay 2: mail only; n = 1 opens the newest mail at
once (1937); leaving the list returns to the script. For this `pm_umn_open_event(n)` replaces `pm_umn_open()`: no lock, no database
or simulator, `event` = 1. The PS2 page stays correct there until it is hooked.

## Surprises

- **A PS2 bug loses Tech Attacks.** The techs of a mail wait in `UmnKosmosSpecialBox` until the U.M.N. is left, and every such mail
  writes from the box's start (`umn_event_text_symbol_check.c:345-369`): read two of 41, 66, 70, 74 in one visit and the first one's are
  lost for good. `pm_umn.c` teaches at once, so nothing is lost. This is a deliberate difference.
- The analysis window shows one weakness when it should show two: the labels are written for two-byte characters, and a one-letter
  label ends the string (`e_battle_win_open.c:482-495`). `weak_text` has both, `weak` all.
- Labels in mails 13 and 14 are indented, so the PS2 shows ": Shion Uzuki". Fixed here.
- Mails 62 and 73 are dummies.
- `#47` in a text is a character of the game's own font page. The whole page is transcribed in `font_page[]`, read off `font1.tex`.
  `pm_text()` prints it as `#47`; it is used outside the U.M.N. nowhere I looked, but I looked only at the U.M.N.'s files.

## Left out, on purpose

| What | Why |
|---|---|
| The turning **Gnosis model** (zoom, rotate; `UmnDataBaseModel`, `MenuModelCreate(id)`) | presentation only. `gnosis[].id` is the model's id, if the renderer wants to show one |
| The models of Shion and her A.I. during talks (`umn_procurator.c`) | presentation; `line[].speaker` and `.motion` say who and how |
| Background cube, page music (`Umnmode.SWD/SMD`, `UmnInit` 146-153) | presentation |
| `xglFSrand(0.12345679f)` on entry (154) | only moves the cube, but it does reseed a shared generator |
| "Reply" as a list, "Is this okay?" | the UI's: `open.choice[]`; an answer cannot be taken back, so ask |

No 3D effect here has a gameplay function: nothing has to stay on the original screen.

## Needs from the lead

1. `PM_CORE_CLOSE`: refuse while `pm_umn_must_stay(r)` returns 1 (mail 30 unanswered, or a talk still to come). On the PS2 there is
   no way past these. Without it nothing breaks: the mail or the talk simply waits.
2. Optional: call `pm_umn_close()` when the menu closes. It frees the open text; the next `pm_umn_open()` does it too.
3. **Images**: the JPEGs are in the game's process (`pm_umn_image(n, &size)`, at most 154 KB for one text, a new `doc.serial` means
   new images). They need a shared block, or the renderer reads `umn\NNNN.uml` (mail id, or keyword id) off the disc itself.
   They are plain baseline JFIF files. Only mails have pictures; every text has the 48 x 48 background tile.
4. Hook `UmnMailMain(n)` when native menus are on: a new `PM_SCREEN_*` on which only this page is used, opened with
   `pm_umn_open_event(n)`. The camp lock does not apply there; `GameLoopState.flags` 0x04000000 is set while it runs (`UmnMain2` 288, 345).
5. The UI needs glyphs for U+2500..257F, U+25xx, U+2015, U+2605 and U+E020 (`PM_UMN_CIPHER`).
6. `PmUmn` is about 72 KB.
7. A disc read needs `xglCdSync() == 0`; else an op is denied with "Try again" and nothing has changed.

## Test

`port/tools/agent/tests/test_pm_umn.py`: `test(g)` covers each op but the last step of `PM_UMN_SIMULATE`; `test_area(g)` does that one, on
its own and last, because the game then leaves for the area. It expects `g.pm` to return signed values.
