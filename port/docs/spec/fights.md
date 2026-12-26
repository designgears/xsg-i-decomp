# Fights played (2026-12-25)

Which fights were played on the PC port, how they ended and what is special about them. The auto battle (`[game] auto_battle`,
MENU.md "Difficulty, cheats, auto battle") played them unless it says otherwise; "original" and "story" are `[game] difficulty`.
Tools: `.work/tools/play/` (`bosses.sh`, `boss.py`, `techs.py`, `story_boss.py`, `room_fights.py`, `orig_fight.py`, `heal_test.py`).
What is still open is in ../TODO.md.

## How they are started

- **Battle tests** (cf9001 to cf9026): the developers' 17, from the test room, with the level-1 pair they bring (`bosses.sh`).
- **Story bosses**: by their own map event, from the save nearest their point, with the story flags up to it set and the room's own
  flags (`story_boss.py`), played from the start to the map after the result screen, and a save there.
- **Ordinary fights**: walked into on the map from a save in or near the room (`room_fights.py`).

## Battle tests and the test fight

| fight | how it ended | special |
|---|---|---|
| cf9001 to cf9026 | all 17 seen to their end, on story with one-hit and haste | the level-1 pair of each test |
| Tiamat (cf9021) | won with a level-40 save's late party (`boss.py`) | only Shion and Jr. can end it; its result screen comes before its scene |
| Simeon test fight | every Ether of the six, their tech attacks, the A.G.W.S. weapons of the four who can board (`techs.py`) | KOS-MOS and Ziggy see Board greyed; seen at 16:9, a row at 21:9, 3440x1440 and 1440x1080 |

## Story bosses

