# The enemy book: what it shows, where each field comes from, when it is known

View "Enemies" of the Progress page (`port/gpu/pcui/page_book.cpp`), game side `port/runtime/pcmenu/pm_book.{h,c}`. The PS2 has
only the U.M.N.'s Gnosis database (29 Gnosis, ids 0x22..0x3E, `window_tex_load.c` `UmnDataBaseMonsterSet` / `AnalisisSet`). The book
has every enemy: the ids `dataUnitInitSet` takes as enemies, 0x21..0xBA, of which those the game has a name for are counted.

## Kept, and in the save

Two bytes per enemy: bits 0..3 where it was first fought + 1 (an area of the Progress page, or "elsewhere"), bit 4 analysed, bit 5
its item stolen, bit 6 its rare item stolen, bits 7..15 times beaten (up to 511). They go into the save's header after the area map's
trail (`PmSaveFile.book`, 312 bytes; byte 0 is a version, 0 in every save from before). Version 1 had times beaten in bits 5..15 and
nothing stolen: it is read as that, the count cut to 511. A save without it gives an empty book. New Game+ with "Enemy records"
kept carries the book into the next round (`pm_newgame.c`, `from_book`). Nothing else is stored: the figures are read
from the game's tables each time the page is published.

| when | hook |
|---|---|
| a fight sets up an enemy unit | `dataUnitInitSet` (data_unit_org_get.c), the enemy branch: met, in the area of the room (an event's fight: the last room) |
| one is beaten | the death handler in battle_init.c, beside `monsGainSet` / `UmnDataBaseMonsterSet`: every enemy, not only the database's |
| Analyze is used | `specAnalyzeProc` (battle_init.c), beside `UmnDataBaseAnalisisSet` |
| Steal takes something | `specNusumuProc` (battle_init.c), after `dataBoxInc`: the item taken is compared with the enemy's two drops |
| a new game, and before a load | `TitleGameInit`: empty |
| a save, a load | `save_to` / `apply` (pm_save.c), as `xsg_areamap_store` / `restore` |
| a lost fight is tried again | `pm_save_keep` / `pm_save_put_back`: the book of before the fight |

## The fields

| field | source | shown |
|---|---|---|
| name | `dataEnemyNameGet` | once fought |
| Bio / Mech / Gnosis | the record's flags at +0x1C: 0x4000, 0x2000, else the third; menu.c draws the battle cursor's picture by them (hud.c's names) | once fought: the cursor shows it |
| where first fought | the Progress page's areas (`pm_progress_area_of`) | once fought |
| times beaten | counted here | once fought |
| Experience, money, T/E/S.Pts | `dataGainGet`: s32 +0, u16 +4, bytes +6..+8 (`monsGainSet` adds exactly these) | once beaten (the results show what a win gives), or analysed |
| level, HP, EP, STR, VIT, EATK, EDEF, DEX, EVA, AGL | `dataUnitInitGet`, laid out as a character's record (`dataUnitInitSet` copies it to the same place; pm_chars.c `CharRec`); the stats' short names are the game's (`MenuParaNameGet2`) | once analysed |
| weak to | the record's +0x18, bits 0..7 (`calcCrit`), named as the U.M.N. page names them | once analysed (the analysis window shows them) |
| resists | the record's +0x1A (`calcSpec`): elements in bits 0..4; 0x4000 absorbs, 0x2000 defends; 0x800 all, 0x400 three quarters, 0x200 half, 0x100 a quarter taken off | once analysed |
| drops | `dataGainGet` +0x0D/+0x10 and the rare +0x0E/+0x11, names by `pm_name`; their chance +0x0A, +0x0B: the rare one is tried first, the other only when that fails (`monsGainSet`), shown without skills | once analysed |
| steal | the same two: the rare one first (`specNusumuProc`) | once analysed |
| stolen | counted here: a drop taken by Steal is marked "Stolen", and named even before Analyze (the battle's message named it) | once stolen |

Left out: the weakness bits 8 and 9 (no enemy on the disc is known to have them), 0x4000 at +0x18 (a larger critical hit; its meaning
for the player is not clear), the AI, and everything of the record past +0x1C. An entry of the U.M.N. database analysed on the PS2 or in an
older save counts as analysed once the enemy is in the book.

## The 3D model

The live model is not shown in the menu: it would need the battle overlay's files and the battle heap outside a fight, and the field
has to be exactly as it was when the menu closes. Instead the new renderer takes a picture of each enemy once, in a fight, on the
player's own PC (`port/gpu/engine/eg_book.cpp`), and the page turns that.

- **When.** While the party chooses an attack (`HudBattle.moves >= 0`), the battle display passes the living enemies to the engine
  (`eg::book::Want`, from `ui/hud.cpp`): their id (`HudUnit.chara`) and the actor whose models they are (`HudUnit.actor`, hud.c
  `xsgUnitActor`; the parts carry it as `EgPart::slot`). After a picture is drawn (`g_after`, eg_scene.cpp), the first of them that
  has no sheet yet is drawn once more, alone. Only with `[renderer] engine = new` and the modern battle display; the classic
  renderer draws no models of its own.
- **How.** The enemy's parts are those `FigurePart` (eg_light.cpp) gives: drawn with its slot, no floor mirror. Its box is
  `FigureBox`, from the bones as the shadows fit it. Up is the world's axis that goes most up the game's screen; the first side is
  the one the game's camera saw. 36 sides, 10 degrees apart, seen from 12 degrees above, orthographic, each drawn at 768 x 768
  with its own depth and halved into a cell of 384: a sheet of 6 x 6 cells. The program is `eg_view.vert` with `eg_book.frag`: the
  game's own lighting of the moment (the vertex colours), its textures, no fog, no shadows. A command buffer of its own, read back
  under a fence a picture or two later; a thread un-premultiplies the edges and writes a PNG.
- **Where.** `<cache folder>/book/<id, hex>.png` (`pcui::CacheDir`: `$XDG_CACHE_HOME/xsg` or `~/.cache/xsg`; Windows
  `%LOCALAPPDATA%/xsg/cache`), through a `.tmp` and a rename. It is never taken again; deleting the file takes it at the next fight.
  Nothing of it is in the repository or the save.
- **The page.** `pcui/art_book.cpp` reads the sheet of the enemy looked at by a worker (one held at a time, let go when the menu
  closes). It turns by itself (once in 14 s, not with `ui_motion` off), by a drag, and by the right stick (`xsginput::MenuRightX`);
  the two sides nearest are faded into each other. Until the enemy is beaten it is a black silhouette against its kind's light.
  Without a sheet the kind's icon and "No picture yet".
- **Not done.** No idle motion: the sheet is one pose, the one of the moment it was taken (usually standing, while the party
  chooses). Parts the enemy draws as effects (glows, `d.source >= 0`) are left out.

## The battle display

The names view (`details`) shows no weaknesses after Analyze, because the original does not: Analyze opens its window once
(`hud.c xsg_hud_analysis_open`), and the weaknesses are read again only by the U.M.N. database (`UmnDataBaseAnalisisCheck`, ov02).
