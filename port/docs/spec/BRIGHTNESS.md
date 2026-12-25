# Where native 1 is brighter or darker than native 0 (2026-12-24)

By the agent "Effects" (native_fx). Part 1 is the test list for the new base, part 2 what the base must be able to do for the game's effects
(for "Base" and RENDER2.md).

## 1. The test list

### How it was measured

One game gives both pictures of the same vblank: the PS2 GS of ours (paraLLEl-GS) gets every packet, also with `renderer.native = 1`, so its frame
is what native 0 shows. A private build writes the two side by side, 4:3 part, ours at scale 2 brought down to 512 x 448.
Build before any of the cures: `.work/out-brt0`. Settings: sky original, shadows 0, widescreen auto at 1280 x 720, same dice.

    python .work/tools/bright.py run brt0 NAME 0/1 ev ev2120 frames=1300 every=15      # or cf cf0890, bt cf9001
    python .work/tools/bright_net.py NAME 10                                            # the worst picture of each scene
    python .work/tools/diffmap.py OUT.png NAME=picture.png ...                          # ours | the PS2's | the difference x 6

Covered: 465 scenes, 6,432 pictures: 361 rooms (from arriving on, 150 vblanks), 97 cutscenes (the first 1,500 vblanks, one picture in 45) and 7
fights in the test rooms with techs, ether and items (cf9001 to 9004 and 9011 to 9013; up to 3,600 vblanks each, one in 15). **59 scenes differ**
by the measure below; cf0810 is the 60th (in the survey its glows had hardly come up yet, its numbers are from a run of its own). The others do not.

Not covered, so not known to be right:
- 21 cutscenes that could not be started from outside: ev1400 1410 1420 1430 1440 1441 1900 2000 2010 2310 2561 2570 2580 2611 2620 2630 2640 3000 3020
  3580 3583.
- 63 that were started and gave no picture to compare (many are over in moments, films are off in tests): ev1000 1032 1050 1060 1170 1280 1320 1330 1350
  1381 1390 1391 2070 2071 2100 2121 2170 2180 2320 2330 2331 2340 2440 2460 2480 2510 2530 2550 2560 3030 3034 3070 3080 3081 3093 3100 3110 3150 3200
  3220 3260 3281 3350 3368 3370 3390 3392 3400 3420 3450 3460 3461 3471 3472 3473 3480 3504 3520 3543 3560 3561 3562 3581.
- 3 rooms where the game ended before a picture was kept: cf0350, cf0380, cf0410.
- the fights in cf9005, cf9014 and cf9021 to 9026: that run was stopped. Ten fights were asked for, seven were measured.
- what comes after a cutscene's first 25 seconds, and rooms after one has walked about in them.

### The list, worst first

frame: vblanks after the scene's first picture (good to 45 in cutscenes, 15 elsewhere). area: the share of the 4:3 picture that is off by more than 5 of
255 once what is only sharper is blurred away (14 px). amount: by how much there, brighter / darker. The letters are explained below.

