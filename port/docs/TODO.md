# What is left to do

As of 2026-12-25. Take a line out when it is done.

## The new graphics engine (ENGINE.md)

- Play it: fights, minigames, films and cutscenes had only quick looks. That a click with the mouse picks a target is not confirmed.
- Cutscenes and the game's own cameras are shown one step late, about 48 ms from the pad to the picture. Third person: 6 to 7.
- Name tags and markers follow the last step, not the picture's moment.
- `textures = enhanced`: about one slice of work in a hundred took 36 to 73 ms instead of 1. Look for stutters on entering a room.
- `shadows = 0` with a high frame rate: thin lines at her feet, from the game's own shadow volumes in the pictures between two steps.
- The glow of a lamp at the picture's upper edge is weaker than in the classic renderer (cf2560).
- Snapshots that read the picture back get zeros while the engine runs alone.
- Written but never seen working: morphing, the motion target, giving a picture to the classic renderer by itself, some rare shining programs.
- The scene drawn a little wider than shown, so that occlusion does not jump at the edge.
- HDR: designed (`spec/RENDER2_PICTURE.md` P7), not begun.
- Then: one check of all rooms, scenes and fights, `engine = new` as the default, and the classic renderer taken out.

## Bugs

- Third-person camera: a hitch of up to 0.1 s at some doors (`freecam_patch.cpp`, `xsg_patch_build`).
- Third-person camera: black instead of a ceiling when it looks up as far as it goes, in cf0820, cf1751, cf3070 and perhaps cf2210.
- After a trap in the field the PS2's lettering "FIELD / SLOW, BATTLE / CRITICAL" stands over the new battle display.
- Widescreen: scenery ends at the side in some cutscenes (`spec/WIDEEV.md`). The beach and the council hall are done.
- The Theater: about 0.26 MB more memory for each scene started, cause not found.
- The menu can open late while an autosave is written: once by a second in 119 saves.
- ev2561 once did not start; the same command worked the next time.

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
