# The third-person camera

`[game] camera = free` (settings: Gameplay > Camera; default `fixed`, the game's own).  Behind the leader while the
player walks in the field; cutscenes, scripts that place the camera, battles and minigames keep theirs.

| | |
|---|---|
| mouse, right stick, arrow keys | turn it (`camera_mouse` for the mouse, `camera_speed` and `camera_curve` for the stick and the keys, `camera_invert_x`, `camera_invert`); W A S D and the left stick walk by its direction |
| R3 (the right stick's click, the key 3) | turns it behind her (`camera_center_button`: R3, L3 or none) |
| mouse wheel | nearer, further, on top of `camera_distance` |
| left / right / middle mouse button | CIRCLE (talk, examine), SQUARE (shoot), TRIANGLE (menu) |
| nothing | after a moment it comes round behind her while she runs (`camera_follow`) |

`camera_fov` is its field of view from top to bottom (the game's cameras have 40 degrees).

## Where it is (`port/runtime/freecam.c`)

`game.c` calls `xsg_freecam` after the game's own camera, which runs as ever (camera areas, fog, scripts) and is then
overruled.  It is a ball of 22 cm that is pushed from the leader's head to where the camera should be and stops at the
first thing that is drawn: at once when something comes between, slowly out again.  It feels to both sides as well and
comes nearer before an edge is in its way (`feel`), or it would jump where it grazes one.  Going out again it eases in and
out (`away`): a little faster each step up to a speed that shrinks as it nears its distance, at most 15 cm a frame, so a wall it passes lets it go without a
jolt, and only after a third of a second without coming nearer: down stairs between walls it went in and out four times in
40 frames (cf1850); not within a metre, where she fades.  Nearer it goes the same way, at most 20 cm a frame, and `feel` looks 2 to 20 frames ahead as she turns, tilts and walks
now (every second frame while it turns: at full speed a pillar passes between two looks 5 frames apart), and from a third of a second
ahead it comes in evenly to be where that will put it in time (`need`): easing in as on the sides it came too late and jumped the rest,
0.6 to 1.1 m in a frame (cf0239, cf3010).  Turned by the player into a wall faster than that, it turns only as far as brings it
0.2 m nearer in the frame and the rest in the next ones as it comes in: it jumped 0.2 to 0.4 m in one frame turning at full speed at a
pillar's edge (cf1850, cf3010; none in `brk.py` there now).  It feels above and below as well as to the sides (`feel`): looking
down on her from 3 m, the top of a post beside her came into its way for two frames as she walked past, 1 m nearer and out again
(cf1850).  Her way ahead ends at a wall, not at a lintel over her head nor a step at her feet, and
where the ground does, and goes at the ground's height: taken straight on, turning onto cf1850's stairs at a slant went into their side
wall, and climbing the Woglinde's stairs (cf0241) went on over their head into the ceiling; it came in to 1 to 1.4 m for walls she
never came to.  What it counts as tipped ahead is only what the player (or the button) did, not `rise`'s own 0.02 a frame: taken to go
on, that was a look from above that a lintel stopped, and it went in and out between 0.5 and 1.05 m at cf1850's stairs' head.  Only a
wall nearer than that takes it at once; on a ladder above and below too, or going
down past a ledge it would sit just over it, the ledge filling the picture, and then jump under it.  Her head's height is that of
her highest joint, so it fits every leader and the A.G.W.S.  The point it turns round is at 0.6 of her head's height, raised up to 0.4
more where nothing over her head is in the way; blocks lower than her head (a crate at her chest) are not (`xsg_walls_up`): walking
against one after a fight it was pushed down 0.5 m at once and then 0.65 m more (cf0239).  Near a wall it rises and looks over her head, and how high it may go
there looks 10 frames ahead too: a beam she walked under brought it down 0.4 m at once (cf0239).  A low wall, a railing or the
stairs she goes down, behind her: it rises over it, looking down by up to 0.4 more (`rise`), where that brings it at least 0.6 m out
and to three quarters of its distance, for where she is and where she will be in 12 frames; 0.02 a frame up, and down again half a
second later, slower, and only where that does not push it in.  Higher walls, a ceiling or a beam: it stays nearer as before.  At the
head of cf1850's stairs it stays 2 m out or more now.  Within half a metre she fades,
and anybody else when it is in them or about to be (`xsg_freecam_shows`, `act_2.c`; machines from type 1618 on are wider): people
and units are no walls to it, and a security robot walking into it filled the picture (cf0241).  In a new room it starts behind her, or to the side when a closed door is at her back.  Back from a menu, a talk or a
fight where she was (within a metre, the same room) it goes on from where it was; set anew it came 0.8 m at once after the menu, and
0.25 m in the first frames back from a fight (cf0239).  When a wall pushes it
within half its distance and nobody has turned it for 1.5 s, it comes round slowly to the side with more room, or behind her
where both are alike (`clear`, with `camera_follow`): she could stand with her back to a wall for good (cf0550, 2026-12-25).  Once
going it keeps its way until the other side has clearly more room (0.3 m): by the nearer of the two it went to and fro a quarter turn
every few frames against cf0241's shelves, her face and her hair in turn.  Where the player has just turned it, both wait as they
are (0.8 s to come round behind her, 1.5 s to clear a wall), near or not: a player turning it there may mean it, so a metre from
her over her head along cf0520's ring lasted about a second (TODO.md).

She faces it, walking, and a wall holds it within half its distance (`toward`, measured as it would be without its own look down):
the player walks back toward it, and it backs onto the wall.  Then it looks at her rather than over her head (the lift goes down to a
third), and comes round to the freer side a fifth of a second after the stick stops turning it instead of 1.5 s, and faster,
going by the room at the player's own tilt.  While it comes round by itself she keeps her way as long as the stick is held as it was
(`xsg_freecam_walk`): going by the camera, she turned as it turned and went round along the wall with it at her head.  Meanwhile it
looks down at her a little, steeper as long as each step takes it 0.2 m further out, to 1.2 m and to 40 degrees at most, 0.015 a frame
(about a second for that); only in a dead end (no room a right angle to either side either) further, to 60.  The look is held while
she walks at it (let down at once, the room it got by it went again, and it went out and in by 1.5 m every second or two, cf0510), and
goes back to the player's tilt in about a second once she does not, or the room is there again.  Nearer than 1.2 m she fades too, to
less than half at 0.5 m.  Seen with `.work/tools/feel/toward.py` (she walks at it for 150 frames, nobody turns it, 2026-12-25):
against cf0241's shelves it is 0.45 to 0.6 m from her for about a second, at most 25 degrees down, and then 2.6 m behind her at the
player's tilt, she walking into the wall; in cf0510's small room it goes out to 2.4 m and is back at the player's tilt within a second.
Before, it looked at her from 60 degrees above for seconds, the ground filling the picture, and at the top of cf0241's walkway stairs
it once stood still where both sides were alike while she walked on until it was a third of a metre from her, over her head.

`look_at_player.c` takes the stick's direction from it, and in every direction instead of sixteen (`xsg_freecam_walk`).  Into a room
with the stick held she walks on as she came in, until it is let go (for more than 8 frames: the game has no stick for a frame of the
room's first ones) or turned by more than a third of a right angle: the camera there starts behind her or to the side, and with the
stick held to the right as she went through the door (the camera was at her right) she turned right after it and walked along the wall
(cf0030 to cf0040).  Seen with `.work/tools/feel/door.py` (route.py's saves, nav's walk through the door and its stick held on for 90
frames, 2026-12-25): cf0811 to cf0870, on 3.5 m and up the stairs, the camera within 34 degrees of her way; cf0870 to cf0820, within 74
degrees, until a fight; cf0030 to cf0040, on 4.3 m into the hall, until the lieutenant's event.

The stick turns it along a curve (`camera_curve`): linear, standard (the square, slow near the middle for small corrections) or precise
(the cube).  The mouse has its own sensitivity (`camera_mouse`), and both turn the other way with `camera_invert_x`.  The centring
button (`centre`) brings it behind her and level in about a quarter of a second, and the stick takes over at once; it is the game's
R3 (or L3), so its key follows the bindings, and photo mode gives it up when they share it (`xsg_input.cpp` `CenterButton`).

On a ladder she hangs so near to the wall that the camera would be pushed into her head whatever its direction.  It turns round the place half a metre before
the ladder then, and comes round to her back until the player turns it (`ladder`).  `get_ladder.c` takes up as up and the sides as her own on every ladder; the
game's stick goes by the room, where the way up a ladder at a side wall is to that side.
Down is down the same way, from the top as well as after turning round half-way (tried in cf0230 and cf2480, 2026-12-25).

## What stops it (`port/runtime/freecam_walls.cpp`)

The game knows walls only as the end of the ground.  The room is one model; its triangles (the strips its blocks send to
VU1, `freecam_model.h`) go into a tree of boxes when it is entered.  That is read a part a frame, so no frame takes more than
about 11 ms (cf1800, the largest): the patch (below), then the triangles and the tree, then their groups of four
(`xsg_walls_ready`).  `game.c` starts it every frame of the field, also while a script has the camera; the game's camera
has the first two frames of a room, which are still under the cross-fade from the last one (`map_1.c MapChangeFadeSet`).  Blocks that move and the map's units (doors, lifts,
boxes) are read every frame while they are near, but not what somebody carries (Shion's plate of curry is a map unit), nor
what turns on the spot: the signs of save points and shops pushed the camera away with every turn of theirs.
Things that are only blended (light, glass) do not stop it, except a window with nothing behind it.

It asks some hundred times a frame how far it comes, a good part of them for the pictures in between.  SSE throws out what
certainly is not in the way, four triangles at a time; the exact test has the last word, so the answers are the same to the
bit as without it.  While she stands and nothing near her moves, nothing is worked out again.  For that, and so that the
camera does not graze an edge at one time and pass it at the next, her breath does not move it (`freecam.c tall`).

VU1's strip program has no clipper: it drops a triangle whole when one corner is behind the camera or far outside.  From
the middle of a room that is the floor at her feet.  While this camera has the picture `gs_bridge.cpp` keeps such
triangles for the native renderer (`WholeAdc`) and adds them, clipped, to the packet for the GS (`WholePacket`).

## Rooms with an open side (`port/runtime/freecam_patch.cpp`, `freecam_rooms.h`)

Many rooms look like a stage from the inside: nothing stands where the game's own camera does.  A survey of the walkable
rooms (64 places, 16 directions each) found nearly 90 of 180 open somewhere, about 55 of them widely.

- **The game's own walls**: 86 rooms have hidden blocks, and in many these are the wall and the ceiling the original's camera
  looks in through; the room's script hides them.  With this camera they are shown (`freecam_model.h Kept`: blocks called
  `ten` or `kabe` and a number, and a list), only while the room is entered to be drawn (`map_1.c`).
- **Patched**: `freecam_rooms.h` has one line per piece: a box round a stretch of the room and where to put it again, turned,
  repeated or mirrored.  When the room is entered the pieces become a model like the room's own (same textures, painted
  light, fog), drawn behind it by `map_1.c MapDraw` while the camera has the picture.  The file has only numbers, nothing
  of the game's data.  Each block is read once and cut by each piece near it once; a repeat only moves the cut triangles
  (cf1800: 11 ms instead of 330).
- **Drawn on upwards** (flag 16): painted woods that end in mid-air ten to fifteen metres up.  The last strip of the picture goes on
  to `to_y` and fades away there.
- **Kept away**: where a room stays open the camera does not turn there.  Rays measure all around her how much of the picture
  would be empty, a few directions a frame.
- **Not up**: nor does it tilt up to where more of the picture would be empty than when it looks straight on, as it starts.
  When she walks on under the open part with it tilted up, it comes down by itself.  The right hall of cf0820 has no ceiling,
  nor any hidden one.  cf3070 had none either: it has a piece now, a square of its own floor, darker, at 5 m where all its
  walls end.  Nor had the corridors of cf1751 but the part on the right: its ceiling, 8 m up where all the walls end, goes over
  the rest now.  cf2210 had none of cf2070's pieces (its map is 1319, not 1306): it has them now.  Kukai's streets (cf2030,
  cf2160, cf2210) have no sky in the data, hidden or not; the game's own camera never looks up there, so the black above them
  is as the original has it.  cf1210's great hall had a black square high up on the west:
  its great wall again there.  cf1850's ceiling ends 16 m in over 8 m walls: the ceiling again four times further on.  cf3010's gallery
  (the simulator, map 1401) has no ceiling and walls of 6 m: the shaft's floor again, darker, over all of it.  To find
  such holes: `.work/tools/lead/tiltwalk.py NAME ROOM` in the game, `.work/tools/feel/upscan.py` (rays on the dumped rooms, list in
  `.work/shots/feel/upscan.txt`) without it.  A player trying to break the camera: `.work/tools/feel/brk.py NAME ROOM...`; on ladders, lifts, out of a fight, after a
  load, through a door while tilted and into a cutscene: `brk2.py` (`BRK_ALL=FILE` writes every frame with the game's frame counter;
  where it went on by two, a step twice as big is no jolt); a lift ridden with the camera turning: `lift_ride.py`; a lift and a
  cutscene from the story's saves: `ride.py`; a player walking about, talking and opening: `play.py` (`PLAY_FAST=1`: turned as fast
  as a player turns it).
- **Open on purpose** (flag 8): under the sky or in space neither applies.
- **Beside 4:3 with the game's camera too** (flag 32): where a room's model ends inside 16:9 under the game's own camera, as at the
  right end of cf2210's street (map 1319; cf2070 is map 1306, the same set).  While the picture is wider than 4:3 and the new
  engine draws, these pieces alone become a second model (`freecam_walls.cpp Beside`, its own store), drawn the same way.  The
  engine is told by `EG_KIND_BESIDE`: such a triangle is dropped inside 4:3 (`eg_part.frag`, mode bit 16384) and casts no
  shadow, so the 4:3 picture stays as it was.  cf2070 and cf2210 have the walls over the gates and the gates' far side so.

To try pieces without building: `[debug] freecam_patch = FILE` with such lines.

## A sky over Kukai's streets (`port/runtime/sky_night.cpp`)

cf2030, cf2070, cf2160 and cf2210 (maps 1302, 1306, 1323, 1319) have nothing over the roofs: the game's cameras never look there, and
this one saw black.  Kukai lies in space, and the game shows it so (cf2020's sky, MC_KUK02 `utyuu`), so with this
camera a ball 100 m round it is drawn with the room, as cf2020's looks on screen: a dark navy, lighter toward the horizon, with sparse
stars of about a pixel, the brightest about half white (more and larger ones, on black, looked like another game's sky beside it).  It is made in the
picture (`sky_kinds.h` NIGHT, `port/gpu/sky.glsl SkyNight`), with either `renderer.sky`, from no texture of the game; the ball
borrows a block of the room for its head and is called `xsg_night`, which marks it.  The game's own cameras do not get it.  With
`engine = ps2` it shows that block's texture under a light of 12 of 128: as dark as before, without stars.

## Skies that end (`port/runtime/sky_hull.cpp`)

The start's street and the ruins of cf2560 have domes with open sides, no foot or no top.  When such a room is entered the rest is made from
the dome's own rim: a panel over each gap, a foot below the horizon, a cap.  Each goes on with the texels it starts from.  This one is
drawn with every camera, and has no setting.  How skies are drawn: NATIVE_RENDERER.md §12.

## Cutscenes beside the 4:3 picture

Two backdrops end there.  They get what is missing in the same way, only while the picture is wider than 4:3 (`Dome::wide`): the beach
(ev2561) a panel over its open east side and a deeper foot; the council's hall (ev2010, ev2021, ev2101) its stars and planet once more in small
pieces, since the VU program drops a large triangle with a corner behind the camera.  Do not cut a panel between horizon and top:
scenes multiply the painted light up to its limit at each corner, and new corners show as a band.

Figures that a script switches on or off just outside 4:3, in the middle of a shot: `port/runtime/aside.c`, a line each (ev2300, ev1080).

The new engine drops such triangles as the VU does only inside the 4:3 picture.  Beside it a triangle with a corner outside the guard band
or behind the camera is drawn (`eg_part.frag`, `eg_side.frag`: draws into the screen, mode bit 8192).  That closes the end of ev2160's warp
tunnel without a dome.  Inside 4:3 the rule stays, since close-ups through a wall count on it, and so does it beside 4:3 for a triangle
that is also seen in the 4:3 picture (`eg_beside.glsl`): there the game counts on the drop too.  Kept, the room's own wall that the camera looks
in through covered the sides up to a hard edge at 4:3, a flat pale colour or a veil (cf0351 Virgil's talk, cf0390 at the hangar's desk).  To
tell, each fragment gets its triangle's three corners (`eg_part.vert v_corner`: in a strip any three in a row have different vertex numbers
mod 3) and cuts the triangle to what lies in front of the camera inside the middle 512 pixels.  A sky the game marks (`kind` bits 8 to 15,
`sky_kinds.h`) keeps the rule beside 4:3 too: it is a few huge pieces over one another, and the drop picks the one to be seen.  Kept,
another piece of ev2020's space covered its star field beside 4:3 (200 to 400).  Such a triangle's corners keep their
depth unclamped (`eg_part.vert`): it runs straight in clip space, so what the GPU cuts off at the camera lies at the right depth.  Clamped,
the floor behind a close-up came in front of the face beside 4:3 (ev3391 3432).

The new engine also keeps DATE (draw only where the top bit of the alpha says so) for model parts (`eg_scene.cpp`, `DateReady` in
`eg_prim.cpp`).  The game lays its projected shadow by drawing parts of the room once more, darkened, inside marks it put in the alpha.
The widened culling brings more of the room into that pass (the pillar `hashira_original09` in the council's hall, ev3391's floor), and
without the mask all of it went dark: the black wedge of ev2021, ev2101 and ev3391.

Most of the hall's close shots lay the shadow without DATE: the room drawn again as colour times the shadow picture's alpha, which the
game reads with REGION_CLAMP from the left 256x224 of a work buffer 512 wide.  That buffer is as wide as the picture, so the engine widens
it as it does the screen.  A read that reaches both of the picture's edges goes on beside them (`ReadBuffer` in `eg_prim.cpp`); any other
read ends where the clamp says, also plain CLAMP at the texture's size.  Before, a clamp from 0 counted as reaching the edge, and the
shadow read the never-drawn part left of 0: alpha 0, black, inside 4:3 too.  The clamp's far edge is our pixel holding the GS texel's
corner, which the GS goes by, not the far side of that texel: ev3391's shadow draws its border half a pixel up and left, so that side, never
drawn at our size, put a black wedge on the box beside Momo (with `shadows = 0` and at 4:3 too; `.work/shots/shadows2/wedge_fix_43.png`).

A flat fill drawn over all of 4:3 and past it is stretched to reach as far past the wide picture (`Prim::fill`, `Image::flat`).  ev2042's
red alarm is a 700-pixel square from a 32-texel image whose last column is dark; it ended short of 16:9 at the right.  Being flat, the
middle is the same.  Any other image drawn so, with CLAMP or REGION_CLAMP across, has the corners beside 4:3 moved out to the wide
picture's edge and its texture carried on along the same line, so that the clamp repeats the texels at its edge there and the middle
stays as it was: the flash in the fights, a 632-pixel square of a 64-texel image, ended in hard edges at 21:9 (battle_kosmos 1560).
A picture drawn so with its texture repeated but shown once, whole (a small film laid over a scene as a memory: ev2561's soldiers over the
white beach, ev2420 at 1646, tilted), has no more of it: its corners go out the same way, all of them, also those just inside 4:3, and
past 4:3 its edge's texels darken into black over 48 of the GS's pixels (`eg_prim.frag`, flag 4096).  The bare scene showed beside it,
white and grey at the beach.  ev3250's flashback covers the width by itself and is not touched.
An untextured sprite over the whole width (x 1 or less to 511 or more: a clear, a fade) goes out to the wide picture's edges at least,
and to the top and bottom rows where it ends within a line of them.  Moved out only by the sides' width, the clear ended a column short
at the right and a row short at the bottom; beside 4:3, where the room has nothing, those kept an older picture's pixels, and ev2042's
red alarm added up to full red on them in cf0840 (`.work/shots/sides3/edge/`, `.work/tools/sides3/edge840.py`).

The swirl into a fight is one mesh of some 7,600 triangles over exactly the 4:3 picture, reading a copy of the screen.  Screens and
their copies are as wide as the picture, so the engine widens such a mesh about the middle, its texture with it, and the swirl takes
the sides along, as the classic renderer did (`BeginPrims` in `eg_prim.cpp`).  Before, it was a 4:3 swirl between black bands.

Where a shot's room simply ends and nothing was made there to be seen, the shot is framed narrower, black beside it, rather than given
scenery that was never there: `port/runtime/wide_frame.c`, a line each (the scene, the box the camera is in, the width in the GS's
pixels), carried by `EgStep.show`, so with `renderer.engine = new` only.  ev2401 (the hangar's back wall, which ends at 16:9 too) and
ev2090 (the galley's open door) are framed at 588, about 3:2.

## Cutscene shape (`[display] cutscene_shape`, `port/runtime/scene_shape.c`)

The player may show the scenes drawn by the engine (`ev…`, new engine only) narrower than the rest of the game: 4:3, 16:10, 16:9 or 21:9,
black at the sides; `game` (the default) as everything else.  The field, fights and menus keep `widescreen`; a shape within 3 % of the
window's width or wider is the window's, so nothing changes there.

- The game side picks the width once per step (`xsg_scene_shape_next`, after `EngineEnd` in `eg_next.cpp`): while `xsg_room_scene` is
  an `ev` scene and the field loop runs it (`xsg_game_kind`, `src/main/game.c`: 1 to 3, so not in a fight), the shape's width in the
  GS's pixels (512, 616, 684, 896), else 0.  It goes there over 30 vblanks, eased, never in one frame: an `ev` scene often opens with a
  crossfade from the field's last picture, and cut at once that lit picture jumped from wide to 4:3 in the middle of the fade
  (`.work/shots/display/f1_3440_43/` against `f2_3440_43/`).  Between rooms (kind 0) it holds for up to 10 vblanks, so a scene that
  follows a scene keeps its bars through the black.
- The width rides on `EgStep.shape` (the old padding).  The game's culling goes by it too (`xsg_widescreen_cull` in `settings.c`):
  scenery left out beside the narrower picture is not drawn.
- The engine plans its picture at the window's width and narrows it (`Shaped` in `eg_scene.cpp`), the way films and 4:3 2D were
  already narrowed (`Narrow`).  A ring of the last eight narrowings, keyed by the picture's width, tells the presenter how wide a
  picture is (`NarrowWide`), so one that is still in the swapchain's queue when the width changes is shown at its own width
  (`FrameW` in `xsg_gpu.cpp`): no single frame stretched or squeezed.
- The HUD follows what is shown (`xsgshape::Shown`, `ShownW` in `picture_shape.cpp`; `ui.cpp Begin`): the skip prompt and the
  subtitles (`dialog.cpp Caption`, wrapped within the picture) stay inside it; the System page and other full-window screens ignore it.

Seen (2026-12-26, `.work/tools/display/shape.py`, `chain.py`, `field.py`; pictures in `.work/shots/display/`): ev1200 from the Theater at
3440x1440 in 16:9 and at 1920x1080 in 4:3 with `frame_rate = 120`, its start, the skip prompt, a pause and its end, a skip into ev1210
(the bars stay through the black), and the field's jump into ev1200 (the bars slide in during the crossfade).  Not changed and seen
the same with `game`: the Theater's first picture and the scene's pause card are 4:3 (the film-narrowing of 2D-only pictures).  Not
seen: a fight that starts straight from a cutscene (its swirl reads the screen copy at the shape's width).

## Where a field room's set ends beside 4:3 (`port/gpu/engine/eg_edges.cpp`)

By the game's own camera 45 field rooms (23 sets) end inside the wide picture, 26 of them at 16:9 too (every room once where she
comes in, 2026-12-26: spec/WIDEEV.md, "Where the set ends"). Mostly black nothing beyond them; in the Woglinde's corridors (cf0060,
cf0110) the stars of the cabins' sky, which nobody inside sees at 4:3. Beside 4:3, in each row, what no surface of the set covers from
the picture's edge inward (the sky, or nothing: the side targets, `eg_side.h`) is black, and the set darkens into it over a 30th of the
picture's height: the share of what has ended in a box round each pixel, so the soft edge follows the set's shape and moves with it.
A row whose open part goes on into 4:3 is left as it is: that sky is the original's (cf2130's windows). Inside 4:3 nothing changes, and
the darkening goes to nothing toward its edge. The black is laid after the last opaque surface or sky, so smoke and glass come over it, and
before the interface. The picture is not made narrower: its width moving as she walks was judged worse than a black corner.

The game says which pictures are a field room by its own camera (`EgStep.field`: the room's name begins with `cf`, not third person), so
not cutscenes and not the third-person camera; nothing with `engine = ps2`. It has no setting: it comes with the wide picture.
`[debug] engine_edges = 0` leaves it out, to compare. It reads the side targets' depth and class. Where they are drawn anyway (High and
Ultra: the light; soft effects) it is laid in every field room, for 0.07 ms a picture more at 3440 x 1440, High, drawn at 200 %, RTX 5090
(`[debug] gpu_prof`'s `[prof] edges`). Where nothing else wants them (Standard), it is laid only in the 63 rooms whose set ends beside 4:3
where she comes in (`SetEnds` in `port/runtime/eg_next.cpp`, `EgStep.field` 2, from `.work/tools/edges/scan.py`), and the side targets are
drawn for it alone: only depth and class, only in the strips beside 4:3 (`eg_side.cpp DrawSides`). On the processor's own chip (Ryzen 7
9800X3D's, `[renderer] gpu = 1`, Standard, 1920 x 1080) that is nothing in the other rooms (cf0840), and about 0.45 ms a picture in cf0100
and in the forest's cf2410 (the strips 0.29 to 0.35, the black 0.10), where all the side targets cost 1.00 and 1.44. The picture is the same
to the bit. A room the scan did not see an end from, where one shows elsewhere, keeps what it showed before at Standard; five larger rooms walked
through at 21:9 (cf2210, cf0230, cf2560, cf2070, cf1710, `.work/tools/edges/walkscan.py`) showed none.  The soft effects read the same
depth and class, so where only they and the edges want the side targets, those two are all that is drawn, over the whole width
(`[debug] engine_lean = 0` draws all, to compare: the same picture).

## In-between pictures

With `[display] frame_rate` above the original the renderer makes pictures of its own between two of the game's.  For
these the game publishes the camera (`hud_shared.h HudLook`: the point it turns round, direction, distance, what the mouse
had moved by then, and how far it could go in the directions around), so that it turns with the mouse as it is now while
the world is a picture behind.  Both sides place it with `freecam_look.h`.
