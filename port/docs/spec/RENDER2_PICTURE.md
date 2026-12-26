# From the scene to the screen (section of RENDER2.md, by "Picture")

State: version 1, the choice is made (2026-12-24), against part A version 9.  Every statement says what it stands on:
**[measured]** by me, how is said beside it; **[driver]** asked of the owner's card (RTX 5090, 621.47, `vulkaninfo`); **[code]** read in today's source;
**[model]** out of a simulation; **[plan]** reasoned, not tried.  Numbers that are not there yet are called *open*, not guessed.
The prototype is .work/proto/picture (nothing in port/ or src/): `make_dump.py` a private xsg-gpu that writes colour, depth, motion and ids of each picture, `compare.py`
the methods side by side, `pacing.py` the clocks.

## P1. Today: the numbers to beat

- At 3440x1440 `native_scale = auto` is 4 [code: ceil(1440 / 448 - 0.15)].  The scene is 3672 x 1792: **1.07 samples a pixel across, 1.24 down**.  There is no anti-aliasing.
- One bilinear blit takes that to the window [code: `BlitPicture`].  At a step of 1.24 it reads two lines of the source for each of the screen's, wherever it lands, and
  weighs some lines less than others: a pattern that stands still on the screen while the scene moves under it.
- The step between the two is no whole number and not the same in both directions, because a PS2 pixel is not square.  With a free size (A4) this goes away.
- Motion vectors and pictures between the game's exclude each other today [code: `KeepWanted`], and the shaders for in-between pictures write none.  So no method that
  needs a history could have been put on today's renderer for the way the owner plays.  In the new engine there is one kind of picture (A7): this is the largest gain here.
- Crawl 3.73, the worst sparkles 44 (P4; cf0230, slow turn).  The scene pass takes 0.45 ms in the street (NATIVE_RENDERER.md section 12); the cost of the blit was not measured.

## P2. How it is judged

Reference: the same moment with about 36 samples a pixel (scale 8, four places of the samples, averaged).  E = picture less reference.
**Crawl** = how much E changes from one picture to the next when it is followed along the motion, on edges.  A picture that is merely softer has error but little crawl;
one that sparkles has crawl.  Beside it the sharpness against the reference, so that nothing can win by blurring.  Ghosts are judged apart: behind a figure that runs, and in effects.
Slow turn: 0.4 pixels a picture, which at 175 pictures a second is an unhurried turn.  Normal: 2.3 pixels.

## P3. Resolution

