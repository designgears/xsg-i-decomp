# The randomizer

Files: `port/runtime/xsg_mix_rules.c` (the mix itself, no game state), `xsg_mix_table.h` (which boxes take part and when each
shop opens, made by `.work/tools/randomizer/gen_table.py` from the scripts), `xsg_mix_fights.h` (which enemy groups may
swap, made by `.work/tools/randomizer/fights.py` from the battle files and the scripts), `xsg_mix.c` (when a game is mixed,
the save, the menu's page, the fight's swap), `xsg_mix_list.c` (the list for the player), `pcmenu/pm_mix.h`,
`port/gpu/pcui/page_random.cpp` (the options).

An option of a new game, off by default. It mixes, each on its own: what the containers and finds hold, what the shops
sell, what enemies drop and can be stolen, and (off until chosen) which enemies an ordinary fight brings (section 7).

## 1. Where it happens

The game's tables are not changed on disc. They are read as always, then mixed in memory from the seed:

| what | table | read by | mixed |
|---|---|---|---|
| containers and finds | `ItemBoxTbl`, karakama\itembox.dat, 601 rows of 8 bytes {kind, id, count, weight, money} | `InitUwamonoSys()` in `Game()` | in `Game()` right after `entryFirstInit` (src/main/game.c), on every start and load |
| drops and steals | the gain table in `batDatBuf` (yamamoto\batdat.bin, offset at +0x34, 154 rows of 20 bytes up to +0x38) | `entryFirstInit` | the same place |
| shop stock | `ShopData`, a record of shopdata.bin (20 of 0x170 bytes) | `pm_shop_open` (pcmenu/pm_shop.c) on each visit | right after the copy, every visit |

A gain row: +0 experience, +4 money, +0xA/+0xB the chances of the normal and rare drop, +0xD..+0xF the kinds and +0x10..+0x12
the ids of three drops: normal, rare, and one an enemy leaves under a status. Stealing (`specNusumuProc`) takes the rare one,
else the normal one. A shop record: rows of 20 ids, 0 items, 1 weapons, 2 accessories, 3 ammo, 4-6 the A.G.W.S.'s, 7 frames,
8 generators.

## 2. Why the game stays finishable

The scripts ask only for key items (`checkItem(10, …)`, `removeItem(10, …)`, `getItemName(10, …)`; the classes in
.work/progress). Nothing else a script waits for is in a table that is mixed. So:

