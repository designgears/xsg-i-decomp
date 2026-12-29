# Textures and materials (section of RENDER2.md, by "Surface")

State: DRAFT 3 (2026-12-25; S6: list of writing with rectangles, limit, measured speed), against part A version 4.  Nothing in port/ or src/ was edited.
**[disc]** counted over the whole disc by `.work/proto/surface/census` (1,340 models that have a picture file, 51,955 materials); **[read]** in src/; **[tried]** with the prototype;
**[calc]** computed from those; **[plan]** reasoned only.  What I could not find out is in S10.

**In short.**  The game's textures can be known by what they are, once, when a model arrives: 12,087 pictures, 63.5 million texels, all of it. Memory is no question (60 MB for the heaviest scene at
four times the size). Mipmaps with anisotropic filtering are a clear gain. Enhanced textures without files work, best with **the small network the port already ships for the menus**, with a
correction of our own round it (the lead agreed); pictures with writing are left alone by a list (S6).

---

## S1. Where the textures are

| what | files | how it gets to the GS | how many |
|---|---|---|---|
| models: rooms, figures, enemies, A.G.W.S., things, weapons, cards | `NAME.lex` with `NAME.xtx`; the same again inside `scene\*.a`, `yamamoto\{map,pc,wpn}\*.bin`, `nisimori\*.rbg` | `nmlPacketAddTexture` -> `xglPacketTextureTrans`: the whole set, before each model with another one | **12,087 pictures** [disc] |
| effects | `.esp`: images of 4 or 8 bits with palettes of their own, found by name | `svLoadImageList`, all lists of a kind at once | 1,516 images, 3,502 palettes [disc] |
| 2D, minigames, window parts | `.xtx` without a model (`tanaka`, `texture`, `carddata\tuto`, `endou`) | `nmlModelDirectSendXtx`, `xglPacketTextureTrans`, `menuTexTrans` | 250 files, 62 MB [disc] |
| fonts | a file, two halves of 240 KB and a window sheet | `xglFontReloadTexture`, twice a picture and more | 1 |
| the shooter (ov12) | `.bxx`, `.npr` | `XrgBxxPs2Tex0`, positions from the file's header | not counted (S10) |
| films, JPEG | `.ipu` 133, `.pss` 5, `.jpg` 13 | decoded, then uploaded as CT32 | made at run time |

- An `.xtx` is **a picture of video memory**, not a list of textures: one or two rectangles, uploaded as CT32 and read as something else. Which textures are in it only the model's materials
  know: each has TEX0, TEX1, CLAMP (+0x120, relative to the work area) and **the artist's name of the texture** (+0x150) [read, disc].
- All files come through `xglCdReadFilePart`, packed ones through `xglArxExtract`, scene archives through the reader in `res_get_path.c` [read]. No hook is needed there: the content says what it is.
- A width field of 0 means `(w + 63) >> 6` (`xgl_packet.c`). Our older tool `gsart.py` does not know that and decodes such files wrongly (mc_kuk01 for one). With that rule it and the census
  agree on 396 of 396 textures in 45 files [tried].

## S2. What they are like [disc]

- **99.8 % of the textured materials name their rectangle in CLAMP** (30,888 clamp to a region, 17,845 repeat one, 940 mixed); 96 use the whole size. So nearly every texture is an image of its own already,
  and an atlas never has to bleed. In the same set only 3 of 15,530 parts overlap another one.
- Format: 8 bits 92 %, direct colour 8 %, 4 bits 58 materials. Palettes are always CT32. TEX1 is 0x60 (linear, no mipmaps) in 49,053 of 49,696.
- Size: longest side 32 or less 35 %, 64 or less 68 %, 128 or less 94 %; six reach 512. 1,999 are no power of two.
- **Palettes do not multiply them**: 11,901 without palettes, 12,087 with. 125 pictures have two or more, 17 at most (plain colour chips).
- *Correction (2026-12-25)*: of the 12,087 up to 149 are not real. 37 come from materials whose TEX0 is empty (1 x 1 texel, 159 materials, most in rooms): by CLAMP they look like pictures, but the GS clamps every
  look-up to one texel and shows one colour. 112 are known only from packs where I guessed which picture belongs to which model; at least 22 of them are visibly garbage. The other counts here still contain them.
