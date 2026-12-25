# Characters (page `chars`, PM_PAGE_CHARS)

PS2 source: `src/main/menu_para_pt_rate_get.c` ("mpp" below), all of it: `MenuCharactor(0)` = "Characters" and `MenuCharactor(1)` =
"Battle Formation"; `src/main/menu_1.c`, `src/main/party.c`, `src/ov01/calc.c`, `src/ov01/data_unit_org_get.c`; the top menu's status
panel (`menu_top_command_check.c:933` `MenuStatusDisp`).
Game side: `port/runtime/pcmenu/pm_chars.h/.c`. Test: `port/tools/agent/tests/test_pm_chars.py`.
Values quoted from the disc were read from the US ISO (`paraup.bin`, `batdat.bin`, the ELF's tables).

**Status: both files pass the syntax checks of the brief. Nothing has been linked or run; the test has only been imported.**

## Member ids

`char_name_6`: 1 chaos, 2 KOS-MOS, 3 Shion, 5 Ziggy, 6 MOMO, 7 Jr., 10 Virgil, 11 Mary, 12 Soldier (the first
`pm.h` had chaos, Shion and MOMO mixed up; it is right now).
The model id (`dataCidGet`, used only for the leader) is another numbering: Shion 1, KOS-MOS 2, chaos 3, MOMO 4, Jr. 5, Ziggy 7.

A battle slot can hold an A.G.W.S. id instead of a member's: `MenuMaryIdChange` (menu_1.c:261) makes 20 Mary, 19 the Soldier, any other
id >= 17 Shion.

## What is shown

- **Who** (mpp:4692): the battle slots in order, then the joined members who are not away (`PartyFriendLockCheck(id, 1)`). Members who are
  away were not listed at all; the snapshot has them with `away = 1` and `listed = 0`. Members who have not joined have `id = 0`.
- **Status panel**: name, level, HP, EP, EXP, EXP to the next level (dashes at 99, menu_top_command_check.c:1267), a mark on the leader.
  `exp_level` (the size of the current level, `dataExpTblGet`) is new, for a bar.
- **Stats** (mpp:2791): seven are drawn: STR, VIT, EATK, EDEF, DEX, EVA, AGL. An eighth, "Weight" (+0x1E: Shion 46, KOS-MOS 96, Ziggy 176),
  is computed and never drawn (the loop stops at 7). HP and EP are in the panel.
- **T.Pts, E.Pts, S.Pts** (mpp:1749): `dataPlChaGet(id)` +0x0C, +0x10, +0x14.
- **Equipment** (mpp:3048): the weapon, its ammo if there is an ammo row, three accessories.
- **Status effects: there are none outside battle.** Only HP and EP are copied back (`calcPara2OrgSub`, calc.c:221), and a member at 0 HP is
  set to 1 (`calcDeadReset`, :231). The page shows none; so does the snapshot.

### Where a stat comes from

- `total`: `calcTotalParaMenu` (calc.c:312) plus the attack word of the menu's weapon slot, physical and ether defense
  (`MenuCharParaSet`, mpp:4457). The skill effects of accessories and set skills are in the record it returns.
- `gear` = total - the character's own value: what `MenuCharEquipCalcPointGet` computes (mpp:766). It includes skills set on the Skills page.
- The own value holds level growth and T.Pts together; the PS2 never told them apart. `base` / `bought` do: growth is also kept by itself at
  `dataPlChaGet(id)` +0x18, starts equal to the own value (same numbers in `batdat.bin` for all six), and rises with it in `calcLvUp`
  (calc.c:3830), while T.Pts raise only the own value. If a value ever hit its limit (999 / 99) the split is off by the overflow.

`calcTotalParaMenu` **cuts the stored HP and EP** down to the new maximum. The PS2 menu called it every frame, so taking off HPMAX+15 costs the
HP above the old maximum. Publishing does the same, and it is idempotent. `MenuCharParaSet` puts some of the HP back for accessories 95 / 96
(mpp:4463), but `CharInfoMain` recalculates later in the same frame (mpp:1051), so it has no lasting effect and is not ported.

## Equipment

One weapon slot is the menu's (`setSlotTbl`): record slot 0 for chaos, Shion, MOMO, Jr.; slot 1 for KOS-MOS and Ziggy, whose slot 0 is a
fixed arm weapon the page never mentions.

1. **Weapon** (mpp:4985) -> `PM_CHARS_EQUIP`. From the character's id range (`D_004C5438`, menu_1.c:1638) with at least one in the inventory.
   - Shion's weapon cannot be changed (mpp:4948; the PS2 played the OK sound and did nothing).
   - The new weapon comes loaded with its standard ammo (+0x1A), which is **not** taken from the inventory.
   - The old weapon goes back. Its ammo goes back too if the weapon has flag 0x100; the standard kind only when the inventory has none
     (so there is always one left, and never a second).
   - Jr.: the second gun (slot 1) becomes the same weapon. **Its ammo does not change** until ammo is chosen (mpp:5006 against :5179). Kept.
   - There is no "no weapon".
2. **Ammo** (mpp:5141) -> `PM_CHARS_EQUIP`. Only when `MenuBulletCheck2` (menu_1.c:1297) shows the row: never for chaos and MOMO; for Shion
   once she knows tech 62, Shock Blade, whatever the weapon; for the others when the weapon has flag 0x100. The ammo must be for the equipped
   weapon. Loading the standard ammo takes none; unloading it returns one only when there is none. Jr.: both guns.
3. **Accessory** (mpp:5017) -> `PM_CHARS_EQUIP`. `MenuAccessoryEquipCheck` (menu_1.c:1183): the character must be able to use it; one piece
   of clothing (kind 0), one of headgear (kind 1), any number of others (kind 2) but not the same one twice. Replacing one of the same kind
   in its own slot is fine. Ids 1..128.
4. **Unequip** (mpp:4932) -> `PM_CHARS_UNEQUIP`. Accessories only.
   - On an empty slot the PS2 also ran `dataAccBoxInc(0)`, which counts up the halfword **before** `accBox`. Denied here.
5. **Preview** -> `PM_CHARS_PREVIEW_EQUIP`: like the PS2 (mpp:5043, :5056, :5149): change the record, sum up, restore it whole (HP and EP too).

While flag 0x3F9 is set (`MenuEquipStealMaskCheck`) the item lists are empty and all names blank: nothing can be equipped, but **taking
accessories off still works**, as on the PS2.

Who: members in the battle line, and joined ones who are not away. `PartyLockParty` does not matter for equipment. Guests: refused
(12 at the list, mpp:4777; the others at the command menu, :4844). Their equipment was never shown, so it is not published.

A count stops at 99 (`dataBoxInc`); a 100th item is lost, as on the PS2.

There is **no "optimal equipment"** on the PS2, and no "remove all".

## T.Pts

`PM_CHARS_UPGRADE` / `PM_CHARS_PREVIEW_UPGRADE`; HP, EP, STR, VIT, EATK, EDEF, DEX, EVA. AGL cannot be bought.

- **One step**: 10 HP, 2 EP, otherwise 1 (`ParaPointTbl`).
- **Cost** (`MenuParaNextPointGet`, mpp:352): `base + rate * own / 99`, for HP `own / 10`. `paraup.bin` has the same row for everyone:

  | | HP | EP | STR | VIT | EATK | EDEF | DEX | EVA |
  |-|-|-|-|-|-|-|-|-|
  | base | 20 | 20 | 10 | 8 | 10 | 9 | 10 | 8 |
  | rate | 200 | 200 | 200 | 140 | 200 | 180 | 200 | 180 |

- **Cap** (`MenuParaUpMaxGet`, mpp:327): **the highest own value among everyone who has joined**, away or not, without equipment; HP rounded
  down to tens, EP to twos. Level is no limit by itself. The best character in a stat cannot raise it.
- **Several steps at once** (states 0x82, 0x83, mpp:5234): each at the price of the value it starts from; the last may be cut at the cap.
- Buying HP or EP raises the maximum only, not the current value.
- The PS2 asked Yes / No after showing the total (state 0x85); that is the UI's now.
- At most 127 steps per command (the PS2's counter was a signed char). With 9999 T.Pts nobody gets there.

`paraup.bin` is read once, in `pm_chars_open()`. If the drive is busy (`xglCdReadFile` < 0) `costs_ok` is 0 and the UPGRADE ops try again.

## Leader (the on-screen character)

Square on the Characters list (mpp:4767) -> `PM_CHARS_LEADER`, by the game's `MenuCharLeaderMask` (mpp:477):
- scenario 1..34, 46..48, 126, 142..144: only Shion; 159, 160: Shion, chaos or Ziggy;
- must be in the battle line, and not be the leader already.

**Costumes**: a story script can put the leader in one (`PartyLeaderSet`'s `CostumData`, party.c:340: Shion 2, chaos 1, MOMO 2, Jr. 2). No menu
offers it. In a costume the leader does not count as leader (`PartyLeaderCheck` compares ids), so choosing the same character is allowed and
ends the costume. `leader` / `leader_costume` name both. The Swimsuit accessory (45) is separate: battle code tests for it (`dataLeaderChk`).

## Battle formation

- Three slots, each with a position 1..6: 1..3 front row, 4..6 back (`posTbl` line 1 / 2), `(pos - 1) % 3` the lane. In battle the back row
  takes a fifth less from some attacks and cannot use near attacks (`calcLinePos` calc.c:2403, `calcAtkChk` :2786).
- **The entry is greyed out in scenarios 0x90..0x98** (`MenuTopCommandLock = 0x332`, menu_top_command_check.c:311, command 5).
- Guests 11 and 12 cannot be picked (mpp:5351). Others can change places with them.
- **Move** (mpp:5437) -> `PM_CHARS_MOVE`: an empty position, or change places.
  - With an A.G.W.S. in the slot the PS2 let the member be picked, found nobody by that id, and in an exchange set the *other* one's
    position to 0. Denied here.
- **Replace** (mpp:5392, :5539) -> `PM_CHARS_SWAP`: needs a reserve, and the one who leaves must not be locked (`PartyFriendLockCheck(id, 2)`).
  A lock on the one coming in is not checked. The position stays; if the leaver was the leader the newcomer is now, **without** the scenario
  check above. A leader in costume does not hand over: the on-screen character stays who it was.
- **No minimum**: members are only exchanged, so the line never shrinks. An empty slot cannot be filled from the menu either.

## Sounds the PS2 used (`xglSoundEffectNormalID`)

1 done, 2 back, 3 cursor, 5 refused, 10 moving over the grid, 24 picking a position, 23 swap. The ops play none.

## Surprising in the data

- KOS-MOS's F.MSHOT (19) has flag 0x1000 where F.GSHOT and F.RSHOT have 0x100, so it gets no ammo row, although there is ammo for it (17, 19,
  22, 24, 26). By `MenuBulletCheck` that ammo cannot be loaded from this page. Read from the disc, not seen in the running game.

## Left out

- `MenuCharCamera*`, models, spotlight, the grid's lines: drawing.
- `MenuKeepSelect` and "cursor memory" (`MenuCursorKeepCheck`): navigation. The option itself belongs to the Options page.
- `paraUnit[]`, `UpPara[]`: page state that only this PS2 file reads; not written.

## Needs from the lead

1. Call `pm_chars_open()` each time the menu opens, before the first publish. It reads a file synchronously (blocking), so it must run where
   the PS2 menu's own reads could: not while an asynchronous read is queued (then it fails and is retried as above).
2. A new leader appears on the field only through what `MainMenu` does on its way out: `GameCfPlayerLoadResource(1)`, `MenuGameDataPop()`
   (window_tex_load.c:723, game.c:504). The new loop has to keep that.
3. `sizeof(PmChars)` is 140,704 bytes, 104,160 of it `item[248]` (420 each). Only `n_item` are used; copy that many if it matters.
4. No change in `src/` is needed. Used by address name: `D_004C67D0` (the file's path), `D_004C5438` (weapon ranges).
5. `MenuScenarioNo` is refreshed here in every publish, as `MainMenu` and the shop do on entry.
6. To check once in the game: `menu_1.c:1295` declares `func_A197E8` (`dataSpecLearnGet`, which returns `short`) as `int`; `MenuBulletCheck2`
   tests the whole of eax for Shion's ammo row. If she has the row without Shock Blade, that is why.