| scene | frame | area | amount | cause | meant? |
|---|---|---|---|---|---|
| ev2404 | +1440 | 93 % | +33 / -19 | G: ours still shows the shot before the cut | no |
| ev2120 | all of it | 100 % | +27 | C: tint of the soft focus missing, 147 for 84 | no |
| ev1181 | +630 to +720 | 20 % | +38 / -10 | C and B: the lights go out by that tint, 115 for 22 | no |
| ev1140 | +45 to +225 | 34 % | +16 / -14 | B: double picture | no |
| cf0810 (cf0819 is the same room) | from +50 on | 11 % | +13, at worst 135 for 73 | A: effects drawn twice | no, cured |
| cf1821 | +75 | 28 % | +10 / -9 | F: opening of a fight | yes |
| cf9001 | +2070 | 40 % | +8 | G: a spell, in 18 of 237 pictures | open |
| ev2042 | +765 | 23 % | +9 / -11 | B: and the motion trail is missing with it | no |
| cf9002 9003 9004 9011 9012 9013 | +0 | 10 % | +15 / -11 | F: opening of a fight, one picture | yes |
| ev2021 | half of it | 4 % | +24, at worst 171 for 116 | A: fire drawn twice behind the ghosts | no, partly cured |
| cf0890, cf0899 | all the time | 21 % | +8 / -11 | D | see D |
| ev2470 | +1035 | 14 % | -9 | A: smoke missing in the outlines of two figures in the dark | no |
| ev2470 | +225 to +450 | 5 % | +8 | D: a patch of the floor | see D |
| ev2043 | +900 to +1485 | 14 % | +9 / -10 | B: double picture | no |
| ev2402 | +765 | 10 % | +10 / -8 | B: double picture | no |
| ev2090 | +540 to +945 | 19 % | +7 | D: the ceiling, 160 for 149 | see D |
| cf1090 | +120 | 13 % | +8 / -9 | F: opening of a fight | yes |
| ev3062 | +1305 | 12 % | +8 / -10 | E | yes |
| ev2401 | +765 to +1305 | 8 % | +8 / -10 | B: double picture | no |
| ev1190 | +495 | 13 % | +7 / -8 | E | yes |
| ev1031 | +945 | 10 % | +8 / -9 | E | yes |
| ev1901 | +1125 | 8 % | +9 / -8 | E | yes |
| ev2404 | +1305 | 6 % | +8 | D: a wedge of the floor | see D |
| ev1030 | +1350 | 8 % | +8 / -5 | E | yes |
| ev3300 | +450 | 4 % | +9 | D: the back of the sofa | see D |
| ev1040 | +315 | 6 % | +7 / -7 | E | yes |
| ev1902 | +495 | 5 % | +8 | E | yes |
| ev2430 | +630 | 2 % | +11 | G: a glow under the ship, 37 for 18; edges are E | open |
| ev1074 | +225 | 6 % | +7 / -11 | E | yes |
| ev3230 | +450 | 5 % | +7 | D: polygons of the ground | see D |
| ev2390 | +180 | 7 % | +7 | E, and the glow of the engine | open |
| ev2141 | +90 | 3 % | +8 | D: one plank | see D |
| ev3033 | +720 | 6 % | +7 | E | yes |
| ev2500 | +1080 | 4 % | -8 | G: the red web is missing in parts, in boxes | no |
| ev2420 | +630 | 5 % | +7 / -6 | E | yes |
| ev3060 | +495 | 5 % | +7 / -5 | E | yes |
| cf0060 | all the time | 2 % | +8 | D | see D |
| ev1080 | +1080 | 3 % | +7 / -6 | E | yes |
| cf0520, cf0521, cf0670 | all the time | 2 % | +6 / -10 | D | see D |
| ev3250 | +405 | 9 % | +6 | G: shafts of light | open |
| ev2011 | +675 | 4 % | +6 | D: the ceiling | see D |
| ev1120 | +90 | 1 % | +9 | E | yes |
| ev3090 | +900 | 1 % | +8 | G: a lit frame | open |
| ev2130 | +1440 | 2 % | +7 | E | yes |
| ev2403 | +1170 | 1 % | +9 | E | yes |
| ev1020 | +1305 | 1 % | +7 / -7 | E | yes |
| ev3550 | +540 | 3 % | +6 | G: shafts of light | open |
| ev2450 | +1485 | 2 % | -6 | E, and the fog behind | open |
| ev2101 | +360 | 2 % | -6 | D: the ceiling | see D |
| ev3190 | +1395 | 1 % | +8 | D: a corner of the arm | see D |
| ev3061 | +1395 | 1 % | +5 / -9 | E | yes |
| cf0560, cf0561 | all the time | 1 % | -7 | a fine grid, sampled finer than at 1x | yes |
| ev2080 | +1170 | 1 % | +7 | E | yes |

Good test scenes for another reason: here the native layer gives large parts of the picture back to the GS at 1x (the share that is still ours, at the
lowest). The colours may be right and the picture is coarse all the same: cf0810 and cf0819 0 %, ev2021 0 %, ev2470 28 %, ev3170 31 %, ev2390 39 %,
ev1100 45 %, ev2500 48 %, ev2404 54 %, ev3470 58 %, ev2420 60 %, ev2403 67 %.

