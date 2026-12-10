# Native 16:9 widescreen: findings and staged plan

Research only, 2026-11-08, branch pc-port. "UNCERTAIN" marks things I inferred and did not verify.

## 1. Where the projection comes from (EE side)

The whole chain is in `src/main/xgl_camera.c`. Struct offsets are inferred from the `XglCamera`
layout at xgl_camera.c:89-133 and checked against the users at 0x470 and 0x4F0.

* `xglCameraScreenInit` (xgl_camera.c:24-62) seeds `resolution`, `window` and the scissor rect
  (camera+0x60..0x6C, i.e. `screen.window`) from `sRender.width/height` (512x448). It also
  seeds `clipRange` from `sClipRange_0`.
* `xglCameraViewScreen` (xgl_camera.c:692-755) computes:
  * `magnify = 54/(DISPLAY.MAGH+1)` and `aspect = 12.272727/magnify` (:706-707). This is the
    pixel-aspect correction, and **the constant PS2 widescreen patches usually hit**.
  * the guard band: `scaled = resolution * (4096-|2c|)/res` (:722-728), so
    `screenScale.x = scaled.x*0.5 = 2048` px for clip x/w = ±1 (:751).
    `screenOffset = centre + 2048` (:746). These are VU1 constants 966/967, uploaded by
    `nmlPacketAddScreen` (src/main/nml_packet_add.c:870-896).
  * `clipRange.z/w = projection * scaled/res` (:729-730): the guard-band extent in projection
    units. It reads the *previous* call's `projection`, because projection is recopied from
    `resolution` afterwards at :731-744.
  * `projection.x *= aspect` (:745).
* `xglCameraViewTravel` (:757-860) builds `travel.frustum[0..3]`, a 4x4 table:
  * rows: -x, +x, -y, +y;
  * columns: near/far at the **screen** edge (cols 0,1) and near/far at the **guard band**
    (cols 2,3).
  * The horizontal screen extent comes from `ratio.x = projection.x/projection.y` (:772).
  * The guard-band columns come from `ratio.z = clipRange.z/clipRange.w` (:774).
* `xglCameraViewVolume` (:862-945):
  * `xglMatrixStackFrustum` from **column 2 (the guard band)** x view-inverse gives
    `volume.viewMatrix` (camera+0x470, :912-916). That is the base of VU1 M962, the object→clip
    matrix (`_CurSetMatrix(camera+0x470)`, nml_model_set.c:2472/2500/3280/3502).
  * The 12 planes (6 at the screen edge, 6 at the guard band) go to `planeSet` (camera+0x4F0,
    :936-942).
* Scissor: `nmlModelFlushSub` sends SCISSOR_1/2 from camera+0x60 (`SCISSOR_F`,
  nml_model_set.c:6646, 6752-6761).
* Frame buffer: `xglRenderSetReso(1)` → `asDispReso[1]` / `asVramBase[1]` (xgl_render.c:886-897),
  which gives 512x448, FBW 8, and two colour buffers plus Z (port/gpu/native_fx.cpp:225-227 hard-codes
  512x448x32). VRAM is 4 MB.

**Consequence.** M962 and the VU1 constants 966/967 map the ±2048 px guard band, not the
screen. The 512-px screen is only the GS scissor. Clip space already holds ±4x the screen
width, so anything within 2048 px of the centre is transformed by VU1 / the C reference and
reaches xsg-gpu. **What drops objects at the new edges is EE-side culling against the
screen-edge planes (cols 0,1), not the VU guard band.**

## 2. Culling that would drop objects at a wider edge

* Frustum test: `_ModelCalcClipInit(camera+0x4F0)` loads `planeSet[0..1]`, which are the
  *screen* planes (face_point.c:887; wrappers at face_point.c:1417-1690). Callers:
  * map blocks: `nmlModelCalcClipMat2AllCam(&block->clipBounds, ...)` (nml_model_set.c:4907);
  * models: nml_model_set.c:4127, 4147, 3461, 3470;
  * joints and particles: jnt.c:3877, 4036;
  * hair: hair_test.c:583, 803.
  * Widening the x screen planes fixes all of them together.
* Map occlusion volumes: `xglCullingCheck` / `check_occlusion` (face_point.c:611-630, data from
  `xglCullingMapSet`, map_1.c:125) hide objects behind authored occluders. Those were tuned for a
  4:3 view, so objects might be missing behind an occluder that a wider view sees past.
  UNCERTAIN; `xglCullingIgnore` (face_point.c:833) can switch the check off for a test.