- **Containers and finds.** Rows of kind 10 (key items and decoders) never move, nor does anything put in a row's place.
  Left out entirely: the 18 Segment Address prizes (7, 33-35, 63, 119, 120, 143, 198, 320, 321, 363, 385, 386, 450, 452-454,
  named by the Segment File), the drill's rows 501-555, every row no script places (247 of 601 take part). The rest are dealt
  out again in three pools, each only among itself: items, weapons, ammo and accessories of the boxes that can be had at any
  time; the same of the 33 boxes that are lost for good once the party has passed (the list in `progress.md`), so nothing can move from a box one can always come back to into one that is gone, or the other way; money
  among the boxes that hold money (the purses keep a purse's model). A row moves whole: a box gets another's thing with its
  count.
- **Shops.** Only rows 0-6 of the shops that open in the story (shops 2, 5, 6, 19, 20 are left as they are: a test shop, the
  one that will not sell while the equipment is stolen, and the places only to sell). A shop sells as many things of each
  row as it did, chosen from what any shop sells in that row up to two stretches of the story later (seven stretches, by the
  story point at which the shop opens: 0, 115, 158, 301, 346, 362, 389). Frames, generators, the A.G.W.S. and the cards the
  code adds are left alone.
- **Drops and steals.** Each of the three drop slots is mixed among the rows that have a drop there; the chances stay with
  the row (so a rare drop stays as rare). The drop kinds in batdat.bin are 0, 1 and 3 only: no key item can be among them.
- Gifts of the story (`addItem` / `addItemWin` in the scripts) are not mixed.

When in doubt a box is not mixed: it is not in `xsg_mix_box_list`. `.work/tools/randomizer/mixcheck.c` proves the rules for
many seeds without the game: every key item is where it was, every pool holds what it held, nothing lost-for-good is
elsewhere, no shop sells too early.

## 3. The same game everywhere

The mix uses only 32-bit integer arithmetic (splitmix32, one stream per part: boxes, lost boxes, money, each drop slot, each
shop row), an unbiased draw below n and Fisher-Yates. The order is the tables' own. So one seed and options make one game on
every system and build (`mixcheck` runs the same seeds in a 32- and a 64-bit build and compares them).

## 4. In the save

The PC save's header (`pm_save.h`, `mix[16]`): [0] = 1, [1] the options (1 containers, 2 shops, 4 drops, 8 enemies), [4..7]
the seed.
A load sets the mix before `Game()` mixes; a new game takes what the page chose and the next new game is ordinary again unless
chosen again: New game always opens with the randomizer off, and turned on it keeps the kinds chosen last with a new seed
(`page_random.cpp RandomOpened`), so nobody starts a mixed game without choosing it. A save without it (all saves from before, a PS2 card's) is an ordinary game. A game exported to a PS2 card loses it.

The save list shows "Randomized" on the row and the seed with the options in the details. In the camp menu's Saves a mixed
save, and the save screen of a save point, also have "Write the randomizer's list" (`PM_MIX_LIST`): `Randomizer/Seed XXXX-XXXX, N.txt` in the save folder, every
mixed container by place (now, and what it held), the shops, the changed drops and steals, and which group comes for which.
It is made from the disc's tables and the save's seed, so it names what is not found yet too: it is for whoever asks for it.
Only these two offer it, as only they take the randomizer page's commands (`pm_core.c page_used`); the title's Load does not.

## 5. What else knows

The Progress page reads `ItemBoxTbl` itself (`pm_progress.c`), so its names of finds and its missables are what the boxes
really hold. The Log takes the names from there. The area map counts boxes and does not name them. The U.M.N.'s enemy pages
read the gain table live. A box that was first a key item is not mixed, so nothing that names one is wrong.

## 6. Checked

`.work/tools/randomizer/run.sh`: 500 seeds pass `mixcheck` in a 32- and a 64-bit build with the same result; one seed listed
twice gives the same list. In the game (`check.py`, `real.py`, `fight.py`, Linux): the boxes in memory equal that list
after a new game and after a quicksave is loaded again; an ordinary game's equal itembox.dat and its log has no `[mix]` line;
shop 3 and the Progress page's finds of the Woglinde differ from an ordinary game's; the save list marks the mixed save; the
options from the title start a mixed game; back at the title the options show the last choice, and turned off the next game
is ordinary; a mixed save loaded from the title is mixed, and an ordinary, a mixed and an old save loaded over a running
game are each as saved; the Progress page as the player has it names no find not made yet; an ordinary fight brought
another battle file's group, was won, dropped that seed's drop (an accessory where the disc has an item), and the room's
battle file was back afterwards; the list was written from the camp menu; New game after a mixed game opens with it off, and on again with the kinds kept and
a new seed. Not seen: the list button at a save point (believed from the code), a box opened by walking to it (the
scripted walk did not reach one), a steal (believed from the code: `specNusumuProc` reads the same mixed gain rows), Windows.

## 7. Enemies in ordinary fights

Off unless chosen (options bit 8). A fight is an ordinary one when an enemy on the map is touched (`Check_Encount` with
`enable` 0) and the enemy has no `encounter_event`: bosses, story fights and fights a script starts are never swapped. The
group the game chose may then be swapped, when the fight begins (`battleProc` in `Game()`, src/main/game.c), for another
group of the same pool:

- **The pool** (`fights.py`): a group of an ordinary enemy of the room (one placed with `setGroup` and no event), in a battle
  file no script and no drill asks for by group, not also used by an event fight with scripts, every unit with a gain row.
  Left out as well: VOK04B (battle file 7, Allen's A.G.W.S. lesson, cf0322) and ELS04B/ELS05B (16, 17, where A.G.W.S. is
  forced on). 216 groups.
- **The same stretch, about as strong:** the stretch is the battle file's map number / 100 (the story's areas), and within
  it groups go in tiers by experience (a tier ends at 1.5 times its weakest). A tier of one is left alone. 28 buckets, at
  most 9 kinds each. In each bucket the groups are shuffled from the seed (`PART_FIGHT` + bucket), so each group always
  brings the same other one in that game.

**Why it is safe.** The PS2 fight takes everything from the room's battle file (`thinkBuf`, yamamoto/think/thinkNNN.bin, at
most 11220 of 0x4000 bytes) and the group number: the units, their AI scripts (offsets into that file), the arena (its own
map, loaded from the disc to its fixed place), the camera. Enemy models load from the disc into the fixed 1 MB slots 3-5
(the field's copy is used only when the room holds the same model), unit sounds per unit, the music by boss or not. So the
swap loads the other group's whole battle file into `thinkBuf` and sets its number and group (`xsg_mix_fight_in`): the fight
is exactly as in its own room, the largest groups too (5 units: group 10 of battle file 64, two Shot Crabs and three Vives,
brought into cf2809, whose file is 66, loaded its models, sounds and arena and drew all five). After the fight the room's file, number and group are put back (`xsg_mix_fight_out`); "Try again"
keeps the swapped group. The log says `[mix] fight: group G of battle file F, instead of group g of f`.

Drops and steals follow the group that came (its gain rows, mixed or not by the drops option).
