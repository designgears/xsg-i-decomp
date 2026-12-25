# The engine (RENDER2)

Design only; nothing here is built yet. Led by Base. Light, Picture and Surface write RENDER2_LIGHT.md, RENDER2_PICTURE.md, RENDER2_SURFACE.md against part A.
State: **part A is version 10 (2026-12-24; what changed is in A9)**, meant to be objected to. Parts B (inventory), C (reasons), D (high frame rates in the code), E (order of work) follow below as they are done.
"Measured" = from recordings of the running game; "read" = from src/; everything else is a plan or an estimate and says so.

---

# A. Interfaces, version 10

## A1. Decisions the rest hangs on

1. **Models are taken at the model library, everything else at the packets.** `nml_packet_add.c` sees every model part with its context (read): model, block and
   material by name, texture set, matrices, light sets, camera, actor slot. One hook there replaces 2,000 to 12,300 VU1 batches a picture by 57 to 256 parts (measured, 17 scenes).
   Effects, shadows, 2D, fonts and films stay GIF packets in the same ring, in the same order; we follow the GS's *registers*, never its *memory*.
2. **Video memory becomes a directory of names.** Per 256-byte block: which image (or which picture of ours) lies there. No pixel is stored in it.
3. **A picture is drawn by one engine.** `renderer.engine = classic | new`; never a mixture inside a picture. What the new one cannot draw yet sends the whole picture to the
   classic one (and is counted). `both` sends both descriptions through the ring, so one recording feeds both and is compared.
4. **Two processes, the game in 32 bit** stay. With parts instead of batches the crossing is small (estimate 0.1 to 0.5 MB a picture instead of 3.7 to 11 MB measured).
5. **The game says at each step what is, and what the next step will be if nobody intervenes** (A5). Where the view's next is known the picture is made between the two, without a step of delay; where it is not, between the two last steps (A5).
6. Granite stays as the device layer, seen only by the base. Forward scene pass with thin side targets.

## A2. What the game sends (new message kinds in today's ring, `gpustream.py` records them unchanged)

**As built** (`eg_ipc.h`): a part carries the constants of its VU1 program (quadwords 962 to 1023) and its matrices as VU1 memory holds them when the stream reaches the part, not rebuilt from the game's structures; `EgLights` and the drawing fields of `EgPart` below are read out of them, next places and materials come as further messages.

**The engine alone** (`EG_ALONE`): with `renderer.engine = new` the game runs no VU1 program of a model and sends no batches; a model's texture set is named (`EG_LAY`) instead of uploaded, and what has not been drawn for ten seconds is dropped (`EG_FORGET`). xsg-gpu makes neither the GS nor the classic layer before somebody needs them. A picture with something large missing asks for everything back through shared memory (`GpuSettings.classic`); the GS then starts with the registers as they stand, and ours stays up until its first picture. `debug.engine_alone = 0` sends everything all the time, for comparisons.

**Side targets** (A4) are filled by a pass of their own before the picture, not by the picture's own pass (`eg_side.h`): exact stays the same to the bit, and all of them are there before the first draw.

All fields 32 bit, matrices as rows as the game has them. Assets go once, when first drawn, and again when their content hash changes.

```c
EgStep     { u32 step, vblank, vblanks;      /* how long this step lasts: 2, seldom 1 or more */
             u32 flags; }                    /* CUT (the view does not follow on), HELD (paused), NO_FORECAST */
EgModel    { u32 id, hash[2], bytes; }       /* + the model as in its file: blocks, VIF chains, matrices */
EgTexSet   { u32 id, hash[2], bytes, name; } /* + the texture set as in its file; name = crc of the disc path, 0 unknown */
EgCamera   { u32 id, view_port, flags; float world[4][4], proj[4][4], pos[4], fov, near_, far_; s32 scissor[4]; } x 2   /* now, next */
EgLights   { u32 id; float dir[3][4], col[3][4], ambient[4], point_pos[3][4], point_col[3][4]; float fog_col[4], fog[4]; }  /* world space */
EgObject   { u32 key, gen, kind, slot, parent_key; u32 model, texset; u32 flags;
             float place[2][4][4];           /* now, next */
             u32 joints, joint_at[2];        /* matrices in this step's buffer: now, next */
             u32 shadow_kind, shadow_alpha; float height; u32 map_parts[2]; }  /* what the script decided about its shadow (Light, L3) */
EgPart     { u32 object, block, camera, lights; u32 family, row;   /* s_nProgType 1..7, row of s_aUcodeTbl: which VU1 program it was */
             u32 stage, cls, material, culled;    /* 0; outside the view; hidden by a script (never drawn) */ float mul[4], alpha, spec, uv[2][2], morph[2][4], refl[4]; }
EgStage    { u32 stage, source; }            /* the packets that follow: see A3; source = which function made them */
GIF        as today                          /* prims, uploads, copies, films */
```

- `key` names the *thing*, not the draw: kind (actor, room, map unit, stage, effect model, card, menu) + number + the parent's; `gen` counts up when a slot is taken again.
  A part's identity is (key, gen, block). It holds from step to step and while the thing is culled.