* VU1: there is no clipper. ADC is set only for vertices outside |w|, which is the guard band
  (port/docs/VU1_PROGRAMS.md:183-196). The batch "all ADC → kick qw 0" rule is the same test
  (VU1_PROGRAMS.md:213). At 16:9 the screen reaches ±341 px against a 2048 px guard, so
  **there is no VU-side change**. Set 2 sends per-vertex ADC bits (NATIVE_RENDERER.md:299-303),
  and those stay valid.
* Not checked (UNCERTAIN): actor/LOD visibility that is tested in screen space against 0..512
  (event actors, `sef*` effect emitters, the radar). A grep for 512/448 tests in src/ is still
  to do.

## 3. GS-side and native-renderer constraints

* paraLLEl-GS is the authoritative 512x448 frame: the composite, Z, the ownership GS and the
  effect snapshot all read GS VRAM (NATIVE_RENDERER.md:126-140, 572-580).
* Widening the GS frame would need FBW 9-11. That changes the VRAM layout (the frame, Z and
  texture pages in `asVramBase`), and the game's own frame-read effects (defocus TBW 8,
  NATIVE_RENDERER.md:559) use it. **Not feasible as a first step.**
* Native target size: `MakeRegion` takes `w` from SCISSOR/FBW and `ofx/ofy` from XYOFFSET
  (port/gpu/native.cpp:387-401).
  * `RenderGpu` passes `target = (ofx, ofy, 1/w, 1/h)` (native.cpp:504-507).
  * native.vert maps `px = scr - target.xy + 0.5`, then `ndc = px/w*2-1` (port/gpu/native.vert:40-51).
  * The per-batch GS scissor becomes the Vulkan scissor (native.cpp:576-584). **That clips the
    draw at 512.**
  * The MV scale is `966.xy * scale` (native.cpp:513-514).
* Composite (`port/gpu/composite.comp:27-87`): one output sample per `g = o/s` GS pixel. A native
  sample is taken only where the ownership plane (`gs[2wh+gi]`) says native. Outside 0..w
  there is no GS colour, Z or owner.
* Effects: `native_fx.cpp` triggers on a full-screen area measured against a fixed 512x448
  (:371-390). The replay and `Pmode` take `rg.w, rg.h` (native.cpp:956-957). Frame-read
  sprites sample the S× copy with UVs ×S (native_fx.cpp:977, 998-1041).
* Present: `Source()` crops the live image to DISPFB × s (port/gpu/xsg_gpu.cpp:428-453).
  `Fit()` already has `aspect = 16:9`, but it only **stretches** the image (xsg_gpu.cpp:410-421).
* Not native, so absent from any widened band: other VU1 programs (effects/particles,
  set 1, env), PATH2/3 3D, billboards, movies, UI. These are all paraLLEl-GS-only.

## 4. How PS2 widescreen hacks are usually done for this kind of engine

* Anamorphic: scale the horizontal projection factor by 3/4 (for example the `aspect`
  constant at xgl_camera.c:707, or `projection.x` after :745) so a 4/3 wider view squeezes
  into 512 px, which a 16:9 TV then stretches.
* Widen the horizontal culling planes by the same factor, or objects pop at the edges. Here
  that is `ratio.x` (:772), because the screen planes come from it.
* The guard band usually needs no change.
* 2D comes out stretched unless its X is also scaled about the centre. HUD hacks patch the
  sprite builders.

That approach suits paraLLEl-GS-only mode (stage 2b). In the native path a true wider target
is better.

## 5. Staged plan

### Stage 1: native-only widescreen, GS image pillarboxed in the centre

Goal: the native 3D scene renders over W = 512·k columns, with k = (16/9)/(4/3) = 4/3, so
W ≈ 683. The GS 512 image stays the centre 4:3 band. The side bands show only native output.

1. **Game: widen EE culling only** (port-gated, for example `xsg_widescreen_k`, default 1).
   * In `xglCameraViewTravel`, multiply `ratio.x` (not `ratio.y`) by k for cols 0,1. Leave
     cols 2,3 and `projection` alone, so M962, 966/967 and the GS output stay byte-identical.
   * Open question: x and y share `ratio.y = ratio.x` (:772). I believe y gets `tangent` via
     extent and x gets `tangent*ratio`, but this needs a careful check against the row/column
     use at :776-801 (UNCERTAIN).
   * Expected result: objects in the side bands are transformed and sent. paraLLEl-GS scissors
     them away, and the native renderer gets them.
   * Check: a GS screenshot at 1550/4000/6000 stays byte-identical (the projection is
     unchanged). More batches may arrive, but they do not change pixels.