### The causes

**A. Figures that refract what is behind them** (cf0810, cf0819, ev2021, ev2470). Proven by the cure. The game sets the frame's alpha to "off" with a
sprite over the whole screen, the figure's batches set it back on their pixels, and two later draws test it. Our renderer keeps a second GS to know whose a
pixel is, and that one never saw the first sprite: it is a blended draw, so it is replayed later (`Defer`). There the test passed everywhere, and the whole
picture counted as the GS's. The GS's picture has the glows in it already, and the replay drew them once more. Cured for the most part in
`out-bright1` (`AlphaOnly` in native_fx.cpp): in cf0810 99 % of the picture is ours again, before it was none, and no block of 16 x 16 pixels is off by more than
6 levels. In the delivered build itself, 200 vblanks after arriving, blocks off by more than 20 against native 0: 104 before, none after
(`.work/shots/bright/cf0810_cure.png`). 13 pictures of five recordings without such figures (field, ev1080, ev2110, two fights) are byte for byte as before. What is left are pixels that really are the GS's and lie under a glow: ev2021's fire, 150 for 105. ev2470 was right with the patch below; which
part of it did that I have not separated.

**B. The near half of the soft focus** (ev1140, ev2042, ev2043, ev2401, ev2402, part of ev1181). Seen in the trace and proven by a cure that is not in the
tree. The game copies the frame into another buffer, blackens there what is behind the focus, and blends the rest back over the frame. Our replay has
no such copy and takes the GS's, 4:3 and at 1x, stretched to the window: everything near is there twice. In a scene with a motion trail (ev2042) the
whole group of effects was refused, and the trail was lost as well.

Since 2026-12-25 the cure for B is in the tree, alone (`NearStep`, `NearFocus`, `NearTint` in native_fx.cpp, build `out-near1`): ev2043, ev2060 and ev2402 seen
clean at 21:9. The table above is from before it.

**C. The tint of the soft focus** (ev2120, ev1181). Proven the same way. The blur is blended back in a colour. Normally that is 0x80, which is 1.0, and
leaving the blur out changes nothing but the blur. In these scenes it is darker (`fe0e0600` in ev1181): the game dims the scene by it, and we leave the
dimming out together with the blur.

Since 2026-12-25 the cure for C is in the tree as well (`TintOnly` in native_fx.cpp, build `out-near2`): ev2120 and ev1181 seen beside native 0.

**D. Colour between the corners of a polygon** (cf0060, cf0520, cf0521, cf0670, cf0890, cf0899, ev2011, ev2090, ev2101, ev2141, ev2404, ev2470, ev3190,
ev3230, ev3300). Proven in one picture (below); the scenes named here
show the same signs, but I have not tested each. The GS interpolates only the texture's coordinates with perspective. Colour and fog go in a straight line across the screen. Our
shaders do all of them with perspective (`native.vert`, `native.frag`: `v_col`, `v_fog` without `noperspective`). On large polygons near the camera, a
corridor's walls or a ceiling, the light sits elsewhere then; in ev2404, ev3230 and ev2141 the difference has the shape of single polygons. It is not the soft
focus: with that drawn, cf0060, cf0670, cf0890 and ev2090 differ by the same amount.
The proof: the recording cf0520.m, vblank 1320 (KOS-MOS in the ruins, large floor polygons), the same bytes in two builds. As today 1.8 % of the picture is off, sum
561; with both colours straight across the screen (private build `.work/out-brtn`) 0 %, sum 0, and the wedges on the floor are gone. What the soft focus does stays as it is
(vblank 1260: 1,600 and 1,599). Picture: `.work/shots/bright/D7.png`.
NATIVE_RENDERER.md does not say that it is meant. **For the new base this is a decision:** straight across the screen is the PS2's look, with its visible
wedges, and belongs into the exact mode; with perspective is the better light and belongs into the enhanced one. Today's renderer has the second everywhere
without anybody having chosen it.

