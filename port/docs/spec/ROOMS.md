# The ten rooms no round had seen with the third-person camera

Build `.work/out-sky13`. Pictures in `.work/shots/rooms/`. Each room: 36 places all over the ground, all directions, tilted down, level and up, at 3440x1440;
besides that rays from 14 to 24 places in 12 directions and 3 tilts through the room's shape (`roomrays.py MAP --open`).

| scene | map | how one gets in | what was there | now |
|---|---|---|---|---|
| cf0010 | 16 MC_VOK01 | an event, clicked through | whole | - |
| cf0210 | 36 MC_VOK21 | an event | whole (the white test hall) | - |
| cf0680 | 117 MC_ELS04B | walks at once | whole | - |
| cf0740 | 123 MC_ELS13B | an event | whole; the lift's back is painted black by the game | - |
| cf1510 | 1710 MC_GNU11 | walks at once | whole; tunnel and lift are painted nearly black by the game | - |
| cf1891 | MC_EVE02 | never gives the controls | she calls a lift and rides down, after 1800 vblanks cf0541; the stick, held all the time, does not move her (for the last 60 vblanks the flags say she may walk; she does not then either) | needs no camera |
| cf2020 | 1301 MC_KUK02 | the talk with Allen | whole: the "hole" over the counter is a window, see below | - |
| cf2110 | 1310 MC_KUK11 | a long event (4700 vblanks) | no south side, no ceiling: 38 % of the views had more than 15 % black in them | closed |
| cf2230 | 1321 MC_KUK09B | walks at once, in the game's test mode without fights | whole; two open doors lead into the dark, that is painted | - |
| cf3150 | 1420 MC_GNK21 | by entrance 0 (by the story's own it goes on to ev3550) | from the dark place behind the door one saw the bright room past the door's frame; that place had no ceiling | closed |

**The cafe (cf2020).** Straight up there is something everywhere over the counter. The blue is block 84, `polySurface561F`: a pane that slopes from the low
ceiling to the high one, with the game's picture of a blue sky with clouds on it (32 x 32 texels of `window`, the same as on the sky outside, `utyuu1`).
A skylight, then, and left alone. My first report called it a possible hole; that was wrong. It is easy to cover if it is not wanted.

**cf2110.** The hidden blocks of the room are only monitors, so pieces: a clean stretch of the west wall (two storeys and the ledge) along the south, its lower part once
more down to the pit, the pit's floor on to it, and the ceiling of the hall behind it, ten metres lower. `cf2110_a.jpg`, `cf2110_b.jpg` (before | after).
**cf3150.** Its own side wall left and right of the door and above it, its floor, darker, as the ceiling. `cf3150_a.jpg` (brightened).

`renderer.sky`: of the ten only cf2020 has a sky at all (sky_kinds.h against the rooms' blocks). cf2020 and cf3150 looked at in both settings, the others in one.

**Fixed camera, 4:3**: 7 places in the two repaired rooms, sky12 against sky13: 5 the same to the last pixel; in 2 only the professor and she
herself differ, who move (`fixed_ten.jpg`).

## finalcheck.py

- `arrive.py` (new): clicks through talks and events, closes save screens and shops, tries the other entrances.
- It takes all scenes of a map, not only the first three, goes on after a door or a talk, and starts anew after a fight.
- At the end it names every map it has not seen or has seen in less than half of the views, and why (also `notseen.txt`, exit code 1). `--missing`: only that,
  for all slices of a round. Over the old round `last` it names exactly the ten.
- A picture file that is locked for a moment no longer counts as a crash; what failed that way is tried again on the next start.
- Whole round with sky13: `.work/shots/final/all13`, 186 of 187 maps; the one that is missing is cf1891. No view is emptier than in `last`.

It cannot tell a hole with a sky or another room behind it from a window.

## Found on the way, not repaired (freecam.c is not mine)

**The camera jumps up and down while she stands still**, close to a wall. `room` in `xsg_freecam` (how far the camera may rise over her head) is felt with a ball that
already touches the wall; from one frame to the next that hits the wall or not, and `lift` follows at once. In play (camera left alone, she stands still):
cf0180 at 6.747, 0, 0.376: 0.21 or 0.54 m, 4 jumps in 5 seconds; cf2110 at 14.735, -0.5, 6.341: 0.14 or 0.75 m, once. With the direction held also cf0200 and cf0830.
It is not new: `last` has it (cf0180 42 %, cf0630 21 %, cf0830 20 %, cf0550 10 %), and what finalcheck calls flicker is, in the four
places I measured, this and not two surfaces in one plane (in cf2230 it was the fire and the enemies, which move). A way out: let `lift` glide as `cam.far_` does, or feel from a little further off the wall.
Measure with `.work/tools/camjump.py BUILD SCENE:x,y,z,yaw,pitch`.

**Views without anything in them** (100 %): cf0660, cf1060, cf1830, cf2090, cf2150, cf2450, cf3020, cf3100, cf3110, the same ones as in `last`. The test holds a direction the
camera avoids in play; I have not looked into them.

## Files

Port: `port/runtime/freecam_rooms.h` (maps 1310 and 1420, 11 lines and their comments).
Tools: `finalcheck.py`; new `arrive.py`, `roomenter.py`, `roomlook.py`, `roomrays.py`, `roompair.py`, `flickview.py`, `camjump.py`, `room1891.py`.
New room shapes: `.work/patch/rooms.txt.{16,36,117,123,1301,1310,1321,1420,1710}`.
