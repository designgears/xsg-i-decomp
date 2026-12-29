# The light (section of RENDER2.md, by "Light")

State: **version 1 (2026-12-24), against part A version 8.**  Occlusion with its bounce is tried out; shadows (L5) are a plan.
**Asked of Base and not in part A yet: the margin (L3).**  Everything else of L3 is there.
  What a statement stands on:
**[data]** counted over the game's own files or its running memory, by the script named; **[code]** read in src/; **[seen]** in pictures of the prototype;
**[measured]** timed; **[plan]** reasoned, not tried.  What is not there yet is called *open*.
Prototype and scripts: .work/proto/light (a private xsg-gpu, built by SWAP; nothing in port/ or src/ is touched).

## L1. What the game knows about light

**Rooms**
- **No room's model has normals.  Not few: none.**  181 rooms, 2.5 million triangles: every single block is prelit (material flag 0x10), and none has even the facing normal
  (render flag 0x10).  [data: rooms_survey.py]  (45 % of the triangles have the shine flag 8, but the program for
  prelit blocks never looks at it. [code: add_exec_prog])
- **Their light is painted into the vertices**: the middle of the area has 42 of 128, the darkest twentieth 14, the brightest 87; within a room the bright parts are 5 times as light as the dark ones
  (median).  The texture is multiplied by it.  There is no way back from the paint to lamps.  [data]
- Glass and light cones: 9 % of the area only ever blended (flag 2), in 141 rooms; additive blocks in one room only; cut-out ones 0.5 %.  [data]
- **What glows is not marked by the game.**  Opaque lamps, screens and neon are blocks painted evenly at 120 or more: true of 14 % of the blocks whose names say so (light, lamp, moni, neon, mado ..) and of 1 % of
  the others, and those are mostly skies, lamps and screens under other names.  [data: glow.py]  So the flag `glows` = that rule, or a telling name painted at 60 or more, and a short list by hand for the rest.

**Figures and lit things**
- Unit normals, white vertices (95 to 100 % of them exactly 128): their light is the light set times the painted texture, nothing else.  [data: figcol.py]
- A light set is one ambient and three parallel lights, colours and directions; the script or the floor may change it (`GameIdLight`, blended over some steps), an actor may have its own
  (flag 0x8000).  Up to three point lights besides (`nmlModelSet[Global]PointLight`).  [code]
- **In rooms the sets say next to nothing about the room.**  361 scenes of the field on 187 maps, all but three there are.  67 different sets, the commonest in 35 scenes; grey but for 8 (channels apart by 0.15 at
  most); ambient 0.30, light 0 0.30, lights 1 and 2 0.45, which mostly come along +z and -z whatever the room looks like.  Light 0 is exactly overhead in 320 of 361.  189 scenes have other sets for parts of the
  floor.  [data: roomlights.py, roomsum.py]  Where a room's light is red or blue is known only from the paint.
- **In cutscenes they are the author's light**, and differ from figure to figure.  ev1020: ambient 0.1, a key of 0.75 from the side, 11 degrees above the ground.  ev2540: ambient 0.08, a yellowish key of 0.7 at 7 to 16
  degrees.  ev1080: nearly overhead.  ev2450: the strongest is light 1, not light 0.  [data: lights.py on the recordings]
- **In fights a spell lights the figures.**  cf9014: light 2 (the third) goes up to 1.9 from where the spell is, each figure with its own direction.  [data]  It has to survive in the new engine; it is the one
  light that could fall on the room as well (*open*, an idea only).

**Shadows of the game**
- Each actor has `shadow_kind` and `shadow_alpha`: 0 none, 1 circle, 2 feet, 3 circle dropped onto the ground, 4 the limbs dropped onto the ground, 5 to 10 a silhouette projected onto named blocks of the room
  (`mapShadowPartIds`).  Among 2368 actors of the field: none 984, kind 3 951, kind 4 383 (both alpha 16 of 128), kind 1 35 (alpha 80), kind 9 15, in cf0840, cf1090, cf1821 and cf1861.  [code, data]
