# Skies: result

The current build is `.work/out-sky12`. Of the older ones only `out-sky11` is left; others named below are deleted.

## Part 1, the odd geometry in the alley (cf0230, MC_VOK23, map 38): DONE, seen in the game

What it was:

1. **Copied pieces** (mine, `freecam_rooms.h`): the street's sky is two half rings with a gap of 22 m on the east and on the west
   side. 15 copies of one stretch of it stood in the gaps, at angles, one behind the other: the upright slabs of sky with hard
   edges down the alley. They are gone.
2. **The game's own set piece, open to the side**: the house beside the alley (`pCube35`) has a front and a roof but no wall
   towards the alley, so the pale underside of its roof hung in the sky; and the side of the tall ruin behind it (`pCube36`) is
   painted pure black, like a hole. Both have a wall now, from the plain end of the house's own front (third-person camera only).
   (Not one of the hidden pieces in `Kept`.)

How the sky is whole now (`port/runtime/sky_hull.cpp`, new): when a room with such a dome is entered, what the dome lacks is made
from its own rim: one panel over each gap, a foot below the horizon, a cap on top (it was open there too). Each goes on with the
texels of the rim it starts from. Always drawn, with every camera, no setting. Only numbers and code, no game data.

Checked: 30 places all over the walkable ground, all directions, up and down, 21:9; and the old places at 3440x1440.
Fixed camera, 7 places: 4:3 the same as before to the last pixel; 21:9 only what moves by itself differs.

Pictures: `.work/shots/sky/alley_before_after.jpg` (3440x1440, before above, after below), `alley0/` before, `alley2/` after,
`ground1/sheet.jpg` the survey, `fix_43.jpg`, `fix_21.jpg` the fixed camera.

### The two walls, finished (build `.work/out-sky2`)

1. The black slit along the upper edge, and 3. the white hole at its end: the ruin's wall is in two rows, and these ended at 5.95 m
   and began at 6.00 m. They overlap by 55 cm now.
2. The upright slit by the fire: the ruin's black side slants, its lower half stood before my wall. The wall is before all of it
   now; and the slot of 18 cm between the two houses, through which one saw the sky when looking exactly along the wall, is filled.
4. The dark remains were the awning over the house's door (not a window): the piece I copied reached under it. It ends before it now.
5. The black line at the ruin's back edge: my wall was 26 cm too short; and the ruin's own floors stick out 2.4 m behind it. The
   wall is as deep as the house beside it now and covers them.
6. The dots in the flames are the fire's own sparks: the build from before has them as well, in other pictures of the same fire
   (`fire0/03.png`, `fire0/08.png`; `fire_cmp.jpg`, top right and bottom middle). They are yellow, and none are there in some moments.

Planes that meet go through each other or overlap; one stands a few millimetres before the other where an edge would show.

Looked at: 64 views at 3440x1440, enlarged and brightened (`.work/shots/sky/walls5/crops*.jpg`), chosen by casting rays from the
camera (not from her) at 760 places all over the walkable ground; for each of 8 spots on the walls the nearest place, the furthest, the
flattest angle, the steepest, and four far apart from these:

| spot | seen from | x | z | distance | angle to the wall |
|---|---|---|---|---|---|
| house, front edge of the side | 448 places | -8..9 | -21..13 | 4..25 m | 0..89 |
| house, under the roof | 286 | -8..9 | -21..-2 | 8..26 m | 0..82 |
| house, back of the side | 287 | -8..9 | -20..-2 | 10..29 m | 0..56 |
| ruin, corner below | 444 | -9..9 | -19..15 | 5..34 m | 0..90 |
| where house and ruin meet | 491 | -9..8 | -21..13 | 8..34 m | 0..87 |
| ruin, top | 482 | -11..9 | -21..9 | 12..34 m | 0..85 |
| ruin, back edge | 290 | -11..7 | -21..8 | 13..37 m | 0..72 |
| ruin, back edge above the roof | 40 | -8..4 | -17..9 | 17..37 m | 0..46 |

That is the street, the pit (-1.5 m), the gallery (4 m) and the roof (9 m). Besides that, rays a quarter of a pixel apart across all eight
joints: of 170 places tried for each, 17 to 151 see it, and no slit is open from any (what the tool reports at the house's front edge
from 6 places is the real sky beside the house, 10 pixels and wider). The ruin's flat roof is black from above, as the game painted it: left.

Files of part 1: see the list at the end.

## Part 1, the other outdoor maps: DONE, seen in the game (build `.work/out-sky11`)

| place | what was wrong | now |
|---|---|---|
| cf2560, the square | above 38 m the dome's own texture coordinates run past the picture; it ends 9 m up | the picture's upper edge goes on to the zenith; a foot below |
| cf2460, the park | the painted woods stopped in mid-air 10 m up, against black, and ended beside the long house | they fade into the dark 6 m higher, and go on behind the house |
| cf2490, cf2500, cf2510, the woods | the painted woods stopped 15 m up against black; in cf2510 a gap in the corner | they fade into the mist |
| cf2410, cf2420, cf2430 | nothing | |

The woods are pieces of the third-person camera only (flag 16 in `freecam_rooms.h`), the sky of cf2560 is repaired with every camera.
Looked for gaps with rays from 24 to 40 places all over the ground, all around, 5 to 50 degrees up (`.work/tools/skygaps.py`): in sky12 none gets
through from 40 places (cf2460 at 6 and 8 degrees, above that is its night sky; cf2510 at 30, 50 and 57), pictures `l_woods/bright.jpg` (brightened).

