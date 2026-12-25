# What is left to do

As of 2026-12-25. Take a line out when it is done.

## The new graphics engine (ENGINE.md)

- Play it: a dozen fights, minigames, films and cutscenes were each looked at once beside the classic renderer, and were alike. The A.G.W.S. minigame was seen only to its title.
- Cutscenes and the game's own cameras are shown one step late, about 48 ms from the pad to the picture. Third person: 6 to 7.
- Name tags and markers follow the last step, not the picture's moment.
- `textures = enhanced`: about one slice of work in a hundred took 36 to 73 ms instead of 1. Look for stutters on entering a room.
- `shadows = 0` with a high frame rate: thin lines at her feet, from the game's own shadow volumes in the pictures between two steps.
- The glow of a lamp at the picture's upper edge is weaker than in the classic renderer (cf2560). Not seen again on 2026-12-25, at 1920 x 1080 and 3440 x 1440
  with the room's first view: perhaps it needs another view or frame rate.
- Written but never seen working: the motion target; the programs for point lights (sets 4 and 5, switched on by event scripts with `Chr.setPointLight*` and
  `Light.setGlobalPointLight*`; no scene that does so was found); the FBA bit of parts (Ziggy's, so that drop shadows leave him out).
- FBA of a part whose blend reads its own alpha: the alpha written stays the pixel's own (`Add` in `eg_scene.cpp`).
- HDR has never been seen on an HDR screen, only read back and tone-mapped (`debug.hdr_test`). To judge there: paper white against the desktop, whether lamps and spells glare, dark rooms against SDR, and that the Display rows come up when Windows or KDE switch HDR on. Not built or run on Windows; Wayland on NVIDIA not tried.
- HDR highlights: the game's own 2D over a lamp can be lifted with it; fog or a bright wall could be taken for a light. `resolution = exact` has none.
- The margin covers the targets beside the colour, not the colour: what bleeds in from past the edge (a glow, the lamp at the upper edge above) still stops there.
- Then: one check of all rooms, scenes and fights, `engine = new` as the default, and the classic renderer taken out. With it goes the way out for a picture
  with much missing (`WantsClassic`, `debug.engine_large` tries it): that has to become rare enough first, or get another one.

## Bugs

- Third-person camera: a hitch of up to 0.1 s at some doors (`freecam_patch.cpp`, `xsg_patch_build`).
- Third-person camera: black instead of a ceiling when it looks up as far as it goes, in cf0820, cf1751, cf3070 and perhaps cf2210.
- After a trap in the field the PS2's lettering "FIELD / SLOW, BATTLE / CRITICAL" stands over the new battle display.
- Widescreen: scenery ends at the side in some cutscenes (`spec/WIDEEV.md`). The beach and the council hall are done.
- The Theater: about 0.26 MB more memory for each scene started, cause not found.
- The menu can open late while an autosave is written: once by a second in 119 saves.
- ev2561 once did not start; the same command worked the next time.
- Third-person camera: cf3070 and the hall of cf1751 have no ceiling in the game's data. It no longer tilts up into the black, but above
  their low walls some stays (up to 14 % of the picture in cf3070). A roof piece in `freecam_rooms.h` would close it.
- Third-person camera check (`.work/tools/camera/finalcheck.py`, 2026-12-25, `engine = new`): the same as the last one on Windows. Not seen:
  cf1891 (goes on to cf0541 by itself). Ten views see nothing at all; all are at places on the ground beyond the room's model (past a door), and
  one in cf3020 at 10 m in the dark. Whether a player can stand there was not checked.

## Never tested

- The last fight won, the credits, the save made after them.
- Most of the game from about hour 6 on (`spec/PLAY8.md`).
- 44 late cutscenes in widescreen: ev3000, and from ev3210 on.
- The setup screen of the first start; a real window with G-Sync; the Linux build of what is new since 2026-12-24.
- The defeat screen with the mouse, "Load game" and "Quit to title" on it.
- The Progress page with the mouse and a gamepad, in a new game, and in a save at the very end.
- Climbing down a ladder with the third-person camera.

## Features

- Mods: textures from files (`spec/RENDER2_SURFACE.md` S7), later models; translations.
- RetroAchievements: designed (`spec/achievements.md`), not begun, not decided.
- Difficulty, cheats, automatic battle; a minimap.
- Ideas: music player, enemy book, photo mode, New Game+, randomizer, subtitle size, a preset for the Steam Deck.