- Kind 4 falls along **light 0** of the actor's set, and never leans by more than its horizontal part for every metre of height (45 degrees at most).  [code: DrawDropShadow]
- Today's `renderer.shadows` takes away kinds 1 to 4 but not the projected ones (`nmlModelRenderTexture` has no such line): a scene that uses them shows two shadows.  And it does not use the
  game's light but a fixed lean of 40 degrees to one side for the whole game.  [code]

## L2. What follows from it

1. Nothing can relight a room.  Its paint stays as it is; the enhanced light may only add what the paint lacks: near occlusion, and what a *moving* thing does to a room.
2. Occlusion in a room must be told how dark the paint is already, and spare what glows.
3. For figures the split into ambient and direct light is known exactly.  Occlusion takes from the one, a shadow from the other.
4. The honest key light is overhead in most rooms, and slants in cutscenes.  The two need different care: a light 11 degrees above the ground throws a shadow of nine metres.
5. Per-pixel light for scenery has nothing to work with: no normals, no lights.  **Point 4 of the old task is dropped** for rooms.  Figures and lit things have it.

## L3. What Light needs from the base

| | what | why |
|---|---|---|
| `normal` | world space, also for the rooms, made at arrival (welded, smoothed below about 40 degrees) | occlusion without facets, and for thin things where depth cannot tell |
| `share`, RG8, a new target **or** `cover` before stage 4 | on opaque pixels.  R: the part of this pixel's light that is ambient; G: the part that is light 0.  Both times (1 - fog).  Rooms: R = 1 - fog, G = 1 - fog.  Glowing, sky: 0 | occlusion and shadow act on their part only, fog hides both, lamps stay bright.  The shader has all of it when it draws; nobody can find it out later |
| `base` | texture colour as in A4.  **Answer to A8.2: yes**, without the paint; the paint need not be stored: colour / base gives it where `share` says there is no fog | the light that comes back from white walls; how dark the paint is |
| `object` | with figure / face / glows in the object table, for **every** program that draws figures: ev2110 draws them by others than set 2, and today nobody can tell them from the room | occlusion of a figure by itself, faces |
| actor | `shadow_kind`, `shadow_alpha`, `height_override`, `mapShadowPartIds`, light 0 of its set, in `EgObject` or `EgLights` | who casts, how strong, onto what: the scripts decide that, also to have none |
| per block | name, box, the flags of L1, evenly painted or not | `glows`, `no_cast`, choosing what goes into a shadow map |
| `DrawParts(cmd, view, filter)` | depth only, any view, parts by object and by box, figures at their *drawn* pose (`SceneState`), and one variant with a fragment test against another depth | shadow maps |
| stage 2 | left out for exactly those objects for which Light says it draws the shadow | never two, never none |
| margin | the targets of A4 may be wider than the picture by some percent on each side; culling has to know | what leaves the picture takes its occlusion and its light with it (L4) |
| time | everything for a moment, no history needed | see L4 |

Not needed: light sets of the rooms, velocity, anything of the last picture.

## L4. Occlusion

**Method.**  Half size.  A few slices of the hemisphere over each pixel (Jimenez et al. 2016), in each a mask of 32 sectors instead of two horizons (Therrien et al. 2023): a thin leg hides only what is behind it, so no
dark halo round a figure, and the floor behind it stays clean.  Radius 1.5 m with a soft end: corners and furniture as well as feet.  Then one square of 4 x 4 of the same surface against the pattern, a second one with
its places three pixels apart against what is left, and an upscale that goes by the distance from the surface's plane.
- **No history.**  The pattern stands still on the screen and is cancelled in the same picture.  So nothing boils, nothing trails, pictures between steps get the same, and Picture's anti-aliasing takes the rest.
- **Figures and themselves: a switch, not a rule.**  I expected dirt on faces from it and was wrong: in ev1020 two faces close up stay clean, and hair, ear and collar gain depth; what it costs is a dark smudge
  where the fringe hangs free.  [seen: shots/faces_self.jpg: off, without, with]  In ev2110 the polygons of face and body show in it.  [seen: shots/faceA.jpg]  That is with normals out of the depth and at full
  strength.  So: off until there is `normal` from the base, then tried again with less on `face`.  Without it faces are the game's to the last step, unless something of the room is near.
