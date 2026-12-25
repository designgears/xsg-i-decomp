# Items page (`PM_PAGE_ITEMS`)

Sources: `src/main/menu_item.c` (the page), `src/main/menu_1.c` (lists, prices, equip checks), `src/ov01/calc.c`
(effects), `src/main/window_tex_load.c` `MainMenu()` (what happens after the page returns a mini-game).
Item data below was read from the disc's `yamamoto/batdat.bin`, `karakama/evtitem.dat` and `endou/mapex.bin`; nothing
was run in the game.

Files: `port/runtime/pcmenu/pm_items.h`, `pm_items.c`, `port/tools/agent/tests/test_pm_items.py`.
`sizeof(PmItems)` = 367,360 bytes (the same from the i686 and x86_64 compilers).

## Leaving the menu (for the core loop)

`PM_ITEMS_USE_KEY` on a passport sets the game's global `mini_game_no` (12..15) and answers `PM_OK`,
`val[0] = PM_KEY_MINIGAME`, `val[1] = mini_game_no`. On the PS2 the page returned the key item's id and `MainMenu()`
stored it and closed the menu (`window_tex_load.c:647-649`). So:

1. **Before the loop**: `mini_game_no = 0; UmnSimulationNo = 0; MenuDrillCall = 0;` (`window_tex_load.c:586-588`).
2. **After every command**: `if (mini_game_no) ` leave the loop, without waiting for `PM_CORE_CLOSE`.
3. **After the loop, once the menu's own resources are released** (`window_tex_load.c:680-727`). `mini_game_no` stays set
   while its branch runs; nothing in `MainMenu` clears it until the next opening.

| `mini_game_no` | key item | what `MainMenu` does |
|---|---|---|
| 12 | Battle Passport | the mini-game branch with `xglCdLoadOverlay(12)`, `func_00A01EA8()` |
| 13 | Card Passport | the mini-game branch with `xglCdLoadOverlay(10)`, `func_00A00338()` |
| 14 | Casino Passport | the mini-game branch with `xglCdLoadOverlay(11)`, `func_00A00070()` |
| 15 | Drill Passport | `MenuDrillCall = 1`, then the normal way out |
| 0 | none | the normal way out |

The mini-game branch, in this order (`:689-717`): `xglCullingIgnoreOff`, `nmlModelSendMenuEnd`,
`GameStateRestoreCameraLight`, `Game_Data_Push`, `ACT_init`, `MenuCfTaikiPush`, the overlay and its entry,
`MenuCfTaikiPop`, `xglRenderClearDepth`, `nmlModelInit`, `xglCdLoadOverlay(1)`, `ACT_init`, `Game_Data_Pop`. It does
**not** run `GameResourceWorkReload`, `GameCfPlayerLoadResource(1)` or `MenuGameDataPop`.
The normal way out (`:718-726`): flag `0x40` on, `GameResourceWorkReload`, `GameCfPlayerLoadResource(1)`, `MenuGameDataPop`,
flag `0x40` off. Its condition `!MenuDrillCall || !UmnSimulationNo` is always true for the drill.
Both end with `GameLoopState.flags &= 0xfbffffff` (`:728`).

For the drill, `MainMenu`'s caller does the rest (`game.c:2263-2282`): with `MenuDrillCall` set it stores the player's
position and scene and jumps to scene (0xA0, 1). `MenuDrillCall` must therefore still be 1 when `MainMenu` returns; it is also
read at `game.c:222`. If the core loop only replaces the `while` loop of `MainMenu`, nothing after it has to change.

Nothing else on the page affects the exit. Bio Sphere, the Segment File and the robot parts set no global.

## What the page shows

- Eight tabs (`msg00_0_0036D670`, `menu_item.c:1121-1263`, L1/R1 `:2785`). The lists are `MenuSortSet`'s (`menu_1.c:1552`):

| tab | list | ids |
|---|---|---|
| 0 Items | consumables | 1..72 |
| 1 Special Items | key items | 1..254 |
| 2 Character Weapons / 5 A.G.W.S. Weapons | weapons | 1..69 / 70..114 |
| 3 Character Accessories / 6 A.G.W.S. Accessories | accessories | 1..128 / 129..180 |
| 4 Character Ammo / 7 A.G.W.S. Ammo | ammo | 1..63 / 64..178 |

- `MenuEquipStealMaskCheck()` (flag 0x3F9): tabs 2..7 are empty and key item 10 (M.W.S.) is left out
  (`menu_1.c:1609, 1615, 1665, 1682`). Published as `equipment_stolen`.
- Weapon 69 has a blank name while `MenuShionMwsCheck()` is 0 (`menu_1.c:467`). `MenuTextGet` does that; the entry is still listed.
- Tab 0 shows the party: attack members, then reserves (`PartyAllPartyGet(.., 0)`, `:2745`), tagged by `PartyAttackerCheck`
  (`:704`), with level, HP, EP and points to the next level (`MenuStatusDisp`). At level 99 the PS2 shows -1 there.
