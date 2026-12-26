# Mods

A mod changes the game without touching the player's disc image: its files, its texts, its textures, the fonts of the
interface. Each mod is a folder. The player switches mods on and off and puts them in order on the Mods page
(System > Mods); without a mods folder the game is exactly as on the disc.

This is the guide for making mods. The textures chapter is MODS_TEXTURES.md.

## The folder

```
mods/
  my-mod/                 the folder's name is the mod's id: the order and the switches go by it
    mod.ini               name, author, version, description
    files/                the disc's files, by their path on the disc
    text/                 translations and new wording (.po)
    tables/               items, weapons, ammo, accessories, enemies and shops (.csv)
    textures/             texture packs (MODS_TEXTURES.md)
    fonts/                .ttf / .otf for letters the interface's fonts lack
    readme.txt            readme, license, .txt, .md, .png and .jpg files beside these are allowed
```

`mod.ini`:

```ini
[mod]
name = Better words
author = Someone
version = 1.0
description = What it changes, in a sentence or two. \n starts a new line.
```

The game looks for mods in these folders, the first first:

| where | Linux | Windows |
|---|---|---|
| the player's data folder | `$XDG_DATA_HOME/xsg/mods`, else `~/.local/share/xsg/mods` | `%APPDATA%\xsg\mods` |
| beside the program | `mods/` beside `xsg`; for the AppImage, beside the AppImage | `mods\` beside `xsg.exe` |
| `[mods] dir` | any folder | any folder |

A mod in an earlier folder hides one of the same id in a later one (the Mods page says so). "Open the mods folder" on the
Mods page opens the first, and makes it if it is not there yet.

The Mods page lists every mod found, numbered in order. Where two mods have the same file, the one higher in the list
wins. It shows what each one has and what is wrong with it: no `mod.ini`, a folder the game does not read, nothing in
it, another copy. Enter (or a click on the switch) turns one on or off; Move (R, or the arrows on the row) puts it
higher or lower; "Look for new mods" (F) looks at the folders again for mods added or changed while the game runs.

The settings behind it, in `settings.ini` (MENU.md has them all):

```ini
[mods]
enabled = 1                 ; 0: no mod at all
order = better-words,hd-ui  ; folder names, the first wins; mods not named come after, by name
off = test                  ; folder names switched off
dir =                       ; one more folder to look in
```

Textures and fonts change at once. Files and texts change where the game next loads them: the next room, scene or
battle.

## files/: the disc's files

`files/<path>` replaces the disc's file of that path, `data\` left out and in any case: `files/umn/header.lst` is the
game's `data\umn\header.lst`. The game reads it as it is, so it must be in the format the game expects; packed (ARX) or
not, both work. Only the files inside the disc's archives can be replaced, not the program, its overlays or the archives
themselves (`SLUS_...`, `*.bin` at the disc's root, `XENOSAGA.*`).

To see and copy the disc's files (needs Python 3 and an .iso, not a .chd):

```
python port/tools/mods/xsg_files.py list   game.iso '*\bgm\*'            path, size, packed or not
python port/tools/mods/xsg_files.py get    game.iso 'umn\header.lst' out.lst  one file, unpacked
python port/tools/mods/xsg_files.py getall game.iso 'sound\*' outdir/         every match, folders kept
```

What is where, by folder: `scene` (scene scripts), `umn` (the U.M.N.: mails, database, its list), `sound` (music,
sound effects and voices), `movie` (films), `char`, `enemy`, `weapon`, `robo`, `obj`, `map` (models `.lex`, their
textures `.xtx`, skeletons `.jnt`), `motion` and `mtnpack` (animation), `carddata` (Xenocard).

To find which file to replace, turn on the inspector (MENU.md "Looking inside": `[display] inspector = 1`, then the
`` ` `` key) where the thing is in the game. People names each actor's model file, Sound the music, effects and
streams that play, Files the last files read with their size; R copies the chosen row. Each name there is the path to
put under `files/`, and once a mod's file is used instead, the row says "mod" and which mod's file it was.

### Sound, music, voices and films

They are files like any other, and the game streams the big ones (voices, the scenes' music, films) from a mod's file the
way it streams them from the disc. A replacement must have the original's format:

- music and sound effects: the sound driver's sequences and their banks (`sound/smd/*.SMD`, `sound/sed/*.SWD` and
  `*.SED`; the battles' music is `yamamoto/snd/smd/BATTLE1.SMD` to `BATTLE3` with their `.SWD`, the U.M.N.'s
  `sound/smd/Umnmode.SMD`);
- a scene's voices with its sound: streams, `sound/vda/s1NNNNN.vds` (PS2 VAG ADPCM, stereo; the
  opening's first scene plays `s191000.vds`), and a few `.vdm`;