2. **Native target width W.**
   * `MakeRegion`: add `rg.wx = (W - w)/2` as a margin, and use `target.x = ofx - margin`,
     `target.z = 1/W` (native.cpp:504-507).
   * The Vulkan scissor is the batch scissor extended by the margin when it is the full-screen
     scissor (0..511). A sub-rect scissor (split views, `viewport != 0`, nml_model_set.c:6763)
     is kept as is.
   * Size the render targets, the MV image and the shadow pass at W·s.
3. **Composite (`composite.comp`).**
   * Add `margin` and `W` push constants. For `o.x` in the bands (`g.x < 0 || g.x >= w`),
     there is no GS pixel: take the native sample if `nd > 0`, else the clear colour (black,
     or optionally the edge-extended GS sky: clamp g.x).
   * The centre band keeps the current rule with `g.x -= margin`.
   * `ResolveMv` (native_mv.comp) needs the same index shift.
4. **Effects in the bands (native_fx.cpp).**
   * Keep the trigger area test on 512x448 (:371-390).
   * In replay, extend a sprite that covers the full width (x0 ≤ 0 and x1 ≥ 512 in GS pixels)
     across the margin. Fades (ALPHA 0x44 flat), the defocus blur (TEX0 = the frame, UV offset)
     and the screen flash all fit this. The frame read samples the W·s copy with its UV shifted
     by the margin.
   * Draws that are not full-width (dialogue box, minimap, afterimage) stay in the centre.
   * `Pmode`/BGCOLOR runs over the whole W.
   * Unreplayable post frames (`Post::Unsupported`, native.cpp:891-899) fall back to the
     pillarboxed 1× GS image with black bands.
5. **Present.** `Source()` crops `(dbx·s - margin·s, W·s)` (xsg_gpu.cpp:440-450). Add
   `aspect = 16:9 native` to `Fit()` so it fits a W:448·(4/3)/(512/448) image without stretch.
   The rebuilt UI (port/gpu/ui) and the menu layer already draw over the present (commit
   1878d2e5, "wide layout"), so they are unaffected.
6. **Known gaps.**
   * Non-native 3D (particles, other VU programs, PATH2/3 geometry) is missing from the bands.
   * Fully non-native scenes (movies, some cutscenes, title) are pillarboxed.
   * Gate the bands per frame: draw them only when the native layer owns some share of the
     frame, else output 4:3.

### Stage 2: what else is required

a. **More native coverage.** Move the remaining VU1 programs (effect/particle sets, env,
   shadow) to the C reference + native draw, as was done for sets 0/2. Without this, particles
   pop at the band edges. Highest value.
b. **paraLLEl-GS-only widescreen (anamorphic).**
   * Scale `projection.x` by 1/k after :745 and `ratio.x` by k. That changes M962 (from
     `clipRange.z`) and squeezes the 3D into 512.
   * At present, stretch the image to 16:9.
   * 2D then needs inverse X scaling in the builders: `xgl_*` sprite paths and font/window
     code, `end_print.c` MOP_* (end_print.c:1955-2088), `game_radar.c`. Full-screen fades and
     blurs work unchanged.
   * This is also the fallback for non-native frames in stage 1, if they need to be 16:9.
c. **Occlusion volumes.** If objects vanish behind authored occluders at the edges, test with
   `xglCullingIgnore`. Then either widen the check or skip it in widescreen mode (costs GPU
   time).
d. **Screen-space game logic** (UNCERTAIN): look for tests against 0..512/256 such as
   on-screen checks for NPC talk icons, lock-on, the radar extent, `twsys_init.c:1715`
   widgets and `file.c:2122` clip rects.
e. **Split-screen / second studio** (`s_nAnotherStudio`, `_DoubleScreenStudio` in
   ov12/rg_draw.h:138): keep 4:3 when `viewport != 0`, or when the window/scissor is not full
   screen.
f. **DLSS/MV.** The MV target grows with W, and the jitter plan (NATIVE_RENDERER.md:276-279)
   must use the W-wide target.
g. **Screenshots/stream** still read GS VRAM at 512 (NATIVE_RENDERER.md:22). Add a W-wide
   live dump.

## 6. Validation

* Stage 1 step 1 alone: GS screenshots at 1550/4000/6000 are byte-identical with k = 4/3
  (projection untouched). The log shows more set-0/set-2 batches.
* Native shots at scale 4: the centre band is identical to k = 1 within the composite
  tolerances (NATIVE_RENDERER.md:205-213). The bands contain scenery/characters with no
  seam at x = margin.
* Hangar defocus at ~1401 and the fade at 1401: the bands are blurred and faded like the
  centre.