- **What hides also gives light back, by its own colour.**  The usual fit for several bounces takes the thing that hides for as bright as what it hides: a white floor got nearly all of its occlusion back, and black
  boots floated on it.  The trace knows the colour of what it hits, so that is used instead: white walls give back, black boots do not.  **Tried, and it is what makes figures stand**: cf0110 and the white hall
  cf0310, where the fit changes next to nothing.  [seen: shots/feet_b.jpg: off, fit, own colour, own colour with more steps; shots/cf0310.1600.jpg]  White stays white.
- **The rooms' paint holds little occlusion.**  180 rooms, up to 700 small triangles in each: how much is open within 1.5 m (by rays) against how light the painter made it, compared only within one block and one direction.
  In the middle room a place half closed is painted 12 % darker, in a quarter of the rooms 22 % or more, in a tenth 31 % or more; real occlusion would be 50 %.  [data: baked.py; the correlation is weak, 0.17, so the
  painter's lamps matter far more than corners]  So occlusion may be drawn in full in most rooms.  It is made weaker in the dark only so that dark places stay readable, and by little
  (0.4 of the way, `baked` in the prototype): the first version held back so much that the street, the woods and the fight had next to nothing.  With none at all the street gets murky.  [seen: shots/dark_*.jpg]
  What is painted into the *textures* this does not show: *open*.

**The setting for players: 4 slices of 8 steps, both blurs.**  Off by 1.2 to 2.9 of 255 on average against the reference of 8 x 16 in rooms, street and fight, by 3.6 to 5.5 where there is foliage.  [measured, 8 places]
The second blur takes away the blotches on a wall close to a figure [seen: shots/blur2.jpg] and is calmer in motion, for a little less exactness (0.0 to 0.9 more on average).  Corners, consoles and feet are found; no halo round
figures; sky and stars untouched.
What is left: noise on struts thinner than a pixel, speckles in foliage, polygons of legs.  All three come of normals taken from the depth, which is the reason for asking for `normal`; for cutouts the effect is
to be weaker besides.  [plan]
**What it can not do**: in the dark arena of a fight feet hardly stand, not even at full strength.  [seen: shots/dark_a.jpg]  That needs L5.

**In motion** each pixel of what stands still was taken through its depth and the two cameras into the picture before, and the occlusion compared there (motion.py; the plain picture changes by 0.3 to 0.5 that way, so the
method is sound).  cf0520, a very fast turn of 50 to 100 pixels a picture, 3 x 6: 1.3 and 2.3 on average, 2.6 and 5.8 % of the pixels by more than 8.  The large changes are no noise: a corner or a crate leaves the picture,
or goes behind the figure, and its occlusion goes with it.  Without the outer tenth of the picture on each side the first is halved (1.2 %), the second hardly better (4.9 %).
**So Light asks for a margin**: depth, normal, base and share a little wider than what is shown (5 to 10 % on each side, a setting), and occlusion let go softly toward the edge.
In slow turns, which are what is seen most, the finished picture with the light changes as much as without it, the weight in the dark off so that all of the light counts:

| | pixels a picture | without | with |
|---|---|---|---|
| bridge, cf0110 | 0.3 | 0.38 | 0.39 |
| bridge, cf0110 | 1.9 | 0.55 | 0.56 |
| street, cf0230 | 1.5 | 0.34 | 0.35 |
| woods, cf2410 | 2.3 | 0.54 | 0.54 |
| bridge, she runs | 41 | 0.42 | 0.56 |

[measured, motion.py: mean change of what stands still, of 255; 4 or 5 pairs of pictures each]  Pictures between two steps take the same way; not tried apart.


## L5. Shadows of what moves  [plan, not yet tried]

- **Direction: the game's** (since 2026-12-28 only where the paint does not tell: L12).  (x, 1, z) of light 0 of that actor, as its own drop shadow has it: at most 45 degrees, straight down in most rooms, and never the nine metres that the key light of ev1020 would give.
  `shadow_alpha` scales the strength (16 of 128 for nearly all actors), kind 0 has none.  Whether cutscenes look better with their *strongest* light: *open*.
- **A map for each figure**, fitted round its joints, its size in steps and its place on whole texels, so that edges do not swim: 512 x 512 for one near by (4 mm a texel), 128 for one far away; one image for all,
  at most 16 figures, the largest on the screen first.
- **Not through things.**  Into a second depth the scenery is drawn from the same view, but only what lies *below* the figure's own surface at that texel.  That is the first floor, bench or table under
  it.  A pixel is in shadow only if it is not below that.  So nothing comes through floors, benches and walls, and the ceiling cannot shadow the room, which is why today's map has no scenery at all.
- **Soft with distance**: the width goes by how far the caster is above the pixel, from sharp at the sole to about 15 cm at the head.
- **Feet**: with 4 mm a texel and the occlusion on top there is no gap.  No ray through the screen for contact: it breaks at the picture's edge and behind things.
- It takes light 0's share (L3) of what it falls on.  In a room, where that share is not known, `shadow_alpha`'s part of the whole.
- Figures receive none, their own or others', at first: faces.  To be tried later for the shadow of one figure on another's body, never on `face`.
- Kinds 5 to 10 stay with the game (stage 2), projected as the scene's author wanted, until ours is as good there.
- Rooms cast nothing (painted already), but doors, lifts and other things that move do.  [built 2026-12-29 for what is over 6 m long and not flat, and for crates and the like: ENGINE.md "Light"]


## L6. One bounce

It is in L4 already: what hides gives back light of its own colour, and never more than was hidden.  That is the bounce that can be stood for: it only fills up occlusion, so it can not make anything brighter than the
game has it.  A second kind, that *adds* light (a red carpet warms a white wall beyond what the game drew), was tried in two rooms (the `b` pictures): it changes 0.8 to 2.4 of 255 on average over the occlusion and is
hardly seen, and a room's paint is all of its light, bounce included, so it would count twice.  **Dropped.**  `renderer.bounce_light` then is no row of its own; it comes with `renderer.ao`.

*Built after all, for figures only (2026-12-25):* a figure's light comes from the game's lights, which know nothing of the floor beside it, so there the bounce does not count twice.  `renderer.bounce_light` adds what the trace saw near a figure onto it, by the figure's texture colour (ENGINE.md "Light").

## L7. Cost

[measured] RTX 5090, 3672 x 1792 (more than 3440 x 1440), whatever else ran on the card beside it, ms a picture, mean over 300:

| | half size, normals | trace | blur | upscale | together |
|---|---|---|---|---|---|
| 4 x 8, two blurs (players) | 0.03 | 0.42 to 0.47 | 0.12 to 0.13 | 0.11 to 0.12 | **0.68 to 0.74** (once 1.04) |
| 2 x 4, one blur (small cards) | 0.03 | 0.11 to 0.18 | 0.04 to 0.06 | 0.11 to 0.16 | **0.31 to 0.42** |

The normals fall away with the base's.  A card a tenth as fast would need 3 to 4 ms for the small one at this size; at two thirds of the resolution, which such a card needs anyway, about half of that. [plan]
Shadows, from what they draw: 16 small maps and a second depth, perhaps 0.2 to 0.4 ms.  [plan, a guess]  Together well inside the 3 ms for everything.

## L8. What would make it impossible later

- `share` left out of the scene pass.  Everything else can be made up for; what part of a colour was ambient cannot.
- Fog or a blend applied before the light pass without a trace in `share`.
- Glass, cones and shadows of stage 2 and 4 drawn into depth, normal or base.
- Opaque parts drawn after pass 4.  Today opaque scenery after the first shadow never gets any light effect, because it is drawn over the composite.  A3's stages settle that: keep opaque in stage 1.
- One pose for the picture and another for the shadow map.
- Reordering that loses which actor a shadow packet belongs to.
- Room normals smoothed over hard edges: the occlusion would leak round every corner.  Better too hard than too soft.

## L9. Settings wanted

| key | values | default |
|---|---|---|
| renderer.ao | 0 .. 100 | on, if it holds on the new base with its normals in all the places of GFX.md; until then 0 |
| renderer.light_quality | small, full | full; small below a card yet to be fixed |
| renderer.shadows | 0 .. 100, as today; `shadow_angle` and `shadow_azimuth` are no longer read (the lead decides) | *open*, after L5 is tried |
| renderer.bounce_light | 0 .. 100, figures only, see L6 | 0 |

## L10. Not tried, or not known

- All of L5.  First thing to try on the new base, since feet in the dark depend on it.
- That scenes with projected shadows show two today is read in the code, not seen.  To look at: cf0840, cf1090, cf1821, cf1861.
- Places of GFX.md that were not judged: cf1210, cf1710, cf2020, cf2450, cf2560, ev2561, and cf9002 and cf9021 (another fight stood in).  cf0310 is the white hall, not a dark corridor; dark rooms are cf0811, cf1760, cf0870.
- Shadows painted into textures.
- ev2110: there the prototype could not tell figures from the room.


## L11. Built (2026-12-25, builds lt1 to lt6)

- **Shadows** (`eg_light.cpp`, `eg_layers.frag`, `eg_shadow.frag`): as L5, but the soft edge is not scattered samples: each silhouette is taken apart into four layers by height, and each layer is read from the
  mipmap that fits its distance.  No noise, nothing to remember.  Strength at 100: half of light 0, up to 62 % for alpha 80.  0.12 to 0.14 ms for 2 to 3 figures.  Kinds 5 to 10 are ours too.
- **Occlusion** (`eg_light_ao.cpp`, `eg_ao*`): as L4 with the base's normals, 800 lines at most.  A figure leaves itself alone, not the others.  Cutouts take half.
- **Bounce light** (`eg_ao_lay.frag BOUNCE`), for figures only, and **glow** (`eg_glow.*`) round what glows by these names or is brighter than its texture: ENGINE.md "Light".
- **What glows** (`eg_light_names.cpp`): names first (glows from 60 on; ceilings, walls, floors never), then evenly painted at 120 or more.
- Pictures between two steps: `Frame::cams` has the camera of the moment.  Mean error on the bridge 1.55 with both, 1.52 without.

## L12. The light out of the paint  [2026-12-28, eg_paint.cpp]

L5's "straight down in most rooms" gave a spot under the soles nearly everywhere.  L2.1 says there is no way back from the paint to the lamps; for one
direction round one place there is:
- The room's opaque triangles, as they come with the pictures (a door or lift that moves is left out), in a tree of boxes; their paint in bits of about half a metre.
- Round a place, 1 m over the floor, the 420 bits that count most of those that can be seen from it within 14 m.  (Seen: strips have no front, so a bit's front is the side that is seen.)
- Some 150 lights are tried, 27 degrees over the horizon and more: suns, and lamps 3 and 8 m away.  For each, what every bit would get: how it faces the light, with
  rays for what stands between.  So shadows that are painted on a floor count as much as walls that face the lamp.
- Out of the paint and out of each light's gift goes what needs no lamp: floors, walls and ceilings apart by themselves, corners darker.  The part of what is left that the light explains (r2)
  gives its weight, (1 - r2)^(-n/2) with n at most 45; the answer is the weighted mean of all directions.  One clear light: its direction, long.  Many that fit alike: short, so little lean.
- Places lie on a grid of 2.5 m and are found when a figure first comes near, between them it is blended.  [measured: 10 to 17 ms a place, 30 ms for a room of 6,500 triangles, on a thread of its own]

[seen] The catapult (lit from its bright far end), dock, park, restaurant, shuttle, infirmary, the simulator's street, ev1080, fights in cf1090 and cf9014.
The best single light explains 56 to 89 % in the shuttle's dock, the street and the restaurant, 10 to 30 % on the Elsa's bridge and in the infirmary.
What it can not do: light that is only in the textures (tried 2026-12-29: reading them as well turned too many rooms on thin evidence; the one room that needs it is told by hand, ENGINE.md "Light"); two lamps of the same strength give the direction between them.

A room's blocks come with the camera already in their matrices, so taken out again they differ by its rounding.  A block has moved (a door, a lift) only from 3 cm or
0.006 of a turn on (`Stays`).  Until 2026-12-29 any difference counted: in v0.1.51 most of a room was taken for doors after three turns of the camera, and the
direction fell back to the standard one.  [seen] The Elsa's bridge, hall, park and dock from four sides: one direction each, away from the lit side.

## L13. Figures under that light  [2026-12-29, eg_figure.*]

- The game lights a figure by three lights and an ambient; in most rooms the strongest hangs straight overhead.  That one is turned to where the figure's shadow falls from
  (L12).  The pixel takes the ratio of what it gives there to what it gave: textures, painted shades and the author's colours stay.
- With the light behind them (ev1020's ruin) figures went dark on the side that is seen, which the author had lit.  So what looks at the camera gets at least what it had,
  and the whole figure goes up with it.
- The shadow maps are there already: the figure, and who stands beside it, take the light away where they are in its way (24 places over 3 to 6 cm, always the same: no noise), on cloth
  by four fifths, on skin by half, on faces by two fifths: the models have few corners, and hard shadows on them were blotches. What the light raises
  fills only the room left under white (0.96), with its colour kept: bright skin had gone flat white.
- Hair, metal, leather by their names (`eg_light_names.cpp`): a strand's highlight, a hard one, a broad one.  Models from mods keep their own (`eg_kind.*`).

## L14. The light of the effects  [2026-12-29, eg_effect.*]

- What the game adds onto the picture (spells, shots, explosions) is gathered into up to eight lights where it stands, and laid on by each surface's own colour.
- A room's own lamps glow the same way, and their light is painted on the walls already.  Time tells them apart: a light counts when it begins in sight, for some seconds.
- The hue stays, however much there is.  [seen] The yard's fight, the light switched every second picture: the sword lights the gun, the enemy and Shion; nothing goes white.

## L15. The lit air  [2026-12-29, eg_beam.*, eg_paint.cpp]

- Rooms have almost no lamps as models (the game's cameras look down), so the beams come from the paint: a bit of air (75 cm) takes the light of what lies straight under it
  (to 12 m) and beside it (to 2.5 m), where that is painted lighter than four fifths of the room's floors or walls, and light at all (from 0.15 on, whole at 0.5).  54 x 18 x 54 m round the camera, on a thread.
- A room whose air is lit all over would lie under a veil: the strength goes down with the share of the air that is lit (2 % and less: whole; the park 0.5 %, corridor
  1.5 %, hall 6 %, Elsa's bridge and hold 8 %, dock 17 %).
- 32 steps along the line of sight in a small picture (540 lines), laid on by depth; 2,600 motes of dust in a box of 14 m, seen only where the air is lit.