- For a Frame Repair it shows the A.G.W.S. instead: the first six owned, or always 18, 19, 20 while the scenario number is
  0x90..0x98 (`:2749`).
- Sort orders (`msg00_2_0036D6A8`): Categorical = id ascending, Numerical = count descending, Alphabetical = the sort name
  (one letter in the US text). The choice is stored as 2 x choice in `SaveData + 0x10254 + tab` (`:3028`), so it is in the save:
  `PM_ITEMS_SET_SORT`.
- Money and play time are the top menu's (`menu_top_command_check.c TopFaceExWinMain`). `PartyTimeUpDate()` writes the play
  time to `SaveData`; the top menu called it every frame and it only adds the time since the last call.

## Using a consumable (`PM_ITEMS_USE`, `PM_ITEMS_PREVIEW`)

`MenuItemUseCheck` (`:32`) decides whether and on whom:

| answer | condition | here |
|---|---|---|
| 0 | item flags (+4) without 0x8000, or no menu attribute | denied: "This item cannot be used here." |
| -1 | item 36, neither 0x400000 nor 0x20000000 in `GameLoopState.flags` | denied: "This item can only be used at save points." |
| 1 | attributes (+0xC) & 0x1E43, target byte (+8) without 0x10 | one party member |
| 2 | the same with 0x10; item 36 when allowed | the whole party |
| 10 | attributes & 0x2000 | one A.G.W.S.; the page refuses when there is none (`:2825`) |

On the disc that gives:

| items | effect | target |
|---|---|---|
| 1-4 Med Kit, S, DX, MAX | HP +50, +150, +300, +2000 | one |
| 5-8 Ether Pack, S, DX, MAX | EP +10, +20, +50, +100 | one |
| 9 Rejuvenator | HP +2000, EP +400 | one |
| 36 Bio Sphere | HP +2000, EP +400 | all |
| 37, 38 Frame Repair A, Z | 25 %, 50 % of max HP | one A.G.W.S. |
| 41 Skill Upgrade | skill level +1, at most 5 | one |
| 42-44, 45-47, 48-50 | T.Pts, E.Pts, S.Pts +10 / +50 / +100, at most 9999 | one |

Every other consumable (10-25 battle items, barter items) has no 0x8000 bit: not usable in the menu, Revive and Cure-All
included.

Refusals on a target (`:2932-2982`, A.G.W.S. `:2878`), tested as an if/else chain on the item's attributes:
1. item 36: everyone's HP **and** EP full;
2. attribute 1: HP full (that member, or everyone for a whole-party item);
3. attribute 2: EP full;
4. 0x800 / 0x400 / 0x200: T.Pts / E.Pts / S.Pts at 9999;
5. A.G.W.S.: HP full.

Then `MenuBoxDec`, then `calcUseItemMenu(target, item)` (`:2983-2989`), which finds the whole party itself.

The preview runs `calcUseItemMenu` on the real records and puts them back: the unit record (0x180 bytes), the character
record (0xA8) and the skill level. That way Recovery-x2 (Life Stone, "Recovery Double") and all caps are the game's. It assumes
nothing else runs between the two, which holds as commands run on the game thread. For the menu's items `calcUseItem` writes nothing else.

## Key items (`PM_ITEMS_USE_KEY`, `:2839`)

- 11 Segment File: always opens the segment page.
- 12..15 passports: only with flag 0x400000, i.e. the leader within 0.7 of a map symbol of kind 8, an EVS point
  (`game.c:1660-1722`). A save point does not count.
- Every other key item: the PS2 page did nothing, without even a sound. Here: denied with the page's "cannot be used" text.

## Segment File (`MenuItemSegmentMain`, `:2171`)

Read-only; no op changes anything. 18 segments, flags per segment i (from 0): 3201+i address found, 3221+i decoder found,
3241+i opened. All three: drawn as complete.

- Location text only with the address; item name and text only when opened.
- Six segments hold robot pieces (`subRoboPartsCheck`, `:1860`). When the finished part's flag is set, the part's name replaces
  the piece's (`:2365-2425`): 1 head (0xCE5) Seraphim Bird, 2 body (0xCE7) Kelbim Dragon, 7 and 9 arms (0xCE6) Throni Blade,
  3 and 8 legs (0xCE8) Dominion Tank. Before that the name is the key item's (56..61).
- The page draws a robot from the pieces owned: `segment_robot`. With an opened robot segment selected it lights up **all**
  opened robot segments (`:2468-2478`): in the snapshot, all entries with `robot != 0`.