| fight | point | how it ended | special |
|---|---|---|---|
| cf0740 (ev2290) | 110 to 113 | won about one fight in two from save 110's low levels | the boss's blow to all is near the party's HP and it heals itself. The party record is the fight's in both builds (Jr.'s A.G.W.S., 18, alone at place 8): the menu shows its pilot and "Set by this fight" over the empty places |
| cf0850, cf1440 to cf1460, cf3021 (four rounds) | | seen from the start to the map after the result | cf3020 after the last round is dark in both builds (the player stands at the shaft's bottom) |
| cf1030 (A.G.W.S.) | 152 | won, also in the 64-bit build | the hit list of an A.G.W.S. fight has no enemies, in both builds |
| cf2170 | | won without one-hit | after it no script starts a fight that was not played but the three below and cf2799 |
| cf2799 (cf2790's E.V.S. boss) | | won | comes from map trigger 3, the line at the shaft's bottom (y 15 and below), after the breakables and the lift |
| cf3130 | | won without one-hit | the first save after the fight is refused ("You cannot save right now."), in the original build too; the next is taken |
| Mintia (cf2180, cf2041; MOMO leading) | 361 | story: won in 86 s (11000 EXP, 18000 G, her talk follows). Original: not ended in a test's time (cf2180 5817 of 7777 left, cf2041 2589 on easy); lost once at 199 s with 4393 left; held 290 s with 3315 left on the next build | her drain and her blow that leaves 1 HP keep the party healing (74 to 76 items a run); her ST Lock is a good status of hers that blocks others |
| Great Joe (cf1881; Jr., KOS-MOS, Shion) | 374 | story: won in 44 s (9000 EXP, 300 G, his talk follows). Original: four runs of up to 5 minutes lost (106, 148, 241, 159 s, him at 1121 to 1988 of 9999) | an optional boss that wants a stronger party than the story's at 374. His blow on the whole party (517) comes five to eight times a fight; after his Focus Ether Atk (629) it did 538, 786 and 810 at once, which fells Jr. and Shion from full HP on a critical. Down Force and Down Dex do not take on him (the game's own status check says no) |

The E.V.S. copies (cf1449 Svarozic, cf1459 Stribog, cf1469 Perun, chaos in his E.S.) were won: 18 EXP each and an item.

## Ordinary fights

| fight | how it ended | special |
|---|---|---|
| cf0230, cf0231, cf0240, cf0241 (Woglinde) | won | |
| cf1040, cf1050, cf1060, cf1090 (U-TIC ship) | won (cf1040 53 EXP, cf1090 66) | cf1090's soldier stands at the way in: the fight begins on entering |
| cf0320, cf0321 (Woglinde, Goblins) | the game's own escape, no result | the Gnosis before the Hilbert Effect take no damage; on the frozen original build (played by buttons) her first blow does 0 (the formula's 4) and the map is back 1200 frames later with no result screen, as in the 64-bit build |
| cf0381, cf0382, cf0413 (Manticore), cf0411, cf0412 (Goblin) | game over (story 35, Shion alone) | 0 damage from her, criticals too; they deal her 9999 at their first action (Mission 3: a Gnosis that catches her ends the game) |
| cf0210 | no fight | no enemy is placed at points 1 and 35 (the white test hall, an event room) |
| Pleroma, Elsa (the route, `route.py`) | won | see ../TODO.md, "The story, played" |

## What the fights showed of the port

- **The defeat screen**: Try again, Change equipment, Load game and Quit to title leave no fight, HUD or battle music behind, by pad,
  by the HUD pointer's test set and by the real pointer (SDL events). Change equipment opens the camp menu and starts the fight again
  when it closes. A click on a row acts at once, as in the title menu. Try again after a fight lost with the leader in an
  A.G.W.S. (Shion in cf1450) crashed as the leader was made again: the A.G.W.S.'s model lay over the leader's. pm_fight.c
  loads the leader's again when its heads are not whole; seen in cf1450 in both builds (six tries 64-bit, one 32-bit).
  On Windows (t3box1, 2026-12-25, `xsg.exe`): the A.G.W.S. test fight cf9002 lost and taken again twice in a row, back in
  the fight each time, no crash; cf1450 itself not run there.
- **21:9** (3440x1440): cf3130 won by the auto battle (3400 EXP each), MOMO's Miracle Star, Shion's Dominion Tank and Ziggy's
  Bodyguard cast from the battle menu, the combos Floral Tempest, Gravity Well and Cyber Kick; the HUD stays in the corners, nothing
  is stretched (`.work/shots/play/fights5/f5w3130_*`, `.work/shots/play/techs/f5e_*`). The pictures of Dominion Tank are of its
  cast, not of the tank's arrival.
- **Escape**: an Escape Pack ends a fight; its results say "Escaped".
- **Side**: a fight touched from the enemy's back, or with it at hers, starts face to face, as on the PS2: the battle reads no side
  (`encounter_side` is written in set_motion.c only).
- **Result screen**: the +20 / +26 EXP of one win were two moments of its count; both logs say 4500 EXP and Jr. 12 to 14.
- **Clicks** in a running game (story 373, 1920x1080): a skill slot, a U.M.N. area and a row of the Theater's music act on one click;
  hovering only lights the row (+17 brightness, nothing else changes).
- **By reading, not played**: `_DamageExecCmd` returns its command's result on every path and `_BodyExecCmd` ORs it into the robot's
  accepted commands (rg_robot.c); a 0 from `objDmgNumCreate` (no object task free) is checked by the HUD (`xsg_hud_weak`) and ignored
  by the PS2 path.

## The fight's areas for models and motions

On the PS2 a fight loads each unit's model and motion pack into an area of fixed size (ov01 `mdlAdrTbl`, `motAdrTbl`):
0x180000 for each of the party's models from 0x1000000, 0x100000 for each enemy's from 0x1480000, 0x1e000 for the party's
third weapon, 0x40000 for each of the party's motion packs, 0x32000 for each enemy's and 0x10000 for the motion all share.
A model fills its area from the bottom and its weapons from the top; so do a pack's motions. Nothing checks the sizes, and
eleven enemies of the disc do not fit (`.work/tools/oldbugs/fights.py` reads every monster set of the think files): boss_021's
model is 0x192000, boss_018's 0x133800, boss_016's motions 0x6e000, and seven more motion packs are larger than 0x32000.
Where such an enemy has a neighbour in the set, its file runs into the next unit's area or is overwritten by it: broken
models and a frozen fight. The 64-bit game had the PS2's addresses too.

The port (`port/runtime/battle_room.c`, `src/ov01/data_unit_org_get.c`) gives every unit 0x280000 for its model and 0x100000
for its motions, and 0x40000 for the third weapon and the shared motion, in its own memory outside the PS2's 32 MB; slot 0
stays at 0x1000000, where the leader's field model already lies. A file larger than its area is still loaded, but the log
says `[battle] model|motion|weapon NAME (... bytes at ...) does not fit its area`. Seen with boss_018 beside enemy 0x58 in
the test fight cf9005 (`.work/tools/oldbugs/fightmem.py battle_boss TAG 0xa8,0x58`): the original draws boss_018 broken, the
port whole.

The fight's other fixed areas hold the disc's largest files: batdat.bin (0xe0d0 of 0x10000), the think files (0x2bd4 of
0x4000), the maps (0x1b4ba0 of 0x200000), each character's first sound bank (GUNO010 0x5224c of an enemy's 0x55000, Jr.'s
0x4bba8 of the party's 0x50000). Not checked: a party member in an A.G.W.S. adds the sounds of its three weapons after its
bank (0x69e0) in the same 0x50000; their names come from the effect list (`srs.c sefGetEffectName`).

## What the fights showed of the auto battle

Fixed after these fights (MENU.md has the rules): Mintia's blow that leaves 1 HP counted as a usual blow (it then let Jr. stay at 1 HP);
the smallest item when no heal clears the next blows (50 HP to KOS-MOS at 280 of 951); a second Boost for an emergency the acting
member handles; revives into a fight nearly won; no Ether when a member has only support Ethers (KOS-MOS at 374: Mode A7, Down Dex,
Down Force, Ether Limit). Since then it casts support Ethers in long fights (seen: Mode A7, Ether Limit, Jr.'s Psycho Arm, Dandyism,
Ether Flare), counts a raised attack double, heals only by at least a usual blow and not in a fight that ends this round. Against
Great Joe that cut a run's items from 51 to 29, without a win.

cf9002's A.G.W.S. turn, when Shion has boarded it, brings a run of tutorial pages ("Controlling the A.G.W.S.", W-ACT, Item,
Move, A.G.W.S., Guard, Warning), six of them after its attack, about 3000 vblanks, each typed out and turned by
text_auto or the auto battle before the fight goes on
(t3box1, 2026-12-25, with a log of the window from outside it once a game frame: eBattleWinMain4 called once a frame, the window
in state 3, the message typing in mode 35 until whole, then the next page; the same on Linux). The "Guard" page that seemed to
stop mid-word on Windows was the test's end: run.ps1's `lose` waited 6000 vblanks for a defeat, which ended inside these pages, and
always in the same one as the runs go in lockstep. With room for them (`"steps": 700`) the fight went on to its defeat, and its
Try again. windows4's `lose-stall-N` pictures were no stall either: run.ps1 took one every 1800 vblanks without a defeat.