- 335 have one colour only. Alpha: 11,013 opaque, 596 cut out, 438 soft, 40 brighter than 1.0.
- **Nothing is animated by changing texels.** Movement is an offset: 1,389 materials scroll by a step in the model (187 pictures: water, monitors, lights), and `nmlModelSetTexOffset` shifts one by its
  name [read]. Eyes, water and screens therefore need one image each.
- Every (file, artist's name) means exactly one picture: 15,524 pairs, no exception. A picture has up to 34 names, 73 % have one.
- 586 pictures exist only in packs (457 battle rooms and figures, 79 shooter, 50 scenes); 2,007 models in packs are copies of loose ones.
- **How large a texel is**: half of all room triangles have 2.7 cm a texel or more. A metre away, at 1440 lines and 50 degrees, that is 41 pixels a texel; the best tenth 13, the worst 103 [calc, a unit = 1 m].

## S3. The 4 MB in the code, and what breaks without them

Blocks of 256 bytes [read; the recordings agree]: Z at 0, two frames at 0xE00 and 0x1C00, a third buffer at 0x2A00 (captures, `flip_base`), **the work area 0x3800 to 0x3FFF, 512 KB**, whose upper half also
holds menus and fonts (0x3C00). Everything textured goes through that one area.

- So the game uploads the same sets again for every picture: 1.4 to 4.7 MB [recordings, r2]. `s_pCacheTexture` only remembers the last set, by address. With images by content all of that goes.
- **What depends on the memory being memory:**
  1. *A model without a set draws with whatever was uploaded last.* That it does so is [read]; who relies on it I only infer from the files: the Xenocard models (161 `.lex` without a picture file of their name), and `acc_064`, `utma_001`, `de_mss`. To be confirmed in a recording of a card game. The
     directory of A1.2 answers this ("which image lies at this block now"), and only that. It must be asked at the draw, in stream order.
  2. *Fonts are thrown out by the next model* and sent again (`xglFontReloadTexture`). Harmless: an upload is a name.
  3. *Captures* are read as textures at 0x3800 as well (thumbnails: `game_snap_shot.c` 0x3800, 128 x 112). A name for a picture of ours, as Base plans.
  4. *Read back to the CPU*: JPEG snapshots (`xgl_jpeg.c`), `tya.c`, a debug tool (`yajima_test.c`). The first one is live code and needs a real read-back; it may be slow.
  5. *The circle shadow*: a T8 image and palette sent to the work area by the game itself; a constant.
  6. *Made by the CPU*: the background band of `game_bg_draw_type.c`, 32 x 64 CT32, shifted by a line in every picture. An image that changes; not to be hashed or enhanced.
- Not seen in models: 16-bit and T8H/T4HL/T4HH textures, CSM2 palettes, TEXA effects. The effects' and the shooter's code can ask for 16 and 24 bits, so the decoder keeps them.

## S4. Identity, and when a texture is decoded

```cpp
struct ImageKey { u64 texels, palette; u16 w, h; };   // as in A6
struct ImageUse { u8 alpha;  u8 ref;  u8 wrap_s, wrap_t; };       // none | blended | cut at `ref`: the mipmaps differ, the picture does not
```

- `texels`: the indices of the CLAMP rectangle, row by row (direct colour: the colours). `palette`: only the entries that are used, with their place, so junk in unused ones does not matter.
- **An objection to A6, small but important: the window must come from CLAMP alone, not from the part's coordinates.** Two parts that show different corners of one texture would otherwise be two images with two
  hashes, no file of a player's could be named after either, and a repeating one has no window at all. By CLAMP it is exact for 99.8 %; the 96 others take the whole size.
  S and T still go by the size in TEX0, and where that is 1 x 1 the image is the one texel at MINU, MINV (S2, correction).
- Decoded **once, when the set arrives with its model** (`EgTexSet` + `EgModel`): the materials say which rectangles there are. Median 6, at most 136 a model, 0.45 million texels at most. The CPU can
  do it on the asset thread; no GPU decoder, no per-draw look at all. A part then carries the index of its image.
- Effects, 2D and fonts: keyed by the upload (bytes, format, size) and the TEX0 of the draw through the directory. The same key function on the same decoded texels, so files work there too.
- What changes in every picture (films, captures, the band) is told by its source, not by counting: it never gets a key.

## S5. Filtering

Images are RGBA8 or BC7, with all mipmaps, and are sampled by the hardware: repeat or clamp per axis from CLAMP, 16x anisotropic, trilinear. "Exact" samples level 0 with the GS's own rule (nearest or 1/16 steps).

- **Mipmaps** are averaged in linear light and weighted by alpha where alpha is used, else a leaf's edge takes on the colour of what is invisible.
- A floor of the game's own tiles seen from 1.6 m, the camera creeping forward 2 mm a picture, against 64 samples a pixel [tried, `filter.py`; five textures]:

  | | crawl, far | error, far | detail kept, far (truth 100) | error, near |
  |---|---|---|---|---|
  | as today | 0.33 to 4.65 | 7.5 to 51.6 | 224 to 331 %: false detail | 1.8 to 23.0 |
  | mipmaps | 0.13 to 1.62 | 4.0 to 23.2 | 1 to 4 %: a blur | 3.1 to 18.3 |
  | mipmaps, 16x | 0.13 to 1.62 | 2.0 to 13.2 | 28 to 55 % | **0.1 to 6.8** |

  Crawl falls to 28 to 40 % of today's. Mipmaps alone would be a step back near by; only together with 16x is it better everywhere. Both belong to one setting.
- **Cut-outs.** Scaling the alpha of each level so that as much passes the test (Castano 2010) helps where the shape is irregular (tree of kas12: 42 % pass; the 5th level 25 %, scaled 44 %). It is **no cure for fences
  and lattices**: `dock_ami1` passes 44 % or, from the second level on, nothing at all, or everything when scaled. Those need Picture's `Cutout()` to give coverage instead of yes or no. So: scaled
  mipmaps *and* coverage from `Cutout`, please keep both.
- Answer to A8.3: the view is enough. I need no footprint from the base; for Picture's jitter a bias of the mip level per view is wanted (one number in the pass constants).

## S6. Enhanced textures without files

Prototype: `.work/proto/surface/up` (own Rust program), forty textures of the game (`compare.py` SET), sheets at 8 pixels a texel in `out/`, whole faces in `out/whole.png`.

| | what it does | figures dB, detail | rooms dB, detail | seen |
|---|---|---|---|---|
| as today, linear | | 26.95, 49 % | 27.12, 31 % | soft, palette noise as a grid |
| edges | kernels drawn out along edges (Takeda et al. 2007), noise of the palette removed, back-projection | 27.90, 56 % | 27.77, 37 % | clean lines, still soft |
| own, crisp | + detail from the same texture near by (Freedman, Fattal 2011) | 28.22, 60 % | 27.77, 41 % | **worms**: plaster and stone become brush strokes; letters crack |
| network | the port's `animevideov3` as it is | 26.28, 81 % | 26.15, 52 % | best shapes by far; colours shift, stone is wiped smooth |
| **network, mended** | + its slow errors of colour corrected, + the roughness it lost given back where the surface is rough all over | 27.65, 80 % | 27.28, 52 % | shapes of the network, colours of the original, stone has its grain |
| **the same, limited** | + nowhere darker than the darkest original texel of the 3 x 3 around | **27.76, 77 %** | **27.34, 51 %** | no lines that were not there |

(dB and detail: 40 + 40 pictures of 128 to 256 texels made a quarter as large, enlarged, compared with themselves. dB rewards softness, so it does not decide; the eye did.)

**Verdict.** Faces, eyes, brows, hair, clothes, trim, panels, signs with readable letters: clearly better, in none of the six faces wax or a changed expression. Stone, plaster, brick: a little better.
Rough floors with very faint speckle (`floor-D`, `floor1`): no better, a little emptier than the original.

**What fails, and stays as it is:**
- *Letters too small to read* (`moni0008`) and the worn relief DURANDAL (`yuka_b018`): the network draws clean strokes that are **other letters**. That is forbidden, rightly.
- I looked for a way to notice this by calculation (made small again, the result must give the original: `doubt.py`). **It does not work**: both lie in the middle of the forty, among good ones. So a list.

**The list of writing, first version**: `.work/proto/surface/keep_first.txt`, whole pictures only: 1,902 pictures, 2,536 names, 21 % of the texels there are to enlarge. (The version in force has rectangles, below.)

| pictures | how they were looked at | kept |
|---|---|---|
| 391 whose name points to writing | **original beside result, each judged**, twice | 268 |
| 7,558 others | original only, 116 pixels a picture, once: **skimmed** | 1,238 (1,245 marked, 7 slips taken out), 37 of them garbage |
| - 462 of these over 128 texels, not marked before | again at 1:1 | + 50 |
| - 294 of these, small, drawn at random | again, large | + 10 |
| - neighbours of slips, copies that differ | large | + 10 |
| 1,477 very smooth ones | original with its contrast stretched, 116 pixels: **skimmed** | + 17 |
| 1,342 near copies of one of the above | only the 222 that differ from it by more than a shade | go with it |
| 1,319 of 16 texels or less, or of one or two colours | **not looked at**; never enlarged | by rule |
| card game; pairings guessed by the census | not judged one by one | 59 and 79 more, as a class |

- There is far more writing than names say: doors, crates, floor panels, coats, bottles, books, gravestones, old inscriptions. The network turned LOCKED into LOCXED (`monitor_no3_red`) and changed a kanji (`uzu07_kanban`).
- **The list is not complete.** Of 294 pictures drawn at random from the 5,796 small ones I had passed over, 5 do have writing and 5 more perhaps (`sample_*.png`). So some 95 are still missing, between 30 and 215 [calc, 95 %].
  The five are specks of two to twelve texels on doors and walls (`missed.png`): the result does not change them into words, it only makes strokes of them.
- For the others than the 391 I marked that there *is* writing, not that the network harms it; hence the second round:

**The list in force, with rectangles**: `.work/proto/surface/keep_original.txt`, file | artist's name | x y w h ; .. in original texels, nothing = the whole picture | why. 1,775 pictures, 2,375 lines, **11 % of the texels** instead of 21.
Inside a rectangle the original, outside the enlargement; they go over into each other within two original texels *outside* the rectangle (`rects.py` `join`, alpha multiplied in). Notes `rects.txt`, made by `keep2.py`.

| pictures | how they were judged | rectangles | whole | none needed |
|---|---|---|---|---|
| 66 marked ones: playable characters 10, A.G.W.S. 18, other people 29, weapons 9 | beside the result, large | 39 | 11 | 16 |
| 734 others of the playable characters and the A.G.W.S. | *original only*, 1.6 and 2 pixels a texel; 6 suspicious ones then beside the result | 4 new | | 2 |
| the 700 largest of the 1,396 marked outside the telling names | beside the result; 200 large, the next 300 at 2 to 3 pixels a texel, the last 200 at 2.7 but small | 474 | 111 | 115 |
| 696 left, all of 64 x 41 texels or less, 1.5 % of all texels | **not judged**: whole | | 696 | |
| 440 more: telling names, card game, garbage, guessed pairings | **no rectangles yet**: whole, 4.6 million texels | | 440 | |

- Large letters nearly always come out right and clearer (DURANDAL PARK, MADE IN HEAVEN, ELSA RESTAURANT); under about 8 texels in height they break; relief letters and screens with scan lines fail at any size.
- *How sure*: 57 verdicts "none needed" from the smaller sheets were looked at again, larger: 1 was wrong. Of 24 rectangles drawn at random 2 cut something off; of 15 among the last 200 none. All three are mended. So some 30 of the 517 may still be a little too small [calc].
- KOS-MOS's field models keep 1.0 % of their texels instead of 37 and 39, Shion 0.4 instead of 7; `shion6_h` still 7: its grey palette is so coarse that the network makes lines of its noise.
- Laid on the model without the engine (`model.py`: rest pose, one plain light, no shine): `out/rects/kosmos_front.png`, `kosmos_close.png`, `kosmos_body.png`, `kosmos1_front.png`, `kosmos1_close.png`; the textures before and after: `kosmos_before_after.png`.
  The bands on her thighs meet in hard steps in all three columns, the original's too; whether the game shows them so or my program reads those blocks wrongly I have not found out.
- The unmarked pictures of the *other* people were not searched a second time.
- **Stopped here (2026-12-25, the lead's word):** playable characters and A.G.W.S. finished. Of the largest others the last one judged is number 1053 of `rects_index.tsv` (`mc_eve30`, `hane07`, 48 x 56); go on with 1055.
  Then the 440 without rectangles. Until then all of these keep the original as a whole.

**KOS-MOS's hairline** [tried, `lab.py hairline`, `out/hairline.png`]. The line comes from **the network**: 4,506 of its new texels are more than 8 levels darker than the darkest original of the 3 x 3 around them. The colour correction makes it
5,813, the roughness step takes some back (4,687): that one is innocent. With the limit 78 are left. What remains is the soft brown contour the original has.

- Six faces before and after: `out/limit_0.png`, `limit_1.png`; hair, brows, lashes, leaves, a fence: `limit_hair.png`. Beside KOS-MOS (1.7 % of the texels change by more than 8 levels) the faces change by 0.1 to 0.2 %; brows, eyes and lashes do not
  visibly. It costs a little in hair: fine dark strands get fainter (MOMO's fringe keeps 83 % of its fine contrast, a child's hair 93 %). A slack of 3 % would keep 90 and 97 %, but leaves a part of the line (1,436 texels). I take the strict one:
  it is also the nearest to the truth in both groups.

**Decided by the lead (2026-12-25).** `animevideov3` (in the repository already: `port/assets/sr`, 1.2 MB, BSD 3-Clause) for all textures; `renderer.textures` stays `original` by default until the owner has seen it.
`realesr-general-x4v3` is not fetched; that is the owner's decision. (4,885,111 bytes, the repository is BSD 3-Clause; the terms of its training data I have not read; no checksum is published.)

**Cost** [measured, `speed.py`: the loops of `sr.cpp` in a program of my own, one thread, idle priority, processor time, Ryzen 7 9800X3D, other work on the machine; 448 textures, every 24th by size].
619,200 multiplications a pixel. AVX2: 40,000 texels a second with `sr.cpp`'s border of 6, 37,000 with the prototype's 8; SSE 19,000. A picture of 256 x 256 takes 1.4 s, 64 x 64 0.13 s.
The network alone: **the whole game 27 minutes of one core, not the 13 I had calculated**; a room 4 s (half of them), 8 s (90 %), 13 s (the largest). With the steps round it a third more: 38 minutes for everything. (30 without
the pictures of the first list; with rectangles it lies between.) On a processor without AVX2 the network takes twice as long. So it runs in the background, on the GPU later if wanted, and **the result is kept** in `%LOCALAPPDATA%\xsg\cache\textures`, a file per picture (BC7 with mipmaps): 1.35 GB for
all 12,087, in practice only what was seen. Pictures of 16 texels and less (1,116) and of one or two colours (948) are left out.
The folder is kept under `[renderer] texture_cache` (MB, 2048 by default, 256 at the least; `engine/eg_surface_trim.cpp`): after every
64 MB written, a thread at idle priority takes out the files longest unused (a file read is touched), never one this run has used and
never a file the port did not write (only its own `.egs` names). The System page shows the size and the limit ("Kept textures").

**It is not enough a metre from a wall** (S2): 41 pixels a texel become 10. More than four times would be invention, and grain laid over everything is what GFX.md forbids. For the
camera close to walls the answer is packs (S7), not a stronger filter.

## S7. Files of the player's: packs

Built (2026-12-25), differently in three points: packs are mods (`mods/<name>/textures/`, order and on/off by the mods' own settings, `MODS_TEXTURES.md`); only the key
addresses a picture, there is no name table yet; written-out pictures go to `textures_written` beside `mods/`. The rest of this section is the design.

Folder: `textures` in the folder of the saves (`game.save_dir`, else Saved Games\Xenosaga Episode I Redux). Each folder in it is a pack.

```
textures\My pack\pack.ini                          title, author, version (all optional)
textures\My pack\char\pc\shion_h_face\shion_eye2.png          by file and artist's name: for people
textures\My pack\~3f0c...9a-51d2...07.dds                     by key (texels-palette): for tools, and for what has no name
textures\My pack\~3f0c...9a.png                               the same for every palette
```

- **Both addresses are exact** (S2: 15,524 names, no two pictures under one). A named file counts for its picture *wherever it is used*, in other rooms and in the battle packs too, because the name is turned into a key.
  That needs a table name -> key: 15,524 lines, made on the player's PC from his disc in the background (the census needs 3 seconds with four threads, the disc image in the file cache) and kept in the cache. Nothing of the game goes into the repository.
- PNG (8 bits) and DDS (BC1, BC2, BC3, BC7, RGBA8, BGRA8; its own mipmaps are used, missing ones are made). Any size with the same shape; a power of two is not needed. Alpha: 255 = opaque; a picture whose original goes beyond 1.0 (40 of them) has 255 = 2.0,
  and MODS.md lists them.
- Order: `renderer.texture_packs = "A|B"`, first wins, picture by picture. What no pack has is enhanced or original.
- Live: an image is a slot in the bindless table; switching fills the slots anew in the background and swaps between two pictures. No restart, nothing stops.
- **Writing out**: `renderer.texture_dump = 1` writes each picture once when it is first loaded, under its name, into `textures\_written` (never read as a pack). Also as a command "write all", from the disc, without playing.
- **Translations of writing in pictures** are packs like any other. For the fan translation in the menus' language later: `pack.ini` `language = de`, used only with that language [plan].
- **Models, the same door**: `EgModel` has a hash as well. `models\PACK\char\pc\shion_h.*` replaces the mesh of a block by its name; it must carry the block's joints and keep the block names, since the game
  hides and shows them by name (`nmlModelSetNameVisible`). The base only has to ask `surface::Model(hash, bytes) -> bytes` once before it makes a mesh. Nothing more now.

## S8. Loading without a hitch, and memory

- Order for a new image: original at once (decoding 0.45 million texels at most), then pack or cache file, then network. The original is always there, so nothing waits and nothing is missing.
- Better versions come in on a transfer thread, at most 16 MB a picture, and are swapped in between two pictures. To avoid sharpness popping up after a cut: the scene's files are asked for **when the set arrives**, which is during
  loading and not at the first draw; what is late is blended in over 0.2 s [plan].
- [calc] The largest room, 12 large figures and 4 large enemies: 2.8 million texels. As they are, RGBA8 with mipmaps **15 MB**; four times the size in BC7 **60 MB**, in RGBA8 239 MB. A median room 3 MB, a figure 1.7 MB (BC7).
- Limit: `min(1 GB, an eighth of the card)` for better versions; over it the least recently seen ones go, and a pack's picture larger than its share is loaded from the next smaller mipmap. The originals are never dropped while their model lives.
- Needs a BC7 encoder of our own (mode 6 is enough for these) or the RGBA8 numbers above; both fit.

## S9. Materials

What is known without any list, from the material's flags [read] and their counts [disc]:

| | from | how sure |
|---|---|---|
| painted light, no light sets | flag 0x10: 41,056 room materials, none on figures | certain |
| shine | flag 8 on *lit* things (3,161 of 8,069 figure materials). In rooms it is set on 21,821 but they are unlit, and there the program choice does not look at it | certain; do not use the rooms' flag |
| mirror, environment picture | flag 0x1000 (901, 704 on figures); its picture is a second TEX0 | certain |
| glass, cones | flags 2 and 4: 9,292 room materials | blended for certain; *what* it is, no |
| additive, subtractive | flags 0x20, 0x40 (17 and 1) and the ALPHA of the layout | certain |
| eyes | the game's own `lenz`, `eye` in the block name | certain, it relies on it itself |
| cut-out | alpha of the picture (596) and the test of the draw | certain |

By the artists' words, for what flags do not say. In figures `face kao hada te kubi mimi` 1,085 materials, hair (`kami`) 965, cloth 495; in rooms glass 424, lamps 1,315, screens 936, metal 1,511, water 456, plants 2,132, floor 2,299,
wall 3,040. **One of these words is in 11,969 of 36,332 room materials: a third.** So names are a help, not a system.

- `metal` in figures agrees with the shine flag in 73 %, `metal` in rooms with the unused flag in 95 %: the artists set it knowingly. It is the best hint for roughness there is, if anyone ever wants one.
- What needs a list by hand: skin where the texture mixes skin and clothes (KOS-MOS's chest is one picture), glass among the blended, and what glows (Light has a rule and a list of its own; the same file should hold both).
- Form: one table `material_kinds.h` like `sky_kinds.h`: file, artist's name, kind. Written by us, it holds names only.
- I would **not** invent normal or roughness maps from the painted textures. Their light is painted in; a second light on it is what GFX.md warns of.

## S10. Open

1. The shooter's `.bxx` and `.npr`: seen, not decoded; `aircarrier.rbg` pairs its models and pictures in a way I did not follow (29 materials).
2. Which 2D sheets are cut how: that is in code, not in data. The key by upload and TEX0 covers it, but names for packs would have to be written down.
3. Not measured: GPU time of 16x filtering in the real scene pass, hitches; the network on a slower processor. All sampling numbers are from a simulation.
4. The sheets were judged by me alone, on stills. In motion only the filter was tried.

## S11. What would make this impossible later (please keep)

- An image window that depends on the draw.
- Texel sizes in the shader: it must work with 0..1 inside the image, and get the original size only for "exact".
- Alpha in the image on the GS's scale: 255 = 1.0 (or 2.0, one bit in the material), or BC7 and files lose half their steps.
- An image index baked into anything that outlives a picture.

## S12. Settings and functions for the menu

| key | values | default |
|---|---|---|
| renderer.texture_filter | original, smooth (mipmaps, 16x) | smooth |
| renderer.textures | original, enhanced | original until the list of S6 is done and the owner has seen it |
| renderer.texture_packs | names, first wins | empty |
| renderer.texture_dump | 0, 1 | 0 |

`surface::Packs() -> {folder, title, author, on, place, pictures, unknown files}`, `SetPack(folder, on)`, `MovePack(folder, by)`, `OpenFolder()`, `Rescan()`, `WriteAll()`, `Status() -> {images, from packs, enhanced, waiting, MB on the card, last problem}`.

## S13. Order of building [plan]

1. Keys and decoding when a set arrives, original images, "exact" sampling (with Base's first slice). 2. Mipmaps, 16x. 3. Name table, packs, writing out, MODS.md. 4. Cache, network, the list. 5. Material kinds with Light.
