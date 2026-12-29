# The new graphics engine (preview)

`[renderer] engine` (settings: Graphics > Graphics engine) says what draws the game: `new`, this engine, the default; or `ps2`, the PS2's graphics chip
reproduced (paraLLEl-GS) at 512 x 448, the exact reference, which the looks "Original" and "Original with CRT filter" choose. It can be switched while the
game runs. The game hears of a switch only when settings.ini is saved, 600 ms after the change, so xsg-gpu's engine goes off only when the game
stops drawing for it alone too (`EG_ALONE` 0; `Vsync` in `eg_scene.cpp`): until then the GS has nothing to show, and the picture was black for that
long. What the game sends once (meshes, sets, what to forget) is kept while the engine is off, as the game may still send it then and counts on it
when the engine is on again (`Message`). It is not finished: TODO.md has what is missing.

This engine has no emulation under it: neither the GS nor a VU1 program of a model runs. Older settings files are read so (`settings.c`, `menu/cfg.cpp`,
which writes the file back): `engine = classic`, any other value or no `engine` becomes `new`, and `ps2` where they had `renderer.native = 0`; `native`
is dropped.

The classic renderer (NATIVE_RENDERER.md: the GS's emulation with its own picture painted over it) was taken out on 2026-12-25, with the cmake option
`XSG_CLASSIC` and `[debug] classic` ("What the classic renderer left behind", below). `drawn_by.h` says which of the two draws for xsg-gpu, `xsg_eg_on`
for the game.

The design, its reasons and measurements are in `spec/RENDER2.md` and, for its parts, `spec/RENDER2_LIGHT.md`, `RENDER2_PICTURE.md` and `RENDER2_SURFACE.md`. They were
written before and during the building; where they differ from the code, the code is right.

## How a picture comes about

1. **The game says what it draws.** Every part of a model is taken at the model library (`src/main/nml_packet_add.c`, `port/runtime/eg_game.cpp`): its mesh, its texture set, its
   matrices, which VU1 program would have drawn it. Meshes and textures are sent once. Everything else (effects, 2D, fades, films) stays the
   packets it always was, in the same ring and the same order (`port/runtime/eg_ipc.h`). With each look the game sums a 30th of a mesh or
   texture set again and sends it anew when the sums of all of it have changed (`Know`): one changed in place is drawn as it was for 30 looks
   at most. The renderer keeps all meshes in two buffers in which each keeps its place (`eg_scene.cpp Gather`): a new one goes into a gap or
   after the last; without room the card copies them into larger buffers.
2. **Video memory is a directory of names** (`eg_names.cpp`): which upload, or which picture of ours, lies at an address. A texture without a name leaves out that one draw. Parts read their model's set, except
   a texture thrown from a light (set 3) that the game uploads anew in each picture over it: that one is taken as it lies when the part comes (`Uploaded` in
   `eg_scene.cpp`; the set's own darkened ev2640's bridge floor).
   If one over a quarter of the picture is missing, the last picture stays for 30 steps at most, then what there is is drawn; the log has one line for it and one for how many steps
   the held picture stood (`Complete` in `eg_scene.cpp`; seen 2026-12-25 with `debug.engine_large`: the window's picture did not change while it was held).
   The engine no longer hands the picture to the classic renderer. The only such texture in any log was a 32 x 32 read of a buffer as 8 bits in ev1010, near vsync 1190,
   on Windows; it was not missed any more on 2026-12-25.
3. **The parts and prims are drawn in the game's order** (`eg_scene.cpp`, `eg_part.*`, `eg_prim.*`), at the size `resolution` asks for. What comes after the scene, the interface, is
   drawn at the window's size. The GS's destination alpha test is the stencil's top bit; a part that also writes that
   bit as 1 (FBA) flips it as it darkens, so the pieces of a projected shadow over each other (the A.G.W.S.' machines)
   darken a pixel once, as on the GS.
4. **The scene is brought to the window** (`eg_picture.cpp`) with a wide filter, and dithered at the very end.

| file (`port/gpu/engine/`) | what it does |
|---|---|
| `eg_frame.h` | what a picture consists of: registers, assets, the list of draws |
| `eg_mesh.cpp`, `eg_image.cpp`, `eg_program.h` | meshes from the game's VIF codes, textures, the VU1 programs by number |
| `eg_ahead.*` | threads that decode textures and make skies before the picture that needs them ("Textures ahead") |
| `eg_upload.*` | their images onto the card in batches ("Textures ahead") |
| `eg_scene.cpp`, `eg_part.*` | the models |
| `eg_regs.cpp`, `eg_names.*`, `eg_prim.*` | the packets: registers, names, prims, copies and captures |
| `eg_side.*` | normals, depth, objects beside the colour, for light and mouse; parts from any other view |
| `eg_light*.*` | shadows, ambient occlusion and bounce light |
| `eg_glow.*` | glow round what shines |
| `eg_picture.*`, `eg_fine.comp` | size, edge smoothing, dither |
| `eg_hdr.*` | HDR: the screen, the formats, the encoding |
| `eg_surface*.*`, `eg_maps.glsl` | mipmaps, 16x filtering, sharper textures and their cache, texture packs; a pack's normals, metal and roughness |
| `eg_time.*`, `port/runtime/eg_next.*` | pictures between two of the game's steps |
| `eg_mouse.*` | the object under the pointer, outlines |
| `eg_book.*` | the enemy book's pictures: an enemy from 36 sides, once, into the cache folder (`spec/book.md`) |

A picture with nothing drawn beside the 4:3 frame (a film, a screen of plain sprites; a clear in black or a fade over the whole width does not count) is
drawn as that frame alone and shown between the window's black bars (`Beside` in `eg_prim.cpp`, `Narrow` in `eg_scene.cpp`): beside it is only what an older
picture left, and the filters laid that over the frame's edges as a line. A picture of nothing but such clears and fades (`OnlyOver`) shows the
picture before it and keeps that one's width: wide after a room (the first pictures of a load during play were cut to 4:3 for 33 ms), 4:3 after a page or a film. A sprite that goes 1:1 with its image at half pixels and is sampled nearest (the
films: -0.5 to 511.5) is moved to whole pixels before it is drawn, as the GS fills it; else its last half pixel at the right and bottom stayed empty.
Such a sprite over the whole frame with a large image (a film's picture), where we have more pixels than the GS, is enlarged with Catmull-Rom
(`Sharp` in `eg_prim.frag`), its taps clamped to the texels it shows: nearest left steps of uneven width (2 and 3 pixels at 1080) that crawled as
the picture moved, and linear is soft.
A film's picture laid unblended over a scene the game goes on drawing (ev2072's two films over the cockpit) hides it at 4:3; beside it
the scene went on, and what the game lays over the film (a pass over the whole screen, glows) keeps the frame wide.  Such a picture goes
over our width, black beside 4:3 (`film` in `BeginPrims`, mode bit 4096 with no fade). What the game draws over it afterwards on that
screen is cut at 4:3 (`Built::inside`): the cockpit's glows reached past 4:3 and showed blue in the black at 21:9. A pass of one colour
over the whole width (a fade) is not cut.
The bilinear filter on a buffer of ours, which has more pixels than the GS's, goes by the GS's texels where the game counts on their size.
A sprite 1:1 with a buffer mixes two texels a whole texel of the GS apart, in the GS's mix (`Apart` in `eg_prim.frag`): the game blurs
a shadow picture by copying it half a texel off onto its other half and back (ev2420, 3x3 texels), and between our pixels that only
moved it. A picture a light throws on a room (set 3, a buffer) is mixed between the GS's texels, each as our first pixel of it has it
(`eg_texture.glsl`): between ours it was as sharp as we draw it, where the game's is its 256 x 224 texels enlarged on the wall.
(`.work/shots/picture2/pairs/p3_ev2420_blur2_crop.jpg`: before, the copies alone, both, the game.)

What the game reads back out of video memory (TRXDIR 1: the picture of a save on the PS2's file screen, the pause snapshot) comes from our buffers (`eg::ReadFifo`):
the scene is drawn once more without a trace, and each pixel of the GS is the mean of ours over it.

## What still needs the GS

With `engine = new` the engine is alone: the GS's emulation is not even made (`StartGs`).
What is left of them, from the code paths on 2026-12-25:

| what | with `engine = new` today | what it needs |
|---|---|---|
| fields, events, fights, the menus' 3D, films, the title, minigames, fades | the engine: models by name, everything else from its packets, films and the title as uploads into the screens | nothing |
| read-backs in 32, 24 or 16 bits (`xgl_jpeg.c`) | the engine (`eg::ReadFifo`); the classic UI's save picture (`GameSnapShotSaveThumbnail`) is not read back: the engine leaves out the game's blit of the frame into it, so it takes the scene from `xsg_gpu_thumb` (as the native saves do) and hands it to `xgl_jpeg.c` (`xglJpegPixels`), made coarser until it fits the save's 4 KB | nothing |
| read-backs in 8 or 4 bits or of Z (`tya.c` capture with depth, `yajima_test.c` texture to BMP) | zeros | the GS's layout over our buffers; only the original's debug code asks |
| save thumbnails (`GPU_MSG_THUMB`), screenshots of every kind, the menu's blurred background, the frame-rate repeat check | the engine's picture (`Source`, `TakeBackdrop`, `Thumb` in `xsg_gpu.cpp`); one black beside 4:3 (a still the game draws into the frame alone, as at a story break's save) gives its 4:3 middle, stretched under a menu as the classic renderer's was, with its blur beside it in a thumbnail (`still_sides.h`) | nothing |
| pictures between steps, the third-person view, the object under the pointer | the engine's own (`eg_time`, `eg_mouse`) | nothing |
| defocus type 9 (`game_defocus.c`: EXTWRITE writes circuit 2's picture back and circuit 1 shows that copy; Shion's dream, ev1190; test: `debug.defocus9`), PMODE's mix of the two circuits | the engine shows the picture it drew, whatever circuit 1 points at (`Shown` in `eg_prim.cpp`); EXTWRITE is still a copy in its own memory (`eg_display.cpp`). The circuits are mixed by neither renderer: `Priv` in `xsg_gpu.cpp` shows circuit 1 opaque | nothing; see below |
| `debug.shot` | the engine's finished picture at those vblanks (`EngineShot` in `gs_bridge.cpp`); `shot_fbp` and `shot_vram` only with the GS | nothing |
| `GPU_MSG_READ_VRAM` (all 4 MB: `gs_compare`, `.work`'s engine comparisons), `debug.stream`, `debug.glyph_log`, `gpu_prof`'s GS times | the GS (`engine = ps2`, or `debug.engine_alone = 0` beside the engine), else nothing | they stay with the GS look |
| the picture's width and scale, the window's shape (`picture_shape.*`), `StreamDomain` (`stream_domain.*`), `Eye` (`eye.h`), the GS's texture formats (`gs_texture.*`: the menus' portraits, the glyphs), the skies' pictures (`sky.*`, `sky.glsl`), the pictures between steps (`between.*`), the timers (`gpu_prof.*`) | files of their own | nothing |
| the looks "Original" and "Original with CRT filter" | `engine = ps2`: the GS's own picture | the GS, which stays |

The GS stays for those two looks: the engine could draw the 4:3 picture at 512 x 448, but it lacks what makes the GS's picture the PS2's: its blending,
rounding and dithering per pixel, 16-bit buffers, the GS's texture sampling, and the circuits' mix.

Shion's dream, played from the story on 2026-12-25 (`.work/tools/scene/realdream.py`: `debug.jump = ev1181`, `skip_events = jump`; her nap, ev1180, ends in
her quarters, cf0050, where CIRCLE at her bed started nothing after a jump): the game sets type 9 itself as ev1190 starts, in the misty field (MC_EVE22), and the engine drew it
as the GS does. With the copy left out (`debug.engine_extwrite = 0`) the pictures 60 and 180 vblanks in were the same to the bit: the copy is what circuit 1
shows on the PS2, and the GS needs it (without it the dream was gray, issue 3), but the engine does not show circuit 1's memory and nothing drew from the copy.

### What the classic renderer left behind

Its files went on 2026-12-25: `native.cpp`, `native_fx.cpp`, `native_skin.cpp`, `native_sky.cpp`, their headers and shaders, `composite`, `gs_planes`,
`outline` and `shadow` (9,800 lines), with `XSG_CLASSIC` in both CMake files and `eg_game.cpp`, `[debug] classic`, and what only it used:

- the settings `lighting`, `shadow_angle`, `shadow_azimuth`, `native_edge_fx` and `[debug]` `rt_pool`, `native_adc`, `native_live`, `native_thr`,
  `native_shot`, `dump_tex`, `native_mv_dump`, `native_owner`, `shadow_bias`, `shadow_margin`, `owner_thread`, `fx_trace`, `mv_view`, `mid_test`,
  `mid_shots` (an older file that has them keeps them, unread);
- in `xsg_gpu.cpp` the frame-rate thread's own pictures between the game's (the engine draws its own) and with them `look.cpp`'s `Find` and
  `frame_rate.h`'s `Timeline`; the per-stage timers of `gpu_prof`; the menu overlay's batch count; `gs_addr.h`, `xsgsky::Sample`,
  `xsgshape::Margin` (`xsgtex::ClutColours` is `gs_texture.cpp`'s own now);
- the draw identities the game worked out for it (`NativeKey` in `gs_bridge.cpp`, `GpuSettings.draw_keys`);
- what the game sent it besides (gone 2026-12-25, `clean`): each batch's vertices, skins, constants and bone palette (`GpuNative*`), the
  object, sky and camera marks `nml_packet_add.c` put in the VIF stream (`MARK 0xCB00`, `0xCD00`, `0xCA4E`), and `debug.native_screen`,
  `native_skin` and `native_set0_lit`; GPU_MSG_NATIVE is GPU_MSG_KICKS now (below). Recordings (`*.gpu`) made before then mark only set 0's
  strips as batches: make them again;
- the paraLLEl-GS patches for its composite (`get_vram_buffer`) and its textures (`xsg_pgs_gpu_copy`), and Granite's `drawIndirectFirstInstance`.

What stays:

- The C references of the models' VU1 programs and the kicks they make, for the GS and for the parts the engine does not know; before them the
  game says whose the PATH1 packets are (`GPU_MSG_KICKS`: a model's batch, a program's, nobody's; `gs_bridge.cpp` `TellBatch`, `eg::Kicks`).
- The patches for a GS beside other threads on one device (`xsg_pgs_manual_frames`, the staging buffer): the engine's threads are such.
- NATIVE_RENDERER.md, as the record of what it did; the docs still point there for the batches, the skies and the frame rate.

## Settled differences from the PS2 chip

What TODO.md had of the engine drawing otherwise, looked at again on 2026-12-25:

- The circuits' mix (PMODE): the game mixes them only for the TV's line blend (`xglRenderDispEnvMove`, off: `en2` stays 0) and in defocus type 9 at
  `alp` 255, circuit 1 opaque, which is what `Priv` shows. Not a fault.
- EXTWRITE's copy changes no pixel in Shion's dream: it lands in the texture area circuit 2 shows (`tex0_state_14`), as on the PS2, and nothing draws
  from it there. Kept, as it is what the GS does and costs a copy only while type 9 runs.
- Read-backs in 8 or 4 bits or of Z come back zero: only the original's debug code asks (table above). Not a fault.
- ev1310's black parts 15 s in: the room whole 16 s in once more (`.work/shots/scene/cost/ev1310.png`), after 15 clean runs. Not seen since the shadow's
  read left of 0 was repaired (`CAMERA.md`).
- The weaker lamp glow at the upper edge (cf2560) and thin lines at her feet with `shadows = 0` at a high frame rate: not seen again at 1920 x 1080,
  3440 x 1440 or in cf9051 with both cameras. Above the edge there is nothing for the PS2's glow either.
- ev2020's see-through figure: repaired by w1-wide (`.work/patches/missing.patch`, `.work/shots/missing/ev2020_fixed_pair.jpg`).
- Still open: FBA where the blend reads the alpha (TODO.md). The teal veil in the Command Center was cf0351's fault and is repaired (`spec/WIDEEV.md`;
  the `lure` leg played again from a copy of the saves shows the sides clean at its line).

## Time

The game computes 30 steps a second. With `[display] frame_rate` above that, a picture is made for its own moment. Nothing waits for the next
step: the game is asked where the figures and the camera will be (`eg_next.cpp`: motions are curves, and their clocks have moved on already; the game's own
cameras, of cutscenes and of the field, are made once more by their own code with the player where she will be, and everything is put back), and the
picture lies on the way there (`eg_time.cpp`, up to one step past the newest). If the real step differs, the difference is let go within 50 ms for the
player's figure and the camera and 150 ms for others. When the walking input (stick or d-pad: on or off, 25° of direction, a third of its
length) changed after the newest step read the pad (`xsg_input.cpp Steered`), she and the cameras that go with the main one stay where the last
picture had them, at that step or as far past it as that picture was, never back (`Way::Hold`; the third-person eye too): the next step already has the
new input, and a forecast past it would go on as she went and come back by up to 14 px (1080 lines) within 50 ms when she starts or stops.  Snapping
back to the step itself was a jump of up to 3 cm when the input changed in the middle of a forecast (turning on the spot, 2026-12-25). Nothing is waited for: that step is the newest one. A game camera whose forecast misses by half of its way three steps in a row (a script moves it) is
drawn between the last two steps for a second, one step later. A figure whose forecast turns it far beyond what the step it was for shows (by more than 0.15 rad and half its real turn) twice in a row, or that is to turn at once by more than 0.35 rad and twice its last turn, stays at the newest step for half a second (`Way::Doubt`, `Time::Came`); the player's turn by the stick is exempt from the second, as it may come at once (`EgNext.leader` 2: `GameCfPlayerMove` turned her in that step). The game's turn to the stick's aim is forecast only then: in a cutscene the aim was the last one of the field, and Shion's whole figure was forecast turned by 0.98 rad in ev1020's close-up (2026-12-25). That change costs one picture shown twice: the wait at the newest step goes into the delay at once
(`Time::At`); grown a tenth of a vblank at a time, it held every other picture for a third of a second (cf2130 and cf2240 entered on foot, 2026-12-25). At a cut the newest step is shown at once. What marks a place in it goes with the picture's
moment (`hud.cpp` Then, from the last two steps that say: the target cursor, the A.G.W.S. sight, the damage numbers, which the game puts a step late; the
minimap's arrow and its view, and with them the goal's ring). Sounds go out with their step, voices 19 ms earlier than with the classic renderer, 45 ms while the picture is ahead.

Between two steps go: the parts' places, bones and constants (colour, the texture's scroll, lights, fog), the prims of the same state and as many
vertices in both (place in the world, colours, the blend's fixed alpha), and a part's blend whose fixed alpha alone differs (`Fades`: effects fade
in and out by it one value a step, 63, 127, 191, 255; Medica's figures and pieces, 2026-12-26). They stay at the steps' 30 a second: what is new in
a step or gone from it (a particle that appears). One draw holds all the sprites of one state and grows and shrinks with them; those go sprite by
sprite (`Way::Pieces`). The game keeps each particle in its place of its line's 256 for life (`sef.c`: a new one takes the first free place from
a cursor on, and the list is drawn in that order), so those in both steps come in the same order, with the new and the gone between them. A sprite
(triangles that share two corners) is paired, in that order, with one of as many corners and up to twice or half its size that lies where the
effect's common drift (the median of a first pairing) takes it, within its own size; the rest appear or go at the step, and none is pulled across
the screen. Medica at 144 on the same build: the part of the picture that moves only with a new step went from 7.9 to 5.0 % (87 % of the sprites'
corners paired; 2026-12-25, `.work/shots/scene/scene6/medica_30_before_after.png`). Also at 144, at the game's own pace (2026-12-26,
`.work/shots/scene/scene7/{lift,agws,ring}.txt`): cf0120's lift doors and the man beside them change as much between the steps as on one, the
A.G.W.S. fight cf9015 has nothing that moves only with a step, and cf2790's ring turned by its script 0.59 % of its place on a step against 0.62
between (the rest of that run's 30-a-second part is its two cuts, around one black step). That lift's ride is the game's own camera from the doors on,
so the third-person camera does not ride it. While the game is held behind a menu (its pad is not read: every step looks like a new start) the newest step is shown alone; the menu
itself is laid out once for each picture shown while something in it moves (an animation, the pointer; until it was the same for 100 ms), 1.5 ms
before that picture takes it, up to 240 a second (`LayoutNext`, `xsg_gpu.cpp`), and at most 125 times a second when nothing moves (`kUiPeriod`).
On the Raphael with the menu open at 144 that is 156 layouts a second against 180 before (the game's vsyncs lay it out as well), and the renderer
takes 3 to 4 % of one processor either way, the game 1 % (headless, one run each, 2026-12-26, `.work/tools/scene/scene6/menu.py`). Headless, the
menu's clock goes by the game's vsyncs, so its motion changes 60 times a second there; only a window shows the rest.

A test can see such a moment: the test link's shot `s PATH|t` (`wingame.py` `shot(path, at=(0, 0.25, ...))`) draws the picture, the HUD and the
minimap at t between the game's last two steps (past 1: on to what is next), as a screen faster than the game shows them then; without `|t` a shot
is the newest step's, as headless runs always lay the HUD out. A line `hold=KEY=VALUE` among the shot's lines sets a setting for the rest of the run
before the shots after it, so that one moment is drawn with a setting and without (`hold=renderer.soft_particles=0`, `A|1`, `hold=...=1`, `B|1`):
fights do not play the same twice.

## Light

- **Shadows** (`[renderer] shadows`): a map for each figure, sharp at the foot and softer above. The game's own marks on the floor are left out for
  those figures, and only for those: whom the engine saw and cast none for (drawn glowing, as the see-through Gnosis on the Woglinde, cf0381, or
  past the 32 it casts) keeps the game's mark as in the original. The engine tells the game in `GpuMouse.marks` (`eg_light.cpp FindCasters`); the
  game holds that for 30 vblanks, so a mark does not blink (`eg_marks.cpp`; models of nobody's lose theirs as before). Figures receive none. Until
  2026-12-28 a round dark patch lay at each figure's feet besides; it is gone.
- **Who casts one** (`eg_light.cpp Things`, since 2026-12-29): besides those the scripts give a mark, outside cutscenes also people without one (some
  stand behind counters, some were forgotten), and what stands on the floor by itself: crates, barrels, robots of stiff pieces (0.6 to 3.5 m, not what
  somebody holds, no door's leaf). Shuttles and other models of few joints (at most 12, over 3.5 m) take shadows as the room does, and over 6 m, if
  they are not flat, cast one too; whoever stands inside one is lit through its door. Up to 16 casters have maps of 512 texels, more have 256.
  Who is drawn see-through (faded because the camera is upon them) keeps the game's mark; who is camouflaged (`xsg_eg_camo`) has none at all.
- **People stand on the floor that is drawn** (`Off`, `Hangs`, `SetDown`; `Part::down`): the ground they walk on is a mesh of its own that nobody sees,
  and in some rooms it lies up to 20 cm over the drawn floor (cf2430 12 cm, cf3050 11, the shuttle in the Durandal's dock 25), in a few up to 10 cm
  under it (cf0819, cf0860). A figure is moved by that much, eased in, but only outside cutscenes, only where its model's zero is on that ground, where
  the drawn floor is level round it, and never onto water, on a lift or on steps. It is for the picture only: the game knows nothing of it. The
  PS2's own drawing (`engine = ps2`) shows it as it was.
- **Where the shadows fall** (`eg_paint.cpp`, `eg_light.cpp Falls`): the way the place itself is lit. In 320 of the 361 field scenes the figures' light
  comes from straight above, and a shadow along it is a spot under the soles; what lights the room is only in its paint. So the engine finds the light
  that explains the paint (docs/spec/RENDER2_LIGHT.md L12). Where the paint is clear, its light counts; else the scene's author's, if it slants
  (cutscenes), one for all who stand within 10 m of each other; else the paint as far as it goes. Where every side gives the same, the shadow still leans
  a little, one way everywhere. It turns slowly as a figure walks from one lamp to the next.
  The Elsa's restaurant (map 102) is told by hand (`kStrips`): its stools' shadows are drawn into the floor's texture, away from the lit strip under the
  bar, and hers go the same way up to 4 m from it. All 44 floors with one large picture were looked at; it is the only one with slanted shadows in it.
- **A change of rooms** (`eg_paint.cpp There`, `Named`): the game gives a mesh up only after 600 vblanks unseen, so the engine notices a new room by the
  map's number (`EgPart.spare`) and by new meshes at the addresses of old ones, and drops the old room at once. Before 2026-12-29 the finder went on
  with walls of the room before for up to 10 s, and forgot the room when it was out of sight as long. `XSG_PAINT_LOG=1` prints what is found.
- **Ambient occlusion** (`ao`, `light_quality`): out of depth and normals, without a history, so nothing trails. What blocks light gives some back in its own colour
  (half of it since 2026-12-26; at 0.8 it took back most of the dark in bright rooms). Two reaches in one trace (`eg_ao_trace.comp`): the long
  one (1.5 m) spreads a little dark wide, and a short one (0.45 m, three samples of its own per direction) darkens where things meet: the foot of a
  seat or console, the seam of a wall and the floor. Seen 2026-12-26 at 65 on the Elsa's bridge and in the Woglinde's A.G.W.S. hangar: about a third
  more dark than before, all of it at the bases and seams (`.work/site/rm/aod_*.png`).
  The strength goes by `k (2 - k)` of the setting (`eg_light_ao.cpp`), so the middle, Ultra's 50, takes three quarters: half was hardly to be seen. Normal
  quality traces 3 slices of 6 steps (`gpu/CMakeLists.txt`), `small` 2 of 4; 4 of 8 looked the same and cost a third more.
- **Bounce light** (`bounce_light`, 0..100, off by default): what the occlusion trace saw near a figure (its colour as lit, within the trace's 1.5 m)
  is added onto the figure, times the figure's own texture colour (`eg_ao_lay.frag BOUNCE`, one more pass beside the occlusion's; at 100 five times
  what was seen). Figures only: a room's paint holds its bounce already. Black takes nothing, and where the texture is near black (under 0.12) less,
  so nothing dark gets lighter; no history, so nothing trails. Seen: legs and boots take the purple of cf2560's floor, fading upward
  (`.work/shots/light/bq_crop.png`, 100); in cf1210's dark corridor at 50 it is hardly seen, in ev1020's close-up nothing is within reach. It
  runs the occlusion's trace when `ao` is 0. Cost within the noise on the RTX 5090.
- **Rim light** (`rim_light`, 0..100, off by default; `eg_ao_lay.frag RIM`): where a figure's surface turns away from the camera (the scene's own
  normals at full size, `(1 - facing)²`), the light the trace saw around it is added, through the figure's texture half way, so dark hair takes a
  dark rim and a white coat a bright one. Figures only, no history; it runs the occlusion's trace when `ao` is 0. Seen 2026-12-26 at 50: KOS-MOS's
  legs and armor stand off the Dock Colony's wall in the third-person camera; from the Elsa bridge's high camera a soft edge down Shion's legs.
- **Sharpening** (`sharpen`, 0..100, off by default; `eg_picture.comp SHARPEN`): after the scene is enlarged to the window and before glow, the
  interface and text, a contrast-adaptive cross of five (in the manner of AMD's CAS) on the 16-bit picture, kept from overshoot where the
  neighborhood is already near black or white, so no halos. Only on the 16-bit path (`picture::Convert`, scene only).
- **Floor reflections** (`reflections`, 0..100, off by default; `eg_reflect.frag`, first in the light's hook, so the occlusion and the
  figures' shadows fall on it too): where the side targets' normal faces the world's up (within about 23°), the view ray is mirrored and
  walked evenly along its line on the screen (up to 7 m, a step every 3 pixels, at most 64, depth in perspective), each pixel starting at
  its own offset so that steps show as fine noise rather than bands; then 5 halving steps. A hit is where the ray passes behind the depth by
  no more than a step's depth, or 12 cm and 6 cm per metre gone. The picture's colour there is laid on, softly blurred, weighed by a
  Fresnel term (0.15, more at a grazing view), faded toward the picture's edges, beyond 2.5 to 7 m and where the ray turns back to the
  camera, at most 0.7; and by the floor's own shade (its light against the brightest of 16 points around it), so a shadow at a figure's
  feet stays. Screen space only: what the picture does not show is not mirrored. Figures and cut-outs never mirror, the sky is never what
  is mirrored. Seen 2026-12-26 at 100: the Woglinde's bridge (cf0120) mirrors the door and the crewman whole, the lab's corridor (cf0020)
  its orange pillar, the infirmary (cf0060) the walking Realian and the machines in its white tiles, the
  A.G.W.S. hangar (cf0130) the mechanic's legs in its dark floor; KOS-MOS at the Dock Colony's door keeps her shadow. Growing world-space steps (the first version) left the
  Woglinde's reflections in repeated bands and stair-steps. Little shows under the high, steep cameras (the Elsa bridge, the Woglinde's
  corridor cf0030 and hall cf0040), as a floor seen from above mirrors little.
- **Depth of field** (`depth_of_field`, 0..100, off by default; `eg_post.comp FOCUS, BLUR`): in cutscenes only (`EgStep::scene`, a room `ev*`
  of the kinds 1 to 3), never in photo mode, which has its own. The focus is the figure nearest the picture's middle (a grid of 9 x 9 in the
  side targets' `base`), else what lies in the middle; it eases within a shot and jumps at a cut. Photo mode's disc of taps (32), at most
  1.2% of the picture's height, at 100, and only in close-ups: a focus within 2.5 m blurs fully, one beyond 8 m not at all. At the window's
  size after glow, before the interface. Seen 2026-12-26 in ev1020: the bridge crew's consoles soft behind a sharp face, hair
  and shoulders clean at the edge, subtitles untouched.
- **Color grading** (`color_grade`, 0..100, off by default; `eg_post.comp GRADE`): the last step on the scene before the interface, in place
  on the 16-bit picture: a soft S-curve on each channel, more color where there is little (vibrance), lights a little warmer and shadows
  cooler; black stays black and white white. It changes the original's colours, so it is a setting only (Remastered has it at 50).
- **Surface detail** (`surface_detail`, 0..100, off by default, Remastered 60; `eg_detail.frag`, first in the light's hook, before the
  reflections and the occlusion): a height read from each pixel's own texture (the side targets' base, its colour before any light), as
  relief. Grooves: where it is darker than the mean at 2 and 4 pixels round it, the picture darkens, by up to four fifths at 100. Relief: the
  side targets' normal is tilted by the height's slope (Sobel over every other pixel of 5 x 5, slopes under 0.004 a pixel left out so the
  texture's own grain is not taken; the height counts as up to 37 cm at 100, by the metres a pixel is wide there, so far away it fades), and the
  change of a soft light from above and behind the camera (half-Lambert, the ratio held within 0.6 to 1.5) multiplies what the game lit:
  never a light of its own, since the rooms' light is painted in (RENDER2_SURFACE.md). On figures by their light 0's share. Shine: what
  the artists named metal (`metal`, `kinzoku`, `tetsu` in the block's or texture's name; `eg_light_names.cpp NamedMetal`, kept as bit 8 of
  the side targets' class, `eg_draw.h kMetal`) takes a broad highlight off the tilted normal (Blinn, power 12, of a light from overhead and a
  little behind the camera: the mirror of the softer light above never met the eye from the game's high cameras, so it was not seen). The
  surface's directions along the screen are where the next pixels' rays meet its plane (taken at the same depth, a wall whose normal ran
  along the screen's x had none, its tilted normal went NaN and it lost two fifths of its light). Only the same surface is read round a
  pixel (its kind and its depth), so an outline is no groove. Faces and skin (`m.stuff`: the shades painted on them came out as
  bruises and scars, and the eyes would stand out; `eg_draw.h kFace`), what glows, what is blended, the sky and
  where the game's fog took over keep theirs. Seen 2026-12-26 at 60 and 100: KOS-MOS's hair takes strands, the Dock Colony's lettering on
  the doors and its mouldings stand out, the seams of the hangar's consoles darken, Shion's and the crewman's hair and folds are crisper;
  faces unchanged. No block in the Elsa's bridge or the hangar is named metal; the Kukai Foundation's garage (cf2240) has the bike, a
  spare tyre (`car_fro_metal_black2`, rubber that takes the shine too), the catwalk and the engine's cover: their ridges catch it. Stronger than 2.5 times
  the relief now taken, the moulding in the Dock Colony bands in steps.
- **Wall and floor relief** (`relief`, 0..100, off by default, Remastered 50; `eg_detail.frag`, with the surface detail): rooms only. The line of sight is
  followed below the surface to where it meets the height read from the texture, at most 4 cm deep, and the pixel shows what lies there.
- **Character lighting, material shine** (`character_light`, `character_shine`, off by default, Remastered 80 and 60; `eg_figure.*`; RENDER2_LIGHT.md L13): the
  game's strongest light on a figure comes from where its shadow falls from. Figures shade themselves and each other; hair, metal and leather, by their names, shine.
- **Light from effects** (`effect_light`, off by default, Remastered 60; `eg_effect.*`; L14): up to eight lights gathered from what the game adds onto the picture.
- **Light beams and dust** (`light_beams`, off by default, Remastered 60; `eg_beam.*`, `eg_dust.*`, `eg_paint.cpp AirRound`; L15): the last in the light's hook.
- **Background blur** (`distance_blur`, off by default, Remastered 50; `eg_post.comp BLUR` in play, never in cutscenes, which have the depth of field): from twice the
  focus's distance on (the figure nearest the picture's middle, 1.5 to 12 m, eased; at least 5 m) it grows to five times that, at most 0.5 % of the picture's
  height at 100. Figures there take two fifths of it, so that they are still known; what is near never bleeds into what is far.
- **Distance haze** (`haze`, 0..100, off by default, Remastered 40; `eg_haze_mean.comp`, `eg_haze.frag`, last in the light's hook, so before
  what is seen through): the picture is made small (64 x 36), and one group takes its mean colour, the farther a pixel the more it counts
  (the sky a little), with a third of the colour taken out, and the picture's own depth: from halfway between its nearest and its mean to
  its farthest. Both are eased from picture to picture (6 % a picture). What lies in that range gives way to the colour, by a smooth curve, at
  most half at 100, and a little more for what is really far; not on the sky, half on what glows, none where the game's fog has taken the
  place (ambient share 0). By the picture's own depth because the game's cameras stand 8 to 15 m from all they see: a haze by metres alone
  laid nearly as much on the floor in front as on the back wall. Seen 2026-12-26 at 60: the A.G.W.S. hangar's window and machines behind
  it and the far end of the Elsa's bridge lie back, the figures in front stay clear; the Dock Colony's flat wall barely changes
  (`.work/site/rm/hz_all.png`).
- **Glow** (`glow`, 0..100, off by default; `eg_glow.*`): bright pixels that shine spill a little over their edges. What shines: a surface that
  glows by its names (`base`'s flag, as for HDR), or, at half, where the picture is clearly brighter than its texture could be lit (and the sky);
  of those only the top of the range (from 0.6). Half size, five levels down and up (13 taps down, a tent up, each level 0.8 of the one finer),
  added onto the scene at the window's size before the interface is drawn, so no text, menu or subtitle glows. Faces in white light, walls in
  sunlight (ev1020) and the fights' own effects stay as they were, or nearly (the stars of a fight in cf9021 a little brighter, never doubled,
  `.work/shots/light/fglow_a.png`); in HDR the halos go above white with the rest (`hdr_pair.png`: 1.06 -> 1.37 % of the pixels).
  0.14 ms at 1920 x 1080 on the RTX 5090. It needs the side targets (`WantSides` bit 128).
- **The margin**: while occlusion is on, depth, normals and the rest beside the colour (`eg_side.*`) are drawn a sixteenth of the height wider on each side than the picture, so that occlusion has something to look at past the edge and does not jump there. The colour itself is not drawn wider.
- **Soft effects** (`soft_particles`, on in Ultra): the game cuts a spell's light where it goes into the floor or a wall, in a straight line, as the
  PS2 does (Medica's columns, Mode A7's). With it an effect's sprite (blended or added, tested against depth, not writing it) fades out over 30 cm
  before the opaque surface behind it, by the side targets' depth (`eg_prim.frag Soft`), or over a quarter of its batch's smallest sprite or
  triangle where that is less (cf9024's little flames standing on the floor went faint all over in the 30 cm; `eg_prim.cpp Smallest`). Left alone: what lies along that surface (a ring or band on
  the ground, a mark on a wall), figures (the glow at their feet), and what is not tested against depth (screens, the interface). The side targets
  are drawn for it when nothing else wants them; the effects' passes cost the same within the noise (0.29 and 0.28 ms through two Ethers on the RTX 5090,
  `.work/shots/scene/scene6/soft_*.png`). Those side targets are the cost where shadows and occlusion are off: on the Raphael at the Standard look in
  cf9021, 8.1 -> 11.8 ms a picture (the sides 4.0 ms; `.work/shots/scene/cost/s7soft*.txt`), which the System page says. Seen off and on in one vsync
  through cf9012, 9015 (an A.G.W.S. fight), 9021, 9022, 9024, 9025 and ev2021's torches (`.work/shots/scene/scene7/pairs2_*.png`): fire on the floor
  keeps its strength, the light streaks of a ring end soft instead of in steps, stars behind a figure lying down fade, torches against a wall
  unchanged; nothing in front of a figure dimmed.
- **Beside 4:3 alone** (`EG_KIND_BESIDE`, mode bit 16384): pieces the runtime adds only for the width beyond 4:3 (`CAMERA.md`, flag 32) are dropped inside 4:3, in the colour and beside it, and cast no shadow (`DrawParts` leaves them out), so the 4:3 picture stays as it was.

## HDR

`[display] hdr = 1` (Display > HDR, shown only while the screen is in HDR mode, off by default). The picture, the CRT filter and the interface go into a 16 bit float canvas instead of the window, in the same values as in SDR; `eg_hdr.frag` then turns them into light (a power of 2.2 times paper white, a soft shoulder up to the peak) and into scRGB or HDR10 (BT.2020, PQ, dithered at ten bits). The interface stays at paper white. When the driver offers neither format, or the screen leaves HDR mode, it is SDR again by itself.

- `hdr_white`, `hdr_peak`: paper white and the brightest the picture gets, in nits; auto is the desktop's white as SDL gives it, and its headroom.
- `hdr_format` (advanced): auto takes scRGB first (Windows puts the desktop together in it), then HDR10.
- Brighter than white, in the new engine only: where a surface glows by its names (`eg_light_names.cpp`), or where the picture is clearly brighter than the textures under it could be lit (spells, fire, the sun), and only at the top of the range. The SDR picture does not go through this at all.

## Textures

`texture_filter = smooth` has mipmaps and 16x filtering. `textures = enhanced` enlarges the models' textures four times with the network the menus' portraits use
(`port/assets/sr`), on the graphics card, in the background, and keeps them in the cache folder. Pictures with small writing keep the original, whole or in part
(`eg_surface_keep.inc`), because the network would draw other letters.

In the distance and in motion (`.work/tools/faraway/`, 2026-12-25, `resolution = 100`, `frame_rate = 120`, one run each): with the camera still nothing
flickers in any preset; moving, High draws the room exactly as Standard and occlusion adds nothing, but the enlarged textures crawled 10 to 20 % more
than the originals on the square's railings, the trees and the balustrades, where their sharper lines and see-through bars come as fine as the pixels.
They are drawn half a mipmap softer (`eg_surface.cpp Sampler`): the railings and trees then crawl a little less than Standard's, and Shion's face in
ev1020's close-up and the cloth and stone near by are as they were (close by the enlargement is still four times as fine). On Kukai's street the
enlarged bricks and floor still change more than the originals from picture to picture, but there they are larger than the pixels: that is their
detail moving, not a crawl, and the half mipmap leaves it as it was. What remains, in every
preset, is the picture's own: thin lines and edges at one sample a pixel; `resolution` over 100 is what smooths them.

**Edge smoothing** (`antialiasing`, System > Edge smoothing: Off, Fast, Fine, Temporal; Fast and Fine at a `resolution` of 100 or less, Temporal at any): Fast is the morphological filter
of `eg_picture.comp`. Fine (`eg_fine.comp`, in the manner of SMAA 1x, written anew; nothing read from a file) finds edges by luma against the
local contrast, walks each edge up to 32 pixels both ways to its ends, reads from the crossing edges there whether it is an L, a U or a Z, and
blends each pixel with its neighbour by the area under that line; where a pixel would take from both sides (a line one pixel thin), it takes
from one only, so thin dark outlines stay. It smooths long shallow steps (the arch in cf2560) that Fast leaves. 0.07 ms at 1920 x 1080 on the
RTX 5090. High and Ultra use Fine, Standard and Steam Deck Fast, Remastered Temporal.
Temporal (`eg_taa.h`, `eg_taa.cpp`, `eg_taa.comp`) draws the parts and the side targets a fraction of a pixel aside each picture (Halton 2, 3 in
8 phases; `taa::Shift` on the target of `DrawPart` and `DrawSides`; prims and the sky are not moved) and lays the picture over a history of its
own (two RGBA16F images, one read, one written), at the scene's size before it is scaled to the window, so also above 100 % (Remastered at `auto`). Where a pixel was in the last picture comes from the motion target at the nearest pixel of
the 3 x 3 around it where it is known (parts, skinned figures), else from the camera alone: `PixelsToWorld` (`eg_light.cpp`) of this picture
and the last one, so a step's own picture and the effects are placed by the camera too. The history is read with 5 taps of Catmull-Rom and
held inside the colours around the pixel (YCoCg, 1.25 standard deviations, within their least and most), so what was placed wrongly (an
effect, something the camera alone does not explain) is let go instead of trailing; the picture takes 10 % of the new one when still, up to 30 %
when it moves fast. A camera that moved more than 2 m or turned more than 15 degrees in one picture, a new size or no history start over.
Once a picture: a second smoothing in it (`EndScene` of `eg_prim.cpp`) is Fine. Seen 2026-12-26 in the Dock Colony and the A.G.W.S. hangar:
still edges as Fine, no trail behind Kos-Mos while the camera turns, the lettering on the doors a little softer.

The network works in slices of about a millisecond between pictures, and each layer writes on the card; only the finished result is copied to memory the processor
reads (a layer that wrote straight into that memory took 36 to 73 ms now and then). Mipmaps are made on threads, and a thread of the network's own makes its
three programs (on a PC's first start about 50 ms each) while the title stands, and the buffers its groups need, which are used again; so entering a room does not
stall the picture. A texture whose buffers between the layers would pass the card's `maxStorageBufferRange` (1024 x 1024 with its border on a card of 2^27)
is enlarged by the processor's network instead.

**Texture packs** (`eg_surface_pack.cpp`, `MODS_TEXTURES.md`): a file in a mod's `textures/` whose name begins with a texture's key replaces it, PNG or DDS, any size of the
same shape. A thread watches the files in use and the mods once a second, files are read on threads, and the new image is swapped in between two pictures.
Pack images count in the same limit as the enlarged ones, `min(1 GB, an eighth of the card)`: one may take a 64th of it (larger files are read from a smaller mipmap),
what has not been drawn for 300 pictures goes when the limit is passed and is read again when drawn. At the limit nothing more is enlarged; if what is in sight
alone passes it, the largest enlarged ones go back to the original (and stay so), then the largest files are read again a mipmap smaller.
**Normals, metal and roughness** (`eg_maps.glsl`, `MODS_TEXTURES.md`): a pack's file ending in `.normal` or `.metalrough` (and what the game makes of a mod `.glb`'s
`normalTexture` and `metallicRoughnessTexture`, `mods_glb.c maps_out`) is read on the same threads and counted in the same limit, its mipmaps averaged as numbers,
not light (`Levels`, `data`), and bound beside the picture at 4 and 5 (`Issue`; mode bits 15 and 16). A draw that has one is drawn by its own programs (`eg.parts_mapped`:
`eg_part.vert`, `.frag` with `MAPS`; `eg.side_mapped`), never in pieces without discard. The colour: the light the vertex had (`eg_part.vert`, the else of its colour) is
made again for each pixel with the tilted normal, of the game's three lights and ambient, and the vertex's colour is multiplied by the change, so a flat map draws it as
before; then, with metal and roughness, a shine of GGX off each light and Karis's fit of the split sum for the room around it (the ambient and half of each light),
and the colour's part less by the metal. The surface's directions along the picture are a cotangent frame from the derivatives of its place and its texture
coordinates (the `.lex` has no tangents; mirrored halves come out right). Parts whose light is painted (rooms, set 0's and 4's strips) and the second strips
(shine, reflection) keep their colour; the side targets take the tilted normal for all. Without such files nothing changes: the programs are the ones before.

**Hair, skin, cloth and eyes** (`character_shading`, on by default; `eg_kind.*`; MODS.md "Models" for who makes them): a mod's material can name its kind.
The converter writes it beside the maps as `KEY.surface.txt`, `eg_surface_pack.cpp ReadSurface` reads it, and such a draw goes to programs of its own
(`eg.parts_kind`: `eg_part.*` with `KIND`). The game's models and mods without kinds never come there: 0 pixels differ from before in two rooms, with no mod
and with one that has maps only. The light is the game's own, three lights and ambient, in the numbers it lights by. Each formula's paper is named beside it in `eg_kind.glsl`.
- **Hair is drawn twice.** Its core (alpha of a half and more) is a cut-out with depth, in any order of the cards, so shadows, occlusion and smoothing see one
  clean surface. Its soft edges are blended after the covering draws, tested against that depth and writing none, their alpha stretched to meet
  the core. Tried beside it, without smoothing: blended with depth let the lens and the room show through the hair, cut-out alone broke thin strands into dots
  (`.work/shots/charshade/final_hair_ways.png`). It needs no smoothing over time and no noise. Where several soft edges lie over each other
  they are not sorted; their share is small, so it is not seen. Light: two highlights along the strand (the picture's V), wrapped diffuse, light through thin hair, a value a strand.
- **Skin**: each color takes its own softness of normal and shadow edge, red the widest; thin parts let light through; two lobes of shine; occlusion darkens to red.
- **Cloth**: metal and roughness as before, and a sheen at grazing angles, taken off what lies under it. **Eyes**: a sharp highlight of the light
  the figure's shadow falls from (the game lights eyes by ambient alone), the iris read under a bent look, a shade under the upper lid.
- **A figure's shadow on itself** (`eg_kind.cpp Plan, Shadows`): up to four figures that have a kind (the first four drawn), each 2048 x 2048 fitted round it, along one of its lights;
  the light is kept while it has three quarters of the brightest's strength, so the shadow does not jump, and it fades over a quarter second when it changes. 16 fixed places a pixel. 32 MB, made when
  the first such figure is seen.
- **Cost** at 1920 x 1080 on the RTX 5090, a figure that fills half the height, with it off and on: 0.25 and 0.48 ms a picture (field room). Without such a figure nothing.

`texture_dump = 1` writes each model texture once into `textures_written` beside `mods/`, with `index.txt` of the names it was seen under (each PNG under a
`.part` name first, so an end while it is written leaves no broken one).

## Textures ahead

A part names its textures when it comes on the ring, before its step is complete and drawn, and the game sends a texture set before the parts that use
it. So `Want` (`eg_scene.cpp`, the walk of `BuildPart`) asks for them then, and four threads of their own (`eg_ahead.*`) do the work while the game goes on:
textures decoded out of their set (`eg_image.cpp Ahead`), what `textures = enhanced` makes of a sky (`sky.cpp Ahead`), the mipmaps and sharper textures of
`texture_filter = smooth` (`eg_surface.cpp Tick`), and each of them onto the card. The
picture that draws one takes it if it is done, and otherwise waits for that one alone (`ahead::Finish`; one no thread has begun yet it does itself): nothing is drawn
late, grey or with another texture, and the pictures are the same as before. The threads' images go to the card in batches (`eg_upload.cpp`): copied into a
buffer of their own when made, and copied onto the card by one command buffer for all of them, sent when a thread has no more work, the batch holds 32 images or
16 MB or its first is 2 ms old, and by whoever takes a finished job (`ahead::Finish`, `ahead::Done`) before it draws with it, so nothing waits longer than
before. Made one at a time, each image took a command buffer out of its thread's pool, and the driver kept the memory of every one a pool ever had at once. What a texture's first draw says of its alpha (TCC, the alpha test) is still decided
on the drawing thread (`surface::Fit`). A set that changes or goes waits for its jobs first (`ahead::Settle`).

The images made during play (the picture brought to the window, the buffers' copies, the pool of the passes' targets) come out of larger blocks of the card's memory
(`IMAGE_MISC_FORCE_NO_DEDICATED_BIT`): with memory of their own each, one took 26 to 112 ms now and then (NVIDIA). The star skies find the middle brightness around
each texel by counting (texels are whole numbers to 255), not by sorting: a 256 x 256 one is made in 6 ms instead of 23, the same to the bit.

The renderer's heap (glibc, `eg_heap.cpp`): blocks from 256 KB up are mapped, and given back whole when freed. glibc would otherwise raise that limit to
the size of a block that is freed, and from then on keep the decoded textures and skies in the heaps of the threads that made them, where what is freed
stays in the process: xsg-gpu grew by 60 to 150 MB over rooms. A picture's lists of parts, joints and vertices (a megabyte or two) go on to the next
picture when its step goes (`eg_frames.cpp`) instead of growing from nothing each time, which with the fixed limit cost 60 000 page faults a second.

## Less work for the card

- **Parts without `discard`** (`Pieces` in `eg_scene.cpp`, `eg_solid.frag`: `eg_part.frag` built with `SOLID`). A shader that may discard keeps a card from
  testing depth before it runs, and Apple's GPUs from leaving hidden surfaces unshaded. A draw is drawn without it, with early depth, where nothing of it can be
  left out: no alpha test that can fail (ATE with ATST other than always, and AFAIL other than keeping the frame buffer), no facing test (faces, groups 4 and 5),
  no destination alpha test, nothing made for beside 4:3 alone, and no triangle the VU would drop. For that last one each batch of a mesh has a box
  (`MeshBox`, `eg_mesh.cpp`); a room's must be inside the clip volume with all eight corners, a figure's box as each bone it uses would carry it, at the
  largest sum of weights the batch has. A screen program, or a cut one, has nothing dropped. A draw is up to four pieces in turn, with and without
  (the same order of triangles, so the same picture); when in doubt a piece keeps the `discard`. In test room `field`, 56 % of the triangles were drawn
  without it. `[debug] engine_solid = 0` draws everything with it, to compare.
- **One draw for a prim whose blend factor is not its alpha** (`Blends` in `eg_prim.cpp`, `eg_prim_dual.frag`: ALPHA.C = FIX, or FBA): its own alpha goes
  out as the colour's and the factor beside it (dual-source blending), where it took an alpha-only draw first and so ran the shader twice. The opening film's
  soft focus is eleven such layers over the screen. A card without `dualSrcBlend` (and `debug.card_basic`) draws two, as before.
- **Nothing drawn under a native menu** (`Complete` and `Vsync` in `eg_scene.cpp`). While the main menu, a shop, the save screens or the battle
  results are open (`pcui::Active()`, `xsgui::HudBackdrop()`), the window shows the blurred still taken as they opened (`xsg_gpu.cpp TakeBackdrop`),
  but the game goes on drawing behind them, and each of its steps was drawn: 30 pictures a second nobody saw. A step under such a menu is now only
  kept (for the moments beside it, and photo mode); the newest one is drawn on the vsync the menu goes, so the first picture after it is the
  game's as it is then. A save's thumbnail taken then is of the last picture before the menu, as the backdrop is.
  What a step carries on to the next is not lost so: those left undrawn are kept while one is still the last to draw into a buffer (two, one for
  each screen), and drawn in their order before a step that reads what one of them drew (`NeedsBefore`: a screen copied for a wipe, a picture
  made for a texture as a room loads), which is drawn itself then, and so are those after it that read it. A screen a step only draws over is
  not counted: the game draws each step over its screen of two steps before, and through what it leaves open shows the picture the screen held
  from before the menu, which in a world under a menu is the same. Each step left undrawn keeps a copy of what it goes on from
  (`KeepBefore`), so drawn later (the moments beside it, photo mode) it leaves no trace. Closed over nine places, the twelve to twenty pictures
  after the menu went are those of the old way, the same to a run of its own (`.work/tools/scene/slim/cover.py`, `coverdiff.py`: the
  results of a fight, a shop, a save made, the mail, Load from the menu, which brings another room in under it and drew 2 of its 780 steps,
  the main menu with `frame_rate = display` and its moments between the steps, photo mode opened right after it; 2026-12-26).
- **Nothing drawn while the world stands still** (`Complete`, `Same`). In the game's pause each step draws exactly what the one two before drew
  (the two screens take turns; its draws, their registers, constants, vertices, textures and cameras the same to the byte). Once that has held for
  60 steps (two seconds: the same draws over what the last picture left, a fade or a trail, go on changing it for a while), a step is
  kept and not drawn: both screens and the window have its picture. It shares the buffers its twin went on from
  (`Frame::before`). A setting that changes the picture (`picture::Version`) has the next step drawn. What moves by itself in our own
  drawing stands still with the game then (the mouse's outline of what it points at). With `frame_rate` above `original` the moments
  between the steps are not drawn then either (`Show`, `g_settled`): the last one drawn, of a step that had settled, stays, and the window
  is drawn again only for a menu over it that moves. A mouse that turns the third-person camera has it drawn. At 120 a second in the
  field room the pause took the card 505 ms a second before and 0 after, the renderer's CPU 100 and 30 ms a second; the pictures as the
  pause settles and after it goes, walking, are the old way's to the pixel, the first after it at once the room's again
  (`.work/tools/scene/slim/pause2.py`, `pause2diff.py`, 2026-12-26).

Measured on 2026-12-25 at 100 % (`renderer.resolution = 100`, one run each, the card's time a picture; `.work/tools/mac-game/lcost.py`, `maccost.py`):

| | test room `field`, discard always / pieces | the opening's soft focus (ev1010), two draws / one | the opening, typical |
|---|---|---|---|
| Raphael, 1280 x 800 | 6.45 / 5.84 ms | 29.9 / 20.5 ms | 5.77 / 5.56 ms |
| RTX 5090, 1280 x 800 | 0.12 / 0.13 ms | under 0.5 ms both | 0.13 / 0.12 ms |
| M1 (KosmicKrisp), 1920 x 1080 | 8.31 / 7.49 ms | 36.2 / 31.4 ms | 11.40 / 11.15 ms |

The M1's opening ran while its desktop played an animated wallpaper (its morning run: 25.8 ms the soft focus, 5.7 typical). Lockstep, the pictures with and without
the pieces were the same to the bit (Linux, RTX 5090: fifteen rooms, a fight and three films; M1: the beach and Momo films, ev2561 and ev3391). With one draw instead of two the opening's three pictures were the same
to the bit on the M1; on the RTX 5090 two of them had 13 and 17 pixels one step apart in one channel, at the edge of a bright pole (the factor reaches the
blend as a second output, not as the colour's alpha; which of the two is nearer the GS was not found out). On the 5090 the difference is lost in the noise
(one picture of 2.75 ms at the film's start in the run with one draw).

## Pipelines ahead

On a first start (no pipeline cache, none of the driver's) every pipeline a draw meets is made on the draw thread, 30 to 300 ms each: a stutter in the first
room, fight or film. Two things keep that from the player:

- **Fewer pipelines** (`eg_fixed.h`, new engine): parts and 2D set blending, depth and the colour mask as dynamic state (`VK_EXT_extended_dynamic_state3`, as `native.cpp`'s
  `Fixed`), so one pipeline serves every mix; without the extension they stay static, as before.
- **Made before they are needed** (`eg_warm.cpp`, both engines): the pipelines play meets are in a list that ships with the program (`eg_warm_list.inc`, states only: formats,
  static state words, constants, vertex layout). A thread makes them right after the programs, while the logos are shown, with nothing waiting for it; a draw
  that comes first makes its own, as before. The new engine's programs are in it by name (`eg::warm::Name`), paraLLEl-GS's (for `engine = ps2`) by the hashes of
  their shaders; an entry whose render pass this card or these settings do not have is left out, and the log line `[pipelines] N made ahead` counts it, and those whose shaders
  are no longer there. To make the list again: runs with `[debug] pipelines_seen = FILE` (nothing is made ahead then; each pipeline a draw had to make is added to FILE)
  through the opening, a room, a fight, the menu and a room with shadows and occlusion on, with `engine = new` and `ps2`, then
  `python3 port/tools/pipelines_list.py FILE...` (`--add` keeps what is there); `.work/tools/scene/rec7.sh` makes those runs, two at a time.
  A card without blending set while drawing or without dual-source blending meets other pipelines: a run on one (or with `[debug] card_basic = 1`, or `blend` for a card like the Mac's)
  marks its entries with what the card lacks (`k=`, `eg_warm.cpp` `Kind`), made ahead only on a card that lacks it too, and such a card leaves out the
  entries that set blending while drawing, which it may not make (Vulkan's validation said so on the Mac, 2026-12-25). The list has those of fight cf9012,
  jumped to, from the Mac (M1), and those of `rec7.sh`'s runs, a film (ev2110), soft particles and New game to the first room, with `card_basic = 1`
  and `blend` on Linux (`.work/tools/mac-gpu/recb.sh`, 2026-12-25); not `engine = ps2`, whose pipelines do not change with these features.
- **When it has to be made again**: a named entry takes the program as it is, so a changed shader of ours needs nothing (the state in the list is all the
  C++'s: the layouts, attributes and constants it gives Granite). The runs' files carry each pipeline's hash (`h=`), which the list leaves out, since it
  changes with every shader. What does need new runs: a paraLLEl-GS shader that changed (a new `XSG_PGS_COMMIT`; those entries go by their hashes), a
  program renamed or gone, and draws with states the list does not have (a new pass, new vertex layout or constants; only a run shows those, as
  `Stalled compile` lines). The build checks the first two without a card: `port/tools/pipelines_check.py`, run by `port/gpu/CMakeLists.txt` on every
  build, hashes the shaders as Granite does and reads the names given to `eg::warm::Name`; an entry that no longer fits is listed, and a packaged build
  (`XSG_PACKAGED`, so the release workflow too) stops on it.
`eg.parts_solid` and `eg.prim_dual` are twins of `eg.parts` and `eg.prim` (the same vertex shader and states): the list has each state of those for
them too (`.work/tools/mac-game/warm_copies.py`).

Measured on 2026-12-25 with both caches off, RTX 5090, a build without the classic renderer and `resolution = auto` (one run each; longest stall and
count, from Granite's `Stalled compile` lines; "before": the recording runs, which make nothing ahead):

| | opening, new | room (cf9051), new | fight (cf9011), new | opening, ps2 | room, ps2 | fight, ps2 |
|---|---|---|---|---|---|---|
| before | 53 ms, 3 | 247 ms, 9 | 280 ms, 10 | 205 ms, 8 | 231 ms, 9 | 131 ms, 9 |
| after | 73 ms, 2 | 25 ms, 2 | 34 ms, 2 | 88 ms, 7 | 143 ms, 7 | 215 ms, 7 |

What is left comes in the first picture, on the black screen before the first logo, met before the thread has them: the new engine's first 2D pipeline
and the picture's last pass (31 to 79 ms together), and with `ps2` seven of paraLLEl-GS's (0.25 to 0.7 s together). After it: none in the opening, the
room and the fight, but for one of paraLLEl-GS's compute pipelines in ev1010 on the way to the fight with `ps2` (142 ms, in one run of three; the
recording runs did not meet it, nor two more of the fight with `ps2` made for it, so it is not in the list: its entry needs a run that meets it with
`pipelines_seen` on). `[pipelines]` took about 1 s in the new engine (43) and 0.6 to 1.3 s with `ps2` (13). No pipeline had two hashes in
eleven first starts with the same settings (the field room twice with each engine): the one met once in a room with a hash of its own (58 ms; "a native
pipeline" in the notes) was, as far as can be told, one of `native.cpp`'s, which went with the classic renderer. The list was recorded so on 2026-12-25 (16 runs, `resolution = exact` and `auto`); what the older list had beyond that (the enemy
book's, the picture's scaling passes, one of paraLLEl-GS's) stays after it.

## Other graphics cards

The engine was written on one NVIDIA card. What it takes from the card, and what happens without it (`eg_card.cpp`, `eg_picture.cpp`, `xsg_gpu.cpp`):

- **Needed**: colour targets in R16G16_SNORM and R8G8B8A8_SNORM (that one also as storage), depth in D32_SFLOAT (sampled) and D32_SFLOAT_S8_UINT, five
  colour targets at once. Vulkan does not promise these. `eg::card::Check` asks for them before the engine starts; a card without one gets the PS2 chip
  (`engine = ps2`, which the settings then keep), the line `[engine] This graphics card cannot draw ...` in the log, and the Graphics engine row says why
  and cannot be changed. Granite itself needs synchronization2; paraLLEl-GS (the PS2 chip) needs descriptor indexing, timeline semaphores, 8 and 16 bit
  storage, subgroup size control and 32 KB of shared memory, as every card with Vulkan 1.3 drivers has.
- **Used where the card has it**: blending, depth and colour mask set while drawing (`VK_EXT_extended_dynamic_state3`; else more pipelines), BC textures
  (else the packs' DDS files are decoded), anisotropic filtering, the driver's own copies from the CPU (`VK_EXT_host_image_copy`), 16 bit targets
  (else `resolution = exact` and eight bits), memory the CPU writes into on the card (else the per-picture buffers go to the CPU's memory). The log line
  `[engine] card: ...` says which of these it has. `[debug] card_basic = 1` leaves them all out, on a card that has them, to try those ways; `blend` only blending set while drawing, as on the Mac.
- **Limits**: the picture is never larger than the card's largest image (`maxImageDimension2D`: `resolution = 200` in a 5K or 8K window); push
  constants stay within 128 bytes; the engine's own shaders use no subgroups and no 16 bit types.

Tried on 2026-12-25, besides the RTX 5090: AMD's Raphael graphics in the same PC (RADV, Mesa 26; `[renderer] gpu = 1`) and lavapipe (Mesa's Vulkan on the
processor, `VK_DRIVER_FILES`), a field and a fight each, against the NVIDIA picture: alike (on average under 0.7 % of a colour step apart). The Vulkan
validation layers, synchronization checks on, over the title, the opening film, a field, the Graphics page, photo mode, a fight and a cutscene, with both
engines: nothing left on NVIDIA and AMD. Three faults of Granite's they found are patched (`port/gpu/CMakeLists.txt`): a new image's first layout change
waited for nothing; mipmaps made of a texture the driver copied in itself (RADV, lavapipe: they stay in the GENERAL layout) were made from the wrong layout;
and the swapchain's compression extension was asked for without a swapchain. Not tried: a Steam Deck (RADV as here, a GPU between these two), macOS
(MoltenVK, KosmicKrisp). TODO.md has what lavapipe showed.

**Intel, Windows** (t3box1: Core Ultra 7 155U, Intel Graphics, driver 101.8991, 2026-12-25): every xsg-gpu died about 70 vblanks in, at its first
draw (`igvk64.dll`, a read of address 0x68 in `CommandBuffer::flush_descriptor_set`), once with the heap found broken (0xC0000374). That driver
has `VK_EXT_descriptor_buffer`, but not as Granite wants it (`supports_descriptor_buffer` false), and Granite then mixed its two ways: its
command buffers took descriptor sets, but its pipeline layouts left out the update templates those need (a null template reached the driver),
and every image view wrote its descriptors with `vkGetDescriptorEXT` into a descriptor heap that was never made (the broken heap). Both looked
at the feature, not at whether Granite uses it. `port/gpu/CMakeLists.txt` turns the feature off when Granite does not use it, so every part
goes by one answer, on any card. NVIDIA and RADV take descriptor heaps and never met it; descriptor sets (the way Intel takes now) were tried on
the RTX 5090 with heaps and buffers left out of xsg-gpu's context, under the validation layers: the field and its menu drew alike. Their synchronization
checks then found one read after a write (40 times in the field): the game's shadow darkening (`Marked`, eg_prim.cpp) reads its mark through the
stencil and never samples, but had the picture it draws into bound as its texture. It gets none now, and the checks report nothing. Should the
engine still crash a card at the start, the game goes on with the PS2 chip (STAGE9_GPU.md, A crashed renderer).
With that fixed, the new engine ran there without a crash. With the PS2 chip (the fall-back), xsg-gpu died twice in a run in `igvk64.dll`
(a read of 0x350) inside `vkGetPipelineCacheData`: the cache save (`xsg_gpu.cpp PipelineCacheSave`, every 10 s while it grows) read the cache
while paraLLEl-GS compiled a pipeline into it on a thread of its own. Vulkan allows that; this driver did not take it. A Granite patch
(`port/gpu/CMakeLists.txt`) has compiles hold a lock together and the read take it alone, only when it is free at once; the read is made on
the save's own thread, which tries again every 5 ms for up to 5 s, so neither the renderer nor a compile waits for a save. The last save,
at every end of xsg-gpu (the title's or the menu's Quit, the window closed, SIGTERM to the game or to xsg-gpu, the game gone; `Renderer::SaveAndEnd`, which also writes a settings change it still holds) waits up to 1.5 s for compiles to end, inside the 2 s the game gives xsg-gpu before SIGKILL. Seen again on t3box1 (2026-12-25): the fall-back without a crash.

lavapipe's white triangles in the corners of the tutorial fight are Mesa's: its clipper (`draw_pipe_clip.c`, the factor for `noperspective` values) picks
the axis by the corners' clip-space x and then divides by w, so an edge running straight up the screen across its top or bottom edge gives 0 / 0, and the
triangle's colour and fog are NaN. The 12.4 positions (as the GS has them) make such edges common. Seen with a constant `noperspective` value that came out
NaN where the triangle's corners had no infinity or NaN in them; `.work/tools/scene/mesa-clip-nopersp.patch` compares the divided values instead (not
built here). Nothing of ours: the cards that clip in hardware were not lucky, they do not take that path.

**A weak card**: the Raphael graphics (2 compute units) at 1280 x 800 and 1920 x 1080, `resolution = auto`, `.work/tools/scene/cardcost.py`, twice each
(by the card's own timestamps, as test games of others share the processor). At 1280 x 800 it settled at 75 % with 4.1 to 5.3 ms a picture in the street,
the square (cf2560), the effects fight (cf9021) and a cutscene's faces (ev1020); at 1920 x 1080 at 50 % with 5.2 to 6.8 ms. The longest pictures, 12 to 31 ms,
were at scene changes and loading. Two faults of `auto` it showed are repaired (`eg_picture.cpp Automatic`): it began at 200 % on every card that had the
memory (40 ms a picture on this one, two seconds of stutter at each start; a card in the processor, or the processor, now begins at 100 %, and a size far over
its time is left after 30 pictures, not 120), and a size that failed once at an effect's moment was not tried again for a minute (now 16 s, then 32, 64
and 128 for one that keeps failing). After it, in the street at 1920 x 1080: 100 %, then 50 % after 30 pictures in one step, and there (6.0 ms);
in the effects fight at 1280 x 800 between 67 and 75 %, 75 % failing at the effects and tried again after 16 s, then 32. A picture without parts (a fight
or a room loading, black: 1.9 ms) and the 60 pictures after one (what is used for the first time, up to 60 ms) no longer count: they took it up to 141 %
while the fight loaded, and its first pictures there to 33 ms. Since, in the same fight: 100 %, 50 % at its opening effects, then 67 and 75 % (4.6 ms).
The card's times are read within the bits its counter has (`timestampValidBits`, 36 on many Intel cards): across a wrap a picture would have taken years.

What a player there gets on a first start: a card in the processor gets the Standard look (`eg_card.cpp Look`: `resolution = auto`, no shadows or occlusion,
`frame_rate = original`; the Deck its own, at 100 %), and `auto` begins at 100 %. A fight on the Raphael at 1920 x 1080 so (`.work/tools/scene/amdfight/`,
2026-12-26, the card's timestamps, one run each, no sampler; `gpu_prof`'s passes): the field (cf0820) 6.6 ms a picture at 100 % (the parts 1.0, the prims
0.8, those over all of the picture 4.3, the scene's end 0.2, the finish 0.4); the fight 19.2 at 100 % (4.2, 7.0, 6.4, 1.3), at 50 % 4.6 to 7.6 (0.6 to 1.9,
0 to 1.5, 1.6, 2.0, 0.4). What is over all of it there: the depth cleared, the colour where nothing stands, the alpha marked and set again twice (the black
layers that leave the colour as it is write the alpha the game reads after them), all seen or read; nothing that costs is left unseen. At 50 % the
scene's end (made the window's size, smoothed) and those layers are three quarters of it. With only the step's own picture drawn (`frame_rate = original`)
it is shown for a whole step, 33 ms, and `auto` measured it against 8: since 2026-12-26 a step's picture has half of its step's vblanks, up to 11 ms (a fight
costs three times the room before it, and its first pictures come at the room's size); between the steps (`frame_rate` 60 and up) nothing changed. Before,
the fight went to 50 % in 15 s; now to 67 %, and to 75 % where there is time, with 6 to 7 ms a picture, the longest 18, the game's late vblanks and the
renderer's long vsyncs as many as at 50 % (`.work/shots/scene/amdfight/raphael_auto_after.png`). What the Raphael does with two compute units is a floor,
not the Deck's speed (eight). The RTX 5090 stays at 200 %, the most there is, so its picture is the same.

**The six of 2026-12-29** (relief, character lighting and shine, light from effects, light beams, background blur; at 200 % of 1280 x 720 on the RTX 5090,
Remastered without and with them, `.work/tools/pace.py`, whole pictures by the clock): the square 2.01 and 2.43 ms, the fight's field cf9003 2.70 and 2.59 ms.
Original, Standard and Ultra (its shadows off) on the Elsa's bridge and in the yard: every pixel as in v0.1.51.

**Presets** (Settings > Graphics, `page_system.cpp kLooks`), in the square (cf2560) at `resolution = 100`, the typical picture by the card's timestamps,
one run each on 2026-12-25 (`.work/tools/looks/costs.sh`):

| | RTX 5090, 1280 x 800 | 1920 x 1080 | Raphael (2 CUs), 1280 x 800 | 1920 x 1080 |
|---|---|---|---|---|
| Standard | 0.13 ms | 0.21 ms | 7.3 ms | 13.5 ms |
| High (shadows 60) | 0.25 ms | 0.34 ms | 9.9 ms | 17.7 ms |
| Ultra (and occlusion 50, enhanced textures) | 0.43 ms | 0.60 ms | 21.7 ms | 49.3 ms |

High and Ultra at 1920 x 1080 on the RTX 5090 and at 1280 x 800 on the Raphael measured again after the patch at the feet and the lighter trace
(`.work/tools/shadows2/costs.sh`); the rest is from before. Occlusion alone at 1920 x 1080: 0.23 ms on the RTX 5090, 23 ms on the Raphael.
Ultra with `resolution = auto` on the Raphael went to 50 % and still took 9.2 and 16.2 ms. What each step shows, in 22 places (`.work/shots/looks/`,
`run.sh`, the sheet `looks_sheet.png`): High takes the game's own marks from under the figures and lays a shadow along the light instead, with a soft
patch at the feet that stands them on the floor at least as firmly as the mark did, and is cleaner where the marks were broken (Durandal's hangar,
four grey blots); in most places High and Standard differ in under 0.2 % of the picture. Ultra grounds what stands on a
floor (the Woglinde's drones, the square's railings) and sharpens cloth and stone a little; faces, hair, glass and lettering stay as they were (no
occlusion on them was seen, and the pictures with writing keep their original). No fault of the shadows, the occlusion or the enlarged textures was seen
in the stills; the blocky treetops of Shion's dream and the soft signs of the square and the Durandal are the same in Standard. In motion, at
`frame_rate = 120`, the pictures of a walk, a turn and a slope in the square, the effects fight and ev1020's close-up were looked at one by one
(`.work/tools/shadows2/motion.py`, `strip.py`; `.work/shots/shadows2/m_*.png`): the shadow and the patch keep to the feet between steps, and nothing
swims, peels off or pops.

**A first start** (no settings file; `xsg_gpu.cpp`, `eg::card::Look`): a card of its own with 4 GB or more gets Ultra, everything else (a graphics
chip in the processor, a smaller card, one that cannot run the engine) Standard; the Steam Deck keeps its own preset (`deck.cpp`). Tried with an empty
settings folder on both cards here: Ultra on the RTX 5090, Standard on the Raphael. The Mac mini's M1 would get Standard too (KosmicKrisp calls it a chip in the
processor; the first start itself not run there, as without a settings file it opens a window), which suits it: there
High and Ultra keep half the pixels at 1080p (MACOS.md, "Speed as a player has it"). The choice is written to the file, so the game reads it as with the Deck's. The setup screen of such a start (no disc image yet, `page_setup.cpp`) says which preset was taken and for which card, and that
Settings > Graphics changes it (`.work/shots/scene/slim/setup_after.png`).

**Where a picture's time goes on a weak chip** (the Raphael, `renderer.gpu = 1`, with the Standard look a first start gives it, `frame_rate`
original; `.work/tools/scene/slim/slim.py`, one run each, 50 s, 2026-12-25, the machine's load under 6 and the Raphael idle before each; headless, so
the window's present is not in it). The card's time is its own timestamps; "card a second" is the kernel's count of the renderer's work on the
Raphael (amdgpu's fdinfo: its `gpu_busy_percent` and power read 0 on this chip); CPU in ms a second.

| 1280 x 800 / 1920 x 1080 | size (`auto`) | card a picture | sides, parts, prims, over all, scene's end, finish | card a second | CPU game, renderer |
|---|---|---|---|---|---|
| the square (cf2560) | 100 % / 50 % | 9.4 / 8.1 ms | 2.7 2.0 1.1 2.0 1.4 0.2 / 1.9 1.3 0.6 1.3 2.6 0.5 | 308 / 269 ms | 39, 45 / 36, 42 |
| the effects fight (cf9021) | 75 % / 50 % | 5.5 / 6.7 ms | 1.8 0.8 0.0 1.3 1.5 0.2 / 1.9 0.9 0.0 1.3 2.2 0.4 | 192 / 229 ms | 40, 52 / 50, 66 |
| a heavy film (ev2021) | 50-67 % / 50 % | 8.9 / 12.6 ms | 0 1.6 2.0 2.7 2.4 0.2 / 0 1.8 2.4 3.7 4.4 0.4 | 292 / 405 ms | 41, 51 / 45, 55 |
| the main menu over test room `field` | 100 % / 50 % | 2.4 / 4.0 ms | 0.5 0 0 1.6 0 0.2 / 1.0 0 0 2.7 0 0.4 | 97 / 147 ms | 8, 22 / 7, 18 |

Again on 2026-12-26 after glow, bounce light, fine edges, cutscene shapes, photo mode, the map and sound mods came (all off in this look;
`.work/tools/steady/slim_all.sh`, `.work/shots/steady/slim/now_*`): the square 7.3 / 9.3 ms (100 % / 67 %, the sides gone), the fight 4.7 / 5.1 ms
(86 % / 50 %), the film 8.9 / 12.5 ms (61 % / 50 %), the menu 0 of the card; the renderer's CPU 40 / 38, 59 / 58, 42 / 44, 10 / 11 ms a second.
Nothing slower; all held 60 vblanks and 30 pictures a second, the film's longest picture 14.7 ms. What is off costs nothing measurable.

All held 60 vblanks a second, 30 pictures a second; the longest picture was 14.9 ms (the film at 1920 x 1080, where `auto` is at its floor of 50 %
and still over its 11 ms). So the Standard look is the right one for such a chip: it holds the game's pace everywhere measured, and `auto` gives the
film at 1080p half the pixels. The sides in the square and the fight are the edges beside 4:3 (`WantSides` 64), not the soft effects or the mouse. In
the film the scene's end is the most: at 1920 x 1080 it makes about two of the game's other buffers the window's size each picture (4.6 million
pixels through the scaling filter, `Settle`), and they go back to the scene's size as the next picture touches them (1.2 million). With the menu's
pictures no longer drawn (Less work for the card): the menu 0 ms of the card a second instead of 97, the renderer 12 ms of CPU instead of 22; a
picture after the menu closed was as before (`.work/tools/scene/slim/closepair.py`, the eight vblanks after it: two runs of the old way 0.05 % of
the pixels apart, a walker's place; of two runs of the new way one was 0.05 % from the old, the other had closed the menu a vblank earlier, and a
walker stood elsewhere, 0.4 %).

Doing nothing on the Raphael (`.work/tools/scene/slim/idle.py`, 10 s each, 1280 x 800; the card's time a second, then the CPU of game and renderer):
the title 177 ms, 24 and 38 ms; walking 288, 52 and 47; the game's pause (START, the pause card over the game) 294, 43 and 50; the main menu 97, 10 and
24, now 0, 6 and 11; the system screen 0, 4 and 6 (the game held, its picture kept); the window in the background 0, 0 and 2. Under the pause
card the game's world stands still, but it draws it as when walking, and so did the engine: 30 pictures a second of the same picture. Not
drawn now (Nothing drawn while the world stands still), the game's pause takes 0 ms of the card a second against 216 and the renderer's
CPU 28 against 43 ms, the main menu 0 against 97 with what its steps carry kept (one build, the old way by a switch since removed, 2026-12-26).

`[debug] vulkan_validation = 1` turns the layers on (`VK_LAYER_KHRONOS_validation`, with synchronization checks; the layers must be installed, or
`VK_ADD_LAYER_PATH` point at them: `.work/tools/steady/vvl.sh` uses Arch's 1.4.370 unpacked into `.work/tools/steady/vvl`, not installed). `.work/tools/scene/vval.py` runs a scene so and counts the messages. On cachy (2026-12-26, RTX 5090, synchronization checks on): ev1310 from the Theater, the field and battle_kosmos with shadows, occlusion, glow, bounce light, soft effects and fine edges on: no message; best practices on (as a check that it reports) gave 109, none of them errors.

**The window**: minimised, made 64 x 48 and 1 x 1, made large and moved, and the whole game stopped for 10 s and woken, in a window on a virtual X screen
(`.work/tools/scene/window.py`): the swapchain is made again each time and the game goes on. A graphics card that is lost (a driver reset) ends
xsg-gpu, and the game starts another and goes on (STAGE9_GPU.md, "A lost graphics card").

## A full card

What the card has no room for comes back empty, and nothing is drawn from an empty image. A texture is drawn without it and tried again after a wait
that grows each time it fails (60, 120, 240, 480, then 960 pictures; `eg_image.cpp` `Unmade`, `eg_names.cpp`), not at every draw. A pass whose targets find no room
(the sides, shadows, occlusion, glow, a photo's grading) is left out of that picture. A buffer of the GS's keeps the size it had for that picture,
and if it had none yet the picture is not made (`room::NoPicture`, caught in `Render`), so the one before stays on the screen. Granite meant to
give back its spare blocks and ask again after the driver said no, but its loop tested the wrong iterator and never ran (patched in
`port/gpu/CMakeLists.txt`). That patch also counts every allocation that fails, for `eg_room.cpp`.

`eg_room.cpp` looks once a picture at what failed. On a discrete card it also checks every 60 pictures whether the card is within 1/32 of its budget
(two such readings in a row count as full: past it the driver pages, and the game crawls). It answers a step at a time, at least 3 s apart:

1. It lets go of what is not in use: the targets kept for reuse (`picture::LetGo`) and the textures no picture drew in the last two seconds.
2. The render scale goes down to 100 %.
3. Textures and the sky go back to the original ones.
4. Shadows, occlusion, bounce light, glow and soft effects go off, and antialiasing goes down to 1.
5. The render scale goes down to 50 %.

The first time it only lets go. After that, each time it does that and takes the next step that changes something. A setting it turns down is held
for the run only (`xsgcfg::Lower`): the Graphics page shows the lower value, and a choice made there lifts it. Six seconds after the last step, the
player is told once, in a line over the screen, what was turned down, e.g. "The graphics card's memory is full, so the render scale was lowered for
this session." On a chip in the processor only real failures count, because the driver fills and empties the shared heap as it likes.

With `[debug] card_mb` the card is taken as that small (2026-12-26, the square in the heaviest look below, 1920 x 1080, RTX 5090,
`.work/tools/steady/mem.py`, `memsay.py`, `.work/shots/steady/mem/cap*`):

| cap | before | what was turned down | after | told |
|---|---|---|---|---|
| none | 1152 to 1305 MB | nothing | | nothing |
| 1024 MB | crashed three times, then the PS2 chip took over | render scale | 703 MB, no more failures | "... the render scale was lowered for this session." |
| 600 MB | crashed | everything, in about 18 s of play | 579 MB, no more failures | "... the render scale, the textures and the effects were turned down for this session." |

The picture stays whole throughout; while the steps run, a picture that could not be made leaves the one before it on the screen.
Not covered: HDR's canvas (`eg_hdr.cpp Canvas`) and the menu's own renderer, which do not check yet; buffers the CPU writes (their memory is the
computer's); a real small card (only the cap was tried).

**Where the memory goes** in the heaviest look (200 %, enhanced textures and sky, shadows 60, occlusion, glow and bounce light 50, soft effects,
antialiasing 2, frame_rate 60), 1920 x 1080, RTX 5090, 2026-12-26, `engine_kept`'s second line. Totals: the square (cf2560) 1152 to 1305 MB, the
film ev2021 1204 to 1273 MB, the effects fight cf9021 1233 to 1338 MB. In the square:

| what | MB |
|---|---|
| the GS's 4 buffers in use | 66 |
| their copies for the moments between steps (frame_rate above `original`) | 66 |
| depths of both phases | 83 |
| 13 targets kept for reuse: mostly the other phase's buffers (the scene is drawn at 200 % and finished at the window's size, so each picture swaps them) | 243 |
| the copy read for a buffer's alpha | 66 |

The alpha copy was kept for good; it now comes from the reuse pool and goes back at the picture's end, so a full card can let it go.
That saved nothing in the square: it is used in every picture, so the pool keeps it (14 targets, 310 MB, the totals 1152 to 1271 MB).

The rest is textures, models, the sides, the effects' targets and Granite's blocks. Turned off during play, each setting gave back little: textures,
sky, glow, bounce light and occlusion together 120 MB; the render scale from 200 to 100 % 263 to 294 MB; frame_rate `original` 32 to 48 MB. Nothing
else found that could be dropped without changing the picture. At the start (the logos) the card holds 188 to 236 MB with `auto` at a small scale,
and 412 MB when `auto` picks 2.0 or the scale is set: eleven window-sized 16-bit targets then against three, why is not known yet (TODO.md).

## Photo mode

`eg_photo.cpp` (the UI is `ui/photo.cpp`, MENU.md "Photo mode"). While it is open the game stands still (unless the panel's Game row lets it go on:
then each new step is drawn so in its turn, and the camera stays where the player put it), and each picture is the last step drawn again
(`Way(step, step)`) from the photo camera: it starts as the game's camera and moves on its own axes, so turning and rising go the same way whichever hand
the game's camera has. It stays within 25 m of the game's camera and goes through walls (the third-person camera's collision works on the field's walk mesh
around the player, which a free camera far from her does not have). Figures and rooms are only what the engine was given for that step: what the game
culled is not there, and a room seen from behind may be open; nothing is added. Hide party leaves out the party's figures (with their shadow maps).
`eg_photo.comp` then does depth of field (48 taps over the depth, the focus distance and a strength), exposure, contrast, saturation, six looks and a
vignette. With `[renderer] resolution = exact` the picture is the native size (448 lines times the scale), and Double size draws it at twice that once.

## Measured

One run each on 2026-12-25, 3440 x 1440, 60 vblanks a second, RTX 5090 and Ryzen 7 9800X3D, at the classic size and without shadows, occlusion or larger textures:

| | street, classic | street, new | tutorial fight, classic | tutorial fight, new |
|---|---|---|---|---|
| CPU, % of one core, game and renderer | 45.3 | 13.6 | 37.8 | 13.6 |
| memory on the card | 1083 MB | 418 MB | 1186 MB | 401 MB |
| renderer's working set | 381 MB | 286 MB | 419 MB | 318 MB |

Headless at 1920 x 1080 on 2026-12-25 (`.work/tools/deck/cost.py`), CPU per vblank, game and renderer: street (cf1210) 0.9 to 1.1 and 0.5 to 0.7 ms,
tutorial fight 0.8 to 0.9 and 0.5 to 0.7 ms, cutscene ev1310 0.6 to 0.7 and 0.5 to 0.7 ms (the spread is that of runs alike). The renderer's time is mostly the
driver, the buffers made anew each picture and the texture names; the game's is the game. Parts without bones (rooms) no longer carry 3.7 KB of empty matrices
each in the per-picture buffer (about 40 % of it in the street).

Entering a room (`.work/tools/meshes/cost.py`, 2026-12-25): the renderer's longest picture to build on the way in was 17 to 30 ms in the street and 12 to 21 ms
in the tutorial fight from run to run, mostly decoding textures (up to 8 ms) and the engine's skies (up to 12 ms); these are made ahead now ("Textures ahead").
Placing the meshes took up to 1.9 ms of it when the buffers were made anew for each new mesh, 0.8 ms now. The game's looks at meshes and texture sets took up to
0.9 to 1.5 ms of a vblank when every 30th was at all of one, 0.14 to 0.66 ms in slices; a set that is new or changed is summed whole once (up to 1.4 ms), as it is sent whole.

The longest pictures over 80 s (`.work/tools/smooth/cases.py`, 2026-12-25, 1920 x 1080, one run each, before and after "Textures ahead"; ms a step took beyond its
vblanks, the renderer's part in brackets, the film from its start; the machine was shared, so 1 to 5 ms either way is noise):

| | room, two room changes, two autosaves | start of a fight | large effect, attacks | ev1310 from the Theater | main menu |
|---|---|---|---|---|---|
| before | 46 (18) | 34 (2) | 35 (0.6) | 34 (48) | 43 (0.4) |
| after | 42 (7) | 11 (0.7) | 27 (0.2) | 4 (0.5) | 11 and 50 in two runs (0.2) |

What is left over 4 ms is the game's own work in one step: a room change (loading), the start of a fight, the load of a large effect, the native menu's opening
(its tables 6 ms, its first snapshot 6.6). An autosave cost the game 0.04 to 0.16 ms. Uncapped through eight rooms round and round, then ev1310 and its fight
(`.work/tools/smooth/mem.py`, 100 s): the game stayed at 80 to 82 MB and the card at 278 MB (326 in the film); xsg-gpu grew from 470 to 620 MB, less each round
(2 MB the last), the same before.

Since then (`.work/tools/smooth/`, 2026-12-25, one run each): a room change's lookups of files in the disc's archives took 8 ms of it and are gone from the
profile (an index, `port/runtime/cd_index.c`); what is left of a room change and of a fight's start is the game's own setting up and drawing, reading and
unpacking under 1 %. The camp menu's first snapshot with 544 items: 3.8 and 5.8 ms in two runs, 6.1 to 6.4 before (the items' descriptions 0.25 ms instead of
1.2: `pm_words` compares a letter first), the tables 0.35 ms (read once since). Through the eight rooms uncapped (`mem2.py`, 110 s), xsg-gpu: 458 to 550 MB before, 412 to 432 MB with the heap as above
(`eg_heap.cpp`, `eg_frames.cpp`), minor page faults 71 000 before, 6.6 million with the fixed limit alone, 480 000 with both, the CPU the same within the
noise (45 to 50 s). Over 330 s: 417 to 480 MB, the driver's memory behind the command pools of the four threads growing; with the uploads in batches
(`eg_upload.cpp`) 366 to 396 MB, and over 600 s 340 to 346 MB: the device's mappings stay at 112 MB (165 before), the rest of the process's own memory
goes from 100 to 113 MB, 111 to 113 in the last three minutes (it grew 7 MB a minute before). The game process (`game2.py`, 330 s, 123 rounds of two
room changes, F5, the camp menu, a fight and F9, a film and F9): 101 to 105 MB, 5 threads, 8 open files, 4 shared mappings, the same from round 13 on.

Pacing in play (`pace.py`, 2026-12-25, game at 60, three rooms walked through and a fight, 60, 120 and 144 pictures a second and free running): all
pictures on time but one at each room change (a cut: nothing lies between) and one where a game camera's forecast stops being trusted (above); before,
that change held every other picture for a third of a second. The fight: none late at any rate. The opening of a fight is the game's own 30 a second.
From the pad being read to the picture: 4 to 5 ms (median) walking, where the game says what comes next; 37 ms in a fight, which does not (one step and
its lateness: between two steps), the same at 60, 120 and 144. Before the pad is read: up to one step (33 ms, 17 on average: the game reads the pad
once a step) and up to 8 ms until the input is taken from the window (the UI's tick, 125 a second). Not measured: the display's own queue (headless).

`resolution = 200` adds 0.6 to 0.7 GB on the card. From the pad being read to the finished picture, third person, walking, 165 to 175 pictures a second: 6 to 7 ms, with the classic one 82 to 85.

What only the classic renderer needed, in the test room `field` with the engine alone (2026-12-25, before it went, `.work/tools/scene/cost.py`): the VU1 programs that
still run took 0.04 % of the game thread's time (it was busy 6 %), the classic renderer's 4 MB copy of video memory was never touched, the GS's 150 MB were not made.

With the classic renderer gone (`.work/tools/scene/lean/`, 2026-12-25, headless at 1920 x 1080, the default settings, one run of 20 s each in the test
rooms, the machine shared; ms of CPU a second, and MB on the card; `spy64.so` sampled 8 s of each, at 1 kHz of the process's CPU, and was not left out
again), before and after Granite kept its spare memory (`port/gpu/CMakeLists.txt`):

| | field, 60 | field, 120 | fight, 60 | fight, 120 | ev1140, 60 | ev1140, 120 | menu, 60 | menu, 120 |
|---|---|---|---|---|---|---|---|---|
| xsg-gpu, before | 127 | 166 | 130 | 171 | 112 | 145 | 43 | 43 |
| xsg-gpu, after | 78 | 101 | 58 | 82 | 64 | 86 | 31 | 31 |
| its main thread, before | 60 | 62 | 63 | 69 | 51 | 57 | 39 | 37 |
| its main thread, after | 30 | 31 | 27 | 28 | 25 | 28 | 26 | 24 |
| the card, before | 814 | 910 | 815 | 895 | 830 | 910 | 629 | 662 |
| the card, after | 814 | 878 | 831 | 879 | 798 | 846 | 614 | 630 |

A third of the main thread was the driver: each step's picture and the frame rate's needed a 16 MB piece each, and Granite kept one spare of a size,
so pieces were made and freed anew at every step (in the field 90 a second); in the menu a 17.7 MB copy of a buffer, which Granite never reused at all.
Now 14 calls at most in 8 s, from 2,400 to 2,500. The spares are kept on the card only; of the computer's own memory one of a size, as before (four put 14 to 20 MB more
into the process). The game's own CPU (7 in the menu, 50 to 80 elsewhere, from run to run) is not touched by this. What is left: in xsg-gpu, the
step's own picture, reading the GS stream for the texture names (`Collector`, `names::Look`) and the menu's frame on the main thread; on the frame
rate's thread its drawing and the way between two steps (`Way`, once a step pair). In the game, the game; of the port's, `eg_game.cpp`'s look-ups
(6 %), `gs_bridge.cpp` (6 %) and VU1 (3 %); its DMA thread wakes 100 times a second for nothing measurable (it serves a channel nobody started; 10 while the
game is held), the sound driver's 200 (2 ms a second, with sound off too: the game's sound timers run on it). Memory: the game 80 to 100 MB; xsg-gpu 350 to 380 MB,
of it the driver's mappings 55 to 75, the heap 57 and the 32 MB ring, which both processes count but which is there once; it carries files and
interface pictures of several MB and the fights' GS stream, and stays.

On the other cards (`.work/tools/scene/lean2/`, 2026-12-25, one run each, headless): on the Raphael (`renderer.gpu = 1`, RADV, the Deck's driver)
the spares took the driver's buffer calls in 8 s in the menu from 240 creations, 480 mappings and 240 frees to none, Granite's allocations over a run
from 1428 to 694 in the field and 2335 to 571 in the menu, the card's memory from 604 to 571 MB (field) and 572 to 558 (menu), xsg-gpu's own from 205
to 153 MB; the field and ev1140 came out the same to the pixel, and nothing hung. On lavapipe (resolution 50) the allocations at boot went from 675 to
71 and the field looks right.

The longest pictures a player sees (`gaps.py`: the frame rate's log at 60, through two rooms and back, the menu twice and ev1140, 2026-12-25): 33 to 34 ms
on the RTX 5090 and on the Raphael, at each room change, the menu's way back and the film's camera cuts. A cut has nothing between its two steps, so
the new one stays for its whole step (the cut branch of `Time::At`; such a picture is the same as the one before and is not presented again). The
menu's opening has none. The 100 to 215 ms measured before were the sampler's own: `hitchspy.so` sends a signal to every thread every 2 ms, and
`nanosleep` comes back early from each (Linux never restarts it), so it changes the pacing it measures. It is for where the time goes, not for how
long a picture stays. So was the 68 ms at ev1140's start on the Raphael (the frame rate's thread on Granite's device lock): without it (`amd7_rooms`),
no picture there took over 18.5 ms in the first 3.4 s, the film's longest are its two camera cuts (34 and 33 ms). In a fight on the Raphael (at `gaps.py`'s settings then: `resolution = exact` with `native_scale = 2`, 896 lines, and `frame_rate = 60`, 90 scene
pictures a second; not what a player there gets, see "A weak card"), the gaps are 36 to 67 ms: steps came 4 to 7 vblanks after their pad, and over 20 ms went by on 200 to
244 of 600 vsyncs (its main thread drawing each step; the game was not held: no full-ring stalls then). The Game Over screen comes 30 a second ("no
camera": nothing to be drawn between).

Waits for the disc (`loaddoor.py`, the Raphael and the RTX 5090, a log of each file asked for): from F9 to walking 54 vblanks, of which 6 to the room
change; then the check's own wait for a room 20 frames old. The 44 files are read in the vblank of the change, each in one go. From placing her by a
door of cf2120 to cf2110: 66 vblanks, her walk into it and its fade; its 89 files in one vblank, and walking at once. Nothing waits for a drive there;
what is left is the game's fades and scripts, timed by vblanks. The area map then reads the place's rooms one a step (14 in cf2120's), which nothing
waits for (`areamap.c`).

Waiting: from starting the program to the game's first vblank 0.6 s on the RTX 5090 and 0.8 on the Raphael (0.24 s on 2026-12-26, a first start with empty caches: `.work/tools/steady/start.py`; the pipeline list's 1.9 s and the title's sharp picture, 2.5 s, on threads under the logos); what follows up to the title is the game's
logos and its film, in real time (START skips them). The game's CD thread took one queued file per step of the game (two vblanks),
which only the PS2's drive made necessary: a read here is done when asked for. It now takes the next one in the same turn, for up to 4 ms a vblank
(`xgl_cd.c`, `disc.c xsg_cd_more`). From walking into an enemy to the first command: 98 vblanks before, 62 after (same build, one run each, the same
picture then; with the sampler, which does not move it: 72 from the touch to the first command with and without it), its 28 reads at the fight's start in 28 vblanks instead of 62. Fades and sounds are timed by vblanks and are untouched.

Doing nothing (`idle.py`, 10 s each, ms of CPU a second and wakeups a second, game and renderer, RTX 5090; the Raphael the same within 3 ms): the title 38
and 60 (its film: the game decoding it, the renderer taking each picture in), walking 58 and 36, the game's pause 43 and 35, its menu 9 and 21 (the game
still draws its scene behind them, 30 times a second), the system screen 4 and 6 (wakeups 357 and 67, now 268 and 67), the window in the background 2
and 9 (219 and 67 wakeups), now 0 and 1 (75 and 20): there the game is held and only the "Paused" box is drawn, so the held vsyncs come 15 times a second,
not 60 (`pm_system.c`), and the DMA thread naps longer while held. What is left in the background: the sound driver's thread, 50 a second (sound is held then).

Against the GS (`engine = ps2`) at 512 x 448, 0.00 to 0.07 % of the pixels off polygon edges differ by more than 8 in cf0230, cf0520, ev1020 and ev2110. In one picture of ev2450 it was 0.80 %,
by a dark strip that was looked into afterwards. Other rooms were not compared.

## Tests

`debug.engine_alone = 0` keeps the GS fed beside the new engine (for `GPU_MSG_READ_VRAM`), `engine_extwrite = 0` leaves out EXTWRITE's copy, `engine_solid = 0` draws every part with its `discard`, `engine_shot` writes pictures of given vblanks (read again whenever a setting changes, so a test can ask for them as it goes: `SET=debug.engine_shot=V,..`), `engine_edges = 0` leaves out the black where a field room's set ends beside 4:3 (CAMERA.md), `engine_lean = 0` draws all the side targets also where only the soft effects or the edges want them, which read only depth and class (`eg_side.cpp DrawSides`), `engine_seq = FROM,TO` writes every picture the frame rate shows while its newer step is in FROM..TO, at half size, and logs its two steps and moment (the pictures between the steps in a row, as a fast screen gets them; the first stalls the frame rate for about 27 ms), `engine_mid` makes every step from its neighbours and logs the
error, `engine_large = FROM,TO` takes those vblanks' steps for ones with something large missing, `engine_kept` logs what is kept of models and textures. `gpu_prof = 1` adds two `[prof] engine` lines each 60 pictures: the card's time a picture, the size `auto` has, and by passes (the sides, the parts, the prims, the prims over all of the picture, the scene's end, what is drawn after it, the finish; by timestamps between them, so a pass carries what the card still had of the one before). `engine_drops` logs, by reason and name, what the engine leaves out of its pictures: a part without its mesh or with a mesh made for another program, a texture without a name, a prim's texture it cannot read or the card had no room for, a copy in a format it does not take, a texture that reads texels no upload wrote (`unlaid`, counted once when it is made; only the title's logo does, at its first vblanks); one line when a kind starts being left out, one with its count when it stops for a second. The game adds a line for a model's program that was not run while the engine is alone and no part came for it (`EgUnrun` in `port/runtime/eg_game.cpp`). A draw that is made but wrong (ev2020's see-through figure, `spec/WIDEEV.md`) does not show there. `[prof] glow` gives the glow's time each 120 pictures. `engine_nap = MS` makes the texture threads (`eg_ahead.cpp`, `eg_surface.cpp`) wait up to so many milliseconds at random before each job, for work that comes late (as `sound_nap` for sound); `engine_fail = N` makes every Nth texture image come back empty, as when the card's memory is full: such a texture is drawn without for that picture, made again at its next draw, and logged (`[engine] no room on the graphics card ...`, at 1, 2, 4, ... of them). Before 2026-12-26 it stayed empty and its draws were left out until the scene's end: parts of a room black, more or fewer from run to run, the picture once seen in ev1310 with eight runs on the card (TODO.md). With one in four failing, ev1310's pictures came out as a clean run's, pixel for pixel (`.work/shots/steady/f4_after`). `card_mb = MB` takes the card's own memory as that small: what would go over it fails as on a small card that is full (A full card); `card_log = 1` logs each piece of memory taken from the driver and given back (`[mem] + KB heap mode dedicated`; `.work/tools/steady/memlog.py` adds them up). The second `engine_kept` line splits what the GS's buffers, their copies, the depths, the alpha copies and the targets kept for reuse take. `hdr_test = FOLDER` acts as if the screen were in HDR (200 and 1000 nits): it checks the encoder against its formula (`hdr_selftest.txt`) and, without a window, keeps the picture with the most highlights it has read back, tone-mapped (`hdr_look.png`), with what is brighter than white in colour (`hdr_glow.png`).
