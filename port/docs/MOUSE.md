# Mouse

The game can be played with the mouse alone (keyboard and gamepad keep working alongside).
It is native: the game's own menus hit-test the pointer against their own layout, set their
cursor directly and confirm through their own code, and the field walks the player toward
the pointer.  Settings: Esc > Controls > Mouse (`[mouse]` in settings.ini).

| Where | Mouse |
|---|---|
| any menu list (camp menu and its pages, shops, file screen, choice boxes, battle Ether / Item lists, title, defeat screen), Tech roster, A.G.W.S. list and its segment windows (weapon / ammo / accessory lines), item segments, Ether party / target windows, file slot panels | pointing selects (`hover`), a left click selects and confirms |
| Ether tree (camp menu Ether: Set and Use E.Pts lists, Evolve's slots) | pointing at a node that is an entry of the list beside it (or one of the slots) selects that entry, a click confirms; once the tree pans to it, hover waits for the pointer to move |
| casino (minigame): menu and its submenus, coin exchange, prize shop, data viewer, poker (dialogs, cards to hold, Draw), Nine Reel (reels, Spin, Gets down) | pointing selects, a left click selects and confirms (a held card toggles, a reel stops); with `display.ui = modern` the menu, exchanges, slot machine, poker, the nine reels and the data viewer are the port's screens, where pointing only lights up: a click on a turning reel stops it, on a viewer row chooses it and on the chosen one views it (MINIGAMES.md) |
| Xenocard title menu and its submenus, the menu in a match and its options; deck / card list windows (load, save, make deck, view cards); A.G.W.S. Battle title, machines, weapons (slots and list) and pause (minigames) | pointing selects, a left click selects and confirms; a click on the inactive deck-screen list switches to it |
| Xenocard table (minigame) | the board's cards (both hands, battle, standby and situation slots) are picked like battle units: the card under the pointer is outlined cyan, the current one gold, pointing selects it, a click on the current one confirms; the hand strip of the play / discard prompts (below the board, or above it when a 2P table is turned) is outlined the same way and walks its selection to the card pointed at, a click on the selected card confirms. With `display.ui = modern` the PC table (MINIGAMES.md) instead: a click on a card or an empty place puts the cursor there and confirms, a click on a junk pile opens it and on a card in it reads that card; the pointer only lights things up |
| Xenocard deck building, modern UI | a click on a card of the list adds it, a right click takes it out; a click on a deck row takes one out, on its + adds one; the filter tabs and page arrows are clicked, the wheel scrolls the list under the pointer |
| Xenocard START menu, a match's end and the saved decks, modern UI | a click on a menu row opens it, on an option's other word switches it; a match's end goes on with a click on Continue; a click on a saved deck moves the cursor there, on the chosen one asks to take it, on a row of its cards reads that card; the wheel scrolls the cards. The pointer only lights things up |
| Xenocard main menu, modern UI | a click on a row of the menu or of the open submenu moves the cursor there and chooses it; the pointer only lights things up |
| Xenocard card viewer, card packs, help, tutorial and the choice of the match, modern UI | a click on a viewer row moves the cursor there, the wheel scrolls the list; a click on a pack of the shelf chooses it, on the chosen one, the pack itself or the Open button opens it, the arrows go to the pack before and after, a click on a card drawn reads it; a click on a help category shows its topics, on a topic opens its page, the round arrows and the keys at the foot turn pages; the tutorial's arrows and keys turn its pages; choosing the match, its keys (Accept, Change, Exit) are buttons and a click elsewhere does nothing. The pointer only lights things up |
| Xenocard card packs (minigame) | a click on the pack opens it, a click on an arrow shows the next / previous pack; the opened cards are picked like the table's (pointing shows that card, a click on it is done) |
| Xenocard help (minigame) | index: pointing at a category or topic selects it, a click opens it (a click on the other list goes there); a page: a left click turns to the next page, the wheel turns pages, right click is back |
| battle menu and its lists, choices | the same; in the modern UI the rows as drawn |
| battle moves (both UIs), the L1 / R1 prompts, boosts, pause card (modern UI) | a click presses that row's button |
| battle targets | the unit under the pointer is outlined (pointing never selects it); a click on another unit selects it, a click on the current target confirms |
| field, `field = hold` | hold the left button: walk toward the pointer (run beyond `run_radius`); click a person or a thing that can be used: walk up and use it; a click on nothing does nothing (it never opens what she happens to face) |
| field, `field = click` | click a spot: walk there; click a person or a thing that can be used: walk up and use it; holding also walks |
| field, on a ladder (either) | the pointer above her head climbs, below her feet goes down, to her side steps off there where the game lets her (the floor beside the ladder); held, while the button is down, a click until she is off the ladder or the pad moves her; at the top of a ladder left to the side, a click above her steps her off to the side with a floor as up held does (STAGE10_INPUT.md, Ladders) (`mouse.cpp` `xsg_mouse_ladder`, called by `get_ladder.c`) |
| field, third-person camera (`[game] camera = free`) | moving it turns the camera, the wheel is its distance; left: CIRCLE (talk, examine), right: SQUARE (shoot), middle: TRIANGLE (menu); the pointer is hidden and stays in the window |
| field, either | what can be used: people (talk), save points, shops and exits (the symbols she steps on), boxes, doors, and terminals, desks and switches (the floor's button regions); a person, a save point, a shop or a box under the pointer is outlined, a door or a terminal gets the hand pointer only; she walks to where the game would let her use it, turns to it and presses CIRCLE once the game says it is in reach (and does nothing if it never is); the d-pad, keys or the stick end a mouse walk; a right click turns her toward the pointer and shoots (SQUARE: crates, statues), the only way to aim with the mouse under the overhead camera |
| hints, mouse in use | the hints at a page's foot are buttons to click, CIRCLE's and CROSS's shown as the left and right button; the dialogue's advance mark is the left button, its Log and Auto are words to click; the field's first tips name the mouse's way (the area's map: a click on the small map) |
| slot machine (minigame) | side buttons: bet up / down; a click on Spin! spins, a click on the reel that stops next (or its STOP lamp) stops it; the wheel picks the line. Modern: a click on a line chooses it, its - and + bet less or more |
| A.G.W.S. Battle fights (minigame) | moving it turns the machine (`turn_speed`), left / right / middle button: the weapon of the left hand, the right, both; the pointer is hidden and stays in the window ([MINIGAMES.md](MINIGAMES.md)) |
| the drill (minigame) | hold the left button: the arm, then the drill, move; letting go stops them |
| prompts beside or in a minigame's picture | a click presses that button |
| dialogue, anything else | a left click is CIRCLE (`click_advances`) |
| dialogue, wheel up | the log of what was said; the wheel scrolls it, and down past its end closes it |
| everywhere | right click: back (CROSS); wheel: up / down; middle click: TRIANGLE (camp menu); side buttons: L1 / R1 |
| Settings on the pause card | opens the system screen (also with `enabled = 0`) |
| cutscenes and movies | hold the left button on **Hold to skip** (top right; hidden when the scene starts; shown for 3 s after any button press or mouse movement during it, then it fades out; gone for 1.5 s after a skip) for a second: the scene is skipped as from the pause card. Holding TRIANGLE (keyboard: its key) does the same without the mouse. `script.c PauseSkipCheck`, `game_movie.c`, `mouse.cpp xsg_skip_hold` |
| system screen | a click changes a row, right click goes back, side buttons switch sections, the wheel scrolls |
| title with `display.ui = modern`, New Game, the pause page, the setup card | pointing only lights a row up; one click takes it |

A click on empty space inside an open menu does nothing; it never confirms the selection.
The game's own field camera is the map's and takes no input; only the third-person camera does (port/runtime/freecam.c).

## Settings (`[mouse]`, all live)

| key | default | |
|---|---|---|
| enabled | 1 | mouse play (0: the game ignores the mouse; no hover, hand cursor or outlines) |
| hover | 1 | pointing selects (off: only clicks) |
| field | hold | off / hold / click (see above) |
| run_radius | 96 | game px from the player beyond which walking becomes running |
| click_advances | 1 | a left click on nothing clickable is CIRCLE |
| turn_speed | 100 | how far the mouse turns in the A.G.W.S. Battle, percent |
| hide_after | 3 | idle seconds before the pointer hides (0: never); a key or gamepad press hides it at once, a move brings it back |

## How it works

- xsg-gpu (port/gpu/ui/pointer.cpp) publishes the pointer every frame in shared memory
  (gpu_ipc.h `GpuMouse`): its position in the game's 512 x 448 space, buttons and wheel as
  counters, the options, and `ui_kind` / `ui_index` where the modern UI draws something in a
  layout of its own (choices, title rows, the battle's menu and lists, prompts).
- The game (port/runtime/mouse.cpp, `xsg_mouse.h`) turns that into a per-frame state.  Hooks
  (`#ifdef PORT_HOST`, the matching build is untouched) claim clicks:
  - `WindowSPSelect` (e_battle_win_open.c): scrolling lists and grids, exact geometry.
  - `MenuSelectMove` / `MenuSelectMove2` (window_tex_load.c): command lists, by last frame's
    hand cursor (recorded in `eCursolMain`, open_close_main.c), rows 24 apart.  The hand is the
    brightest one on screen; of equal ones the frontmost (lowest sprite `work`), so a popup's
    hand wins over the list's parked one under it.
  - `TMENU_updateDefault` (twsys_init.c): choice boxes.
  - Pages with their own cursor code: menu_tec.c (roster), menu_agws_para_set.c (A.G.W.S.
    list), menu_item.c (segments), menu_ether.c (party / target windows; the Ether tree's nodes,
    recorded where ether_tree.c `EtherTreeObjectDraw` places them), file.c (slot panels), ov11
    mini_g.c (the casino's screens, slot machine bet), ov10 card_play_sound1.c `CardMainProc`
    (Xenocard title), ov10 card_fread.c (Xenocard list windows, the hand strips), ov10 cgp.c
    `CGPCursorMove2` (the table cursor, by object ids), ov10 card_view_proc.c (card packs, by
    object ids), ov10 card_disp.c `CardHelpProc` (help index and pages), ov12 rg_title.c / rg_select_agws.c
    (A.G.W.S. Battle title and selection, by the rows xsg-gpu draws), menu_agws_para_set.c state 0x40
    (segment windows).  Choices laid out freely go through `xsg_mouse_rects`.
  - title.c, ov01 menu.c `menuBatObjFree` (commands), battle_init.c `curSel` (units),
    `keyCmdGet` (the original UI's attack rows as drawn by `menuKeyGuideDisp`; no stray attacks).
  - look_at_player.c `GameCfPlayerMove`: the stick, from the pointer projected through the
    camera (`viewMatrix`, scale / offset) onto the ground at the player.  Not while a window or
    a menu list is live, nor while the pad walks or in the steering mode (`move_mode` 2).
- Objects under the pointer (battle units, talkable people): with the new engine, by object
  ids.  act_2.c / nml_model_set.c tag each model slot with its actor, eg_game.cpp gives each part
  its slot's id (`xsg_mouse_model_tag`), and the engine draws the parts' numbers into a side
  target; the pixel under the pointer is read back a few frames later and becomes the id
  (`GpuMouse.pick`, engine/eg_mouse.cpp), and eg_outline.comp draws the outlines the game names
  (`g_outline`, selected / hovered) plus, at once, any `g_hoverable` id under the pointer
  (256 bits, ids 1..256).
  Without it (`engine = ps2`): units by their projected body (as `menuActCurPut` places the
  reticle), people by their feet-to-head column on screen.
- What the field can use (port/runtime/field_use.cpp): the same tests as the game's CIRCLE (game.c
  `checkTalkPoint`: `checkTalk`, `checkItemBox`, the symbols `CheckGameSymbol` marks; map_1 `CheckDoorSwitch`;
  call_java_method.c `Check_Locater`'s button locators, read by `GameLocator`), the pointer matched by object id
  (map units: map_2.c `MAP_drawUnitAt` tags unit i as `XSG_OBJ_UNIT + i`) or by an upright column on screen (doors,
  locators, and everything with `engine = ps2`). A walk ends with CIRCLE only when `GameFieldUseNow` /
  `GameLocatorUseNow` name the clicked thing, so a click never uses what she happens to face. A box (not drawn
  through `MAP_drawUnitAt`, so no id) is matched by the screen rectangle around its eight corners: the near,
  top-down cameras of some rooms put the pointer above its column. A click that hits nothing else also takes a
  locator by a column 3.6 tall instead of 1.6: the Foundation's island map (cf2130) floats its entrance signs 2.5 to 3.3 over
  their lines, and those signs are what a player clicks. One drawn behind a counter (the hotel's shopkeeper in cf2050, the
  A.G.W.S. parts seller in cf2120) talks through an unseen stand-in at the counter's front edge: a click on the one drawn
  walks her to the nearer stand-in, since she can never come within `checkTalk`'s reach of the other. A point behind the
  camera (w <= 0) counts as off screen: projected, it lands mirrored, and a door behind cf1751's camera took every click.
- The way a click walks (port/runtime/field_path.c), planned once per click: over the floor she stands on (minimap.c
  `ground()`, her part of the room's walk mesh, Undulate.c), past what the game stops her with (look_at_player.c
  `HitCheckActor`'s people, init_uwamono_sys.c `HitCheckMapUnit`'s circles and boxes: bodies, crates, closed doors; not
  the one clicked, nor a door that opens by itself as she comes, init_map_door.c type 1, like the gate in cf2160's
  railing), each only at the heights where it stops her (a way up stairs passes under or over it). Where the straight
  line is clear (on the floor all the way, 0.1 m off its rim or as near as the nearer end is, and clear of all that) it
  is the way, as before. Otherwise the shortest way between the floor's inner corners and round what stands there, 0.3 m
  off the rim (0.12 where that leaves none; where that leaves none either, 0.04 and along the middle of the narrow
  parts down to 4 cm wide: cf2120's steps, cf2160's gate, MC_DYU04's 7 cm stairs, each such place counted 1 m further so
  only the narrow stretch is taken so), never over a walk-in trigger other than the one she or the goal stands on (a
  door she would go through). She turns for the next point within 0.45 m of one where the line on from there is as
  free as a straight way (else 0.3, else 0.15 m), which cuts the corner short where that does not take her into a
  wall. A way of more than 32 points is planned on from its 32nd. The search looks only at places on the triangles she
  can get to through gaps wide enough for that pass, first along the shortest run of triangles to the goal, and checks a
  step between two places only when it would be taken (a lazy A*); a goal cut off from her (another storey, a lift)
  moves to her nearest place to it. A plan looks at 8000 such steps at most (3000 for each wider pass), about 7 ms at
  the worst on the biggest floors, 2 ms on most. A floor over the tables' limits (2048 triangles, 4096 rim edges, 16384
  grid entries, 1024 places), a plan over that count, or a spot where she reaches no place at all (cf2070's mesh lays
  two planks over each other there) walks straight, as before, never not at all.
  The spot clicked is where the pointer's ray
  first meets that floor (on a floor under a gallery or below stairs it lands there, not at her own height); a spot off
  it (a wall, a railing, a floor not linked to hers) or inside what stands there moves to the nearest place she can
  stand. Nothing reachable: as far as she gets toward it, or nothing when that is where she is. She moves only by the
  stick (the pad's), so events, traps and enemies see a pad. Stopped for 40 frames (someone stepped in), the way is
  planned once more with the spot ahead of her kept clear; stopped again, she stops as before. A plan takes 0.1 to 7 ms
  (cf2180: 500 triangles, 160 places). Holding the button steers as before, toward the pointer, without a plan.
- What the pointer says: over a door the hand gets a small "Open" tag, over a terminal, desk or switch "Use"
  (`GpuMouse.g_use`, hud.cpp `UseTag`), since those have no outline; at the screen's right or bottom edge the tag goes to
  the hand's other side. Greyed battle commands and Ethers / items say why
  beside the row (hud.c `menu_off`, `why_off`: "Sealed", "No items", "1 EP short", "No one to use it on"...). With the
  mouse in use the tab bars' side keys (Q / E, Z / Shift) are not drawn (their room is kept, nothing moves), the skip
  prompt shows the left button, Auto battle is a word to click, and New Game's Controls box names the mouse's buttons.
  The casino (casino.cpp) draws no key names for the mouse: not the foot's cursor and bet keys, a row's key chip, or the
  Spin button's glyph, since the rows and buttons on screen are clicked.
  The fight's move cards keep their key caps: with the names hidden a card is only its cap, and the Tech Attacks
  list names its combos by the same caps.
  A click on a message box turns it even where a click elsewhere picks (a fight's targets).
- In a cutscene, two buttons sit before **Hold to skip** while it shows (`hud.cpp SkipDraw`): Pause presses START
  (the scene's pause card, where a click on Resume or Skip cutscene goes on), Fast-forward turns the game's turbo
  on and off (gold while on; `GPU_MOUSE_UI_TURBO`, `pointer.cpp PointerTurbo`). With the mouse the pause card's
  rows show icons instead of key caps (`screens.cpp PauseDraw`), and New Game's controls box lists the mouse's
  buttons, these two among them (`page_pause.cpp FirstControls`). Elsewhere fast-forward has no mouse button: Tab.
  In the field the middle click's menu has System (settings, saves, quitting). A headless run's "Open folder" shows the path instead
  of opening a file manager.
- Tagging your own 3D objects (a card, a part, a reel): ids `XSG_OBJ_FIRST`..`XSG_OBJ_LAST`
  (65..255, above the actors).  Bracket
  the object's nml model entries (`nmlModelEntry`, `nmlModelEntryCard`) with
  `xsg_mouse_object_begin(id)` / `xsg_mouse_object_end()`, as act_2.c brackets actors; only
  opaque draws write the id.  Then `xsg_mouse_object_pick(ids, n, sel)` picks among them like
  battle units (cyan hover, gold current; only a click changes the target, a click on the
  current one confirms).  The Xenocard table does this: card_fread.c tags each board card with
  its cursor target (`XSG_CARD_TAG`, zone * 16 + index, as cgp.c `CGPCursor2Pos` reads them).
  It needs the engine; without it (`pick` -1) nothing is picked and the pad works.
- Confirming goes through the game's own path: a hook sets the cursor and taps CIRCLE through
  the pad (sdk.c `scePadRead`), so sounds, checks and transitions are the game's.  A press
  nobody claims is offered again for two more vblanks (the game's logic may run every other
  vblank), then becomes its pad button (right CROSS, middle TRIANGLE, ...).  A keyboard / pad
  cursor move (sdk.c) makes hover wait for the pointer to move again.

With `engine = ps2`
(no object ids) the Xenocard table's cards, the turned hand strip and the card-pack
models are not picked either (the strip below the board is, by its drawn layout).  In a 2P
Xenocard game only player 1 (pad 1) is driven by the mouse.

## Testing

`[debug] menu_test_set` takes `MOVE=x/y`, `CLICK=x/y[/button]`, `PRESS` / `RELEASE` (same form) and `WHEEL=n` (game
coordinates) at a vsync; `XSG_MOUSE_LOG=1` logs presses, taps, list clicks and field walking (each way planned: its
points, what is in the way, the time it took). `xsg_path_last` holds the last way (count, then x, z);
`.work/tools/path/path.py` clicks world spots in a room and draws her way and trail on the picture, `plan_view.py` the
room's walk mesh from above. Without the game, `rooms.py` takes every room's walk mesh and its doors, people and units
off the disc and `allrooms.c` (field_path.c built for the host with the game's flags, `build_allrooms.sh`) plans
between every two of them in each, in under a minute, times each plan and lists the ways not found: apart in the mesh
(another storey, a lift, a part of its own), only through another door, or the planner's own fault.

A test that drives the game over the agent link (`wingame.py`) moves the real pointer with `g.ui("input=0:MOVE:x/y:1")`
and clicks with `g.ui("input=0:CLICK:x/y:3")` (`MCLICK`, `RCLICK`: the middle and right buttons; window pixels; `xsginput::TestInput` makes SDL events, which reach the
HUD pointer, the title and the game's menus as a real mouse would). `g.ui("mouse=x/y")` and `g.ui("click")` move only
the system screen's own pointer. The setup card runs before the link is up: `[debug] input_test` (same specs, frame =
setup frame) reaches it, since its loop reads the queued events headless too.