The scene is drawn at `W x H = window x r`, any r.  r = 1 means one sample a pixel, exactly in its middle but for the jitter; the picture is then never scaled at all.
`renderer.resolution`: `auto | 50 | 67 | 75 | 100 | 141 | 200` (percent of the window's side).  auto: the largest of these whose measured time fits the budget, changed only at a cut or
after two seconds over or under it, never up and down between two pictures.  The history has the window's size whatever r is, so a change of r does not end it. [plan]

W and H are whole: `round(window x r)`, each axis for itself, and the filter goes by `W / window` as it then is, not by r.

**The margin** (A4) does not touch any of this.  `Resolve` reads at most this far beyond the shown rectangle, half a pixel of jitter and the 3 x 3 round a sample included (computed from the filters
of the prototype): 4 pixels up to r = 1.41, 5 at r = 2, 6 at r = 3.  So the 8 of A4 are enough.  Two rules at the rim:
- A sample beyond the shown rectangle counts only where something was drawn (depth above 0); else the last one inside is repeated.  In cutscenes the margin is often empty, and
  its clear colour would get into the outermost line or two of the picture as a dark rim.
- Views beside each other in one picture (the game's sub views, margin 0) are filtered each for itself, with their own rectangle and no reading across, or one bleeds into the other.

*As built (2026-12-25):* only the targets beside the colour (`eg_side.*`) get a margin, (h + 8) / 16 pixels on each side, and only while occlusion is on. The colour is drawn as shown; occlusion takes the colour in the margin from `base`. Every reader of the side targets (light, shadows, the mouse, HDR) adds the margin to its coordinates.

## P4. Anti-aliasing

**The choice: more samples and a wide filter, without a history.**
1. r = 2 with a Mitchell filter as wide as the step, where time and memory allow; else r = 1.41.  This is the default (`renderer.resolution = auto`).
2. Below that (r = 1 and less) morphological smoothing before the filter: `renderer.antialiasing`.
3. Nothing over time for now.  Jitter, `motion`, `prev`, first-seen and CORRECTING stay in the interfaces, so it can be added; `motion` need not be attached until somebody reads it.

*As built (2026-12-25):* `renderer.antialiasing` 2 is a third way, Fine (`eg_fine.comp`, in the manner of SMAA 1x: edges, their ends and shapes, blending by area).  Over time was looked at again and left out: `motion` has the parts in pictures between steps only, nothing for a step's own picture or the prims, and there is no jitter (ENGINE.md "Textures").

**[measured]** cf0230, slow turn, 12 pictures at 3440x1440, one room only.  self: the change from one picture to the next without a reference, whose own is 2.54:

| | samples a pixel | crawl | worst sparkles | error | self | sharpness |
|---|---|---|---|---|---|---|
| today (scale 4, bilinear) | 1.3 | 3.73 | 44 | 9.1 | 4.43 | 1.13 |
| the same samples, Mitchell | 1.3 | 3.52 | 41 | 7.8 | 4.33 | 1.06 |
| the same, morphological + Mitchell | 1.3 | 2.54 | 23 | 6.1 | 3.45 | 0.97 |
| the same, over time | 1.3 | 2.22 | 17 | 7.2 | 1.96 | 0.85 |
| scale 6, Mitchell | 3.0 | 1.96 | 23 | 4.4 | 3.28 | 1.02 |
| scale 8, today's blit | 5.3 | 1.84 | 19 | 5.1 | 2.92 | 1.01 |
| scale 8, Mitchell | 5.3 | **1.11** | **13** | **3.4** | 2.82 | 1.01 |

Why: scale 8 is calmest against the reference and as sharp; without a history it cannot ghost.  Over time is only a little calmer than morphological from as many samples, and visibly soft: the
mesh of the fence is gone (.work/proto/picture/r/choice_cf0230.png: today, morphological, over time, scale 8, reference).  For that it would bring the risk of ghosts and need every gap in the
motion closed.  Morphological does not bring back what no sample hit: thin rails stay dashed.

What speaks against it: **memory.**  32 bytes a pixel (A4) are 160 MB at r = 1, about 320 at 1.41 and **630 at r = 2**, a fifth more with the margin.  So `auto` goes by free memory as well as
by time.  And Light must not trace per sample: its 0.7 ms are for r = 1 and have to stay that at any r, or r = 2 alone breaks the 3 ms.

**Unproven**, to be seen in the engine:
- r = 2 and r = 1.41 themselves: r = 2 is 4 samples, between scale 6 and 8; r = 1.41 is 2, between scale 4 and 6.
- The lead of Mitchell over other filters is flattered, because the reference is made with it (Catmull-Rom at scale 8: 1.48).
- The cost on the card, of r = 2 and of the filter.  Leaves (cf2410) and the white bridge (cf0110), a normal turn, and the look in motion: nobody has watched it move.
- Ghosts were not tested, and the method over time was not tuned far: it was not chosen, it is not disproved.

**In the engine (2026-12-25)** [measured], cf0230, slow turn, 8 pictures; the reference is the new engine's own picture with 4 x 4 samples (`egcrawl.py`):

| | crawl | worst sparkles | error | sharpness |
|---|---|---|---|---|
| classic (scale 4, bilinear) | 4.92 | 52 | 12.6 | 1.25 |
| r = 1.41 | 2.48 | 33 | 6.5 | 1.09 |
| r = 2 | 1.45 | 17 | 5.2 | 1.06 |

Not to be laid beside the table above number by number: another reference (16 samples, of the new engine, which is hard on the classic one).  r = 2 lies where 4 samples a pixel belong,
between scale 6 (3 samples, 1.96) and scale 8 (5.3 samples, 1.11).  The plain change from picture to picture (5.06, 3.88, 3.81) is no measure of crawl: the real motion is in it.
The dither [measured], the dark wall of cf0230: 81 % of the pixels lay in a patch of one single value, now 0.4 %.  Without the cutting off at every draw this place is
0.9 of 255 brighter than exact and 0.5 brighter than the classic one.

For and against each in general:

| | for | against |
|---|---|---|
| more samples (r = 1.41, 2) and a filter as wide as the step | no history, so no ghosts, ever; helps inside textures and cutouts too | shading, light and memory grow with r squared; two samples a side still leave thin rails crawling |
| multisampling in hardware | cheap edges | every side target of A4 four times over, `light::Resolve` for every sample; does nothing inside cutouts without more work |
| morphological, on the picture | almost free, no history | knows one picture only: what is thinner than a pixel is missing in it and comes and goes |
| over time, jitter and motion | many samples for the price of one | needs true motion for everything; ghosts and softness where that is wrong |

On a made-up scene whose truth is known (`selftest.py`: rails 0.9 pixels thick, a checked floor, a disc that moves by itself; the sample ratios of today at 3440x1440):

| | crawl | error | sharpness |
|---|---|---|---|
| today | 4.92 | 11.5 | 1.23 |
| a wider filter alone | 4.96 | 9.1 | 1.11 |
| morphological | 5.31 | 8.4 | 1.04 |
| 2 x 2 samples a pixel | 2.32 | 4.9 | 1.01 |
| over time | 1.78 | 5.6 | 0.85 |

This proves the code (a motion or a jitter with the wrong sign is found by it), not the choice: that is for the recorded rooms.

The interfaces are the same for all of them (P5).  What P5 says of the history holds for the day one is added; without it `Resolve` needs colour and depth only.

**Cutouts** (leaves, fences, hair).  One function `Cutout(alpha, ref, footprint)` in the fragment shader (A9).  Over time the plain test at a jittered sample already gives a soft edge,
because each picture tests somewhere else.  In a still-smaller view the texture's own alpha has to keep its coverage (Surface: mips whose alpha is scaled so that as much passes the test
as in the large one), or far leaves thin out. [plan]

## P5. What `picture::Resolve` takes and gives

Takes: colour, depth, motion, object, cover (its image is Light's `share` until pass 4 and cleared then: from stage 2 on it is cover); `SceneState.jitter`, `cut`; per object *first-seen* and *CORRECTING*.  Gives, both at the window's size:
the colour (RGBA16F, encoded as the game blends), and **a depth without jitter**, the nearest surface in the pixel, for stage 5 and for whatever of stage 6 stands in the scene.

Motion, for everything:

| what | its motion |
|---|---|
| rooms, figures, map units | matrices, joints and morph as last DRAWN (A5), so a wrong forecast is followed like any motion |
| the camera | in the same matrices; the sky by the turn alone |
| textures that run or change (water, screens, conveyor light) | the surface's motion is right and the picture on it is not: a flag per part when `uv` or the image differs from the last picture, and the history weighs less there |
| glass, shadows, light cones | the opaque surface behind; `cover` says how much of the pixel is theirs |
| particles, beams | none at first: `cover` lowers the history; later their own, for which A4 keeps room |
| captures drawn back, films, interface | not in the history at all: they come after it |

The history ends: for all at a cut, a new size of the window, another scene, coming back from a menu; for one pixel where the thing is seen for the first time, where the
motion leaves the picture, or where another object stood (object index and depth of the last picture).

## P6. Formats, precision, banding

- The colour stays in the game's encoded values, 16 bit float (A4).  Adding up light instead would be right for edges and wrong for the game's own blends, which were chosen by eye in encoded values.
- Banding has two sources today: every draw rounds to 256 steps, and so does the way out.  With 16 bits and no rounding between the draws only the last step is left, and that one is dithered.
  "Exact" (A7) rounds as the game does and therefore keeps its bands.
- Dither at the very end, for SDR and HDR10 alike: a fixed pattern of less than one step, added before rounding.  A colour that is exactly one of the steps does not change, so the interface, black and white stay clean. [plan]

## P7. HDR

- Off by default; the setting is only shown when the screen has it ON.  **The surface offering HDR formats proves nothing**: this card offers scRGB and HDR10 [driver] whether or not
  the screen is switched to it (*to be checked on his screen*).  SDL says it per window: `SDL_PROP_WINDOW_HDR_ENABLED_BOOLEAN`, the screen's white (`SDR_WHITE_LEVEL`), its headroom, and an event when that changes.
- scRGB (RGBA16F, linear, 1.0 = 80 nits) on Windows, because the desktop is put together in it anyway; HDR10 where only that is offered.
- `display.hdr = 0 | 1`, `display.hdr_white = auto | 80..500` nits; auto is what the player has set for the desktop.
- The picture: encoded value -> light by a pure power of 2.2 (what an SDR screen does; the piecewise curve lifts the dark parts, the known washed-out look), times paper white.  Interface at paper white.
- Brighter than white only from **`shine`** (A4), a target of its own that glowing draws write.  The SDR picture never reads it, so HDR cannot change SDR: by construction, not by care.
- Checked without a screen: a test picture (256 grey steps, the primaries, shine from 0 to 4) through the same shader into a 16 bit image, read back, compared with the formula in nits.
- What only the owner can judge: whether paper white fits his desktop, whether lamps and spells glare, whether dark rooms look as in SDR.

*As built (2026-12-25, `eg_hdr.*`):* a float canvas at the window's size takes what would go to the window; one pass at the end encodes it. There is no `shine` target: in HDR the engine's last step (`eg_picture.comp`, FINISH with HDR) lifts the top of the range where `base` says a surface glows, or where the picture is brighter than twice the texture under it (once, for a sky). The game's own 2D drawn over the scene in its late phase can be lifted with it. The SDR finish is a different shader, so SDR stays untouched. The self test runs with `debug.hdr_test`: scRGB within 0.1 %, HDR10 within one of its 1023 steps. **Nobody has seen it on an HDR screen yet.**

## P8. The interface

After `Resolve` and stage 5, at the window's size, never in the history, never scaled.  In HDR at paper white.  Text over a moving scene stays as sharp as today.

## P9. Pacing and delay (with Base; A5)

1. A picture is drawn for the moment it will be **seen**.  `Moment(t)`, t = the refresh it is aimed at.
2. It is begun as late as the last hundred pictures allow (98th percentile of what they took, and a margin), and only then the mouse and the stick are read.
3. A screen with fixed refreshes: aim at the next refresh that can be had.  With variable refresh: evenly spaced, 3 % slower than the screen's maximum, so that it never runs into the fixed kind.
4. When a picture was really seen is known from the driver, and corrects the prediction.  Here **`VK_EXT_present_timing` tells it, and a present can be put at a time relative to the
   last one, but not at an absolute one; `present_wait2` is there** [driver].  So: relative times where offered, else waiting for the last present and a clock of our own.  Whether
   the driver reports a variable refresh as such while G-Sync is on is not known: to be tried on his screen.
5. `prev` moves on only when a picture was presented (A9).
6. **The free camera**, which has the mouse as it is now: the delay that is left, from the last look at the mouse to the middle of the screen being lit, and the judder (how unevenly the drawn moment lies from the seen one, standard
   deviation).  **[model]** (`pacing.py`: assumed times of 2.5 ms a picture at 175 Hz, a spike in 0.3 % of them, no display and no compositor in it; to be measured with the driver's times in a real window):

   | rule, 175 Hz | delay ms | judder ms | missed its refresh | pictures a second |
   |---|---|---|---|---|
   | by the clock alone, as `OutputRun` does | 8.8 | 1.64 | aims at none | 173 |
   | a queue of two (plain fifo) | 14.3 | 0.00 | 0.0 % | 175 |
   | late, aimed at a refresh | 6.8 | 0.50 | 0.8 % | 174 |
   | variable refresh, 3 % under the maximum | 6.8 | 0.15 | 0.5 % | 170 |

   At 4.5 ms a picture: 10.8 / 14.2 / 9.6 / 9.6 ms.  So aiming is worth about 2 ms and most of the judder.
   A queue is the smoothest and the slowest: it is the fallback where a card cannot keep its times.
7. **Everything else** (figures, and the camera where it is the game's): from the pad being read to the light of the first picture that shows it, 175 Hz, in ms.
   **[model]** put together from parts, each with its own footing (`pacing.py`, `way()`):

   | | today, `original` | today, `display` | new, next known | new, next not known | stands on |
   |---|---|---|---|---|---|
   | built, then waits for the second vblank before it is sent | 33 | 33 | - | - | [code] `xglRenderMove`: `xglRenderSyncMove` stands before `xglPacketSend` |
   | lies in the buffer that is not on display | 33 | 33 | - | - | measured by Base in two recordings |
   | waits for the next one, to be blended | - | 40 | - | 33: one step, no margin on top | measured, NATIVE_RENDERER.md section 11 |
   | handed over when it is built | - | - | 4 | 4 | the game's whole CPU time a step on average: 4.3 ms in the field, 5.3 in a fight, 5.9 in ev1020 (12.8 / 15.8 / 17.6 % of a core, NATIVE_RENDERER.md section 9) |
   | until the next picture is begun; drawing, the refresh, half the screen | 8 | 6 | 10 | 10 | [model], as in 6 |
   | **together** | **75** | **112** | **14** | **47** | |

   Which of the two is decided for a whole VIEW by its camera (A5, `NEXT_KNOWN`; measured by Base: the game's own swinging field camera is off by 8 to 26 pixels in nearly every step).  The owner
   plays with the third-person camera: that is 14.  From one to the other the moment moves by 33 ms: at a cut at once, else by letting time run at most a tenth faster or slower, a
   third of a second long, and never backwards.

   So the large gain is not the pacing but that a step is handed over at once and not blended with a later one: some 100 ms for the way the owner plays.
   What this does not say: (a) a press waits for the next read of the pad first, half a step, 17 ms on average, today and in the new engine alike, because the logic goes on in steps
   of 33 ms; (b) 14 ms is when the answer to a press **begins** to be seen: where the forecast had another pose, the difference is let go over some pictures (A5), and how long
   that may take before it feels soft is open; (c) sound and vibration follow the game's own time, so with 100 ms less in the picture their distance to it changes: to be listened to.
   (d) the 4 ms come from averages: they bound the average step, not a single one.  A heavy step, or one the system interrupts, is handed over later; the picture then goes on by the
   last forecast, which is what it is for.  The spread is to be measured at the real point in slice 5 (Base).
   For (b) the first values are 50 ms for the player's figure and 150 for others, both adjustable (A, version 4).
8. **The forecast under the third-person camera** **[measured]** on three recordings made for this (`ahead.py`; cf0230, cf2410, cf0110: she runs to and fro, the stick thrown from one side
   to the other every second, the hardest thing a player does).  A step only extrapolated against the real next one, pixels at 1440 lines, the leader alone:

   | cf2410, run | a step moves it by, median | off, median | 95 % |
   |---|---|---|---|
   | the room (so: the camera, which goes with her) | 5.0 | 0.00 | 0.2 |
   | her body, points gone on in a straight line | 8.9 | 4.2 | 31 |
   | her body, each bone gone on by its last turn and shift | | 4.0 | 15 |

   cf0110 and cf0230 (turning too) are alike: body 4.0 and 4.4, 95 % 20 and 21; the room 0.00 and 0.08.  Three things follow:
   - **The room may be drawn ahead without a doubt.**  Only in the one step in which she turns round it is off, by 10 pixels (cf2410) and 23 (cf0110).
   - **A steady run is off by 4 pixels only because the pose is extrapolated.**  It runs on a curve: read there (A5) this should all but vanish. [plan]
   - **Turning round** takes her four or five steps, and each is off anew: 35, 11, 22, 10, 6 pixels bone by bone (straight lines: 38, 54, 31, 28, 16).  Letting go in 50 ms is longer than a step, so
     the differences run into each other and she turns a little late and softly for some 150 ms.  That is what plain
     extrapolation gives, and it need not stay: her body turns by 3/8 of the angle left to `aim_angle` each step (measured by Base: exactly 0.3750 in
     243 steps; a quarter in `GameCfPlayerMove`, then a sixth of the rest in the actors' update), and she MOVES along `aim_angle` at full speed from the
     first step [code: look_at_player.c 415 to 437, 521].  Both can be computed ahead, so only the step in which the stick changes should be off, and the first pose of a new motion. [plan; Base
     is testing it]  What stays unknown is a wall or a thing in her way, which puts her back to where she was (518).

   Not in it: stairs, talks, enemies, and the camera being turned by the mouse (here a script turned it, evenly; in the engine it is ours and never forecast).  Base has a run for starts, stops
   and turning about, and a second one for the mouse, which did not reach the game in the first (r2/third_cf0230.txt, third_cf0110.txt); it is taken in here when it is there.  In cf0230 `run` she was put
   somewhere else once: at vblank 3857 she is 1,247 pixels away while the room stands still, and only at 3861 the camera jumps after her (778).  No error of the forecast, but two marks at two
   times: first-seen for her at the one, cut for the view at the other.  With only the second she would fly through the picture.

## P10. What would make this impossible later (please keep)

- Anything drawn into the scene without telling class and motion, or after `Resolve` with the scene's own depth.
- `prev` as "the game's last step" instead of "as last drawn".
- Rounding to 8 bits between the draws outside "exact".
- A second path for pictures between steps.

## P11. Settings wanted

| key | values | default |
|---|---|---|
| renderer.resolution | auto, 50 .. 200 | auto |
| renderer.antialiasing | 0, 1 (morphological), 2 (Fine); used where the resolution is 100 or less | 1 |
| display.hdr | 0, 1 (only shown when the screen has it on) | 0 |
| display.hdr_white | auto, 80 .. 500 | auto |
| display.hdr_peak | auto, 400 .. 4000 | auto |
| display.hdr_format | auto, scrgb, hdr10 | auto |
