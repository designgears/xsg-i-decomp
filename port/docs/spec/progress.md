# The Progress page: what is counted, and how it is known

Page `port/gpu/pcui/page_progress.cpp`, game side `port/runtime/pcmenu/pm_progress.{h,c}`, table `pm_progress_table.h` (indices only, made by
`.work/progress/gen.py`). Names, contents and the number of cards are read from the disc at run time.

## Where it comes from

All 386 scene scripts (`scene\st*.evt`) and the event scripts were decompiled again (`.work/progress/alldec.py`, `second.py`, `allraw.py`). Only the
scene scripts give or place anything; the events set the story's flags and jump on.

| kind | total | flag | how the total is known |
|---|---|---|---|
| Story | 226 | 1..399 (`MenuScenarioNoGet`) | every flag an event script sets. The page shows how many lie at or below the last one set |
| Items found | 246 | `0x79EC7 + n`, n = index in `karakama\itembox.dat` (`taskItemGet`) | the different n that scripts place in rooms: 270, less 5 of the drill, 18 behind Segment Addresses, and n 404 (below) |
| Segment Addresses | 18 | address 3201.., decoder 3221.., opened 3241.. | the game's own page; scripts set exactly these 54. The rooms whose scripts set a decoder's flag are in the table too (`segments[].decoder`): the area map's key |
| Drill | 10 | the same flags, n 541..545 and 551..555 | `CreateContainer` gives 541..545 once each; the script of room 160 places 551..555. 501..540 come back every time |
| Casino | 46 | `SaveData + 0x15190 + n`, n 2..50 without 36..38 | `mini_g.c init_shpmenu` hides these once bought |
| Xenocard cards | 148 | two bits a card at `SaveData + 0x15094` | `card.dat`'s own count; the packs' lists hold 147 of them, the last is a prize of the card game |
| Gnosis | 26 names | `UmnDataBaseMonsterCheck` | the database's 29 units without the two the game never enters; two units of one name are one |
| Keywords | 245 | the story flag in each one's header | `db_fileno.txt`; every flag needed is set by a script |
| Ether | 66 | `dataEtherLearnGet` | start, tree (`etree.bin`) and events (`dataEtherTecSet`), each at the character whose own it is |
| Tech Attacks | 45 | `dataSpecLearnGet` | start, level table, events, KOS-MOS' four emails |
| A.G.W.S. | 6 | `PartyTakeAgwsCheck` | ids 17, 18, 24 (scripts), 22, 26, 27 (shops) |

The overall figure is the mean of the eleven shares.

## Where, and when it can be had

A scene is entered only through a script's `jumpCF`. `.work/progress/windows.py` follows these from every place an event sets the party down, with the
story flags known at that moment; an `if` on anything else counts both ways, and locked doors are not known. So "cannot be entered" is certain,
**"within reach" means the room can be entered, not that no door in it is locked.** The simulator's rooms (the scenes ending in 9) open at the points
in `umn.md`, and need the EVS plug-in.

**Lost for good:** 33 finds whose rooms close and are not in the simulator.

| finds | room | gone from story point |
|---|---|---|
| 24 (n 92..115) | Elsa while the Gnosis are aboard (cf0680, 0690, 0700) | 143 |
| 1 (n 1) | Woglinde cf0120 (no copy in the simulator) | 35 |
| 3 (n 237, 241, 242) | Kukai Foundation cf2080, cf2100 | 360 |
| 3 (n 255, 266, 267) | the Foundation under attack, cf2180, cf2230 | 373 |
| 2 (n 396, 464) | the Master Key's box, the stolen equipment: the story leads there | 107, 330 |

A box placed in a staged scene does not count as within reach there: cf0701 (Ziggy and MOMO, entered once from cf0690) puts the player off the
map, out of control, and goes back to cf0700, so n 1's box in it cannot be taken (`gen.py`'s `STAGED`). The Elsa's three rooms are entered only
while flag 141 is set and 142 not (cf0650, cf0660, cf0670's doors); story flags are never cleared, so nothing brings the player back to them.
`.work/tools/log/missable.py` checks the warning of every goal against `windows.py`'s reach: a find counted as lost must not be in reach at any
later point, nor open at its goal only through a staged room.

**Decoder 7** is given only in cf0381 and cf0382 during the attack on the Woglinde, not in the simulator's copy cf0389. Without it Segment Address 7 and the
robot's right arm are lost from point 103.

## Checked

- Copies of 40 saves of the owner's, read outside the game: nothing found before its time, no flag set that the table does not know, prize and door
  of every Segment Address agree. 245 of the finds are taken in at least one save.
- A public guide, not used as a source, gives the same 48 for the Elsa, 20 for the U-TIC battleship, 18 addresses and 26 Gnosis.

## Left out

- **Skills**: 67 are on accessories, for 22 of them I found no place to get the accessory.
- The second M.W.S. box (n 404, cf0100): placed by the script, taken in none of the saves.
- Emails as a total: which ones come depends on the answers. The page says how many came and how many can still be answered.
- Things people give (decoders count through their Segment Address), A.G.W.S. parts (can be sold), minigame records (the A.G.W.S. Battle, poker and the
  slot machine save none), enemies outside the Gnosis database (not recorded).