- `material` indexes a table made with the asset: block name, material name (the game's own words: `lenz`, `eye`, `ten`, `kabe`), GS blend, flags, sky kind, and what Surface adds.

## A3. Stages and classes

Stages are the game's own order (read, `nmlModelFlushSub`, `nmlModelFlush`, `xglRenderMove`); the base never reorders across them:

| stage | what | made by |
|---|---|---|
| 0 CLEAR | clear | xgl_render |
| 1 OPAQUE | rooms, figures, second strips (shine, environment) | nmlModelFlushSubNonAlpha |
| 2 SHADOW | actors' shadows, projected and drop shadows | ACT_DrawShadow, nmlModelRender{Texture,Circle,DropCircle,Drop} |
| 3 EFFECT | particles, beams, effect objects | sefDrawEffect |
| 4 BLEND | glass, light cones, hair edges, refraction | nmlModelFlushSubAlpha, nml_filter_set |
| 5 POST | captures drawn back, defocus, fades, transitions | nmlFilterSetBufferRender, GameDefocus, nmlModelFadeDoit |
| 6 INTERFACE | text, windows, radar, menus, minigames' 2D | final callbacks, xglFontFlush, end_print, ew_* |
| 7 FADE | the global fade, over 6 | xglRenderGlobalFade |

Class of a draw (`cls`, 4 bits): opaque, cutout, blended, additive, subtractive, shadow, refraction, sky, interface, post. Flags beside it: glows, glass, figure, face, no-cast, no-receive.

## A4. Targets of the scene pass (at the scene's own size `W x H`, any size, not 448 x N)

| target | format | written by | holds |
|---|---|---|---|
| colour | RGBA16F; RGBA8 for "exact" | all | **encoded** values as the game blends them (Picture's point 5), 1.0 = 255; alpha on the GS's scale / 255 |
| depth + mask | D32F_S8 | opaque, cutout | larger is nearer, Z / 2^24; stencil bit 7 = the GS's top alpha bit (DATE, shadow marks) |
| base | RGBA8 | opaque, cutout | texture colour before any light; a = class and flags |
| normal | RG16_SNORM | opaque, cutout | world space, octahedral; second-best normals are marked in `flags` |
| motion | RG16F | opaque, cutout | where this point was **drawn** in the last picture *presented* (forecast error included), pixels, without jitter; NaN = seen for the first time, or put somewhere else |
| object | R16_UINT | opaque, cutout | index into this picture's object table (picking, outlines, "is it the same thing") |
| share, then cover | RG8, one image | opaque, cutout; after pass 4 cleared and written by blended, additive | **share** (Light, L3): the part of this pixel's light that is ambient, and the part that is light 0, both times (1 - fog); glowing and sky 0. **cover**: how much of the pixel is theirs: blended, additive. They may write `motion` as well once effects have a source of their own (slice E); until then theirs is the surface's behind |
| shine | R11G11B10F, only with HDR | flag *glows* | light beyond white |

Only what someone asks for is attached (a pipeline variant per set). At 3440x1440 with everything: about 180 MB, and 33 more with the margin below; today's renderer has 900 MB on the card.

**Scenery normals.** No room has any (Light's count: 181 rooms, 2.5 million triangles). The base makes them when a model arrives: welded corners, smoothed below about 40 degrees,
rather too hard than too soft. Rooms' light is painted into vertex colours; `base` is the texture alone, and colour / base gives the paint back where there is no fog.
What glows is found when the model arrives, by Light's rule (painted evenly at 120 or more, or a telling name at 60 or more, and a short list), and stands in the material.

### The margin (Light, L4 "In motion")

Occlusion jumps when what makes it leaves the picture. So the scene may be drawn wider than it is shown.

- `View.margin`: 0 to 10 % of the shown size on each side, a number per view. Default 5 where occlusion is on, **0 in exact**, and 0 for windows inside the picture (the game's sub views).
- **All targets have the wide size**, because one pass writes them: `T = shown + 2 m`, `m` in whole pixels of the scene, `m = round(margin x shown)`. The shown rectangle is the window (m, m) to (m + W, m + H).
  `SceneState.size` stays the *shown* size W x H, whole pixels: `round(window x r)` for each axis; `SceneState.shown` says where it lies.
- **Sub views**: `SceneState.views` has the rectangle of every view in the picture, inside `shown`. A filter never reads across from one into the next (Picture).
- **Empty margin**: its depth is cleared like the rest (0, the far end), and nothing writes depth without colour there, or anywhere in stage 1. So depth > 0 says that something was drawn; Picture repeats the last
  sample inside where it is not, or the picture would get a dark rim.
- **Projection**: made for the shown rectangle, then the jitter (in shown pixels), then widened by T / shown. So the jitter means the same with any margin, and no point of the picture moves by it.
- **Motion** is in shown pixels and a difference, so it knows nothing of the margin, even when that changes. **Picking**, outlines, scissors and whatever the game gives in screen positions count from the shown rectangle.
- **Who draws there**: stage 1 everywhere. Stages 2 to 4 are cut to the shown rectangle and 8 pixels more, for filters. Captures, stage 5 and all after it know only the shown picture.
- **Who reads there**: Light everything, but it writes light only for the shown rectangle and those 8 pixels, and lets occlusion go softly toward the outer edge. `picture::Resolve` gets the shown rectangle and may
  read up to `min(m, 8)` pixels beyond, no further (it needs 4 to 6); its history has the window's size and no margin.
- **The game does not know of it**: no wider camera, no wider `wide_w`, no screen position. What it leaves out is sent all the same, as today's `GPU_NATIVE_CULLED` in small: `EgPart` with `CULLED` and the reason
  (outside the view; hidden by a script). The base tests those *outside the view* against its own wide view and draws them; what a script hides stays hidden. The same is needed without any margin: between two
  steps the third-person camera turns by up to several degrees and sees what was outside at the step.
- In cutscenes the rooms often end where the original's picture does. There the margin is empty, as far away, and Light treats it as open.

| at 3440 x 1440 | targets | pixels | memory | time |
|---|---|---|---|---|
| margin 0 | 3440 x 1440 | 4.95 million | 160 MB, 180 with `shine` | - |
| **5 %** | 3784 x 1584 | 5.99, **+ 21 %** | **+ 33 MB** | filling stage 1 and Light's half-size copy, at most + 21 % of them: below 0.1 ms (estimate, today's scene pass takes 0.45 in the street) |
| 10 % | 4128 x 1728 | 7.13, + 44 % | + 70 MB | below 0.2 ms (estimate) |

(Memory computed from the formats of A4, 32 bytes a pixel. Light's trace itself, 0.7 ms, does not grow: it is made for the shown rectangle only.)

## A5. Time: one contract for Picture and Base (answers Picture's c and e)

- **Can the logic step every vblank? No, not as a switch.** `FLAG_FRAME_60` only drops the wait for the second vblank (read, `xglRenderSyncMove`; its other uses are debug aids).
  Everything counts steps, so the game would simply run twice as fast.
- **But the next step can be known.** Poses are curves read at a `float` frame (`JNT_startProduction(.., float)`, `FCV2_getValue(curve, float)`), and `ANM_update` moves the clock on
  *after* the pose was taken: when a step ends, the time of the next pose already stands in memory. The same holds for cutscene cameras (`TCAMERA_transMPack(.., currentTime)`).
- So each step sends **now** and **next** (A2). A picture for the moment t is drawn at `now + (t - t_now) / step`, by the screw motion we have today, and needs no waiting for the
  real next step. When that comes and differs (a button was pressed, a script cut in), the difference is let go over a few pictures, per object.
- Next is *exact* for what runs on curves, *extrapolated* for what the logic pushes about (the player, enemies walking). A cut inside the curve is seen beforehand and ends the interval.
- **One moment for a whole view, decided by its camera** (measured, D). `EgCamera.flags & NEXT_KNOWN`: it stands, runs on a curve, or is the third-person camera: the view is drawn
  between now and next, 14 ms. Else (the game's own field camera while it swings): the whole view, figures too, is drawn between the two last steps: right by construction, one step later, some 47 ms.
  Never a mixture, or feet slide over the floor. Between the two ways the moment moves over at most a tenth faster or slower than time, never backwards; at a cut at once (Picture's pacing does it, P9).
- **The leader is forecast by the game's own rules, not by going straight on**: her place by her velocity; her heading by the game's (3/8 of the angle left to `aim_angle` each step, exact in all 243
  steps looked at: a quarter in `GameCfPlayerMove`, then a sixth of the rest in the actors' update; `aim_angle` stands in memory); her pose from the curve at the clock that is already set. Only what is left is extrapolated, bone by bone as a screw, never vertex by vertex.
- **The third-person camera is no forecast but a computation for the moment** (measured, D): the direction from the mouse as it is now; its coming round behind her (`follow`) worked out for the moment too,
  since at a step it starts and stops at its full 1.6 degrees and carried on that moves the room by 30 to 50 pixels; **its distance never carried on**, but by `freecam.c`'s own rule. For that the step
  sends the table `reach` for where she will be *next* as well as for now. Only the point it turns round is forecast, with her place.
- **Two marks, at their own times**: *first-seen* for an object that is put somewhere else, *cut* for a view. In cf0230 she is set down elsewhere four vblanks before the camera follows (Picture): with
  the cut alone she would fly through the picture.
- Picture's proposal otherwise stands: three clocks, the moment is the one it will be *seen* at, camera and mouse last. The base offers
  `Moment(double t) -> SceneState` (all matrices at t, plus those of the last picture presented) and does nothing about pacing itself. It has no side effects and may be called
  twice for one picture; `Presented(state)` alone moves `prev` on, so a picture that was dropped never becomes "the last one".
- `prev` is the state **as drawn**: matrix, joints, morph, texture offset. A correction under way is therefore ordinary motion. An object that is put somewhere else (door, cut of
  a pose) does not glide: it is marked first-seen. `Object.flags & CORRECTING` tells while a difference is being let go.
- A difference is let go in 50 ms for the player's figure and 150 ms for others, as numbers that can be changed (Picture): slower would give the gain away again.
- What feeds on earlier pictures (trails, stage 5 captures) goes by **time**, not by picture: its strength for a picture is `1 - (1 - a)^(dt / step)`.
- Snapshots per identity, not packets: yes. Effects and 2D arrive as packets, so they are matched and moved as today (`Match`, `At`) until their stage has a source of its own.

### When a picture can be shown

Today a finished picture waits twice. The game builds it right after reading the pad, waits for the second vblank and only then sends it (read, `xglRenderMove`: `xglRenderSyncMove`
stands between building and `xglPacketSend`); and it draws into the buffer that is *not* on display, so it is seen from the next flip on: two vblanks after its data was complete
(measured: batches and DISPFB name different buffers in every picture). That is about 66 ms from the pad to the screen, and `frame_rate` adds its 40.
The new engine takes a step's data the moment it is built (at `xglPacketMove`) and has no second buffer to wait for. What is left is the step's own computing (a few ms), the picture's,
and the screen's. The step's computing is **on average** below 4.3 ms in the field, 5.3 in a fight, 5.9 in ev1020: that is all the CPU time the game's process
used per step, sound and packets included (from the shares in NATIVE_RENDERER.md, 9). How much it varies by the clock is measured in slice 5; a step that comes late is bridged by the last forecast. **Sound and vibration keep the game's time**: with the picture 61 ms earlier than today, 98 against frame_rate (Picture's model), their distance to it
changes. The sound's queue is to be shortened by as much as it can bear, and hits, steps and lips are checked in slice 5. For Picture: `t_now` of a step is the time its pad was read plus one fixed small offset, not the vblank.

## A6. What each part owns, and the calls between them

```cpp
struct SceneState {            // made by Base for a moment, const for everybody else
  Extent size; Rect shown;     // size: what is shown; shown: where it lies in the targets, which are wider by the margin
  Span<ViewRect> views;        // every view in the picture: rectangle, camera, margin
  float2 jitter;               // Picture's, in shown pixels; never in motion or in SceneState.prev
  Span<Camera> cam, cam_prev; Span<Object> obj; Span<mat4> joints, joints_prev; Span<Part> part; Span<LightSet> lights;
  Targets t; bool cut; double seen_at; };
```

| order | pass | owner |
|---|---|---|
| 1 | new assets: meshes, normals, textures | Base; Surface decides what an image becomes |
| 2 | shadow maps from the same parts: `DrawParts(cmd, view, filter, Depth, against)`, at the drawn pose; `against` = a second depth to test with | Light, with Base's draw call |
| 3 | stage 0, 1 into all targets | Base |
| 4 | `light::Resolve(cmd, SceneState)`: occlusion, contact, shadow, bounce; writes colour only | Light |
| 5 | stage 2 (without the objects for which `light::Draws(object)` says yes, kinds 5 to 10 included), 3, 4 | Base |
| 6 | `picture::Resolve(cmd, SceneState) -> colour, depth`: anti-aliasing, upscaling to the window; the depth is one value a pixel at the window's size, of the nearest surface, without jitter | Picture |
| 7 | stage 5 at the window's size. From here on nobody reads `Targets.depth`, only the depth of pass 6 (defocus, markers, outlines) | Base |
| 8 | stage 6 and our own interface at the window's size, 7 over both | Base, UI |
| 9 | `picture::Present`: HDR, dither, the screen | Picture |

- **Images** (Surface, S4): `ImageKey { u64 texels, palette; u16 w, h; }`, by content, so it does not depend on where the game put them.
  - *Models*: decoded once, when the set arrives with its model, on the asset thread. **The image is the rectangle CLAMP names** (99.8 % of 51,955 materials name one), not the size TEX0 declares and not
    what a part happens to show; the 96 others take the whole size. Decoding is a function of the file's bytes: uploaded as CT32, read as T8 or T4.
  - *A model without a set* (the Xenocard models and a few more) draws with what was uploaded last, on purpose: `EgPart` says so, and the directory names the set at the part's place in the stream.
  - *Packets* (effects, 2D, fonts): the image is the upload seen through the draw's format; the draw has its own coordinates in it.
  - *What changes in every picture* (films, captures, the band of `game_bg_draw_type.c`) is told by its source and gets no key.
  - `surface::Get(ImageKey, source) -> slot in the bindless table`. Coordinates in the shader are 0 to 1 inside the image; alpha is 255 = 1.0, or 2.0 by a bit in the material; the original's size is
    known for "exact" only. One number a view biases the mipmaps (Picture's jitter).
- **Models of the player's, later** (Surface, S7): before a mesh is made the base asks `surface::Model(hash, bytes) -> bytes` once. Today it gives back what it got. A replacement keeps the block's
  joints and names, for the game hides and shows blocks by name.
- **Captures** are pictures of ours at the window's size and width, named in the directory where the game copies them.
- The alpha test is one function in the fragment shader, `Cutout(alpha, ref, footprint) -> coverage`, in a file of its own that Picture may replace (alpha to coverage).
- **Read back**: the snapshot's JPEG (`xgl_jpeg.c`) gets our picture brought down to 512 x 448; it may be slow.
- One bindless table of images, one buffer each for objects, parts, joints, lights; a draw is an index. Light and Picture read the same buffers.

## A7. Rules that keep it one engine

- No pass reads or writes GS memory. `renderer.native = 0` stays as it is, with paraLLEl-GS, as reference.
- Every enhancement off = "exact": colour RGBA8, stage order and rounding as the game's; compared with native 0 within a tolerance per pixel, not byte for byte.
- **Colour and fog across a polygon** (decision of the lead; found by Effects, BRIGHTNESS.md D: 1.8 % of a picture of cf0520 off, 0 % with it). The GS interpolates only texture coordinates with
  perspective; vertex colour and fog go straight across the screen. **Exact does as the GS does** (`noperspective`), visible wedges included; **the enhanced look does it with perspective**.
  - The switch is a variant of the pipeline, not a branch: two builds of the shader, chosen with the look. "Exact" has pipelines of its own anyway, because of its colour format.
  - It holds for what the PS2 worked out at the corners: colour (lit colour of figures too), alpha and fog. Normals, motion and Light's `share` are ours and always go with perspective.
  - **Cut polygons.** The game's programs never cut, they drop the triangle; only the third-person camera has cut ones (`gs_bridge.cpp` `WholePacket`). There the new corner gets its colour in clip space,
    that is with perspective, and the GS goes straight from corner to corner of what is left. A card that clips by itself keeps the straight line of the *uncut* polygon, which means nothing once a corner is
    behind the eye. So in exact the base cuts such triangles itself, by the same six planes, with fog worked out anew at the new corners, before the card sees them. Enhanced leaves it to the card.
- Pictures between steps take the same path as those at a step. There is no second renderer for them.
- What the sections ask to keep possible (L8, P10, S11), as rules: an image never depends on the draw that shows it; no texel sizes in shaders but in "exact"; no image or object index in
  anything that outlives a picture (a recording, a cache, a history: those keep keys); nothing blended is written into depth, normal or base; no opaque part after pass 4; nothing is
  drawn into the scene without class and motion, or after pass 6 with the scene's own depth.

## A8. Open, please object

1. (settled with Picture: anti-aliasing comes before stage 5.)
2. (settled with Light: `base` without the paint; `share` in `cover`'s place until pass 4.)
3. (settled with Surface: the view is enough, and a bias of the mipmaps a view.)

## A9. Changes

- v2: depth as a second result of pass 6; `prev` = as drawn and as presented, `Presented()`; CORRECTING; trails by time; `Cutout()` replaceable; room for the motion of effects.
- v3: images are windows of texels; a step is taken when it is built, not at the vblank or the flip.
- v4: Light's section taken in: `share` in cover's place, shadow fields of an object, `against`, glows by rule, normals for all rooms; correction times; sound's distance to the picture.
- v10: the third-person camera measured: 14 ms hold; follow and distance are computed for the moment, `reach` is sent for the next place too.
- v9: the margin (A4) and `culled` parts; shadow maps first of Light's work.
- v8: how colour and fog are interpolated, in exact and enhanced (A7), and who cuts polygons at the near plane.
- v7: the leader forecast by the game's rules; first-seen and cut as two marks; how fast the moment may move over.
- v6: next is used by view, not by object: measured, the game's swinging camera cannot be extrapolated.
- v5: Surface's section taken in: an image is CLAMP's rectangle, decoded when the set arrives; models without a set; read back; alpha and coordinates of images; `surface::Model`; the sections' lists of what must stay possible, as rules (A7).

## A10. Settled between the sections

| question | decision |
|---|---|
| Light wants a target `share`, Picture wants `cover` | one image, first the one, then the other (A4). They never need each other |
| Occlusion without a history (Light) under a jittered scene (Picture) | yes: its pattern stands on the screen and is cancelled in the same picture; what the jitter moves is Picture's to take |
| Who says what glows: Light spares it, Picture lets it shine in HDR | one flag, set by Light's rule when the model arrives. Occlusion goes by the flag; how far it shines is a number of Picture's |
| Shadows of kinds 5 to 10: today the real ones and the game's are both seen | the object belongs to one of them: `light::Draws(object)` decides for all kinds, the base then leaves out stage 2 for it |
| Light's second depth and maps with figures at another pose than the picture's | not possible: `DrawParts` takes the poses from the same `SceneState` |
| Rounding to 8 bits: "exact" needs it, Picture and HDR must not have it | the format of `colour` is the switch, nothing else. Every pass is written for both |
| Mips and coverage of cutouts (Picture, P4; Surface, S5) | both are kept: Surface scales the mipmaps' alpha, `Cutout()` gives coverage. For fences and lattices only the second helps |
| Is an image the part's window or CLAMP's? (Base against Surface) | CLAMP's: Surface is right, or no file could be named after a texture |
| Two lists of what a material is (Light: glows; Surface: skin, glass, writing) | one file, `material_kinds.h`: file, artist's name, kind. Names only. Surface owns it, Light adds to it |
| The network of the menus' portraits for all textures (Surface, S6) | the lead's word. The base does not care: a better image takes the slot of the first |
| `renderer.shadow_angle`, `shadow_azimuth` no longer read (Light) | proposed to the lead: they are settings of the owner |

---

# B. Inventory: what still reaches the picture through paraLLEl-GS

How: 17 recordings of the running game (`.work/perf/cap`, modern interface), 748 pictures of two vblanks taken apart (`.work/tools/r2inv.py`, `r2kind.py`), and a few samples of
Xenocard and the casino by `r2sweep.py`. The wide sweeps over all rooms and events (`r2sweep.py fields | events`) are written but got no game slot, so "over the fields" means these six. No game ran for the recordings. The share is of pictures, "area" is how many times 512 x 448 the kind covers when it occurs. Kinds are told apart by GS state,
so a rare thing may sit in a neighbour's row.

**A picture in numbers** (mean)

| | VU1 batches | model parts | textures sent | ring data (GIF) |
|---|---|---|---|---|
| fields (6, 218 pictures) | 5,897 | 115 | 2.6 MB | 4.5 MB |
| cutscenes (6, 354) | 5,277 | 147 | 3.4 MB | 5.8 MB |
| fights (5, 176) | 9,525 | 194 | 3.3 MB | 6.0 MB |

ev2110 has **no** native batch at all: all 7,890 VU1 runs of a picture go through programs without a native form and are redrawn from their screen vertices.

**By kind**

| kind | fields | cutscenes | fights | area | made by | the modern interface |
|---|---|---|---|---|---|---|
| clears of colour, depth, alpha | 100 % | 100 % | 100 % | 5 | xgl_render, nmlFilterSetFrameAlphaClear | - |
| models by VU1 programs without a native form (sets 1, 3 to 6, some of 0) | 72 % | 77 % | 42 % | 0.2 to 1.9 | nml_packet_add | - |
| shadow volumes (figures' limbs, in the alpha bit) | 94 % | 16 % | 0 | 0.2 to 1 | ACT_DrawShadow kinds 3, 4 | - |
| round shadow (fan) | 27 % | 49 % | 0 | 0.01 | ACT_DrawShadow kinds 1, 2 | - |
| round shadow under fighters (textured) | 0 | 15 % | 99 % | 0.03 | nmlModelRenderDropCircle | - |
| projected shadow: work buffer, then laid on the room | 0 | 13 % | 0 | 1.3 | nmlModelRenderTexture / Circle | - |
| effects | 98 % | 9 % | 93 % | 0.2; 25 in ev2450 | sefDrawEffect, m_ef_* | - |
| defocus: the picture over itself, 1 to 7 sprites | 42 % | 66 % | 12 % | 1 to 7 | game_defocus.c | - |
| refraction, stealth: picture copied and masked | 0 | 10 % | 0 | 9.7 | nml_filter_set.c | - |
| cross-fade with an earlier picture | 2 % | 4 % | 0 | 1 | nmlFilterSetBufferRender, transitions | - |
| fades | 3 % | 2 % | 1 % | 1 | nmlModelFadeDoit, xglRenderGlobalFade | the interface fades with it |
| light rays, glass strips queued into the flush | 0 | 31 % | 0 | 0.1 | nmlModelDirectSend: unit6003 and others | - |
| radar | 75 % | 0 | 0 | 0.1 | game_radar.c | now replaced (these recordings are older) |
| cursors, numbers in fights | 0 | 0 | 68 % | 0.01 | e_battle_win_open, ov01/menu.c | all but the ring at the feet |

**Minigames, menus, films** (`r2sweep.py rooms`, few samples)

| | what the GS gets | the modern interface |
|---|---|---|
| Xenocard | 16 parts of the table and cards, 6 full-screen blur sprites; the original's text and cards 152 sprites | text and controls gone, cards stay |
| casino | background of 2 strips, sprites; walking about in it 40 parts and the radar | only the help is ours |
| title, films | whole pictures as uploads: 900 of 16 x 16 at the title | title ours; films stay |
| robot game, save, shop, menus | **not sampled**: no game slot this evening | replaced (shop, save, menus), the robot game's display too |

**What decides about the memory** (`r2dir.py`; replays every upload, copy and drawn-into buffer as names only)

- 3.7 MB (walk) to 11 MB (boss fight) cross the ring a picture, native batches included; 98 % of the textures are ones sent before (NATIVE_RENDERER.md).
- By declared size, look-ups seem to mix images; **by the texels really read, 99.7 % lie in exactly one upload**, 0.3 % in several of one layout, none in a mixture, none in an unknown
  place (ten scenes, 2,964,207 look-ups of native batches). Packets: one upload, or a whole picture of ours. My test counts some 1,100 a fight's recording as mixed: all of them read the
  448 lines of the captured picture at its lower edge, where the test rounds up to 464. The engine stops at the picture's edge.
- Some 95 % are uploaded as CT32 and read as T8. A scene uses 700 to 1,250 different images since the start of the game. Palettes come from an upload, but for 36 look-ups on the title.
- **Geometry does not change in memory** (`r2static.py`, 4 recordings with draw keys, 7,000 to 11,000 different draws each): no colour, normal or texture coordinate ever; places only
  in 58 to 127 draws of figures, which is the faces' morphing (sent as weights in future), and one draw of a room whose address was used again. All of a scene is 36 to 52 thousand vertices: 3 to 4 MB, once.
- Local copies are always of pictures of ours. The game reads the GS back in two places only: snapshots (`tya.c`) and the JPEG of the old save picture (`xgl_jpeg.c`).

**Who writes packets.** 48 of 371 source files; 13 of them through one door (`nmlModelDirectSend`), text through one (`xglFontFlush`).

---

# C. Reasons

## C1. Where the drawing is taken

| | gain | cost, and what speaks against it |
|---|---|---|
| all at the calls of the libraries (as the other port does) | meaning of everything | 48 files to be rewritten and kept matching the PS2 build; nothing to show until most is done |
| all at the packets (as today) | one place, complete | 45 to 75 times as many pieces as there are things; no identity, no next step; only screen positions for the programs without a native form |
| at the VIF chains | static geometry by address | the program's constants still have to be guessed from VU1 memory; no names |
| **models at the library, the rest at the packets** | the 5 to 10 thousand batches become 100 to 200 parts with everything known; the rest is complete from the first day | two sources whose order must hold: a MARK in the packet carries it, as today's camera does |

A MARK is reached in stream order, so a part and the packets around it cannot swap places. The part's GS state (blend, tests, fog colour) is what the register tracker holds at that
moment: the library sets it by packets we follow anyway. Later, kind by kind, packets get a source too (`EgStage.source`), first shadows, then effects. Nothing forces that.

What the VU1 work turns into: `family` and `row` say which program of the library a part would have run (51 places in 6 variants). Our C references describe all of them; the shader is written from those.

## C2. No emulated video memory

Tried on the recordings: B, last list. What could still break it, and what is done:

- Something reads texels nobody uploaded or drew: such a look-up is logged, drawn as transparent, and the picture goes to the classic engine in `both` runs.
- The game changes a file in memory: Surface found no texture animated by its texels (movement is an offset), and the recordings no geometry. Checked anyway at every load and, a thirtieth of the drawn parts a step, always.
- A picture of ours read in another format (CT24, depth as colour): seen are CT24 only. Depth as colour is not in any recording; the classic engine cannot replay it either.

## C3. Two processes or one, 32 or 64 bit

- **The crossing is not the problem.** After the change it is 100 to 260 parts and the figures' joints: estimate 0.1 to 0.5 MB a picture, below 0.1 ms.
- One process of 32 bit: the renderer would share 4 GB of addresses with the driver, and a crash of either ends both. No.
- One process of 64 bit: the game keeps pointers in 4-byte fields of structures that lie over the disc's files (they are relocated in place). 189,000 lines to go
  through, nothing to see for it, and every one of those places a chance for a new crash. The logic takes 13 to 18 % of a core now. No.
- What two processes give: the renderer can be tested alone on recordings (our best tool), the licence boundary to paraLLEl-GS stays, a renderer that hangs can be started again.

## C4. Vulkan

Granite stays, for memory, swapchain, pipeline cache and because the reference mode needs it on the same device. Going straight to Vulkan would be 2 to 3 thousand lines (estimate) for no
picture. What speaks against Granite: we patch it. The engine therefore touches it in `eg_device.*` only. Pipelines are known beforehand (family x blend x targets, below 200) and built at the start.

## C5. The scene pass

- **Forward**, because blending in the game's order, two strips with different blends on one surface, and encoded colours leave nothing to a deferred pass. 100 to 260 draws need no culling
  by clusters and no sorting. Side targets give Light what it needs.
- Four blends need care (read off the inventory): `Cs*A + Cd`, `Cd - Cs*A`, `(Cs-Cd)*A + Cd` with A up to 2.0, and `Cd*A` (shadows). In 16F all four are plain blend states, and factors above
  1.0 work, which today stop at 1.0. Clamping after each draw is then missing: a sum may pass 1.0 and come back under a later fade. "Exact" uses RGBA8 and clamps. For 16F: `min(…, 1)` in one
  small pass at the end of stages 3 and 4, or none if nobody sees a difference. To be looked at in slice 3.
- Shadow volumes: the alpha bit becomes the stencil. Same shape, no 24 state changes and reads of the picture per figure.

## C6. What it costs and gives (estimates unless said otherwise)

| | today (measured) | new |
|---|---|---|
| game + renderer, % of a core at 60 vblanks | field 28, fight 36, cutscene 41 | 15 to 25: no VU1 work for models, no second GS, no 6 MB a picture |
| renderer's working set | 370 to 400 MB | 200 to 300 MB: no paraLLEl-GS unless asked for |
| card at 3440x1440 | 900 MB | 300 to 500 MB: targets 180 to 210, two finished pictures and history 80, images 50 to 200 |
| pad to light at 175 Hz (Picture's model, P9) | 75 ms, 112 with frame_rate | **14 ms in third person** (forecast checked: D; one step is wrong after a change, and beside walls), about 47 while the game's own camera swings |

---

# D. High frame rates in the code

The goal is a picture computed for its moment. Three ways, weighed:

1. **The logic at finer steps.** Everything counts steps: 234 counters are called timer, frame, wait or life, among 8,000 increments in the source (counted by name, so a lower bound); motion data has a
   speed per step; the scripts on the disc wait in steps. Each would need its own answer, and the story's timing hangs on them. A change in hundreds of places, with faults that show late. **No.**
2. **Running a step ahead and taking it back** (as emulators do): the step after this one is computed for real, shown, and undone. Exact for everything. It needs a copy of all state, and
   that is not only the PS2's 32 MB but every variable of 371 C files, the fibres' stacks, and whatever the runtime has told the disc and the sound. Two computed steps and two copies a step: estimate 8 to
   10 ms of 33. **Not now**; the way below does not stand in its way.
3. **Now and next** (A5): the game evaluates where its own data says the next step will be. Chosen.

| part of the game | how time enters | next | work |
|---|---|---|---|
| cutscene timeline, cameras from curves | `currentTime += frameStep`, curves at float | exact, also cuts inside the curve | small |
| cameras on splines | float frame | exact | small |
| figures' poses | clock moved on after the pose | exact while the motion stays; blends into a new motion too | one more pose a figure: cost to be measured |
| hair, cloth (EXM) | springs, a state per step | from its last movement | small; it must not be stepped twice |
| the player's place and heading | pad, ground, walls; 3/8 of the angle left | exact but for the step of a change or a contact (measured) | small |
| enemies, people | sequences and scripts | from the last movement; straight walks exactly | small |
| doors, lifts, boxes | per step | from the last movement | small |
| field camera of the game | follows with a delay | **not by extrapolation** (below) | none at first; then `GameCamera` on a copy |
| third-person camera | ours already, for the moment | direction: done (look.cpp). `follow` and distance for the moment, `reach` for her next place: new | small |
| running textures | offset per step | exact | small |
| effects by keys | whole frames, straight lines between | exact, read at a fraction | middle: sef.c's readers |
| particles | speed added per step, slot in a table | place + speed; the slot is an identity | middle |
| effect objects of fights (m_ef_*, 16 files) | each its own | matched by shape as today | later, one by one |
| fades | counters | exact | small |
| minigames | cards, reels, robots: per step | from the last movement | small |
| films | 30 pictures a second | none: shown as they are | - |

**How often is next wrong?** Measured on four recordings (`r2ahead.py`): each batch's first vertex, the last step's way gone once more against where the next step really had it, in pixels of
1440 lines. Only extrapolated: a pose or camera read from its curve would be better, so for those this is an upper bound.

| | steps with movement | a step moves it by (median) | extrapolated, off by: median | 95 % |
|---|---|---|---|---|
| ev1020, figures | 120 | 1.3 | 0.15 | 0.7 |
| boss fight, figures | 49 | 3.9 | 0.01 | 0.02 |
| boss fight, scenery (the camera) | 49 | 0.7 | 0.00 | 0.00 |
| walk, figures | 148 | 10.5 | 2.0 | **26** |
| walk, scenery (the game's camera) | 111 | 22 | **8.9** | **28** |

Step by step the walk says why. She runs under a camera that stands: 15 to 22 pixels a step, off by 0.2 to 2.6. A camera that glides evenly: off by 0.0. **The game's field camera swinging after her: off by 8 to 26
pixels in nearly every step**, and the figures' large errors stand in those steps and where she changes direction (some 10 to 25). So plain extrapolation carries cutscenes, fights and a run, and
fails for that camera. Hence the rule of A5. A better way for it, not tried: call `GameCamera` once more on a copy of its state, with her next place.

**The third-person camera, the way the owner plays** (`r2third.py`, `r2thirdsum.py`, `r2thirdfin.py`; cf0230 and cf0110, four recordings, 4,010 steps). The camera with the mouse as it is and what comes
round behind her worked out for the moment; her place carried on, her heading by the 3/8 rule, her pose taken as the curve gives it at the known time. Pixels of 1440 lines **at the end of the step**,
where the error is largest: it grows from 0 over the step. Mouse at 45, 100 and 180 degrees a second, and short uneven moves as a hand makes them.

| | steps | room: median | 95 % | she: median | 95 % |
|---|---|---|---|---|---|
| runs freely, camera not touched | 732 | 0.0 | 0.6 | 0.0 | 3.7 |
| runs freely, the mouse turns | 552 | 1.0 | 4.3 | 1.9 | 6.9 |
| ... of these by hand | 142 | 0.5 | 5.5 | 0.6 | 5.3 |
| stands, the mouse turns | 499 | 0.0 | 2.0 | 0.3 | 3.7 |
| start, stop, another direction, mouse still | 106 | 6.6 | 15 | 22 | 278 |
| the same while the mouse turns | 30 | 8.3 | 20 | 0.5 | 12 |
| she runs into something (mouse runs) | 44 | 11 | 24 | 1.5 | 11 |
| camera beside a wall, distance carried on (mouse runs) | 110 | 16 | 132 | 18 | 791 |
| ... distance by its own rule, today's table | 110 | **6** | **60** | **7** | **120** |

- **How long after a change**: one step, 33 ms, on the bridge without exception for her. Her body, step by step: start 17, 0.1, 0.1; stop 11, 0.0; another direction 32, 0.2, 0.2; right about 86, 0.0. The room: start 10,
  0.0; another direction 9, 0.0; stop 0.0, 6.5, 0.0. In the street the median is the same, single ones last up to 8 steps: those stand at walls, the camera 0.6 to 0.8 m behind her.
- **What cannot be better**: that one step. The press is not known before it is read.
- **What is not solved**: the camera beside a wall. The table of distances belongs to where she stands, not to where she will be. Hence `reach` for the next place (A5): not tried.
- **What is assumed**: that the curve read at the known time gives the pose the game will have. Read from the code; hair and cloth are springs and will differ a little. Slice 5 shows it.
- With the game's own camera while it swings nothing has changed: about 47 ms.

**Do the 14 ms hold for the way he plays? Yes**, for some nine steps in ten without reserve (89 % of the mouse runs, 92 % of the others: she runs freely or stands). In the step of a change the old way goes on for up to
33 ms and is put right within 50 ms. Beside walls the camera's distance will be off by some 6 pixels, now and then by much more, until the table for the next place is there. The honest account of a press: it waits for the
next read of the pad (17 ms on average, today as well), 14 ms later its answer begins to be seen, 50 ms after that nothing is left of the old way. Today it begins after 17 + 112. The mouse turns the camera
in about 7 ms (P9).

---

# E. Order of work

New files only: game side `port/runtime/eg_*.c`, `port/runtime/eg_ipc.h`; renderer `port/gpu/engine/`. In src/ the hooks sit inside `#ifdef PORT_HOST`: `nml_packet_add.c` (part, model,
textures), `nml_model_set.c` (stages), `xgl_render.c` (step). Today's native*.cpp are not touched.

**Slice 1 proves or sinks the design and comes first**, 2 beside it. Of the other two large doubts one is settled (names instead of video memory, C2), one is half settled (next: D), and
the engine stands without it: drawing between the last two steps is the first half of slice 5.

| | slice | hours | seen on the screen | compared with native 0 | needs |
|---|---|---|---|---|---|
| 0 | Rails: `renderer.engine`, `both`, message kinds, `enginecmp.py` (one recording into both, heat map and figures a picture) | 1 | nothing | the tool compares native 0 with itself: 0 | - |
| **1** | **Parts**: one room and its figures from the library: chains to meshes, VU1 families 1 and 2, images by window, depth, fog | 2 to 3 | the walk room and cf0520 without shadows, effects, 2D | the same pictures with PATH2 draws left out in both. **In exact mode** (A7: colour and fog straight across the screen, or large floors fail without a fault). **Passes if under 0.5 % of the pixels off polygon edges differ by more than 8.** Then once more with the third-person camera close to the floor, for the cut polygons. Fails if parts change in memory unseen, or a program cannot be told | 0 |
| **2** | **Packets**: register tracker, directory of names, prims, captures as pictures of ours, stencil for the alpha bit | 2 to 3 | those rooms whole, with radar, effects, defocus, fades. **First pictures without a GS** | whole pictures, same limit; every look-up named | 0 (beside 1) |
| 3 | The other VU1 families, second strips, environment, refraction, projected shadows | 3 | all cutscenes; ev2110 for the first time from its own geometry, wide and sharp | 17 recordings, then one picture of each event | 1, 2 |
| 4 | Fights whole: drop circles, effect objects, transitions | 1 to 2 | fights | 5 recordings, the opening picture by picture | 3 |
| 5 | Time: first `Moment` between the last two steps, `prev`, early hand-over; then next, by view, and its correction | 3 | 175 pictures a second, at first one step late, then without in cutscenes, fights, third person | at t = a step: the same picture as without; between: every second step left out (`mid_test`) | 1 |
| 6 | Effects with a source: particles and keys with identity and next | 2 | effects that move smoothly | at a step: no difference | 2, 5 |
| 7 | Films, title, minigames, menus' backdrop, save pictures, picking, outlines | 2 to 3 | everything | rooms.c through, all minigames | 2, 3 |
| L | Light: **shadow maps first**, then occlusion with the bounce that is in it; occlusion becomes a default only after them (the lead) | by Light | | off = 0 difference, and margin 0 | 1 (targets, `DrawParts`); shadows whole with 3 |
| P | Picture: free size, anti-aliasing, screen; then HDR | by Picture | | off = 0 difference | 1, 5 for motion |
| S | Surface: images through `surface::Get`, then mips, packs | by Surface | | off = 0 difference | 1 |
| 8 | All rooms, all events, all fights through both engines; the list of the Effects agent; then `engine = new` as the standard | 3 | | the sweep tools | all |
| 9 | Delete | 1 | | native 0 still byte for byte | 8, and the owner has played with it and says so |

- At the same time: 1 and 2 (meshes and images against prims and directory; they meet in `eg_ipc.h` and `eg_frame.h`, which slice 0 fixes); 5 beside 3; from slice 1 on L, P and S.
  Files: 1 `eg_mesh eg_image eg_scene`, 2 `eg_regs eg_names eg_prim`, 5 `eg_time` and `port/runtime/eg_next.c`, L `eg_light*`, P `eg_picture*`, S `eg_surface*`.
- **Hours are an agent's, builds and test runs included.** Basis: what was done in this checkout on 2026-12-24, by the times of its builds: the third-person camera 23 builds in 1 h 41 min, the
  pictures in between 12 builds in 1 h 52 min, the renderer's second round of speed 12 builds in 4 h 32 min; all 196 events play through in 1.1 h of runs. Base in all 20 to 24 hours, 13 to 16 of
  them one after the other. Not in it: waiting for a game slot (10 minutes and more for one run while everybody tests, so the slices test on recordings wherever they can), and the
  owner's own playing. Slices 1, 3 and 5 are the least sure. So the "day or two" of the task is more than a slice needs; I have cut them by what can be seen and compared, not by length.
- During that time the classic engine is what is played. A picture that has a kind the new one lacks goes to the classic one, so `new` can be tried from slice 2 on without holes.
- **Deleted in 9**: native.cpp, native_fx.cpp, native_skin.cpp, native_mid.cpp and their shaders (about 8,100 lines and most of 1,800 of shaders), the native half of gs_bridge.cpp, pgs_strip.inl, the
  ownership GS and most of our patches to paraLLEl-GS. native_sky moves over. **Kept**: paraLLEl-GS, the VU1 interpreter and its C references, for `renderer.native = 0`, started only then.

## E1. What becomes possible when

| | from slice |
|---|---|
| textures from files, a pack, mips | 1 + S |
| no black sides, no double pictures: there is one picture, as wide as the window | 2 |
| shadows of whole figures instead of blobs | 1 + L, first; whole with 3 |
| occlusion | 1 + L, after the shadows; right with everything over it from 2 |
| 175 pictures a second for their moment, two waits less | 5 |
| anti-aliasing over time | 5 + P |
| HDR | 2 + P (shine from 6) |
| models from files | after 9; the door is `EgModel.hash` |

## E2. Is it worth it?

Yes, but not all parts equally. **Slices 0 to 2 and 5 carry most of the gain**: one picture without ownership (the source of most faults of the last weeks), two waits less, identity and motion for
everything Light and Picture want. If the work had to stop somewhere, after 7 is right; stopping after 1 would leave two renderers and nothing better on the screen.
What could make it not worth it: slice 1 failing its limit, and nobody knowing why after twice its hours. Then stay with today's renderer and give it only the identity (a MARK a part)
and the early hand-over of a step, which alone are an hour or two each and worth it in any case.
