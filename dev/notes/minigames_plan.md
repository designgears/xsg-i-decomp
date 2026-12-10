# Minigame 2D UI capture plan (ov10 / ov11 / ov12 / Drill)

Read-only research. Paths relative to repo root. UNCERTAIN = not verified by running.

## 0. Shared facts

- Entry points (overlay is loaded, then the overlay's root function runs its own loop with xglSleep):
  - ov12 robot battle: `RobotGameMain` = 0x00A01EA8 (config/symbols/ov12.txt:38, src/ov12/rg_main.c:1101)
  - ov10 Xenocard: `CardGameRoot` = 0x00A00338 (config/symbols/ov10.txt:3, src/ov10/calc_vert_out_vec_edge.c:139)
  - ov11 casino: `TanakaTest` = 0x00A00070 (config/symbols/ov11.txt:2, src/ov11/tanaka_test.c:52) -> MiniG_Init / MiniG_Main loop
- Two callers reach them:
  1. Script: `Java_xeno_util_Runtime_minigameExec__I` (src/main/runtime.c:1095), arg 12 / 13 / 14 ->
     `xglCdLoadOverlay(0xC|0xA|0xB)` + root, then `xglCdLoadOverlay(1)`, ACT_init, Game_Data_Pop,
     GameCfPlayerLoadResource(1). Self-contained push/pop.
  2. Main menu: `MainMenu` (src/main/window_tex_load.c:627) sets `mini_game_no = MenuItem()`;
     MenuItem returns `selectedItem` in mode 0x40 (src/main/menu_item.c:2767). Event-item tab
     (listTab 1) items 12..15 are the minigame key items; 11 opens something else; 12..15 only if
     `GameLoopState.flags & 0x400000` (menu_item.c:2831-2840). Dispatch at window_tex_load.c:669-698:
     12 -> ov12, 13 -> ov10, 14 -> ov11; 15 -> `MenuDrillCall = 1`.
- Port: all overlays are linked into the exe; `xglCdLoadOverlay` just activates one and restores its
  pristine .data/.bss (port/runtime/overlay.c:1-50). So calling the root from a room is legal.
- Font capture (2) is GLOBAL, not menu-gated: `xglFontPrint` (src/main/xgl_font.c:352-360) diverts
  to `xsg_ui_font_text` whenever `xsg_ui_rebuilt()` (port/runtime/gpu_client.cpp:709), into the menu
  list `g_mops` published by `xsg_ui_frame_end` from `xglFontFlush` (xgl_font.c:1700,
  gpu_client.cpp:757). `xglFontPrintDirectOT` appends (xgl_font.c:377-390, gpu_client.cpp:729).
  => every minigame's xglFontPrint text is probably ALREADY being diverted to the ImGui menu
  renderer today (port/gpu/ui/menus.cpp:100-114 shows it if the list is <= 4 frames old).
  UNCERTAIN whether it looks right; first test should be "does minigame text appear at all".
- Capture mode (3) (src/ov01/gr_gp_init.c:451-457, 476, 583, 688, 880-890, 927) lives in ov01's
  gr* library. None of the minigames call grPut*/GS_REG_SET (grep: zero hits in src/ov10-12,
  init_drill.c). So (3) covers nothing directly, but its recorder API is reusable:
  `xsg_ui_cap_begin/append/end`, `xsg_ui_cap_reg`, `xsg_ui_cap_spr`, `xsg_ui_cap_quad`,
  `xsg_ui_cap_texmark` (gpu_client.cpp:495-590). Limit: 64 ops per channel (gpu_ipc.h
  XSG_GPU_UI_KG_OPS) and 8 snapshot texture slots hashed from TEX0 (gpu_client.cpp:530) - both too
  small for the casino; a minigame needs the menu list (2048 ops) or a new channel size.

## 1. Drill (src/main/init_drill.c, main executable, not an overlay)

- It is a field map unit (`InitDrill`, init_drill.c:472, called from init_uwamono_sys.c:1140), with
  the 3D drill model + camera; the only 2D UI is text:
  - timer: `xglFontPrint` + `xglFontPrintDirectOT` at init_drill.c:754-757 and 777-780
    (label D_004CA9A0/D_004CA9C8, digits via HexToStr, suffix D_004DB7E0).
  - `xglFontDebugPrintf` lines (init_drill.c:834, 872, 883, 935, 973, 1008, 1080, 1123, 1223):
    debug only, ignore.
- Choke points: none new. Already covered by font capture (2). Work = styling a "timer" record
  (could add a GPU_KG_GROUP marker around lines 754/777 to identify it).
- Reach: key item 15 -> `MenuDrillCall = 1` -> game.c:2263-2276 calls
  `Java_xeno_util_Runtime_jumpCF__II(stageVM, {0xA0, 1})`, i.e. a scene jump. UNCERTAIN mapping:
  probably field scene cf0160 entry 1, so `debug.jump = cf0160` may land in the drill room (run
  `debug.scene_list=1` to confirm cf0160 exists). The timer only shows when `save->flags & 1`
  (a drill run is active), which the scene script sets.

## 2. ov11 casino (src/ov11/mini_g.c; slots, Nine, poker, coin exchange, shop)

Pure 2D, hand-built GS packets into the global `Pkt` (mini_g.c:102). No nmlModel / 3D at all.
All GS output goes through five file-static helpers:

| helper | file:line | what |
|---|---|---|
| `MakeSprite(sprite, rect)` | mini_g.c:109 | textured strip quad. sprite record (0x1C bytes): u, v, w, h texels, [4] TBP, [5] CBP, [6] PSM/mode (TEX0 built inline 129-142; modes 1/3 double v (`y*2-1`), UNCERTAIN meaning: 2x-tall/field textures). rect = screen x, y, w, h. 95 call sites (reels 455, windows 460, digits 493/670, buttons 618/644, pictures 706, cards ...) |
| `DrawNonTextureBox(pk, x, y, w, h)` | mini_g.c:272 | flat quad, colour from `BoxRGBA` (SetRGBA 245) |
| `SetDrawStatus(mode, enable)` | mini_g.c:164 | TEST/ALPHA/SCISSOR? regs 0x47, 0x14, 0x08, ALPHA 0x42 per mode |
| `SetTest(value)` | mini_g.c:202 | TEST_1 |
| `SetRegAD(pk, reg, v)` | mini_g.c:221 | only ever reg 0x3F TEXFLUSH (34 uses) |

Texture uploads: `xglPacketTextureTrans(addr)` (src/main/xgl_packet.c:28), ~39 calls in mini_g.c
with fixed EE buffers (0x01089000, 0x0110A000, 0x013CF800, 0x0118B000, CardBuf_70[i] ...), each
uploading an xtx directory to fixed VRAM mid-frame; textures are swapped within a frame.

Text: `xglFontPrint` (30 sites, e.g. mini_g.c:2382-2384, 4155) -> covered by (2).

Minimal hook set: MakeSprite + DrawNonTextureBox + SetDrawStatus (ALPHA) . Under
`#ifdef PORT_HOST` when rebuilt: record GPU_KG_ART (tex0 rebuilt from spr[4..6]) / GPU_KG_RECT into
the menu list (`xsg_ui_mop`), and emit the "XSGM" TEXFLUSH marker (as GS_REG_SET does,
gr_gp_init.c:927+) into `Pkt` so xsg-gpu snapshots VRAM at that point. The texture lives only in GS
memory (uploaded by xglPacketTextureTrans), so the snapshot path is mandatory; a hook in
xglPacketTextureTrans could alternatively forward the xtx as a GPU_MSG_UI_TEX set (gpu_ipc.h
GpuUiTexEntry) keyed by EE address - cleaner, matches menus. Hooking these 3 statics covers 100% of
the casino 2D UI (grep: only 5 sceVif1PkOpenDirectCode sites, mini_g.c:127/170/213/227/280).
Re-render is effectively a 1:1 sprite replay; real ImGui redesign would need semantic GROUP markers
in slot_main (1665), poker, Nine (NgSpinBtnPrint, NgGetsDownBtnPrint ...), coin_main (4145),
shop_main (4376).

Reach: `Java_xeno_util_Runtime_minigameExec__I(0, (int[]){14})` or key item 14. Sub-game choice is
the casino's own menu (pad recipe).

## 3. ov12 robot battle (A.G.W.S. sim; src/ov12)

2D library `XrgPaint2D` (src/ov12/xrg_paint2d.c): users queue requests (`XrgPaint2DDrawRect` 1404,
`XrgPaint2DDrawXYWH` 1443, `XrgPaint2DDrawLine` 1466, state: UseTexture 1327, Color 1239,
Alpha 1273, SetUVOffset/Size 1350/1365, Offset2D/3D 1119/1158) and `XrgPaint2DFlush` (1678) hands the
paint to `RgDrawReq`; the real emission is the deferred callback `_Paint2DFlush` (1525) run by
RgDraw's _DrawMain per studio view. Per request it: uploads the xtx via `nmlModelDirectSendXtx`
(1598), calls the geometry cb (`_Geom2D` 586 / `_Line3D` 737) giving 4 screen verts in GS 12.4
(+2048 offset, scaled by the view rect, 1553-1557), then the draw cb `_DrawNoTex` (950) or
`_DrawWithTex` (982, `req->tex0`, `req->color`, `req->alpha`), sent with `nmlModelDirectSend`.

- Fonts: `rg_font.c` `RgFontPut` (94) / `RgFontStr` (134) are bitmap glyphs drawn through
  XrgPaint2D (UseTexture + DrawXYWH, rg_font.c:120-123) -> covered by the XrgPaint2D hook, but as
  sprites, not text. A text hook in RgFontStr (record string + font_id) is needed for real text.
- `XrgDispMainFont` (src/ov12/xrg_main_font.c:13) -> `xglFontPrint` -> covered by (2). xglFontPrint
  also used directly in rg_select_agws, rg_announce, rg_help, rg_title, rg_disp_* (grep counts).
- Users: rg_disp_life.c:422, rg_disp_wpn1p.c:401, rg_disp_wpn2p.c:302, rg_disp_gameinfo.c:452,
  rg_announce.c:846, plus rg_title, rg_select_*, rg_help, rg_piclist, rg_gauge_disp.

Minimal hook set: `_Paint2DFlush` (xrg_paint2d.c:1525) - one place sees every 2D request with
final screen coords, tex0, colour, alpha and the xtx pointer (`RgBxxGetXtx`, 1583). Record
GPU_KG_QUAD/ART per request (skip `_Line3D` requests = 3D shot trails, rg_shot_effect.c) and skip
the GS draw; add `RgFontStr` (rg_font.c:134) for text semantics. Also `_FadeShadow`
(src/ov12/rg_draw.c:868): full-screen fade quad, leave native.

Risks: HUD drawn per studio view (split screen 2P: `_2PGame`, rg_main.c:1128) - coordinates are
view-relative; Offset3D anchors 2D to 3D actors (rg_disp_gameinfo.c) - fine since we capture
post-projection; `xrg_particle.c` (49, 71, 618, 804) and rg_draw.c direct packets are 3D effects -
not UI. Request order = draw order (prio via RgDrawReq), must be preserved vs the 3D scene.
Reach: minigameExec(12) or key item 12. RobotGameMain loops title -> VS CPU / 2P / Help.

## 4. ov10 Xenocard (src/ov10, ~32k lines)

All board, card and panel graphics are 3D: `nmlModelSetPlace` / `nmlModelSetTexture` /
`nmlModelEntryCard` (src/main/nml_model_set.c:5374), ~211 EntryCard calls. Cards: `CardDispCard`
(src/ov10/card_fread.c:821), `CardDisp` (card_fread.c:929) with textures at
`0x0100C000 + no*0xBAB0` and models at fixed 0x016Fxxxx/0x017xxxxx; help slides
(card_disp.c:205) and even the error window (cgp.c:390-438, model 0x01DA2B00, tex 0x01DB5800) are
models placed with xglMatrix*. Render level 2 (`nmlModelSetRenderLevel(2)`, card_view_proc.c:48,
187...) = probably the screen-space/overlay layer (UNCERTAIN).

Text: 364 `xglFontPrint` sites -> already covered by (2). Typical pattern: style prefix at (0,0)
then text, e.g. `CardDispTxtSub` (card_fread.c:442: prints D_00A4D180 and a colour code with
x=y=0, then the text), `CGPDispErrorMessCore` (cgp.c:399-401), list windows `CardStrListDisp`
(card_fread.c:2661). Risk: the font engine keeps style state across calls; style-only records at
(0,0) captured as separate GPU_KG_TEXT ops may render as stray text or lose colour (UNCERTAIN; check
how xsg_ui_menu_text treats code-only strings).

Choke points: text = done. Panels = `nmlModelEntryCard` (nml_model_set.c:5374) is the single point,
but it is shared with 3D cards on the board; capturing it means projecting geometry and deciding
which models are "UI". Recommendation: leave ov10 graphics native 3D, only restyle text; at most
tag specific panel model addresses (0x01DA2B00 error box etc.) as GROUP markers.

## 5. Testing: new room kind in port/runtime/rooms.c

Rooms already call game code from the field loop at +ROOM_CALL_AT (rooms.c:172-205, e.g.
MenuShopMain). Add e.g. `ROOM_MINIGAME = 0x200` and

    {"robot", "cf9051", 0, "robot battle (ov12)", 0, ROOM_MINIGAME + 12},
    {"xenocard", "cf9051", 0, "Xenocard (ov10)", 0, ROOM_MINIGAME + 13},
    {"casino", "cf9051", 0, "casino (ov11)", 0, ROOM_MINIGAME + 14},

calling `int a = n; Java_xeno_util_Runtime_minigameExec__I(0, &a);` (runtime.c:1095; thread arg is
unused). Prefer this over calling the root after xglCdLoadOverlay(n) by hand: it does the
Game_Data_Push/ACT_init before and the ov01 reload + Pop + GameCfPlayerLoadResource after; a bare
root call would return into the field with ov10/11/12 active and ov01 data clobbered. MainMenu's
path additionally does xglCullingIgnoreOff, nmlModelSendMenuEnd, GameStateRestoreCameraLight,
MenuCfTaikiPush/Pop (window_tex_load.c:670-692) - minigameExec lacks the camera/light save; wrap
in GameStateSaveCameraLight/Restore like the shop room (UNCERTAIN whether needed).
Risks: minigames may read saved deck/coins/robot data (Xenocard needs a deck: card_deck_chk.c;
casino coins RES_Coin_*); give_all does not grant cards/coins - may start with empty deck (UNCERTAIN).
Drill: `debug.jump = cf0160` candidate (see 1), UNCERTAIN.

## 6. Order of work

1. Room entries + run each with display.ui rebuilt: confirm text capture (2) already shows.
2. ov11: hook MakeSprite / DrawNonTextureBox / SetDrawStatus -> menu list + texture marker (or
   xglPacketTextureTrans -> GPU_MSG_UI_TEX). Largest pay-off, pure 2D.
3. ov12: hook _Paint2DFlush (+ RgFontStr); handle split views.
4. ov10 / Drill: text styling only.

## 7. Risks summary

- Texture residency: ov11 and ov12 upload textures mid-frame to reused VRAM; any ART op needs a
  snapshot marker in stream or a host-side texture set. Capture-mode's 8-slot hash will collide.
- Op budgets: KG channel 64 ops is too small (casino reels, poker cards); use the 2048-op menu list.
- Direct GS packets everywhere (no gr* layer) - each overlay needs its own hooks; ov11 helpers are
  `static`, hooks go inside mini_g.c under PORT_HOST.
- ov10 UI is 3D models; ov12 HUD is mixed with 3D (Offset3D, shot lines, particles).
- Font style prefixes as separate xglFontPrint calls (ov10, ov12 XrgDispMainFont inline codes).
- Frame ownership: menu list published at xglFontFlush; frames with no font flush publish nothing
  (title screen needed xsg_ui_menu_end explicitly, gpu_client.cpp:744-752) - same may hold here.