Also with either setting: the filter between two texels of a sky has no steps any more, dithered; the cap over the street has no rays.
Only the HD renderer does that; with the PS2-accurate one the skies have the new geometry, but steps and rays as before.

**The fixed camera in 4:3 with `original`** against the build before all this: 10 places in the field (build sky7; since then only
`enhanced` and the woods have changed): 7 are the same to the last pixel, in cf2130 0.01 % of the pixels differ by up to 3 of 255; in the 2 pictures of
the street the drones stand elsewhere, nothing else that I can see (`fixed_before_after.jpg`). 6 cutscene pictures with a
sky: the sky differs by at most 10 of 255 (filter and dither), I cannot see it (`fixed_events.jpg`). Two more in that file differ
otherwise: ev1190 is another moment of the scene, and ev2561's black beach was mended by somebody else in the meantime.

## Part 2, `renderer.sky` = original | enhanced: DONE (live, default enhanced; Settings > Graphics > Sky; `menu/all.jpg`)

Stock of all skies: `sky/stock.txt`, `.work/shots/sky/textures0.jpg`, `textures1.jpg` (65 textures), `rooms0.jpg`, `rooms1.jpg`.

Side by side, original | enhanced, 3440x1440: `final_1.jpg`, `final_2.jpg` (18 pictures; whole ones in `h_final/`, `j_final/`), at 1:1 `h_final/close.jpg`,
the sunset `j_final/look.jpg`, a fight `fight/17_oe.jpg`, 13 cutscenes `b_evs/*_sheet.jpg`.

My judgement of them:

- **Clearly better**: the street (cf0230; calm overcast with real clouds where there were four blurred bands); the church (cf2410); the square at sunset (cf2560,
  more cloud and no flat top); all stars: cabins (cf0050, cf0080, cf0090), bridge (cf0110, ev1150 with its reflections), Elsa (cf0510, cf0530), Durandal
  (cf1710), ev2010: points instead of blurred squares, in the same places and colours.
- **Hardly to be told apart**: the city at night (cf2420, cf2430: nearly black), the skyline (ev3140), the towers (ev2120: edges without stairs, a little softer).
- **Left as in the original** (kind KEPT, since sky12): the mountain in fog (ev1190, ev2450). At 1:1 the enlarged one was worse: its single texels became
  dark drops with hard edges where the original has soft streaks (`k_mountain/close.jpg`, `close2.jpg`; now `l_mountain/close.jpg`).
- cf2020 and ev2310: seen in both settings (`late/all.jpg`, `late/ev2310.jpg`), not at 1:1.
- No sky to be seen where I looked: cf1770, cf2010, cf2130, cf2710.

One difference to know: the domes stand still around the camera now (far away is far away). So the clouds of cf2560 and cf2410 stand a little elsewhere
than in the original when one is not in the middle of the place.

Checked: 21:9, 16:9, 4:3 and with the CRT filter (`d_sizes.jpg`), a whole fight in the street, switching live in the menu and while playing.
In-between pictures with the camera turned by the mouse at 90 degrees a second, and the costs: `port/docs/NATIVE_RENDERER.md` section 12.

## Kukai's streets, third person: a sky of our own (2026-12-25)

cf2030, cf2070, cf2160, cf2210 have no sky in the data, and only the third-person camera looks above their roofs. There it gets a
ball of night with stars (`port/runtime/sky_night.cpp`, kind NIGHT in `sky_kinds.h`, `SkyNight` in `port/gpu/sky.glsl`): space as cf2020
shows it, made in the picture, nothing taken from the disc. Seen in cf2030, cf2160 and cf2210 looking up eight ways round
(`.work/tools/feel/night.py`, `.work/shots/feel/night_d/`, before and after: `.work/shots/feel/feel5_kukai_sky_before_after.png`), and
with `engine = ps2` (dark, no stars, `night_e/`). cf2070 not looked at (the set of cf2210).

## Not done, or not seen

- ev2310 and cf2020 are not broken, it was my test. ev2310's scene file begins with `save 3`, a story break: the save screen comes before the scene and
  waits, my test only waited too. Esc, and it starts. cf2020 begins with a talk with Allen; my test did not press anything. After it she walks. ev3060 (stars over the towers) and ev3320: looked at small only.
- Not seen: the beach of ev3210's second half (too dark), and the skies I left out because the story does not use them (MC_EVE36, MC_KAS09, ...).
- The costs were measured while other games ran: two averages of the same setting differ by up to 0.4 ms, more than the settings do. So 0.0 to 0.1 ms
  is what I take from it, not a clean measurement. The last run (cf0110, cf2410 once more) I stopped when `out-play6` was started.
- `display.frame_rate = display` in a real window: not tried, only the in-between pictures themselves.
- The graphics presets do not touch the setting (Standard and High leave it as it is).

## Files

New: `port/runtime/sky_hull.cpp`, `port/runtime/sky_kinds.h`, `port/runtime/freecam_build.h`, `port/gpu/native_sky.cpp`, `port/gpu/native_sky.h`,
`port/gpu/sky.glsl`.

Changed: `port/runtime/freecam_patch.cpp`, `freecam_walls.cpp` (one include line, one loop), `freecam_model.h`, `freecam_rooms.h` (maps 38, 1211, 1214, 1215, 1216),
`gpu_ipc.h`, `gs_bridge.cpp`, `xsg_settings_table.h`; `src/main/map_1.c`, `src/main/nml_packet_add.c` (inside `#ifdef PORT_HOST`); `port/gpu/native.cpp`,
`native.vert`, `native.frag`, `CMakeLists.txt`, `pcui/page_system.cpp`; `port/docs/MENU.md`, `CAMERA.md`, `NATIVE_RENDERER.md` (section 12).
