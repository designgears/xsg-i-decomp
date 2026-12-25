# Shops (page `shop`, PM_PAGE_SHOP)

PS2 source: `src/main/menu_shop.c` (all of it), `menu_1.c` (`MenuBoxMoneyGet`, `MenuSortSet`), `data.c`, `party.c`, `calc.c`.
Game side: `port/runtime/pcmenu/pm_shop.h/.c`. Test: `port/tools/agent/tests/test_pm_shop.py`.
Tables quoted here were decoded from the US ISO (`shopdata.bin`, `batdat.bin`, `header.lst`, the scene scripts, the ELF).
Run since: the test passes in rooms `shop3`, `shop7` and `shop17`; the page is `port/gpu/pcui/page_shop.cpp`.

## Entering and leaving

- Two ways in: a script (`Runtime.enterShop(n)`, runtime.c:636) and a shop plate on the map (`checkTalkPoint`, game.c:2483: Circle on a
  plate, `shopNo` from the map unit; -1 means 1).
- `MenuShopMain(n)` (:4395) loads `data\endou\shop\shopdata.bin` (name in `D_004C7AA8`): 20 records of 0x170 bytes, unpacked. Record n - 1
  is copied to `ShopData`: 9 rows of 20 `u16` ids, 0-terminated (items, character weapons, accessories, ammo, A.G.W.S. weapons, accessories,
  ammo, frames, generators), then 4 `u16` A.G.W.S. ids at +0x168.
- "Buy" is locked in shop 20 always, and in shop 6 while flag 0x3F9 is set (equipment stolen, `MenuEquipStealMaskCheck`) (:4516).
- A.G.W.S. the party already has are taken out of the stock (`MenuShopAgwsListChange`, :318).
- "A.G.W.S. Tuning" is open when the party has any A.G.W.S. and the shop stocks a frame (:4546). Decided once, on entry; kept so.
- `MenuScenarioNo` is refreshed (:4554). `pm_shop_open` does all of this.
- Leaving (:4566) only reloads what the menu's models and textures overwrote and puts the actors back. Nothing about money, inventory or
  party, so `pm_shop_close` has nothing to undo.

## What is sold

Tabs, in the PS2's order: Items, Character Weapons / Accessories / Ammo, A.G.W.S. Weapons / Accessories / Ammo, A.G.W.S., Cards.
A tab exists when its row is not empty (:3591). Cards are not in the file: Starter Set and Card Pack #1 (key items 53, 54) from scenario 115,
Card Pack #2 (55) from 301, in **every** shop whose "Buy" is not locked (:1149, :3614).
There is no stock limit and no other unlock condition; an A.G.W.S. can be bought once.

The PS2 has no shop names: every shop is headed "Shop". `name` is that text.

| shop | scene that opens it | stock |
|---|---|---|
| 1 | ST0130, ST0390; ST2050, ST2051, ST2120 before flag 301 | items 5, accessories 2 |
| 2 | plates: ST0520, ST0670; ST0521 before flag 326 | items 8, accessories 6 |
| 3 | ST0620; ST0621 before flag 326 | A.G.W.S. weapons 8, accessories 2, frames and generators 1 |
| 4 | ST1240 before flag 301 | items 8, weapons 3, accessories 7; A.G.W.S. weapons 8, accessories 3, frames and generators 3 |
| 5 | plate: ST1450 | items 8, accessories 3 |
| 6 | plate: ST1880 to ST1883 | items 10, weapons 3, accessories 7, ammo 5 |
| 7 | ST2050, ST2051 from 346; plate ST0521 from 326 | items 10, weapons 3, accessories 11, ammo 5 |
| 8 | ST0621 from 326; ST2120 from 301 | A.G.W.S. weapons 6, accessories 14, frames and generators 5 |
| 9 | ST2170; ST2050, ST2051 from 301 | items 10, weapons 3, accessories 9, ammo 5 |
| 10 | ST2120 from 346 | the same as 8 |
| 11 | ST2050, ST2051 from 362; plate ST0521 from 372 | items 11, weapons 3, accessories 9, ammo 4 |
| 12 | ST0621 from 372; ST2120 from 362 | A.G.W.S. weapons 10, accessories 15, frames and generators 6 |
| 13 | ST2050, ST2051 from 389; plate ST0521 from 389 | items 11, weapons 3, accessories 9, ammo 8 |
| 14 | ST0621, ST2120 from 389 | A.G.W.S. weapons 11, accessories 17, ammo 3, frames and generators 6 |
| 15 | ST1240 from 301 | items 10, accessories 15; A.G.W.S. weapons 8, accessories 15, ammo 4, frames and generators 3; VX-4000 |
| 16 | ST1240 from 346 | items 10, accessories 15; A.G.W.S. weapons 8, accessories 10, ammo 4, frames 4, generators 3; VX-4000 |
| 17 | ST1240 from 362 | items 11, weapons 2, accessories 15; A.G.W.S. weapons 10, accessories 15, ammo 8, frames 5, generators 4; VX-4000, AG-04 |
| 18 | ST1240 from 389 | items 11, weapon 1, accessories 15; A.G.W.S. weapons 18, accessories 17, ammo 8, frames and generators 6; VX-4000, AG-04, AG-05 |
| 19 | none found | empty (cards only, by the story) |
| 20 | ST0160 | empty, "Buy" locked: a place to sell |

