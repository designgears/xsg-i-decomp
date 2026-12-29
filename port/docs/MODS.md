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
    ui/                   the port's own menus and messages in a language: <code>.po (TRANSLATING.md)
    tables/               items, weapons, ammo, accessories, enemies and shops (.csv)
    textures/             texture packs (MODS_TEXTURES.md)
    fonts/                .ttf / .otf for letters the interface's fonts lack
    models/               3D models as glTF (.glb) in place of the disc's, by the disc's path (Models below)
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

Textures and fonts change at once. Files, texts and models change where the game next loads them: the next room, scene
or battle.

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

The U.M.N.'s database pages (`umn/NNNN.uml`) hold their pictures as JPEGs; the PC menu shows those of up to 4096 texels a side
(the disc's are a few hundred) and leaves out a picture that is larger or cannot be read.

To find which file to replace, turn on the inspector (MENU.md "Looking inside": `[display] inspector = 1`, then the
`` ` `` key) where the thing is in the game. People names each actor's model file, Sound the music, effects and
streams that play, Files the last files read with their size; R copies the chosen row. Each name there is the path to
put under `files/`, and once a mod's file is used instead, the row says "mod" and which mod's file it was.

### Sound, music, voices and films

A mod can bring sounds as WAV files: 16-bit PCM, any rate from 4000 to 192000 Hz, mono or stereo (what most editors
write as "WAV, 16-bit"). The game makes them into the disc's format as it loads them, so the scenes keep their timing,
and the game's own panning, volume settings, subtitles and lips work as with the disc's sounds. FLAC, Ogg, MP3 and the
like are not taken: make a WAV of them first (`convert`, below).

To get the disc's sounds as WAV, to start from or to find what is where (Python 3, an .iso):

```
python port/tools/mods/xsg_sound.py list    game.iso 'sound\vda\*'         the streams, how long, which scene plays them
python port/tools/mods/xsg_sound.py list    game.iso 'sound\sed\REGIST.SWD' a bank's sounds: number, name, rate, loop
python port/tools/mods/xsg_sound.py export  game.iso 'sound\sed\REGIST.SWD' mymod/files/   as WAV, named as a mod takes them
python port/tools/mods/xsg_sound.py convert in.flac out.wav [--rate 48000] [--mono] [--loop START END]
python port/tools/mods/xsg_sound.py check   game.iso mymod/              what the game will make of the mod's WAVs
```

`export` writes the files where a mod's `files/` wants them and puts each sound's loop into its WAV (the `smpl` chunk
most editors keep). `convert` uses your own ffmpeg (it must be in PATH; the port does not come with one). Where a WAV
goes:

- **A voice stream** (a scene's voices with their sound): `files/sound/vda/s1NNNNN.wav` replaces `s1NNNNN.vds`
  (stereo; a mono WAV is played on both sides), and `NAME.wav` beside a `.vdm` replaces that one. The opening's first
  scene plays `s191000.vds`; `list` names the scene of most streams. A stream plays once, at the rate its scene asks
  for (most at 48000 Hz; a WAV of another rate is converted). Make it as long as the disc's, with the words where
  they were: the scene's subtitles and lips go by the scene's clock, not by the file. A shorter one is followed by
  silence up to the disc's length, so the scene goes on as before; a longer one plays on as far as the scene lets it.
- **A sound effect, or a note of the music**: the sound driver's banks (`sound/sed/*.SWD`, a piece's `sound/smd/*.SWD`,
  the battles' `yamamoto/snd/smd/BATTLE1.SWD` to `BATTLE3`) hold numbered sounds. Sound NN of a bank is replaced by
  `files/<the bank's path>/NN.wav`, the bank's path as a folder: `files/sound/sed/REGIST.SWD/18.wav`. Anything after
  the number is for you (`18 cl03gain_loop.wav`). A file with several banks (`yamamoto/snd/sed/*.bin`) takes
  `B-NN.wav`, bank B (from 0) as `list` shows them. The game plays a sound at its own pitches (a piece's notes, an
  effect's pitch), so make the WAV sound as the exported one does at the same place; any rate is tuned to match.
  The sounds of one bank share the room the disc's took, as the sound chip's memory is planned by the game: if the
  new ones are bigger, they are all made a little lower in rate until they fit (the log says to which, and `check`
  says it before you start the game).
- **Loops**: a sound loops if its WAV has a loop (`smpl` chunk), from its start to its end; the disc's looped sounds
  come out of `export` with theirs. Or say it in `sound.txt` in the mod's folder, a line per WAV, in frames of the WAV:
  `sound/sed/REGIST.SWD/18.wav = loop 26460 52920` (the end may be left out: the WAV's end), or `= noloop` to drop
  the WAV's own loop. The sound chip loops by blocks of 28 frames, so a loop's ends move to the nearest block (at 48000 Hz,
  0.6 ms at most).
- **Music**: the music is sequences (`sound/smd/*.SMD`, the battles' `yamamoto/snd/smd/*.SMD`: notes, like a MIDI
  file) played on a bank's sounds. A whole piece can be one WAV: `files/sound/smd/ENV_ELS02B.wav` is played in place
  of the notes of `ENV_ELS02B.SMD` ("Escape!"), `files/yamamoto/snd/smd/BATTLE1.wav` in place of the battles'. `list`
  gives the pieces that have a title. The piece still runs, unheard, so it starts, fades, pauses and stops where the
  game has it, and the WAV follows it: it starts from its beginning when the piece does, at the piece's volume and the
  player's music volume. Loop it as above (`smpl`, or `sound.txt`: `sound/smd/ENV_ELS02B.wav = loop 441000`), or it
  plays once and is silent after its end. A field takes its piece out of its scene's archive, not from the `.SMD`
  file, and the WAV is still found: by the piece's header, which is the same in both. The game holds three such
  pieces in memory at once (about 11 MB a minute of music each); a fourth replaces one that is not playing. To change
  a piece's instruments only, replace the sounds of its `.SWD` as above; the `.SMD` itself can be replaced too, by a
  sequence in the driver's format.
- **Films**: `.pss` (MPEG-2 video with ADPCM sound), in `files/movie/mpeg2/` by the disc's names: the opening's is
  `prologue.pss`, a scene's `1001_1.pss` and so on (`xsg_files.py list game.iso 'movie\*'`). Make one from any video
  (MP4, MKV, ...) with its sound track:

  ```
  python port/tools/mods/xsg_film.py make mine.mkv mymod/files/movie/mpeg2/prologue.pss
  python port/tools/mods/xsg_film.py make mine.mp4 out.pss --fill --bitrate 8M --start 12 --length 30 --sound other.flac
  python port/tools/mods/xsg_film.py info out.pss                      size, rate, length, its sound
  ```

  It uses your own ffmpeg (in PATH; the port does not come with one) and makes what the game plays: 512 x 448 pictures
  at 29.97 a second, shown on a 4:3 screen, a wide video with black bars above and below (`--fill`: cut to fill it
  instead), the sound at 48000 Hz stereo, made as long as the pictures. A film may be longer or shorter than the
  disc's, and larger: the scene after it starts when it ends. Its subtitles are part of its picture, so burn them in
  (ffmpeg's `subtitles` filter) if it needs any. A film of another size is
  taken too: it is shown at its own shape within the 4:3 frame at 512 x 448, so a larger one gains nothing on screen yet,
  and above 1920 x 1080 it cannot be decoded in time. The log says what a film's file replaced and, when it closes, how much
  of it was read. `.ipu` films are replaced as they are, in the disc's format.

A WAV the game cannot take is named in the log with what is wrong with it, in words (`[mods] ...: it is 24-bit; the game
takes 16-bit PCM`), and the disc's sound is played instead. A file in the disc's format (`.vds`, `.SWD`, ...) still replaces the
disc's file as it is, and a bank's WAVs are made into it when both are there.

### Models

A model is three files: `.lex` (its parts as the VU1 programs take them), `.xtx` (its pictures) and `.jnt` (its
skeleton). `port/tools/mods/xsg_models.py` turns one into a glTF file (`.glb`) that Blender and other 3D programs open.
A changed `.glb` goes into the mod as it is, by the path of the disc's `.lex` it stands for:

```
mods/my-mod/models/char/pc/shion4.glb       in place of char\pc\shion4.lex (files/char/pc/shion4.glb works too)
```

The game makes it into the disc's kind of files itself, the first time it is needed, on Linux, Windows and the Mac: no
import step, no Python, no disc image to name. What it makes is kept in the cache folder (Linux `~/.cache/xsg/mods`,
Windows `%LOCALAPPDATA%\xsg\mods`, the Mac `~/Library/Caches/xsg/mods`) under the contents of the `.glb`, of the disc's
files it is made from and of the converter's version, so the next start reads it from there. It is made on a thread of
its own as soon as the mods are read; if a room needs it before it is done, the game waits, and after a second says so
on screen. A `.glb` changed on disk is taken up after "Look for new mods", at the next room. A
`.glb` that cannot be made (damaged, or one the converter refuses) never stops the game: the disc's model is drawn, and
the log and the Mods page say why, in one line under the mod.

Where two mods have the same model, the higher one's is used, whether `.glb` or `.lex`; in one mod, `models/` before
`files/`. The game also writes the fight's packs (below) with the made files in.

The tool does the same by hand, and lists and exports the models. It needs Python 3 and nothing else:

```
python port/tools/mods/xsg_models.py list   game.iso 'char\pc\*'                      the models, by path
python port/tools/mods/xsg_models.py export game.iso 'char\pc\shion4' shion4.glb       one model as glTF
python port/tools/mods/xsg_models.py import game.iso 'char\pc\shion4' shion4.glb mods/my-mod   back into a mod
```

The model's name is its path without the extension. One character has several (`list` shows them):
`char\pc\shion4` is the Shion the first rooms and battles load, the others are her in other clothes and scenes; the
scenes' close-ups take `char\pc\shion4_h` with the face `char\pc\shion_h_face`.

**Faces and bodies.** A face is a model of its own, moved by joints like the body, and is shown on several bodies:
`shion_face` on `shion`, `shion1`, `shion3`, `shion4` and `shion5`, `shion_h_face` on the close-up ones. A face has no `.xtx`: its
pictures are in its body's, and every body has its own copy of them. For a mod this means:

- a changed face is right on every body the game shows it on, also on those the mod does not change. Its new pictures
  are written into the `.xtx` of each of them (the log: `the pictures of 1 replaced face put in`). Replace a face, a
  body, or both, in any mix, also from two mods.
- a face and its bodies share the 512 KB of the texture area, and each has a part of it that the other never takes: a
  face up to 128 KB (`shion_h_face` 56 KB, `chaos_h_face` 77 KB, KOS-MOS's close-up faces 11 KB, Virgil's 3 KB: what
  its bodies' pictures leave), the body the rest. This limits only the small copies (below); the new engine draws the pictures at their
  own size. A new picture's small copy takes at least 256 bytes, so Virgil's close-up faces can have 11 new pictures.
- which face goes with which body is in the game's own table (`RES_GetMdlFileName`); a mod cannot change it.

Models without joints work the same way: the props (`obj\...`), the cards (`carddata\...`) and the rooms
(`map\MC_KOU01` is the hangar of the first rooms). A room's map comes with each of its scenes in one bundle; the
game takes a mod's `map\...` file in its place, as it does for models and motions in the bundle. Once a mod has a
file, the log says when a room loads it (`[mods] ... <-`).

In the `.glb`:

- the skeleton, joints `j00`, `j01` ...: the ones the game's animations move. Keep their names and do not move them;
  the game puts them where its animations say, so a joint moved in Blender only moves what hangs on it. A model
  without joints has no skeleton and no skin: its parts are plain objects.
- one object per part of the model, `b03_shion_hairami` and so on: the number is the part's place in the `.lex`. A
  part without joints stands where its object's place (location, rotation, scale) puts it.
- the pictures, inside the file, and the vertex colors. A material's name (`t0007ffe5...`) says where its picture is in
  the game; a picture painted over gets a new place by itself. Rooms and some robots light their vertices brighter
  than glTF's colors go (up to twice the picture): those come as a second color attribute, `_XSG_COLOR`, and import
  takes it wherever the plain colors were left as exported.
- shape keys (glTF morph targets) `shape1`, `shape2` ... on the parts the game moves by shapes, and only there: what
  each shape adds to the first. The game draws such a part between its shapes by a weight it sets itself (a joint the
  animation moves, or the part's own cycle): 0 is the part as modelled, 1 is `shape1`, 1.5 halfway to `shape2`. The
  value in Blender only shows a shape; the game ignores it. On this disc every such part has one shape key, and they
  are few: the eyeballs of the close-up faces (`*_h_face`, Shion's `b06_shion_h_eye_R` and `b07_shion_h_eye_L`: the
  eyes look about by them), Momo's face colours (`momo_h_face` `b00`, `b01`: a colour shape, see below) and some rooms'
  moving parts (`map\MC_BTL01`, `MC_EVE28`, `MC_KAS20`, `MC_PRO02`). The faces' mouths (`kuti` parts) are moved by joints,
  like the rest of the body, and keep moving on a remodelled face as long as its vertices keep their weights.
- no animations: they are in other files (`motion`, `mtnpack`), and the game's own play on the new model.

What can be changed:

- **paint**: edit the pictures, at any size up to 4096 x 4096 pixels. What is drawn depends on the graphics engine
  (System > Graphics):
  - the new engine draws a mod's picture at its own size (sides of 2, 4 ... 4096; another size is scaled to the
    nearest). The game puts it in the cache's `textures/`, which the engine reads as a texture pack (MODS_TEXTURES.md),
    after the mods' own `textures/`, so a texture pack can still paint over it.
  - `engine = ps2` draws the small copy in the model's `.xtx`, as the PS2 would. All of a model's pictures share 512 KB
    of the GS's memory, and a new picture takes four times the room of the disc's (32 bits a pixel, the disc's mostly
    8): room the disc's pictures no longer used by the model or its character's faces is taken first, then the
    biggest new picture is made smaller, and the log says so. A repainted 256 x 256 picture may so become 64 x 64 there.

  Both copies are always made; the switch between engines needs no new conversion.
- **light**: a material's normal map (`normalTexture`) and metal and roughness (`metallicRoughnessTexture`: green the
  roughness, blue the metal, as Blender's Principled BSDF exports them) are drawn by the new engine: the cloth's folds, seams
  and hair strands catch the game's light, metal and glossy parts shine. The game writes them into the cache's `textures/`
  beside the picture they lie on, by its key, as a texture pack's maps (MODS_TEXTURES.md, "Normals, metal and roughness"),
  each at its own size in the shape of that picture, with the material's `scale`, `roughnessFactor` and `metallicFactor`
  laid in. They also work on a picture left as the disc has it. An occlusion map (`occlusionTexture`, red, with its `strength`) dims
  the ambient light where the surface is hidden. Factors without a map and emission are not read;
  tangents are not needed (the engine finds the directions of the picture on the surface itself, mirrored halves too); a
  normal map baked for glTF (OpenGL, Y up) is right as it is. `engine = ps2` draws none of this.
- **hair, skin, cloth and eyes**: a material can say what it is, and the new engine lights it as such. In Blender give the material a
  custom property `xsg_surface` with the text `hair`, `skin`, `cloth` or `eye`, and export with "Custom Properties" on (in the file:
  `"extras": {"xsg_surface": "hair"}`). Without it a material is drawn as plain metal and roughness: right for buckles, frames and
  buttons. A picture is of one kind, so hair and skin need pictures of their own. What the maps mean:

  | Kind | Red | Green | Blue | Also |
  |---|---|---|---|---|
  | `hair` | occlusion (depth in the hair) | roughness | a value of its own for each strand | the picture's alpha: how much of a pixel the strands cover, soft, not cut to 0 and 1 |
  | `skin` | occlusion | roughness | thinness: 255 where light shines through (ears, fingers) | |
  | `cloth` | occlusion | roughness | metal | sheen: `KHR_materials_sheen`, its color and roughness (Blender's "Sheen"); alpha for sheer cloth |
  | `eye` | occlusion | roughness | how deep the iris lies under the cornea, 255 = 2.5 mm; 0 where the model has a cornea of its own | |

  These are the colors of `metallicRoughnessTexture`. For these four kinds its red always counts as occlusion: a map whose red
  was left at 0 draws the part without its ambient light, so fill it with 255 where nothing is hidden. For Blender to export blue, join it to the
  Principled BSDF's Metallic, for hair, skin and eyes too: the engine does not take it for metal there.

  Hair cards: a strand runs down the picture, its root at the top and its tip at the bottom (glTF's V from 0 to 1; in Blender's UV
  editor the root is at V = 1). The shine runs along that direction, so a card laid sideways shines wrongly. Give the cards the smooth normals of
  the whole hairstyle, not their own flat ones. Where alpha is a half or more a strand is solid; what is thinner is blended over it. Eyes need
  round normals, or their highlight has corners. These figures also throw a shadow on themselves (hair on the face, a collar on the neck). System >
  Graphics > Character shading turns all of it off.
- **shape**: move, add and remove vertices; subdivide. A part keeps its joints and weights (vertex groups `j..`). Up to
  four joints per vertex count; more are cut to the four strongest. A part with shape keys keeps them through a
  remodel as long as Blender keeps them (subdividing, moving vertices in edit mode, adding vertices do; applying a
  modifier does not): import writes each vertex's shapes as the disc has them, at any vertex count. A part with shapes
  takes a few more bytes a vertex, so its batches are smaller (19 vertices instead of 33); the game draws as many as it
  needs. Blender writes shape keys as sparse accessors (only the vertices a shape moves), which import reads. Blender
  has no colour shape keys and leaves out `COLOR_0` morph targets, and a part it saves counts as changed (its import
  and export move vertices by a little): Momo's face (`b00`, `b01`) saved from Blender keeps its first colours (the log
  says so). Her eyes, and every other part's shapes, come through.
- **new things** (a hat, a sword): a new object parented to a joint (Blender: Parent > Bone), or weighted to the
  skeleton's vertex groups. The log names the part whose material and light it is drawn with.
- **more triangles than on the PS2**: as many as the game's memory holds. What does not fit where the game loads the
  model goes into memory of the port's own (128 MB in all, about 230 bytes a triangle), and the log says how much went
  where. It is not given back until the game ends. A face, its bodies and their other faces go in together or not at all:
  when they no longer fit, the disc's are drawn for all of them, and the log says so.

Import then writes `files/` in the mod: the `.lex`, and the `.xtx` when a picture changed (the small copies; the large
ones only the game's own conversion makes). In a fight the party's
leader is the model the field already shows; every other member is loaded from a pack (`yamamoto\pc\kosmos1.bin`
and so on, src/ov01/data_unit_org_get.c `dataUnitFileLoadMdl`). A pack holding the changed files is written too.

What the converter says when something is wrong (in the log, and on the Mods page when the game made it), and what it
then does:

| message | |
|---|---|
| `... has no skin and hangs on no joint` | the object is left out: parent it to a joint, or weight it |
| `... has a skin but no joints on its vertices` | the object is left out: weight it |
| `joints ... are not where the model's are` | written anyway; what hangs on those joints is drawn where the game puts the joint |
| `joints the game does not have (...)` | their vertices go to the nearest of the game's joints above them |
| `picture of ...: 1000x1000 is drawn at 512x512` | the picture is scaled |
| `no room for the pictures in the model's texture area` | nothing is written: fewer or smaller pictures |
| `nothing to draw` | nothing is written: no object could be used |
| `this model keeps its own pictures inside the .lex` | nothing is written: seven models (matumoto's four marks, the props `obj\aobj000\acc_037` and `acc_064`, the room `map\MC_GUN08`) are not done yet |
| `part ... moves by shapes on the disc ...; changed and without shape keys` | written; the changed part keeps its first shape (an eye that no longer looks about, a room's part that no longer moves): keep its shape keys |
| `part ...: the game moves it by 1 shape key` | written with the file's first shape keys; the game has no use for more |
| `part ... does not move by shapes in the game` | written without the shape keys |
| `... is not a glTF file`, `the file is damaged ...` | nothing is written |

In the game, a model too big for the memory the port can give is not used: the log says so and the disc's is drawn.

Not built yet: new animations; shape keys on a part that has none on the disc (the game moves only those parts by
shapes); the seven models above; a `.gltf` whose buffers or pictures are files beside it (the game reads a
`.glb`, or a `.gltf` with everything inside it; the tool reads both).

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
Chinese, Japanese and Korean only as far as the language in use needs them (TRANSLATING.md): all their thousands of
letters at every size would not fit in the interface's texture.
A font larger than 32 MB, not TrueType or OpenType (CFF2 and color bitmap fonts are not read), or damaged (cut short, or with
parts that point outside it) is left out, and the log says which: the interface goes on with its own letters.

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
| `port/runtime/mods_sound.c` | WAVs made into the disc's formats as they are opened: a stream (`.vds`, `.vdm`) at the rate the scene plays it (`xsg_mod_stream_pitch`, from `src/main/xgl_sound.c`), a bank's sounds (`.SWD`) in the room the disc's took; a piece's WAV found when the game sends the piece (`xsg_mods_music_sent`, `xglSoundSendSmd2`); a mod's film checked for its size (`xsg_mods_film_ok`) |
| `port/runtime/mods_music.c` | a piece's WAV played by the mixer (`iop_sound.c` `render`) in place of its notes, which are made silent (`SPU2_QUIET`): it follows the piece's start (`SsdStartSequence`), volume and fades (`SsdGetSeqMix`, `src/audio/ssd/ssd_seq.c`) |
| `port/runtime/mods_models.c` | models/: which `.glb` stands for which `.lex`, the thread that makes them, the cache, the notes for the Mods page (`notes.txt` in the cache), the fights' packs made again |
| `port/runtime/mods_glb.c` | the converter: `xsg_models.py import` in C, byte for byte the same files (`xsg_mods_glb.h`); every offset and count of the `.glb` is checked, a damaged one is refused with a sentence |
| `port/runtime/mods_tables.c` | tables/: the columns (which `xsg_tables.py` reads from there), the .csv reader, the one place where a mod changes enemies |
| `port/gpu/pcui/page_mods.cpp` | the Mods page, and the fonts/ |
| `port/gpu/engine/eg_surface_pack.cpp` | textures/, and the large pictures the game made of `.glb` models (the cache's `textures/`) |
| `port/tools/mods/xsg_files.py`, `xsg_text.py`, `xsg_tables.py`, `xsg_sound.py`, `xsg_film.py`, `xsg_models.py` | the tools above |

`xsg_mods_find("textures/ab12.png", path, size)` gives the file of the first mod in use that has it;
`xsg_mods_each(XSG_MOD_TEXTURES, fn, ctx)` lists them; `xsg_mods_gen()` rises when anything changes.

A mod's file reaches the game as a host file (source 1, as on the PS2's development kit), so every loader of the game
reads it without knowing: the game asks `xsg_mod_open` before it looks in the disc's archives, and a descriptor from
64 up is a mod's (`port/runtime/disc.c`). A scene's bundle (`GameResourceLoad`, the scene's file with its last
letter made `a`) holds copies of its maps, models and motions, read in turn by `next_arc_size`
(`src/main/res_get_path.c`); where a mod has the file (`xsg_mod_has`), its own is read in place of the copy, which is
still stepped over. The tool keeps the part the game reads no bigger than the disc's file, so the next copies land
where they did.

A file bigger than the place the game loads it into is written in two (`xsg_models.py` `Split`): the part the game
reads, then the rest, the offsets into the rest, and `XSGRELOC` at the end. `mods_game.c` puts the rest in memory of
the port's own (`xsg_map_at`, 128 MB from 0x50000000, or from 0x74000000 in the 64-bit builds) when it opens the file and adds that place to the offsets as
the game reads them. The geometry records' offsets may point anywhere in the 32-bit space, so both renderers draw it
from there. A part's geometry may be longer than the 1 MB a DMA tag of the PS2 can name: `sceVif1PkRef` (`sdk.c`) uses the tag's
unused bits for the rest of the length.

`mods_models.c` makes each `.glb` by itself (a job) and then, for every body with a replaced face, its `.xtx` again with the
faces' pictures in (`<body>_with_faces-*.xtx` in the cache). Where a face's new pictures may lie depends on the disc alone:
the texture area from its top down, without what any of its bodies or another face of them reads (`face_room`;
`xsg_models.py` `Faces.room`). So one made face fits every body, whatever else is replaced.

## An example

`port/docs/examples/mods/example-wording/` is a mod to copy: a `mod.ini`, and a `text/` with an empty translation
to fill in with `xsg_text.py export`. It holds nothing of the game.
