# The native PC menu

With `[display] ui = modern` (the default) the PS2's menus are not run. Where the game would open one (the camp menu, a
shop, a save point, the title's Continue, the story's mail box) it stays in a small loop of the port's, publishes what
the menu needs to know, and carries out the commands that the renderer process `xsg-gpu` sends back. `xsg-gpu` owns
everything a player sees and presses: layout, navigation, drawing, mouse. The rules and the data stay the game's: every
command is checked and done by the game's own functions, and every "what would this change" is asked of them too.

`[display] ui = original` runs the PS2's menus as they were.

| where | what |
|---|---|
| `port/runtime/pcmenu/pm.h` | the contract: commands, replies, screens, text |
| `port/runtime/pcmenu/pm_shared.h` | the block of memory both processes map, and the list of pages |
| `port/runtime/pcmenu/pm_core.c` | the loop that stands where a PS2 menu ran; autosaves and the quicksave keys in the field |
| `port/runtime/pcmenu/pm_<page>.{h,c}` | one page: its snapshot, its commands, and the game functions behind them |
| `port/gpu/pcui/ui.{h,cpp}` | colours, type, shapes, motion, input, lists and buttons |
| `port/gpu/pcui/link.{h,cpp}` | the snapshot `S()`, commands `Send`, previews `Ask` |
| `port/gpu/pcui/pcui.cpp`, `app.h` | the frame around the pages, questions, and pieces that pages share |
| `port/gpu/pcui/page_*.cpp` | the pages |
| `port/gpu/pcui/art.cpp`, `sr.cpp` | the portraits off the player's disc, drawn four times as large |

Settings, bindings and quitting: MENU.md.

## One command

1. A page calls `Send(cmd, done)`. The command goes into a ring of 32 in shared memory.
2. The game runs it at its next vblank. The page's own rule functions answer `PM_OK`, `PM_DENIED` with a sentence for the
   player, or `PM_BAD` (a bug in the UI; logged).
3. If it changed anything the game publishes its snapshot again, and only then marks the command as answered: whoever sees the
   answer sees the new state.
4. `done` is called with the reply. A denial shows as a message by itself.

Each page of the snapshot has a counter that is odd while the game writes it, so the UI never reads a half-written page and
the game never waits for the UI. While a menu is open the game publishes again only after a command; the play time is the one
thing that changes by itself. Taking the whole snapshot when the menu opens is about 4 ms.

The two processes are 32 and 64 bit: the shared structures hold only `int32_t`, `uint32_t`, `char` arrays and structures of
them.

## Writing a page

- Coordinates are units: the window is always 1080 high, 1440 wide at 4:3, 1920 at 16:9, 2580 at 3440 x 1440. Pages get a
  column of at most 1800. Look at all three.
- One look for the focus: `Slab(r, kFocus)`, with `InkOf` for the text on it. What is current while the focus is elsewhere is
  `kCurrent`.
- **One press does one thing.** `Hit(kOk)` is true for the whole frame. Where OK moves the focus into something drawn later that
  takes OK as well, call `Eat()`, or the same press also activates its first row. The `Ask...` questions do it themselves.
- A count (`AskCount`: Buy, Sell, an upgrade) stops at 1 and at its most, by keys, pad, wheel and clicks alike: going round from 1
  to the most bought 54 Med Kits at one press too many.
