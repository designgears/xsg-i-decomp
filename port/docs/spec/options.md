# Game Options and the top menu (page `options`, PM_PAGE_OPTIONS)

PS2 source: `src/main/menu_system.c` (`MenuSystem` from the main menu; `MenuSystem2` is the same screen, and nothing in `src/` calls it),
`src/main/menu_top_command_check.c`, `src/main/window_tex_load.c` (`MainMenu`). Game side: `port/runtime/pcmenu/pm_options.h/.c`.
Test: `port/tools/agent/tests/test_pm_options.py`. Line numbers without a file are menu_system.c's. Texts and tables were read from the
US ISO. Nothing here has run in the game yet: syntax-checked only.

## The options

All are in SaveData (per save game) and apply at once. Loading a save applies them again (game.c:815-825).

| row | option | choices | SaveData | side effect | in the port |
|---|---|---|---|---|---|
| 0 | Sound Output | Stereo / Mono | +0x28: 1 / 0 | `SsdSetOutputMode` (:627) | **works**, no setting of the port covers it |
| 1 | Cursor Location Memory | On / Off | +0x44: 0 / 1 | none; read by `MenuCursorKeepCheck` | only the PS2 menus and shops read it: means what the new UI makes of it, else hide |
| 2 | Vibration | On / Off | +0x3C: 0 / 1 | PadData +0x56, +0xBE; a short buzz when turned on (:679) | **no effect: hide.** The port has no rumble (`scePadSetActDirect` is a stub, sdk.c:692) |
| 3 | Radar Display | On / Off | +0x100A6: 1 / 0 | `PartyRadarDispSet` | **works** (game_radar.c:157) |
| 4 | Monitor Settings | x, y in -20..20 | +0x30, +0x32 (shorts) | `tyaDisplaySetting`: the display registers | **no effect: hide.** The renderer ignores the registers' position (gs_bridge.cpp `Displayed`); superseded by the [display] settings |
| 5 | HDD | On / Off | +0x40: 0 / 1 | `xglHddActivate` | **hide.** The US game never shows the row (:465, :595), and there is no drive |
| 6 | Default | Yes / No | all | `MenuSystemInitSet` (:507) | works -> `PM_OPTIONS_DEFAULTS` |

- "On" is 0 in memory for vibration, cursor memory and the HDD, but 1 for the radar. The ops and `value` use the choice's index: 0 = the first
  choice (Stereo / On), which is also always the standard one.
- `pc` in the snapshot carries the last column: `PM_OPT_PC_WORKS`, `_UI`, `_NOTHING`. The lead should show Sound Output, Radar Display, Default.
- There is no battle camera, text speed or difficulty option in this game's menu. Text speed and movies are the port's ([game] text_speed, movies).
- Monitor Settings on the PS2 opened a test picture with its own loop (tya_display_setting.c:85): Square reset, Cross restored the old
  position. `PM_OPTIONS_SCREEN` sets x and y at once; undo is sending the old values.

## The top menu (menu_top_command_check.c)

Rows and command numbers (`MenuTopCommand`): Items 1, Ether 2, Tech Attacks 9, Skills 10, Characters 3, A.G.W.S. 4, Battle Formation 5,
U.M.N. 6, Game Options 7. Triangle/Cross closes (12). Characters and Battle Formation are one PS2 page (`MenuCharactor(0)` / `(1)`).

Locked rows are greyed and give the error sound (:311-324, computed once when the menu opens):

| when | locked |
|---|---|
| story scenario 0x90 .. 0x98 | Ether, Tech Attacks, Skills, Battle Formation, U.M.N. |
| no A.G.W.S. owned | A.G.W.S. |
| Shion (3) not with the party, or scenario 1 | U.M.N. |

The PS2 gave no reason; the sentences in `why` are mine. `pm_top_locked(row)` gives the same to the other pages: a locked page's ops should
probably be refused in the core, since the PS2 could not reach them.

The top menu also shows: the attack line's status cards and the reserve's faces (the Characters page's data), the play time and the money.
The last two are in this struct. The play time is computed without storing it, unlike `PartyTimeUpDate`; it stops at 99:59:59.

## The location name

- The PS2 main menu shows **no** location. The game has names only for the 37 maps with a save point (`savemap.bin`, 70-byte records:
  place, area, map id), used by the file menu and the memory card's title. Key: the map number at `GameLoopState + 0x50`
  (file.c:594), e.g. 27 = "Woglinde" / "ComCtr", 803 = "Durandal" / "Casino".
- `place` and `area` are filled on an exact match only. `MenuSaveMapNameGet` answers with the first record ("Woglinde" / "Lab") for any other
  map, which would be wrong here. On maps without a save point both are "": show nothing.
- `save_map_text` (the PS2's pointer) is stale once the file menu has closed, so `pm_options_open()` reads its own copy, once per run.
- `mapex.bin` (`MenuSegmentMapNameGet` ...) is the Segment Address list of the Items page, not a location table.

## Left out

`MenuModelMemorySet`, the test picture, cursor and window work. `MenuCursorKeepCheck` is not called: it is a PS2 menu's concern.

## Needs from the lead

- Call `pm_options_open()` before the first publish (one disc read, kept for the run).
- **`MenuScenarioNo`**: `MainMenu()` sets this global (`= MenuScenarioNoGet()`, window_tex_load.c:640) and other pages' rule functions read it
  (`MenuCharLeaderMask`, the Items page, the shop). `PmRun()` must set it when it opens. This page calls the function itself.
- The vibration buzz is played by `MenuBibrationMain()`, which `MainMenu()` called every frame. Only of use once the port has rumble.
- `WindowSPKeepSelect` and other list helpers no longer matter, so "Cursor Location Memory" is dead unless the new UI reads
  `option[PM_OPT_CURSOR].value`.
- Unlike the other texts, the help texts are found through pointers into the PS2 address space (`D_004C9480` holds PS2 addresses). That works
  because `xsg_load_main_image` puts the original ELF there. If they show up empty, look there first.