**E. The soft focus is left out on purpose** (NATIVE_RENDERER.md 10: "at native scale it shows as a doubled outline around every figure"). The blur
carries light across edges, so our edges are brighter on one side and darker on the other, and flat surfaces are the same. I looked at the difference map of
each scene marked E but ev1030 and ev3062. Those two and ev1901 shrink to a quarter or a third when the blur is drawn (`XSG_SOFT=1` in the private build
out-brt5). ev1031 and ev1190 do not: they have the near half in it, which that build cannot draw as the GS does. For them there is only the map. It is
a decision about the look, not about brightness, and the new base can take it again: with real depth of field in place of the doubled picture.

**F. The opening of a fight.** The torn picture is as wide as the window here and 4:3 on the PS2, so its middle part cannot be the same. At 4:3 it is
as with native 0 (13). In one to three pictures of a fight.

**G. Open, not looked into:**
- ev2404 +1440: one sampled picture, on average 39 for 22: the cut has come on the PS2 and not yet with us. Believed: a picture whose effects could not
  be replayed, so the last one was held (`native.cpp` `Live`, up to 6 vblanks). Would be gone with B, not verified.
- ev2500: an effect missing in rectangular parts. Believed: the boxes within which our composite takes the GS's pixel.
- ev2430, ev2390, ev3250, ev3550, ev3090, cf9001: glows and shafts 6 to 11 levels too bright. Belongs together perhaps, not proven.

The cures for the rest of A, for B and for C exist as a patch and are **not in the tree**, because native_fx.cpp is not to be rebuilt any more:
`.work/round3_full/round3_full.patch` (725 lines over six files, private build `.work/out-brt6`). Single runs gave (sum of what is off
in the worst picture, before / after): ev2120 310,768 / 12, ev1181 77,030 / 0 and ev2021 10,831 / 392 with nearly all of it; ev1140 46,842 / 227, ev2042
16,740 / 791 and ev2043 8,536 / 75 with an earlier stage that had only the part for B. ev2401, ev2402 and ev2404 were not run with it. Its last change (still
pictures) only compiles, no game has run with it. It has **not** been checked for side effects (other scenes byte for byte, pause, openings, 120 pictures a second).

## 2. What the new base must be able to do for the game's effects

The one lesson of today's faults: A, B and C all come from **guessing from sprites what the game meant**. The game knows it, as data, one step earlier. Take these
effects where the game decides them, and none of the three can happen.

### 2.1 Where the game says what it wants

| effect | in the game | as data |
|---|---|---|
| soft focus, trail, mosaic, zoom, waves, frozen picture | `GameDefocusParam[16]` (game_defocus.c), drawn in this order by `DefocusMain` at the end of the frame | type, and up to 16 numbers: which picture is read, how often, from which depth on, colour, shift and size in pixels |
| who sets it | `GameDefocusQuickSet` (presets, called from runtime.c), sdv.c 1040 to 1210 (keys on a time line; I did not check what plays them) | |
| refraction of figures and of the Gnosis | `nmlModelSetFilterStealth`, `nmlModelSetFilterGunosys` (nml_filter_set.c) | `filterAlpha` (how strongly the shifted picture shows), `filterAmplitude` (how strong the tint is), tint 0.5 / 1 / 0.8, the grid that shifts |
| copies for them | `nmlFilterSetFrameToBuffer` (nml_filter_set.c), called at four places in nml_model_set.c | the buffer |
| marks for tests | `nmlFilterSetFrameAlphaClear`; shadows: `nmlModelRenderDrop` | |

`GameDefocusParam` types, read from the code: 1 the drawing buffer or the last picture over itself (far half of the soft focus; with source 1 the
motion trail); 2 copy the frame and blacken what lies behind a depth; 3 blend that copy back (near half); 5 mosaic; 6 a solid rectangle; 7 radial zoom; 8 glare
streaks; 9 feedback through the video output; 10 a frozen picture that moves and fades; 11 waves. Seen running: 1, 2, 3, and probably 10 (the last room's
picture that fades out over the new one). **Not seen in any run of mine: 5, 6, 7, 8, 9, 11.** Whoever builds them needs a scene for each first.

### 2.2 The abilities