- films: `.pss` (MPEG-2 video with ADPCM sound) and `.ipu`. Keep the original's rate. A `.pss` may have another
  picture size than the disc's 512x448: it is shown at its own shape (the aspect in its sequence header) within the 4:3
  frame at 512x448, so more than 512x448 gains nothing yet, and above 1920x1080 it cannot be decoded in time. A film's
  subtitles are part of its picture. They are in `files/movie/mpeg2/` by the disc's names: the opening's is
  `prologue.pss`, a scene's `1001_1.pss` and so on. The log says what a film's file replaced and, when it closes, how
  much of it was read.

Its length may differ from the original's. What does not work: a different format (an .ogg, an .mp4). The game has no
decoder for those, and the timing of scenes is tied to the streams; that would need a converter outside the game, which
does not exist yet.

### Models

A model is three files: `.lex` (the geometry as VU1 packets), `.xtx` (its textures) and `.jnt` (its skeleton). A mod can
replace them through files/ with others in the same formats, e.g. one character's model with another's. Bringing in a
new model needs what is not built: a converter from a common format (glTF) to `.lex`, which writes the VU1 packets the
original renderer and the new engine both draw, maps the new skeleton onto the `.jnt` bones the game's animations
move, and stays inside the PS2's memory the game plans for (32 MB, and each scene's own budget). The reading half
exists in the new engine (ENGINE.md); the writing half and the checks are the work.

## text/: translations

A mod's `text/*.po` files change the game's texts as it loads them. Nothing of the game is in a mod: a `.po` file holds
only words. It is gettext's format, which every translation tool reads (Poedit, Weblate, Lokalize, a text editor):

```po
msgctxt "scene\\SCE01001.evt"
msgid "Wait!\nWhere are you going?"
msgstr "Warte!\nWohin gehst du?"
```

- `msgctxt` is the disc file the text is in, `msgid` the text as it is, `msgstr` what it becomes. An empty `msgstr`
  leaves the text as it is; so does a `#, fuzzy` entry.
- Texts may be longer or shorter than the original.
- `\n` is a new line. The game's codes are `{..}` with hex digits: a colour, a pause, a button, a name. Keep each one;
  where it goes in the sentence is yours. `{` itself is written `{7B}`.
- All of UTF-8 may be used. Letters the game's font has (Latin-1's accents among them) are written with the game's own
  codes; any other letter is given a code of its own, which the modern interface shows (see Fonts, below).
- Several mods may translate; for one text, the first mod in the order wins.

To start a translation, write out all the texts of your disc, then translate the copies:

```
python port/tools/mods/xsg_text.py export game.iso my-mod/text            scenes.po, umn.po, names.po
python port/tools/mods/xsg_text.py export game.iso my-mod/text --split    one .po per disc file
python port/tools/mods/xsg_text.py check  game.iso my-mod/text/*.po       texts the disc does not have, codes that differ
```