The items page's Heal casts the healing Ethers first (Pleroma save: 4 x Life Shot, no item, EP 15 to 7; its plan changes nothing).
The route's Med Kits had run out through that page, which used items only.

cf1450's group (two GUNO005 of 800 HP at about 300 a blow, 440 after their Phys Atk Up, and a GUNO007 that casts a bad
status), walked into from the route's save `hunt_bridge` (Shion 12, chaos 14, Ziggy 13; `.work/tools/hunt/fight_bench.py`,
the first try of each run counted): 3 won of 6 before the heals were cut down to those that save, 4 of 10 after it, 7 of
10 with KOS-MOS in Shion's place (Shion's 362 HP fall to two blows). The turns of a fight to its end or first loss went
from 7.7 attacks, 4.0 heals and 2.0 items to 6.1, 2.9 and 1.7, and a run of seven heals in a row is gone. Boosts are
spent (0 to 3 a fight), most of them on a member who can save an ally. The weakness that chaos's second attack hits is
learned from the hit; nobody casts Analyze. cf0740's boss from w1-log's `elsa_train3`: lost twice before (at 7750 and
10635 vblanks), then lost at 22935 with the boss at 715 of 1800 and won in 135 s; it heals itself (about 540) when low,
from 311 and 358, which a party that saved its Boosts and AP for the end would beat sooner. The soldiers on the station
platform (route_middle.py's `m_dock`) are still won.

The Pleroma with the auto log (route.py's leg `ledge`, cf0860's three fights, MOMO and Ziggy): MOMO healed herself with Life
Shot at 93, 81 and 63 of 147 HP (63, 55 and 43 %); nobody was healed near full HP, and Ziggy
not at all. (`.work/tools/play/route_autolog.py`: a route leg with `debug.auto_log`, in a route folder of its own.)