"From n" = scenario flag n is set; the highest one that is set wins. Shopkeepers call `enterShop(n)`; a plate takes the number its
script gives it (`Uwamono(28679, ...)` then `SetShopNo(n)`, which the game reads back as the map unit's `shop_id`, game.c:1697).
`.work/tools/guide/shops.py` finds both and writes `pcmenu/pm_shop_where.h`; shop 19 is in neither, so it is not used.
The Map's room card lists a shop's stock (`pm_shop_stock_names`, MENU.md, The area map).

## Prices (`MenuBoxMoneyGet`, menu_1.c:680)

- Now = record price x (1 - level / 10), at least half, truncated. Five levels, bytes at `SaveData + 0x102DC`:
  0 items; 1 A.G.W.S. units; 2 A.G.W.S. weapons and ammo; 3 A.G.W.S. accessories (id >= 129); 4 the characters' weapons, ammo, accessories.
- Never discounted: frames, generators, cards, ammo without a weapon, repairs.
- A.G.W.S. have their price in the code: VX-4000 50,000, AG-04 80,000, AG-05 300,000. Cards: 400, 100, 100.
- **The levels come from U.M.N. mails**: the first time one is opened, its header's bonus is added (tsk_umn_mail_pas.c:2126). On the disc six
  "Dividend" mails have one, +1 each: 18 Hasegawa, 19 Vector, 20 Dawson (items); 38 Venture Link (A.G.W.S. weapons and ammo); 45 ACM and
  47 Vector (A.G.W.S. accessories). So the most the player really gets is 30% / 0 / 10% / 20% / 0; levels 1 and 4 are never raised.
- Selling: half the undiscounted price, truncated.

## Buying (:3763, :3807, :3919) -> PM_SHOP_BUY

- At most 99 of one thing in the bag (`dataBoxInc`); equipped ones do not count. The quantity is also limited by money.
- The PS2 adds one at a time and takes `price x quantity` once; the op does the same.
- A.G.W.S.: always one, no quantity (:3832). Joins at once (`PartyTakeAgwsOn`), leaves the stock, the others move up (:3955).
- **The PS2 does not offer to equip after buying**, so there is no such op. The UI sends PM_SHOP_BUY and then PM_CHARS_EQUIP /
  PM_AGWS_EQUIP_WEAPON / _LOAD_AMMO / _EQUIP_ACC, which pm_core.c lets run in a shop. A weapon goes on the mount the preview tried.

## Selling (:3773, :3863, :3925) -> PM_SHOP_SELL

- Listed: everything owned, by `MenuSortSet` (:1389): items 1..72, weapons, accessories, ammo, cards 53..55. Never other key items, nor
  A.G.W.S. While the equipment is stolen only items and cards are listed.
- Refused: record flag 0x1000 (`MenuShopNoSaleCheck`, :1305). In the US data: F-MSHOT, HAND and 28 ammo kinds, mostly the standard ammo of
  a weapon. One of those is itself for sale: RK280 (shops 6, 7, 9).
- Equipped ones must be taken off first, which cannot be done here.
- Money stops at 999,999,999: the PS2 sells all the same and the rest is lost. Kept; `val[1]` is what was really added.

## Tuning (:3982 .. :4273) -> PM_SHOP_TUNE, PM_SHOP_REPAIR

- A part fits one unit: the first of 17..32 whose bit is in the FRAME of that number (:4127), for generators too; in the data the two agree.
- Buying puts it straight in. The old part is lost, there is no refund, and it is never an inventory item.
- **The game does not check** that the party has the unit, nor that the part is not already in, nor that it is not worse. Kept;
  `unit_owned` and `installed` let the UI warn.
- The unit's FHP are lowered to a smaller maximum, not raised with a bigger one (`calcTotalParaMenuSub`, calc.c:342).
- Repair: 100 G flat, any amount, owned units only; refused at full FHP or below 100 G (:4043).
- State 0xD2 (choosing a unit for a part) cannot be reached: nothing sets it.

## What it shows (:1840, :3100) -> stock[].effect, .users, PM_SHOP_PREVIEW

- Portraits of the characters (`PartyAllPartyGet(1)`) or A.G.W.S., lit for those who can use the thing: `users.can`.
- "Equip": how many are equipped in all: `users.equipped`. `users.has` says by whom, which the PS2 does not.
- Weapons and accessories: **not** a comparison per character. The PS2 shows what the thing adds to a bare Shion (`MenuShopParaSet2`,
  :3008), or an A.G.W.S. thing's raw figures. That is `effect[]`. Only frames and generators are compared, old against new (:3143).
- `better`: who gains by a thing without losing anything, worked out by trying it on everybody (again whenever somebody's
  equipment changed). The list marks those with an arrow. The PS2 has nothing like it. WAGL does not count: battle never reads it.
- With slot -1 the preview takes an empty slot, else one where no skill is lost, and of those the one where the stats gain most
  (their plain sum). `msg` names the skill gained and the one lost: an accessory's +0x0E, unless its type is 0x8000 (stats only).
- PM_SHOP_PREVIEW is therefore more than the PS2 offered: now / with for any unit, trying things on as the camp menus do. It puts back the
  records it touched, also the hp / ep that `calcTotalParaMenu` lowers.

Differences from what the PS2 displays, on purpose:

- Character weapons: the PS2 puts the weapon's id in Shion's *accessory* slot (:3029), so it shows the figures of an unrelated accessory.
  `effect[]` uses the weapon slot.
- A.G.W.S. weapons that fire ammo: the PS2 shows DPOW 0; `effect[]` has the power of the ammo they come with.
- `equipped` also counts the right-mount versions (112..114) of GLG76AG, HGG-AG5 and HMP-AG5, which the PS2 misses.

## Left out

Cursor memory (`MenuKeepSelect`), windows, slide-ins, the 3D A.G.W.S. model (`MenuShopModelMain`), the debug print, sounds (the UI's, by
PM_CORE_SFX).

## Needs from the lead

1. `PmRun` for a shop: wait (with `xglSleep()`) until `xglCdSync() == 0`, then `pm_shop_open(n)`. It returns 0 when there is no such shop or
   the read failed; do not open the screen then. It cannot wait itself (no `xglSleep` in the pages). A script can call `enterShop` during a
   read; `MenuShopMain` got around that with `MenuLoadFile`'s queue. On exit, `pm_shop_close()`.
2. `GameLoopState[4] |= 0x04000000` while open, cleared after (:4405, :4578), is the caller's, like the camera and light save / restore around
   `MenuShopMain`.
3. The test runs in room `shop3`. One more room covers buying A.G.W.S.: `{"shop17", "cf9051", 0, "shop 17", 1, ROOM_SHOP + 17}`.
4. `PmShop` is 259,752 bytes, mostly the sell list: 547 rows is one of everything (about 345 have real names). If that is too much for the seqlock
   copy, lower `PM_SHOP_SELL_MAX`; the page never writes past it.