1. **A copy in the middle of a frame.** The picture as it is at that point of the drawing order, all glows and figures so far in it and nothing later. In
   ev2021 there is one for a frame, and all the ghosts read it, so none of them shows another one through it. The code can make more. So the frame is a list of steps, and "copy the colour" is one of
   them; it is no single "opaque pass, then translucent pass". A copy can also be of a part of the picture, into the middle of another (opening of a fight).
2. **The game's order between batches and effects.** Glows, then figures, then glows again, in every frame with a shadow. A wall's
   darkening must not lie over the beams drawn after it (cf9014). Where the order may be changed (opaque and tested against depth) is for the base to prove, not to assume.
3. **Refraction**: a figure's own mask with depth, the copy read with a shift, mixed by one number, then a tint on that mask alone. At full resolution and in the side bands too,
   where the PS2 has no picture to refract. The Gnosis have a filter of their own for it (`Gunosys`, by its name; I have not traced one): it must be cheap enough for a whole fight.
4. **Alpha of the picture as a mark.** The game writes it as a one-bit mask and tests it (refraction, drop shadows, the text box, the blend of an opening). Either
   the base has a real alpha channel with the PS2's meaning (0x80 is 1.0 and "on"), or each use becomes a mask of its own. Both work; half of one and half of the other is
   cause A.
5. **Soft focus as depth of field.** From the data: far from a depth on, near up to a depth, shift in 1x pixels (times the scale), strength, repeats. The **tint is a separate thing**
   and always drawn. The depth must be the scene's, before glows.
6. **Trails and feedback.** They read the last finished picture, before the interface, at full size and width. They are defined per game step: half of the last picture
   thirty times a second. With 120 pictures a second the strength has to go by time, or the trail is four times shorter. After a cut there is no last picture to read.
7. **Pictures that stay.** The base keeps finished pictures by what they are (this scene's last, the copy for the fade, the pause picture), not by address:
   - pause: a copy, darkened **once**, then nothing is drawn. It must stand for minutes, survive another window size, and cost nothing.
   - skip and change of room: a copy is drawn for each picture of the fade-out under a black sprite, and fades out over the **new** scene. Two pictures of different
     cameras in one.
   - results: the game goes on drawing its soft focus over the last picture, again and again, which comes to a dark blur in the GS's memory. That must not be shown. When our own
     screen closes, what comes is a fade from black and not the PS2's striped background.
   - opening of a fight: the copy as texture of a mesh of 8,192 triangles, the last picture blended in twice (a little smaller, a little larger), and a growing part of the new scene
     in its middle.
8. **Side bands.** Each of these pictures has them, at the width of now. A full-screen sprite (fade, flash) goes over them, one that reads the picture pixel for pixel reads
   on into them, a mesh with a whole picture is stretched with corners and texture alike, and flat art stays in the middle. The rule needs the kind of the
   draw: at the packets it is a guess.
9. **Blends of the PS2.** (A - B) x C + D with a factor up to 2.0, subtraction, C from the picture's alpha, clamping after each draw. Glows use factors above 1.0. With HDR
   targets the clamp has to stay somewhere, or stacks of glows get brighter than the game has them.
10. **Between two game steps.** An effect of 1 to 7 has to be made again for the moment shown, copies included. Particles without an identity cannot be matched well today:
    if the base takes them where the game moves them, they have one.
11. **Real shadows, occlusion, anti-aliasing** come before the copies are taken for what is behind a figure, and must not run over a picture of 7 twice.

### 2.3 How to test them

- Reference: native 0, same vblank, brightness by the table above. One number per scene is enough to watch: area and amount. For what is meant (E, F) keep the
  numbers of today, so that a change is seen.
- One scene for each ability: copies and refraction ev2021 and cf0810; order cf9014; soft focus ev1140 (near), ev1031 (far); tint ev2120, ev1181; trail ev2042;
  fade over a new scene ev2020 to cf0810; pause and skip ev1020, ev1080, ev2130, ev2490; opening cf0231, cf1429, cf9002; results after a won fight (cf0231, cf3050); shadows any field.
- Brightness does not see a shifted or a stretched picture. For fades and openings compare the place of the edges as well (`.work/tools/change.py`).
- Look at 16:9 and 21:9, not only at 4:3: B and the pictures of 7 were right at 4:3.