- The texts are `endou/mapex.bin`, which `MainMenu` loaded at every opening. `pm_items_open()` loads it into its own buffer
  (one 1920-byte synchronous read, once per run) and points `map_ex_text` at it. If another disc read is pending the read is
  refused, the texts stay empty, and the next opening tries again.

## Inventory for the other pages

- `chars` bit n = party id n; `agws` bit n = id 17 + n. From `MenuWeaponEquipCheck`, and `MenuAccessoryEquipCheck(.., -1)`,
  which only tests the mask: slot rules (one body, one head, no duplicates) belong to the equip pages. An accessory's mask
  does not say whether it means characters or A.G.W.S.; the id range does (128 / 129).
- Counts leave out what is equipped.
- `attack`: a weapon with +0x10 set takes its power from the loaded ammo (`calc.c:1554`), so its standard ammo's attack is
  published. The ammo actually loaded can differ. Many beam weapons come out as 0: their power is in the technique, and the
  description gives it ("Beam EA120%").
- `buy` / `sell` are `MenuBoxMoneyGet(.., 0 / 1)`: buying has the shop level discounts, selling is half the undiscounted price.
  What a shop really buys back is the shop page's rule.
- `adds` decodes only skills of type 0x8000 (`calc.c:824`). Status protection and the like is in the description.
- Weapon record offsets used beyond the decomp's names: +0x10 ammo class, +0x1A standard ammo, +0x1C defense (`menu_shop.c`,
  `calc.c:1604`).

## Surprises

1. **Party ids: `pm.h`'s comment is wrong.** `char_name_6` and the equip masks on the disc say 1 chaos, 2 KOS-MOS, 3 Shion,
   5 Ziggy, 6 MOMO, 7 Jr. (4 unused). `MenuMaryIdChange` also makes 11 Mary and 12 Soldier possible in the attack party, so
   `party[]` can hold ids above 7.
2. A Skill Upgrade at skill level 5 is taken and does nothing: the page has no check for it. Kept, with `val[2] = 0` so the UI can
   ask first. The upgrade does not touch the points towards the next skill level.
3. A Rejuvenator is refused to someone with full HP even if their EP is 0 (first attribute only). Kept.
4. Bio Sphere also works at EVS points, though its text and the page's help say save points only.
5. "Press Triangle at AP6" in the item texts is the battle's whole-party variant. The menu has no such thing: state 0x22 reads
   only confirm and cancel, and Bio Sphere is the only whole-party item.
6. With debug `plMuteki` on, `calcHp` does nothing: the item is taken and HP stays. As on the PS2.
7. Skill Upgrade on a guest (id 11, 12) would write past the skill level table (`calc.c:722`). Same as the PS2 page; the preview
   puts that byte back too.

## Left out

Cursor memory (`MenuKeepSelect`), slides, tab animation, the segment page's layout, sounds. After using the last one of an
item the page went back to the list; here `val[1] == 0` says so.

## Needs from the lead

1. **Core loop**: "Leaving the menu" above. Call `pm_items_open()` at every opening, before the first publish. Accept this page's
   use ops only for `PM_SCREEN_CAMP` (a shop never let you use items, and does not handle `mini_game_no`).
2. **`pm_text` drops symbols the item texts use** (each becomes `?`): JIS 0x2224 (triangle), 0x2222 (square), 0x217B
   (circle) in "Press Triangle at AP6" and the "Double Buster" texts, best as `PM_GLYPH_*`; 0x2641 / 0x2642 (alpha, beta) in
   "Neo Armor". Checked against every text in `.work/catalog.txt`; only two Japanese character names, never shown, are left besides these.
3. **`#` escapes** (`xgl_font.c xglFontAscii2Euc`): `##` is `#`, `#hh` a glyph. `pm_text` passes them through. The key item texts
   use them and `key_text()` in `pm_items.c` converts them there. If `pm_text` learns them, remove `key_text()`: run twice it
   would eat "#1".
4. `calcCopyParaMake` prints two lines per A.G.W.S. with a pilot at every stat calculation (`calc.c:144`). At a few
   snapshots a second that fills the log; consider silencing it on the host.
5. `pm.h`: fix the party id comment (surprise 1).

## Not sure

- `#8B` in the Segment File's text is converted to the circle: from the rule (the page opens it on circle), not from the font.
  `#62` in "Don't lose this item, or else#62" is written as "...", a guess.
- `wagl`: the name is the decomp's; I did not trace what it does in battle.
- `status` is expected to be 0 in the menu, since only HP and EP are copied back after a battle (`calc.c:221`). The PS2 page never
  showed it.

## Tests

`test_pm_items.py`, written but not run: `test(g)` in room `menu` covers every op with a success and a denial, compares memory
around the previews, and restores what it touched. The passport's success path is in `test_minigame(g)`, apart, because the
menu closes and a mini-game starts. The snapshot struct itself is not tested (its address belongs to the core).
