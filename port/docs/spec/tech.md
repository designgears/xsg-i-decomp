# Tech Attacks (page `tech`, PM_PAGE_TECH)

PS2 source: `src/main/menu_tec.c` (all of it). Game side: `port/runtime/pcmenu/pm_tech.h/.c`. Test: `port/tools/agent/tests/test_pm_tech.py`.
Values quoted from the disc were read from the US ISO (`tecdata.bin`, `tecinit.bin`, `batdat.bin`, the ELF's tables).

## What the PS2 page shows

- **Characters** (menu_tec.c:2415): the three attack slots, then every friend 1..7 who is not out of the party
  (`PartyFriendLockCheck(id, 1)`) and not in the attack line, through `MenuMaryIdChange` (19 -> 12, 20 -> 11, other ids >= 17 -> 3).
  Ids outside 1..7 are listed but "cannot be chosen" (:2473, `MenuMainCharCheck`). `member[]`, `ok`.
- A status card per character (Lv, HP, EP, ...; `MenuStatusDisp`). Not repeated here: the Characters page owns it.
- **T.Pts** (:1285): `dataPlChaGet(id) + 0x0C`. Capped at 9999 where they are earned, not here.
- **Set**: two lists, "SetList/HI" (2 slots) and "SetList/LW" (4 slots), each row with its buttons, "Near" / "Far" and the tech.
  Under them "Times Used" and "Number Defeated" ("Spirits Absorbed" for tech 97, Soul Rhapsody, :2014).
  With a tech under the cursor: level, SPEED, WAIT and what each next step costs.
- **Use T.Pts**: the techs, then the three rows Tech / Speed / Wait: value, cost ("Complete" at the end), "UpOK".

### Which techs

The character's id range (`D_004C92E8`), learned ones only (`dataSpecLearnGet`, :2191): chaos 45-52, KOS-MOS 53-59, Shion 60-67,
(4: 68-75, unused), Ziggy 76-82, MOMO 83-90, Jr. 91-98 (98 is a dummy). Techs still to be learned are **not** shown anywhere on the page,
so they are not published. They are learned by level (`calcLvUp`, calc.c:3807) or by events; nothing on this page teaches one.

### Slots

All six exist from the start for everybody: no unlocking, no story condition.

| slot | list | buttons | range (all but Jr.) | range (Jr.) |
|---|---|---|---|---|
| 0 | HI | Square | Near | Far |
| 1 | HI | Triangle | Far | Far |
| 2 | LW | Square Square | Near | Far |
| 3 | LW | Square Triangle | Near | Far |
| 4 | LW | Triangle Triangle | Far | Far |
| 5 | LW | Triangle Square | Near | Far |

(`MenuTecTrgTbl00` / `01`, icons `D_004C9210`.) A tech is Far when the low two bits of its record's first byte are set (1 Line, 2 Air; `MenuTecTrgCheck`).

## State changes and their rules

1. **Set a tech in a slot** (:2579). Allowed when the tech's range equals the slot's, and, in slots 0 and 1, its SPEED is HI.
   LW slots take HI and LW techs. Written with `calcSpecEquipOrg` (record + 0x82). The same tech may be in several slots.
   A slot can be overwritten, never emptied. -> `PM_TECH_SET`
2. **Upgrade** (:2656..2708, with a Yes/No question). One step at a time; the step must be possible and T.Pts >= cost. -> `PM_TECH_UPGRADE`

| upgrade | step | cost | end | writes |
|---|---|---|---|---|
| Level | +1 | base + increment * (level + 1) (:473) | the save record's limit: 50; 1 for techs that do no damage | level, power bonus = level * 3 - 3, T.Pts |
| Speed | LW -> HI | flat | once | speed = 1, T.Pts |
| Wait | A2 -> A1 -> A0 | flat, every step | 0 | wait, wait bonus, T.Pts |

Costs per tech are in `tecdata.bin` (e.g. chaos' Angel Wings: level 50 + 40 * (level + 1), speed 150, wait 10).

Nothing else changes state: L1 / R1 pick the next character, the rest is cursor memory.
The PS2 played sound 12 when a tech was set (also when it was already there), 1 for a bought step, 5 for a refusal. The ops are silent.

## Beyond the PS2 page

- `power` / `power_next`: the record's power + the level bonus, as `calcPowLevGet` (calc.c:1631) uses it; 0 when the tech's effect kind is 3 (status only).
- `all`, `range`, `attr`: from the record. The bits of `attr` were matched against the descriptions of all 53 techs. They agree except where the
  text and the data differ: Divine Spear says Pierce, the data says Hit; MOMO's Kiss says Beam, the data has no type; Rain Blade's data adds
  Pierce to Beam. The UI may show both; the damage follows the data.
- `fit`: which slots a tech may go in, so the UI can grey out rows without asking.

## Surprises

- Meteor Shot (78) starts at WAIT A3 on the page, but the bonus the battle uses starts at 2 for every tech (`dataPlUnitInit`). Buying a step
  makes them agree. Left as it is.
- `MenuTecSpeedLimitCheck` & co. are named backwards: 1 means "can still go up".

## Left out

`MenuTecCharTLevUpCheck` / `SpeedUpCheck` / `WaitUpCheck` read `MenuWork`; their logic is in `upgrade_of()`.
The confirmation question is the UI's (`page_tech.cpp` asks with the cost and what is left): the op buys at once.

## Needs from the lead

- Call `pm_tech_open()` before the first `pm_tech_publish()`: it reads `tecdata.bin` (512 bytes) into its own buffer once per run and points
  `MenuTecDataBuf` at it. Without it `ready` is 0 and upgrades are refused.
- See also skills.md: `pm.h`'s party ids are wrong.
- Sound 12 (`PM_SFX_*`) for "tech set", if the UI is to sound like the PS2.
- `roster()` is the same in pm_tech.c and pm_skills.c (and any other page with a character list needs it): a candidate for pm_common.c.