- A click on a row that shows something when chosen chooses it, a second click is OK; a row that shows nothing new (an
  area to go to, a Tech's slot or upgrade, a filled skill slot, a piece while another plays) does its work at the first.
- Things that spend or cannot be undone ask first. What would change is shown before it is done (`Ask`, `StatRow`, a bar's ghost).
- `Hint(button, "Verb")` for every action: the line at the foot is also what a mouse clicks.
- Give `Text` a width and `Para` a number of lines: the game's names are of any length.
- Type grows. Over 100, `[display] text_size` makes the menus', the fight's, the hints' and the notices' text larger as well
  (the small faces by all of it, `kNum` by three quarters, `kHead` by half, `kTitle` by a quarter; `kTalk` not, dialogue has
  its own). On a screen under 900 lines high (the Steam Deck's 800) no face is drawn under 17.5 pixels (`Least`): capitals 12,
  small letters 9; a key cap grows with its print. So lay out by `LineH`, and two lines one over the other by `Step(a, b, step)`,
  never a fixed step; a `Text` with a width is drawn smaller to fit before it is cut, except in a list's rows
  (`ListRun`, `ListText`), where it is cut at once so the rows keep one size; a box that cannot grow takes
  `TextRoom(most)`, the largest size its text fits at. `TextAt` and `TextScale` are sizes of their own (text_size is in them or
  not meant for them). Look at 1280 x 800 with text_size 150.
- `Describe` for the game's descriptions: their first line ("One enemy/Near/Slash") becomes tags.
- Words: the terms PC players and the game itself use (Equip, Unequip, V-Sync, Render resolution), short, no jargon of the port's.

## Motion

- Input never waits for it, and the focus is where the press put it in the same frame. What moves is what it left behind
  (`Slab`: a trail, a light that runs along it, a flash on OK), or a frame without text of its own (`Frame`).
- `ListRun` lets its rows come in one after the other; `In(key, seconds, delay)` does it for anything else, `Again(key)` once
  more. Bars fill as they come up, figures run to their new value (`Ease`).
- A value does not move when its row gets the focus: what the focus adds stands around it.
- By time, never by frames: what follows a target (a list's scroll, a map's view) goes `Follow(rate)` of the way each frame,
  which is the same at 30, 60 and 144 frames a second; a step like `v *= 0.8f` a frame is twice as fast at 120.
- `[display] ui_motion = 0` ends all of it: `In` is 1, `Ease` is at its target, `Follow` is 1, so nothing slides, scrolls or
  eases, and what comes or goes on its own (the goal card, the skip hint, the minimap) does so at once. Only the menu's and the
  large map's fade as they open (under 0.15 s) stay, as they move nothing. Anything that swings by itself (`std::sin(ui.t)`)
  asks `ui.motion`.
- A view's first frame is drawn as it will stay: what it shows (the map's level and its tabs' mark) is set before anything is
  drawn, and the large map, which xsg-gpu opens itself, takes its own backdrop of the picture before it (`Vsync`), as the
  game's menus ask for theirs.
- What stands for something of the game's leaves with it, and nothing comes up in its place: the minimap stands for the
  field's radar in a room it has a plan of, so when a scene begins and the game stops sending her place, the minimap fades
  out and the radar's disc stays away (`MinimapHolds`). A minigame's screen (the card game, the casino, poker) covers the
  field: the minimap and the goal card go the frame it comes, not fading over it (`HudMinigame`; the goal card's poll runs
  before the HUD's, so its draw asks again).
- To judge motion, record it: `.work/tools/time/motion_runs.sh` takes a picture a frame headless (the interface's clock is
  the game's vblanks there, so 1/60 s apart) and `motion_sheet.py` makes a strip, a video and each frame's change of them.

A new page of the game's: a header and a source `pm_x`, a line in `PM_PAGES` (pm_shared.h), a page number in `pm.h`; then
`page_x.cpp`, declared in `app.h` and listed in `kPageDef` (pcui.cpp).

Two screens are xsg-gpu's own, drawn without the game (`DrawSetup`): the first start's setup (`page_setup.cpp`, SETUP.md)
and, once the game has stopped on a fault, the crash screen (`page_crash.cpp`, MENU.md, When the game stops).

## The portraits

The menu's texture page (`endou\menu01.xtx`) is sent to `xsg-gpu` once per run. A worker thread enlarges the 17 pictures with a
small network (`port/assets/sr`, Real-ESRGAN's animevideov3, BSD-3-Clause; `sr.cpp` runs it on the CPU) and keeps the results in
`%LOCALAPPDATA%\xsg\cache` (Linux: `~/.cache/xsg`), so it does this once per PC. Until a picture is ready its place shows an icon. No
picture of the game's is in the repository or in a package.

## A.G.W.S. (`page_agws.cpp`)

The foot of the parts list shows, while the pilot row is chosen, a card of the pilot (or of the one the focus is on while
choosing): face, level, and Active or Reserve. A weapon's row shows its attack, labeled, as the figures show it: for a gun
with ammo it is the ammo's, and a beam gun shows none rather than 0. The original interface's equip page (seen on
2026-12-26 with the VX-10000) shows no figure beside any weapon, only the machine's (FHP, DPOW, PARM, EARM, AGL, WAGL); the
LG100VX's description there says "Single/Line/Beam EA300%": a beam gun strikes with the machine's Ether attack, so it has no
attack of its own to show.

## Progress (`page_progress.cpp`, `pm_progress.*`)

What was found and what is left, from the flags the game keeps itself: items by place, Segment Addresses with their decoders, prizes of the drill and the casino, cards, Gnosis,
keywords, Ether, techs, A.G.W.S., the story. "Within reach" is what lies in a room that can be entered at this point of the story; "lost for good" what no longer can. Kinds and places
not seen yet are left out and counted in one dim line at the list's foot ("5 more lists later in the story"), until "Show everything"; each row says
under its name what it counts ("Boxes opened and things picked up"), and the strip says "of the whole game done. Each list below counts for an equal
share." A row is never lower than its two lines at the text size, so at 150 the list scrolls instead of overlapping.
`pm_progress_table.h` has numbers of flags and places only; names are read from the player's disc. What is counted, and how each
total was found, is in `spec/progress.md`; skills, mails and records are left out because their totals could not be proven.

Seen on 2026-12-25 (Linux, KWin): in a new game (3.8 %, Story 1/226, the kinds not met yet as "?") and in the player's save in the
Control Room of Proto Merkabah at 38:54 (65.2 %, Story 218/226, every kind named, "By place" with Woglinde to Proto Merkabah). The
mouse opens the page by its tab, a click picks a row, hovering lights one; the gamepad moves with the D-pad, Y switches By kind /
By place, and the hints change to its buttons.

Enemies (`page_book.cpp`, `pm_book.*`): a third view next to By kind and By place (after Achievements when those are on).
Each enemy is listed once first fought, with its kind, the place and the times beaten; the detail shows its figures,
elements, rewards and drops, read from the game's own tables, each "?" until the game would have shown it (an Analyze
or a win). A drop taken by Steal is marked "Stolen". Beside the head the enemy turns: a sheet of 36 sides the new renderer
took of it in a fight, in the cache folder (`engine/eg_book.cpp`, `art_book.cpp`), a black silhouette until this save has
beaten it; a drag or the right stick turns it by hand. OK, a click on it or its magnifying glass opens it over the whole screen
(turn, zoom by the wheel, Z and C or the triggers, move once zoomed; Back or its X closes it). Two enemies of one name are told
apart by what the page shows of them anyway (kind, place, level, HP or experience; else A, B). The book is kept in the save; how
each field is found and revealed is in `spec/book.md`. The list goes by clicks, the D-pad or the arrow keys, and Y (alt2) turns
the views.

## The Theater

The title's "Theater" (`pcui/page_theater.cpp`, `runtime/pcmenu/pm_theater.c`) plays the story's 181 scenes and films
again. The game has nothing of the kind for players: the developers' script and stage pickers (`SCRIPT_debugMenu`) have
no names and need a running field, and the casino's data viewer shows drawings. What it does have makes it easy:

- An event (`data\scene\evNNNN.txt` and its script) brings its own place, people, clothes and lights, and reads no story
  flag, party or item. So it can start at the title just as "New game" starts `ev1000`: `Title()` clears the game's state
  and names the scene, `Game()` runs it.
- When it is over it sets its own story flag and jumps on. The order of the list is the order of those jumps; a scene
  counts as seen when its flag is set in any save, or when it has been played since (`theater/seen.txt` beside the saves).
- Every jump goes through `jump_sub` (`src/main/runtime.c`). There `xsg_theater_jump` ends the scene, or puts the next
  one of the list in place of where the script wanted to go: a fight or a room is never entered.

Nothing seen there reaches a game, because there is none: the state is cleared before the first scene and again when the
title comes back, saving and loading are refused (`pm_save_safe`), and the question to save at the story's breaks is left
out (`Intermission`).

Names come off the player's disc while the list is open, a little every vblank: the chapters from the names the game gives
its own saves (`endou\savemap.bin`), a scene's from the first sentence its script loads, else its place, else who is in
it. Films have none. Pictures are files in `theater/`: an acted scene's is kept while it plays (in the story too), a
film's is decoded out of its middle.

### Music

The Theater's second tab (`pcui/page_music.cpp`, `runtime/pcmenu/pm_music.c`) plays the music the sound driver plays from
notes: a sequence (`.smd`) and its waves (`.swd`), read off the player's disc when the tab is shown. Most of the rooms'
sequences are the sound of the place; those that are music say so in their header (title, game, composer). So the list
is: "U.M.N. Mode" (`sound\smd\umnmode`), the battles' pieces of OV01 (`ov01/snd.c dataSndMuLoad`: `BATTLE1` normal,
`BATTLE2` boss, `BATTLE3` last boss, and the jingles that end a fight, `JINGLE1` and `JINGLE2`, on the battle's waves), the
three "Escape!" of the Woglinde, the Elsa and Kukai (`env_vok3`, `env_els02b`, `env_kuk03b`), and 「ネピリムの歌声」 and
「天の車」 (`env_uta02`, `env_gnk02`), written in Latin letters because the menus' font has no others. Where a header has no
title of its own (the battles', the jingles') the list says what the game plays it for. A scene's music is mixed into its
voice stream or its film: it plays with the scene, in Scenes.

- It plays on one of the game's own sound channels (`SoundWork`) that is free at the title, through the game's calls
  (`xglSoundSendSwd`, `xglSoundSendSmd2`, `xglSoundSequenceNormal2`). Whatever else plays is paused and goes on, where it
  was, when the tab is left or the Theater closes.
- A piece goes round where its notes say so, as in the game. The driver counts each track's returns to its repeat point
  (`SsdSeqStop`); `SsdGetSeqRounds` (`src/audio/ssd/ssd_seq.c`) gives the fewest, so the page shows the round, and
  `[audio] music_fade` fades it out after the second as the end of a battle does. The first round's length is measured
  the first time it is heard whole and kept.
- Repeat (all, one, off) and shuffle are the page's: when the game says a piece has ended, it asks for the next one.
- Heard: the game notes every sequence it puts in place to play (`xglSoundSendSmd2` calls `xsg_music_heard`), by its
  header's checksum, in `music/notes.txt` beside the saves. Saves from before count by the story: a piece is heard once a
  Theater scene after the place it plays in has been seen. The others show as "Not heard yet" and can be unlocked, as in
  Scenes.
- The moving bars are the mix's loudest sample, a few times a second (`iop_sound.c output`, `xsg_sound_level`).

## The new game's screen and New Game+

The title's "New game" opens `pcui/page_newgame.cpp` (`runtime/pcmenu/pm_newgame.c`, page `PM_PAGE_NEWGAME`) before
ev1000: the difficulty; New Game+, only once a clear data exists; the randomizer's block below them (`page_random.cpp`,
its places marked). "Start" has the focus, so an ordinary new game is one press more. The five levels lie on one
track whose mark slides to the chosen one (it jumps with `ui_motion = 0`); what the level changes, as four large
numbers, follows right under the options. The save list gives a clear data
the action "New Game+", which opens the same screen with it chosen. What is kept, what never is and why, and where it is
written into the new game: `spec/newgameplus.md`.

## Tests

`port/tools/agent/wingame.py` runs the real game without a window and drives it. `g.pm(op, args...)` sends a command past the UI,
`g.ui("down", "ok", "mouse=960/540", "click")` presses the UI's own buttons, `g.shot(path)` takes the finished picture.

| test | what |
|---|---|
| `tests/test_pm_<page>.py` | each command of a page against the game's memory: what it does, and every refusal |
| `tests/test_ui_flows.py` | the menu played with its buttons and the mouse; where something asks first or opens a list, that the first press changed nothing |

Each has `ROOM`, the test room it needs (rooms.c), and `test(g)`.
