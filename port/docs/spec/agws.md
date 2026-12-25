# A.G.W.S. (page `agws`, PM_PAGE_AGWS)

PS2 source: `src/main/menu_agws_para_set.c` (all of it), the shared rules in `src/main/menu_1.c`, `src/ov01/calc.c`,
`src/ov01/data_unit_org_get.c`. Game side: `port/runtime/pcmenu/pm_agws.h/.c`. Test: `port/tools/agent/tests/test_pm_agws.py`.
Line numbers without a file are menu_agws_para_set.c's. Values quoted from the disc were read from the US ISO
(`batdat.bin`, the ELF's tables). Nothing here has run in the game yet: syntax-checked only.

## Corrections to the task and to pm.h

- **Party ids**: pm.h says "1 Shion, 2 KOS-MOS, 3 MOMO, ... 6 chaos". The game's table (`char_name_6`, menu_1.c:409) is
  **1 chaos, 2 KOS-MOS, 3 Shion, 4 unused, 5 Ziggy, 6 MOMO, 7 Jr.** Also used that way by `MenuTopCommandLock` (3 = Shion, the U.M.N.)
  and `port/tools/agent/party.py`.
- **There is no renaming of an A.G.W.S.** `AgwsNameMain` (:1379) draws the name plates of the first screen. No screen edits a name,
  and nothing stores one: names come from the constant table. `PmCmd.text` is unused.
- **WAGL is not a weight and has no limit.** It is the sum of the weapons' WAGL values (`WaglGet`, :10), shown as a stat.
  No battle code reads that weapon field (+0x12): I went through every `dataWpnGet` use in `src/ov01`. What limits weapons is a different
  field (+0x11), which the PS2 page never shows. Here it is called **load** and published with the capacity.
  (The page's seventh stat, "Weight", is computed and never drawn, `i < 6` at :967; it is 50 for every machine. Left out.)

## Units

Owned = `PartyTakeAgwsCheck(17..32)` (:2184). Names: 17 VX-10000, 18 VX-7000, 19 VX-9000, 20 VX-20000, 21 VX-05, 22 VX-4000,
23 AG-01, 24 AG-02, 25 AG-03, 26 AG-04, 27 AG-05, 28 AG-06, 29 Bunnie.

- **VX-9000 (19) and VX-20000 (20)** can be viewed but not changed: OK gives the error sound (:2312, `MenuMainAgwsCheck`). -> `fixed`
- The page is locked in the top menu while no A.G.W.S. is owned (options.md).

### Stats (`MenuAgwsParaSet`, :45; `calcCopyParaMake`, calc.c:115)

| stat | PS2 label | from |
|---|---|---|
| HP | FHP | unit + frame |
| POW | DPOW | engine + the three weapons' attack (a weapon with shots uses its ammo's attack: calc.c:1554) |
| ARM | PARM | unit + frame + accessories + weapons' armor (the shields) |
| EARM | EARM | the pilot's ether defense **instead of** the unit's own, + frame + accessories |
| AGL | AGL | unit + frame; sets the turn order (`calcWct`) |
| WAGL | WAGL | weapons; display only |
| EP, EATK, DEX, EVA | (not shown) | the pilot's, his own skills and accessories included; 0 without a pilot |

The last four are published as an extra: they are what choosing a pilot changes.

### Frame and engine

Nothing on this page changes them; only the shop does (menu_shop.c:4128 ff., `MenuFrameEquipCheck` / `MenuEngineEquipCheck`).
Published with their share of the stats. They have no stock: buying one replaces the old one.

## Weapons

Three slots. A slot has a weapon, a mount code (+0x5A), and ammo. Equipping asks for a **position** first, then a weapon (:2494, :2533).

- **Positions offered** (:2507): R. Arm, L. Arm, R. Shoulder, L. Shoulder, R. Alt, minus those the *other* slots use. The loop ends
  before L. Alt, and no weapon has that mount. -> `slot[].positions`
- **Which weapons a position lists** (`MenuSortSet` with `position | 0x2000`, menu_1.c:1638): in stock, ids 70..114, category 0x2000, and the
  mount bits after keeping only their "best" group (alt, else shoulder, else arm). This is stricter than the equip check: the BL24AG's bits
  include the right arm but only the right shoulder lists it. It is applied as a rule here (`weapon_listed`).
- **The equip check** (`MenuWeaponEquipPosCheck`, menu_1.c:1035), 0 = greyed:
  1. the weapon's user mask has the machine;
  2. load: the sum over the other slots + this weapon <= 3 (**2 for the AG-05**). One-handed weapons are 1, the big ones 2;
  3. the position is one of the weapon's;
  4. no conflict: a weapon that could also go elsewhere on the same side blocks (and is blocked by) those places, e.g. the BL24AG on the
     right shoulder and anything on the right arm;
  5. HMR-AG5 (0x4F) and LG100VX (0x54) need both arms.
- **A second id on the right arm** (`MenuRWeaponCheck`, menu_1.c:802): GLG76AG, HGG-AG5, HMP-AG5 (91, 92, 94) are stored as 112, 113, 114 there and
  converted back when removed. The snapshot always shows the plain id.
- **Moving a weapon** to another position is remove + equip, as on the PS2: an equipped weapon is not in stock.

State changes on equip (:2570): the record gets weapon, mount code, the weapon's **standard ammo**; the old weapon goes to stock, the new one
leaves it; the old ammo is returned (below); HP/EP are capped at the new maximum. -> `PM_AGWS_EQUIP_WEAPON`

Remove (:2455): the slot is cleared, weapon and ammo go to stock. Ammo alone cannot be removed (message at :326). -> `PM_AGWS_UNEQUIP_WEAPON`

### Ammo (:2619)

- Only weapons with flag 0x100 (`MenuBulletCheck(weapon, -1)`). Listed: ammo 64..178 in stock; accepted when it names this weapon.
- **Standard ammo is free**: loading it takes nothing from stock, removing it returns nothing, except that when none is in stock one is added,
  so it can always be chosen again. Other ammo moves between slot and stock. -> `PM_AGWS_LOAD_AMMO`
- PS2 quirk, kept: a GLG76AG on the right arm (id 112) accepts no ammo at all, because the ammo names weapon 91. It has only its
  standard ammo in the US game, so nothing is lost.

## Accessories (:2680)

Three slots; ids 129..180; all in the data fit every machine. The same accessory cannot be in two slots (`MenuAccessoryEquipCheck`, menu_1.c:1183).
Old one to stock, new one from stock. -> `PM_AGWS_EQUIP_ACC`, `PM_AGWS_UNEQUIP_ACC`

## Pilots (:2729)

- Listed: friends 1..7 who are not out of the party, **without KOS-MOS and Ziggy** (menu_1.c:1746). No machine is reserved for anybody.
  The two are published with `can_pilot` 0.
- Chosen character is free: he becomes the pilot, the old one steps down. He pilots another machine: refused (greyed); he must leave it first.
  The current pilot chosen again: removed. Here removal is `PM_AGWS_SET_PILOT` with 0.
- A pilot who is away from the party is not in the list, so he can be replaced but not removed. Kept.
- The PS2 page showed the stats even of a pilot who was refused; the op's answer does too.

## Story

While flag 0x3F9 is set (the party's equipment is taken away) all weapon, ammo and accessory names are "None" and the lists are empty
(`MenuEquipStealMaskCheck`). Removing something still worked on the PS2, blindly; kept. The lead may want to hide that: `equipment_hidden`.

## Surprises

- **A preview could cost HP on the PS2.** `calcTotalParaMenu` writes the capped HP/EP back into the machine's *and the pilot's* record
  (calc.c:342), so looking at worse equipment lowered them. The preview and the snapshot restore them; a real change caps them, as before.
- With no pilot, the PS2's pilot screen wrote through record 0 (`func_A191C0(0)`, before `orgData`). Not repeated.
- A stock of 99 does not grow: what is taken off then is lost (`dataBoxInc`, data.c:34). Kept, silent as on the PS2.
- The calculation prints two log lines per machine with a pilot. The snapshot recalculates only when a record it reads has changed.

## Left out

The 3D model, camera, L1 / R1 and cursor memory (no game state). `MenuAgwsWaglGet` and `MenuWpnMountIdChange`: nobody calls them.

## Needs from the lead

- pm.h: fix the party id comment.
- `sizeof(PmAgws)` is about 150 KB. If that is too much, the ammo list (115 rows) is the first to cut: outside `debug.give_all`
  a player owns at most a few of them.
- Sounds: the ops are silent. The PS2 played 0x10 equip, 0x11 remove, 0x12 assign, 0x13 remove pilot (`PM_AGWS_SFX_*`); `PM_CORE_SFX` must
  accept these numbers.
