# Texture packs

A mod can replace the textures of the models: figures, rooms, enemies. Where mods live and how one is switched on is in `MODS.md`; this page is about the
folder `textures/` in a mod. Packs need the new graphics engine (`[renderer] engine = new`). Effects, the 2D of menus and the films are not covered.

## Getting the game's textures to paint on

1. Turn on **System > Write out textures** (`[renderer] texture_dump = 1`).
2. Play through the places whose textures you want. Each texture is written once, the first time it is drawn.
3. They are in the folder `textures_written` beside `mods/`:
   - Windows: `%APPDATA%\xsg\textures_written`
   - Linux: `~/.local/share/xsg/textures_written` (or under `$XDG_DATA_HOME`)

Each file is a PNG named `<key>-<name>.png`, for example `3f0c19a2b4d5e6f7-shion_face.png`. `index.txt` lists every key with the names it was seen under.

- **The key** (16 hex digits) is what finds the texture: it is made from the texture's pixels, so it is the same in every room, fight and file of the disc
  that uses this picture.
- **The name** after it only tells you where the texture was seen. One picture can be used by several models, so it can have several names in `index.txt`.

Turn the setting off again when you have what you need.

## Making a pack

Put your files in `mods/<your mod>/textures/`, in any subfolders you like:

```
mods/Sharper Shion/mod.ini
mods/Sharper Shion/textures/shion/3f0c19a2b4d5e6f7-face.png
mods/Sharper Shion/textures/shion/8a01d2c3b4a59687.dds
```

The file name must **begin with the key**. After the key comes the end of the name, or `.`, `-`, `_` or a space, and then anything you like. A file whose name
does not begin with a key is skipped, and the log says so (`.txt` and `.ini` files are left alone).

- **Any size, the same shape.** A texture of 64 x 32 can be replaced by 256 x 128 or 1024 x 512, but not by 256 x 256. A file of the wrong shape is not used,
  and the log says why. Sizes need not be powers of two.
- **PNG**: 8 bits, with or without alpha. Mipmaps are made for it.
- **DDS**: BC1 (DXT1), BC2 (DXT3), BC3 (DXT5), BC7, RGBA8 and BGRA8, also with a DX10 header. Include the mipmaps in a BC file: what it has is used as it is.
  An RGBA8 or BGRA8 file without all mipmaps gets them made. A graphics card without BC (rare) needs PNG.
- **Alpha**: 255 means as opaque as the game draws it. A few textures go above that in the game; they are written as `<key>-<name>-a2.png` and marked
  `a2` in `index.txt`. In those, 255 means twice that, as in the written file; keep it that way when you paint.
- **Two mods with the same key**: the one earlier in the order of mods wins.

## Normals, metal and roughness

Beside a texture's picture, two more files may lie, named like it but ending in `.normal` or `.metalrough` before the extension:

```
mods/Sharper Shion/textures/shion/3f0c19a2b4d5e6f7-coat.normal.png        its normals
mods/Sharper Shion/textures/shion/3f0c19a2b4d5e6f7-coat.metalrough.png    its metal and roughness
```

They need not have a picture beside them: they work on the game's own texture too. Same shape as the texture, any size, PNG or DDS, as above.

- **Normals** as glTF has them (OpenGL's way, which Blender bakes): red along the picture to the right, green up it, blue out of the surface;
  128, 128, 255 is flat. The part is lit again for each pixel by the game's own lights, so folds and seams catch them; a flat map draws it as the game does.
  On the side targets the tilted normal is what occlusion, reflections, rim light and surface detail see (surface detail adds its relief from the
  colour on top: turn it down for a part with a map of its own).
- **Metal and roughness** as glTF has them: green the roughness (0 a mirror, 255 matte), blue the metal (0 none, 255 all), alpha is not read, red only
  where a `.surface.txt` says that it is occlusion (below).
  Where it has one, a part takes highlights from the game's lights and a reflection of the room's light around it (its ambient and half of each light),
  metal tinted by its colour, and it is lit less by its colour as it is more metal.
- Only figures and objects the game lights by its lights take them in their colour; parts whose light is painted in (rooms) take the normals on the
  side targets alone.
- **Kind of surface**: a text file ending in `.surface.txt` (`3f0c19a2b4d5e6f7-coat.surface.txt`) says what the texture is of, a word and its values
  a line; what it does not know it passes over:

  ```
  kind hair                    hair, skin, cloth, eye or plain
  occlusion 1                  1: red of .metalrough is occlusion (255 open, 0 hidden)
  roughness 0.5                the roughness where there is no .metalrough
  sheen 0.4 0.4 0.5 0.3        cloth: the sheen's red, green and blue, and its roughness, 0 to 1
  ```

  What the colors of `.metalrough` mean for each kind is in MODS.md ("Models": hair, skin, cloth and eyes).
- The `.glb` of a mod's model brings its maps and its kinds by itself (MODS.md, "Models").

## While the game runs

Save a file again and the game shows the new one within about a second, without a restart. A new file, a file removed, or a mod switched on or off is
seen as soon as the mods are looked through again (see `MODS.md`). If a file cannot be read, the game's own texture is shown and the log says why.

Textures from packs come before `[renderer] textures = enhanced`: a texture a pack has is never enlarged by the network.

## Large packs

A pack cannot fill the graphics card. Textures from packs share one budget with the enlarged ones: an eighth of the card's memory, at most 1 GB. One texture may
take a 64th of that (16 MB with a card of 8 GB or more); a larger file is shown from the largest of its mipmaps that fits. Textures not drawn for a few seconds are let go when
the budget is full, and read again when they come into sight. If what is on screen alone is too much, the largest are shown a size smaller for as long as the
game keeps them loaded. Very large files cost loading time and memory while they are read, so 4 times the original size is a good upper end.
A PNG larger than 8192 x 8192 texels, or with a side above 16384, is not read (the game's own texture is shown); of a file only the first 512 MB are read.
