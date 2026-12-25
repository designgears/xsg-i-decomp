# Ether (`pm_ether.h` / `pm_ether.c`)

PS2: `src/main/menu_ether.c` (`MenuEther()` 2964-3690 is the state machine, the rest draws), `src/main/ether_tree.c`
(the tree). Numbers below come from the disc (`batdat.bin`, `etree.bin`, `EtherTreeFirstData`), decoded offline.
Nothing here has been run: both files pass the two syntax checks, and the test's op parsing was tried without a game.

**Party ids.** The game's are 1 chaos, 2 KOS-MOS, 3 Shion, 5 Ziggy, 6 MOMO, 7 Jr. (`char_name_6` in `catalog.txt`;
`MenuEtherWhoCheck` agrees). The comment in `pm.h` ("1 Shion ... 3 MOMO ... 6 chaos") is wrong.

## What the PS2 page is

Pick a character, then **Use** / **Set** / **Use E.Pts** / Cancel (`menu_ether.c:3127-3196`, states 0x30, 0x50, 0x70).

Characters listed (3039-3052): the three front slots through `MenuMaryIdChange`, then every friend 1..7 who is not locked
out and not in front. Only ids 1..7 can be chosen (3111); a guest (11, 12) is listed, can be cast on, and nothing else.
`party[]` is that list in that order; `usable` 0 is a guest.

On entry `MenuEtherCapSet()` recounts everybody's Wt in use, `org[0x17]` (3037; 152-183), and `etree.bin` is read (3002).
Both are in `pm_ether_open()`.

## Rules

| | Rule | Source |
|---|---|---|
| Learned | bit `id-1` at `plCha + 0x28`, `dataEtherLearnGet/Set`. Never unlearned | `data_unit_org_get.c:243-273` |
| Slots | 12 shorts at `org + 0x8E`, used ones first | `menu_ether.c:93`, 2744-2758 |
| Wt | the page's word for what an Ether takes (`eth + 4`); 12 in all, for everybody, never grows | 2590 |
| Set | learned, not set, `used + wt < 13`, first free slot | 2590, 2726-2742 |
| Remove | always; the later ones move up | 2717-2725, 2744-2758 |
| Cast: which | only a **set** Ether is listed. Medica 1, Medica Rest 8, Life Shot 37: one target. Medica All 4, Healing Dew 28: all. Recharge 74: the caster only. Every other one: battle only (also Refresh and Revert) | 3201 (`MenuSortSet` with `+0x10000`), 133-147 |
| Cast: cost | `calcTakeEpGetMenu` (skills / accessories count; one halves it) must be `<=` EP | 3219, `calc.c:388`, 2464 |
| Cast: target | one / self: the target's HP is not full; all: somebody's in front or reserve is not | 3276-3301 |
| Cast: effect | `calcUseEtherMenu` heals and takes the EP | `calc.c:428-494` |
| Evolve | an Ether of the character's **own** tree, with children; the child is not known; E.Pts `>=` the **parent's** price (`eth + 8`) | 3396, 3435, 3440, 3504-3507 |
| Evolve: change | the child is learned, the parent stays, E.Pts minus the parent's price | 3537-3539 |
| Transfer | own Ether, bit 0x4000 of `eth + 2` clear, somebody else in the party (no guest) who does not know it, E.Pts `>=` price / 2 | 3435, 3449-3450, 3571, 3595 |
| Transfer: change | the target learns it, the giver keeps it, the giver pays price / 2 | 3629-3631 |

Own Ethers (`MenuEtherWhoCheck`, 70-89): 1-16 Shion, 17-26 KOS-MOS, 27-36 chaos, 37-48 MOMO, 49-58 Jr., 72-79 Ziggy.
59-71 are placeholders of the unused id 4 and are not published.

Never transferable: 12-16, 23, 33, 43-48, 51, 57, 58, 73. Learned by story / events, not in the tree: Shion's 13-16
(`dataEtherTecSet`); 43, 46 and 57 are roots that events teach.

## The tree

`etree.bin` has four bytes per Ether, the first three its children; `EtherTreeFirstData` has each character's roots.
MOMO has three roots, Jr. two, the others one. Every node has one parent.

