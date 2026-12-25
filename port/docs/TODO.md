# What is left to do

As of 2026-12-25. Take a line out when it is done.

## The new graphics engine (ENGINE.md)

- Play it: a dozen fights, minigames, films and cutscenes were each looked at once beside the classic renderer, and were alike. The A.G.W.S. minigame was seen only to its title.
- Cutscenes and the game's own cameras are shown one step late, about 48 ms from the pad to the picture. Third person: 6 to 7.
- Name tags and markers follow the last step, not the picture's moment.
- Texture packs (`MODS_TEXTURES.md`): no addressing by the artists' file names (`spec/RENDER2_SURFACE.md` S7), only by key; effects and 2D are not covered;
  never run on Windows. Enlarged textures in sight are never made smaller, so with packs and `textures = enhanced` both, the limit can be passed by those.
- `shadows = 0` with a high frame rate: thin lines at her feet, from the game's own shadow volumes in the pictures between two steps.
- The glow of a lamp at the picture's upper edge is weaker than in the classic renderer (cf2560). Not seen again on 2026-12-25, at 1920 x 1080 and 3440 x 1440
  with the room's first view: perhaps it needs another view or frame rate.
- The credits film (ev3581): a bright line the whole height of the picture at the film's right edge (x 1118 of 1280, grey 206 where the
  film is black), a fainter one at its left; the classic renderer has neither (`spec/PLAY8.md` 0b).
- The motion target works (seen 2026-12-25 with `debug.engine_sides` and `engine_shot`: `shown-motion_*.raw`), but nothing reads it yet.
- Written but never seen working: the programs for point lights (sets 4 and 5, switched on by event scripts with `Chr.setPointLight*` and
  `Light.setGlobalPointLight*`; no scene that does so was found); the FBA bit of parts (Ziggy's, so that drop shadows leave him out).
- FBA of a part whose blend reads its own alpha: the alpha written stays the pixel's own (`Add` in `eg_scene.cpp`).
- HDR has never been seen on an HDR screen, only read back and tone-mapped (`debug.hdr_test`). To judge there: paper white against the desktop, whether lamps and spells glare, dark rooms against SDR, and that the Display rows come up when Windows or KDE switch HDR on. Not built or run on Windows; Wayland on NVIDIA not tried.
- HDR highlights: the game's own 2D over a lamp can be lifted with it; fog or a bright wall could be taken for a light. `resolution = exact` has none.
- The margin covers the targets beside the colour, not the colour: what bleeds in from past the edge (a glow, the lamp at the upper edge above) still stops there.
- Then: one check of all rooms, scenes and fights, `engine = new` as the default, and the classic renderer taken out. With it goes the way out for a picture
  with much missing (`WantsClassic`, `debug.engine_large` tries it): that has to become rare enough first, or get another one.

## Bugs
- Third-person camera: in cf0550 at (-6.42, 0, 17.0), yaw -2.10, it stayed at her head (0.43 m) for over 4 s.
- Third-person camera: black sky above Kukai's streets and out of its doors (cf2030, cf2160, cf2210): perhaps meant.
- Widescreen: scenery ends at the side in some cutscenes (`spec/WIDEEV.md`). The beach and the council hall are done.
- Third-person camera: the hall of cf1751 has no ceiling in the game's data. It no longer tilts up into the black, but above its walls
  some stays (up to 10 % of the picture). A piece in `freecam_rooms.h` as in cf3070 would close it.
- Third-person camera check (`.work/tools/camera/finalcheck.py`, 2026-12-25, `engine = new`): the same as the last one on Windows. Not seen:
  cf1891 (goes on to cf0541 by itself). Ten views see nothing at all; all are at places on the ground beyond the room's model (past a door), and
  one in cf3020 at 10 m in the dark. Whether a player can stand there was not checked.
  Its flicker figures mean nothing with `engine = new` and `fps_limit = uncapped`: a shot takes 84 vblanks there, so its three pictures are
  some 1.5 s apart (at 60 they are 4 vblanks apart and nothing flickers).

## Never tested

- Hours 6 to 40 had nine short sessions (`spec/PLAY8.md` 0b), not a play from end to end.
- 44 late cutscenes in widescreen: ev3000, and from ev3210 on.
- The setup screen of the first start; a real window with G-Sync; the Linux build of what is new since 2026-12-24.
- The defeat screen with a real pointer in a window (tested by the renderer's MOVE / CLICK hook only).
- The Progress page with the mouse and a gamepad, in a new game, and in a save at the very end.
- The Log (`spec/log.md`): the goals from the Elsa on, seen only in a few saves; its words checked against the scenes in play.
- Climbing down a ladder with the third-person camera.

## Features

- RetroAchievements (`ACHIEVEMENTS.md`, built, off by default, tested against a stand-in only): the owner's first login and its work list
  (`achievements_addresses.txt`); pointers in what the set reads; the comparison with PCSX2; the Windows build (not compiled yet); the client's
  name and its registration with RAdmin.
- Mods (MODS.md): the names of items, techs, enemies and the menus' words for translators (they are in the program's
  data, not in a file); tables/ (items, enemies, shops as CSV); new models (a glTF to `.lex` converter). The
  U.M.N.'s mails and lists with a translation have not been seen on screen yet.
- Difficulty, cheats, automatic battle; a minimap.
- The Log: errands, optional bosses and the minigames' prizes by name as side goals (their flags are not known yet).
- Ideas: music player, enemy book, photo mode, New Game+, randomizer, subtitle size, a preset for the Steam Deck.
