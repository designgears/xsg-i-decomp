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
  has no sheet yet is drawn again, alone. Only with `[renderer] engine = new` and the modern battle display; the classic
  renderer draws no models of its own.
- **When.** Only an enemy in its standing motion (`HudUnit.stand`: the actor's motion is `unitMotStandSet`'s, unit_cmd.c) that has
  stood so for 0.4 s, so that the picture is not of a fall or an attack; a flyer's hovering counts as standing.
- **Whole.** The game leaves out every block of a model that the camera does not see (`nmlModelEntry`, the clip masks), and a fight's
  camera often has half of a large enemy out of the picture: Din Gareth came without his waist and the arm that holds his rifle, the
  Sky Fish in pieces. So in a fight, with the new renderer alone (`EgAlone`), the enemies' models keep all their blocks
  (`xsg_eg_whole`, eg_game.cpp; the enemies' actors from hud.c `xsg_hud_enemy_actor`). What the camera does not see costs the
  renderer a few more parts; the picture is the same, but for shadows of those parts that now fall into it.
- **How.** The enemy's parts are those `FigurePart` (eg_light.cpp) gives: drawn with its slot, no floor mirror, and its see-through
  parts (`Class::kBlended` on the screen) over the solid ones with their alpha kept. Both faces are drawn, as the game draws them (a
  wing is often one sheet). Up is the world's axis that goes most up the game's screen (measured a short step around the enemy's middle, or
  ahead of the camera when the middle is behind it: a Gremlin of which the fight's camera saw one arm had no sheet); the first side
  is the one the game's camera saw. 36 sides, 10 degrees apart, seen from 12 degrees above, orthographic. In two steps, each all 36 sides in one picture of the
  fight, so that every side has the same pose:
  1. **Probe**: every side at 64 x 64 from `FigureBox` (from the bones as the shadows fit it: too large, never too small), read back;
  2. **Measure**: the union of what they covered, 4 % more, is the view; a side's cell gets its proportions (between 1:4 and 4:1)
     and about 320 x 320 pixels, a multiple of 8 each way;
  3. **Shoot**: every side at twice that with its own depth, halved into its cell of a 6 x 6 sheet, read back under a fence; a
     thread un-premultiplies the edges, lifts a dark enemy's light toward a mean of 80 of 255 (never darker, at most 1.35 times:
     Tiamat's red came out at 49, hard to see on the page's dark ground) and writes a PNG;
  4. **Again**: before that, if anything of the sheet lies on a cell's edge (alpha over 64), it is shot again the next frame 20 %
     wider, or taller, on the axis it touched, at most twice (`kWider`, `kAgain`). A part thinner than a probe's pixel is not in
     the measure: the Fairy's wing tips were cut on 10 of its 36 sides, and came whole drawn once wider. The log line says how often.

  The program is `eg_view.vert` with `eg_book.frag`: the game's own lighting of the moment (the vertex colours), its textures, no
  fog, no shadows. Its pipeline is in the list made ahead (`eg_warm_list.inc`, `eg.book`); without it the first capture of a run
  waited about 95 ms for it.
- **Cost**, measured 2026-12-25 (RTX 5090, headless test runs, two at a time): recording the 36 sides took 0.3 to 14 ms of one
  frame (mostly 2 to 5), twice (probe, shoot); finding the enemy's draws once per step, not once per side, took it down from
  11 ms. The first capture of a run waited 95 ms for its pipelines until they were made ahead. The sheet is back 3 to 35 ms later.
  A sheet is 1.2 to 2.9 MB on disk (cells 264 x 392 to 400 x 256), about 15 MB in memory while it is looked at (one at a time);
  the PNG is made off the render thread. A bestiary of 150 would take about 300 MB of the cache folder.
- **Where.** `<cache folder>/book/<id, hex>.png` (`pcui::CacheDir`: `$XDG_CACHE_HOME/xsg` or `~/.cache/xsg`; Windows
  `%LOCALAPPDATA%/xsg/cache`), through a `.tmp` and a rename. It is never taken again; deleting the file takes it at the next fight.
  The folder has no limit and needs none: one sheet per enemy kind (a few hundred in the whole game, about 450 MB at the very
  most), and a sheet taken out could not be made again until that enemy is fought again (some only once).
  Nothing of it is in the repository or the save. Sheets of earlier builds (cells of 384 x 384, 2304 x 2304 in all) are still read.
- **The page.** `pcui/art_book.cpp` reads the sheet of the enemy looked at by a worker (one held at a time, let go when the menu
  closes). It turns by itself (once in 14 s, not with `ui_motion` off), by a drag, and by the right stick (`xsginput::PadAxes`);
  the two sides nearest are faded into each other.
- **Large.** OK on the list, a click on the stage or on its magnifying glass opens the model over the whole screen: a drag, Left
  and Right or the right stick turn it; the wheel (toward the pointer), Up and Down, Z and C or the triggers zoom it up to 4x;
  once zoomed a drag up and down or the left stick move it. Back (Esc, the pad's back button) or its X closes it.
- **What the save knows.** The sheets are the PC's, shared by every save; the book is the save's. A sheet is shown in colour only
  when the save's book has the enemy beaten (or with Show everything), else as a black silhouette against its kind's light with a
  "?"; an enemy the save has not met is not listed at all. So a sheet taken in another save or another round gives nothing away.
- **Not done.** No idle motion: the sheet is one pose. Parts the enemy draws as effects (glows, `d.source >= 0`) are left out.

## Namesakes

The game has several enemies of one name (three "U-TIC Soldier": 0x68 a Mech, 0x69 and 0x6b Bio; two each of Goblin, Manticore,
Sky Fish, Troll, Attack Drone, Fed. Soldier, Gremlin, Golem and more). The list and the head show after the name what tells this one
from the others shown, of what the page shows of it anyway, the first that differs: what it is (Bio, Mech, Gnosis), where it was
first fought, its level and its HP (once analysed), the experience a win gives (once beaten or analysed); else A, B, C in the game's
order. The game has nothing else: its enemies have no weapon names (their attacks are tech ids past the named tables), and the
level is mostly 1.

## The battle display

The names view (`details`) shows no weaknesses after Analyze, because the original does not: Analyze opens its window once
(`hud.c xsg_hud_analysis_open`), and the weaknesses are read again only by the U.M.N. database (`UmnDataBaseAnalisisCheck`, ov02).