- **Links**: `ether[id].parent`, `.child[]`. **Positions**: `party[k].e[id].x, y` where `drawn` is set, in PS2 pixels, all
  whole numbers. The game's own functions lay it out (`subPosSet`, `subPosSet2`, `subPosSet3`) in a block of ours, once.
  x is 57, 114, 171, 228; y runs from -324 to 216, depending on the character.
- **Edges** on the PS2 (`ether_tree.c:1438-1570`): one child: straight; two or three: half a column right, up / down to
  the child's height, right to it. Bright when the child is known, dim otherwise.
- **Received Ethers** (`drawn` 2) are a separate block 72 below the lowest node: rows of four, by id, no links
  (`subJoutoPosSet`, 489-523).
- A lamp marks a set Ether (`slot`), a dimmed picture an unknown one (`!known`), 544-548.
- Nobody's tree is drawn for a character who knows no Ether at all (637).

What the PS2 tells, and when:

| | PS2 | published |
|---|---|---|
| Node, picture, links | always | always (`kind`, `parent`, `child`) |
| Name, description | when known. For a child also in the Evolve window (2465-2470, 710-719), which opens only with enough E.Pts | when known by somebody in the party, or its parent is known by its owner there (`revealed`) |
| Costs | known ones, in the lists | with `revealed` |

One liberty: the names of the next Ethers show even when the E.Pts do not reach yet, so the player can see what they are
saving for. To be as strict as the PS2, hide the text of an entry with `next` while `pts < ether[parent].evolve_pts`.

## Ops

`PM_ETHER_CAST`, `SET`, `UNSET`, `EVOLVE`, `TRANSFER`: the header has arguments, `val[]` and denials. These are all the
state changes of the PS2 page. `arg7 = 1` only tries: same code, message and `val[]`, nothing changed. That is the preview
(HP before / after, Wt, E.Pts) and the reason text for something greyed out. `why_*` in the snapshot is for greying without
asking.

A tried cast runs `calcUseEtherMenu` for real and puts the records of ids 1..16 back, since the amount depends on both
sides' stats, skills and statuses.

## Surprises

- The Evolve price is the parent's, not the child's. The PS2 fills in the child's price (2469) but never draws it.
- `calcUseEtherMenu` heals with the caster's **unequipped** Ether Attack, except when the caster is the target being
  healed: then equipment and skills count (449, 473-477). Left as it is.
- In the target screen the PS2 does not check the EP again before a cast; it goes back to the list afterwards by the
  unmodified cost (3304). Every `PM_ETHER_CAST` checks the real cost. A difference would need a doubled cost, and no skill
  in the data gives one outside battle.
- PS2 help shows "Not enough E.Pts." for missing EP (643), and for E.Pts exactly equal to the price, which the rule
  accepts (691 against 3440). Our messages say what the rule does.
- "All" with an empty first front slot: the PS2 plays the OK sound and does nothing (3294). Denied here; `why_cast` does
  not know this case.
- `calcTotalParaMenu` cuts HP and EP to the current maxima. Publishing does that too, as every PS2 status window did.

## Left out

Cursor memory (`MenuKeepSelect`), L1 / R1, the jump to the next set Ether (SQUARE, 3327: `slot` tells), windows. No op for
reordering slots: the PS2 had none, and removing and setting again gives any order.

## Uncertain

- `calcUseEtherMenu` leaves two work records uninitialised and tests bit 0x40 of them (`calc.c:1428`). If `cfEvent & 1` were
  still set from a battle, a cast could heal 0 and still cost EP, depending on stack contents. The only `cfEventSet` caller I
  found is the debug menu, but other code may write the field directly. The original has the same flaw.
- `MenuCharHpCheck(-1)` and the "all" cast use `PartyAllPartyGet(0)`, which stops at the first empty front slot, while the
  page's list skips empty slots. With a gap in the front line the two differ, as on the PS2.

## Needs from the lead

1. Call `pm_ether_open()` when the menu opens, before the first publish, with no asynchronous disc read pending
   (`xglCdSync() == 0`): `xglCdReadFile` then fails, `tree_ready` stays 0 and evolving is denied until the next open. The file
   is read once per run of the program.
2. Zero the `PmEther` before each publish (61396 bytes in both ABIs).
3. Correct the party ids in the comment of `pm.h`.
4. Optional: no other page may change `org + 0x8E` or `+ 0x17` without `MenuEtherCapSet()`.