Which texts: the scenes' dialogue and choices (`scene\*.evt`, about 20 500), the U.M.N.'s talks, mails and database
pages and their lists (`umn\`, about 5 000), and the names (below, about 1 600). Not yet:

- The modern interface's own words (the PC menus, the System screen): English, in `port/gpu/pcui`.
- Words drawn into pictures: the films' subtitles, the title, some menu pictures (textures/ can replace those).
- With `[display] ui = original` the PS2's own font draws the texts: its letters are the Latin ones the game has. A
  letter outside them shows as a wrong letter there.

### Names

`names.po` holds the names of items, weapons, ammo, accessories, skills, ethers, techs, enemies, characters, places
and stats with their descriptions, and the menus' own words. They sit in the program and in a few disc files whose
fields have a fixed length (the key items, the Segment Addresses, the places a save is named after). The game's data
is left as it is: the name is looked up as the modern interface shows it, on its pages and in the battle display, so a
name may be longer than the original's.

```po
msgctxt "name: item"
msgid "Med Kit"
msgstr "Medizinisches Notfallpaket"
```

- `msgctxt` is `name: ` and the kind: `item`, `item description`, `key item`, `weapon`, `ammo`, `accessory`, `skill`,
  `ether`, `tech`, `attack`, `frame`, `engine`, `enemy`, `character`, `stat`, `status`, `place`, `area`,
  `segment item`, `segment description`, `u.m.n. area`, `menu`, `menu help` (each with ` description` where it has
  one). A comment above each entry says where it is from.
- The same word may be in several kinds ("Ether" is a menu's and a tech's). Where the interface knows the kind (an
  item's name and description on every page), that kind's entry is taken, else the first kind that has the word.
- Key items write `##` for a `#`.
- The PS2's own screens (`[display] ui = original`) and the game's own windows (an item found, a shop of the PS2's
  interface) keep the original names.

### Fonts

The modern interface draws with Barlow: Latin-1 and a few more. A mod's `fonts/*.ttf` or `*.otf` brings the letters
Barlow lacks: Latin Extended, Greek, Cyrillic, Vietnamese, more punctuation and currency signs. It is merged into every
size the interface uses; Barlow's own letters stay Barlow's. Where several fonts have a letter, the first mod's is used.
Not Chinese, Japanese or Korean: their thousands of letters at every size would not fit in the interface's texture.
A font larger than 32 MB, or not TrueType or OpenType, is left out (the log says which).

## textures/

MODS_TEXTURES.md.

## tables/

A mod's `tables/*.csv` change the game's own figures: what things cost and do, the enemies' strength and what they
give, what each shop sells. To start, write out the disc's tables:

```
python port/tools/mods/xsg_tables.py export game.iso my-mod/tables      items, weapons, ammo, accessories, enemies, shops
python port/tools/mods/xsg_tables.py apply  game.iso out/ my-mod/tables/*.csv   the disc's files as the game will make them
```

Keep only the columns and rows you change. The first line names the columns, one of them `id`; an empty cell keeps the
game's value; `name` is there to read and is not used (names are changed in `text/names.po`). Lines starting with `#`
are comments.

```csv
id,name,price
1,Med Kit,30
```

| file | rows | columns with a name |
|---|---|---|
| `items.csv` | 72 | `price`, `use`, `amount`, `effect` |
| `weapons.csv` | 115 | `price`, `who`, `kind`, `mounts`, `ap`, `weight`, `wagl`, `ammo` |
| `ammo.csv` | 178 | `price`, `weapon` |
| `accessories.csv` | 180 | `price`, `kind`, `armor`, `skill` |
| `enemies.csv` | 154, ids 33.. | `hp`, `ep`, `str`, `vit`, `eatk`, `edef`, `dex`, `eva`, `agl`, `weak`, `flags`; what it gives: `exp`, `money`, `tpts`, `epts`, `spts`, `item_kind`, `item`, `rare_kind`, `rare` |
| `shops.csv` | 20 | `items`, `character_weapons`, `character_accessories`, `character_ammo`, `agws_weapons`, `agws_accessories`, `agws_ammo`, `frames`, `engines` (20 each), `agws` (4) |

Every other byte of a record is a column of its own, named by its offset (`x0B`; an enemy's gains `gain_x09`), so
nothing is out of reach, though what those mean is not known yet. A shop's cell lists ids, each perhaps with its name in
brackets: `36 (Bio Sphere); 1 (Med Kit)`; `0` empties it.

The tables sit in two of the disc's files, `yamamoto\batdat.bin` (all but the shops; read once, when the game starts)
and `endou\shop\shopdata.bin` (read as a shop opens); the game gets them with the mods' rows put in. A file in `files/`
of the same path comes first and then has no tables put in. Several mods may change one table; for one value, the first
mod in the order wins. The log says, per file, how many values were put in, and each problem with its line: a column
or an id the game does not have, a number that does not fit. Without a mod with tables, both files are the disc's.

## What it costs without mods

Each process looks at the mods folders once at the start. Without mods, every file the game loads asks one question of
a list in memory, and no file is read more; a name the interface shows asks one question too. With mods, a file of the disc with texts in a mod is changed in memory as
it is loaded: a few milliseconds for a scene.

## For programmers

| where | what |
|---|---|
| `port/runtime/xsg_mods.h`, `mods.c` | the folders, `mod.ini`, the order and the switches, which mod has which file; both processes |
| `port/runtime/mods_game.c` | the game's side: files/, texts and tables, as host files (`xglCdGetFilePos`, `src/main/xgl_cd.c`) |
| `port/runtime/mods_text.c` | the .po files, the game's text codes, the patching of `.evt` (Java classes), `.uml`, `.txt`, `.lst`; the names (`xsg_text_name`, asked by `pcmenu/pm_common.c pm_text`) |
| `port/runtime/mods_tables.c` | tables/: the columns (which `xsg_tables.py` reads from there), the .csv reader, the one place where a mod changes enemies |
| `port/gpu/pcui/page_mods.cpp` | the Mods page, and the fonts/ |
| `port/tools/mods/xsg_files.py`, `xsg_text.py`, `xsg_tables.py` | the tools above |

`xsg_mods_find("textures/ab12.png", path, size)` gives the file of the first mod in use that has it;
`xsg_mods_each(XSG_MOD_TEXTURES, fn, ctx)` lists them; `xsg_mods_gen()` rises when anything changes.

A mod's file reaches the game as a host file (source 1, as on the PS2's development kit), so every loader of the game
reads it without knowing: the game asks `xsg_mod_open` before it looks in the disc's archives, and a descriptor from
64 up is a mod's (`port/runtime/disc.c`).

## An example

`port/docs/examples/mods/example-wording/` is a mod to copy: a `mod.ini`, and a `text/` with an empty translation
to fill in with `xsg_text.py export`. It holds nothing of the game.
