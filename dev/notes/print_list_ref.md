# PrintFunc display list: reference for an ImGui re-render

All paths are relative to the repo root. "EPC" means `src/main/end_print.c`. Data tables were decoded
from `build/main/carve/main/end_print.data.s` (spimdisasm output of the retail .data section) and
from `build/main/build/main.elf`.

Coordinates: screen pixels are PS2 512x448. Every screen-space emitter writes
`X = x*16 + 0x6FF8` and `Y = y*16 + 0x71F8`. That is GS 12.4 fixed point with the GS offset at
(0x700, 0x720) = (2048-256, 2048-224), less 8 (half a pixel). The inverse is
`px = (X - 0x6FF8) / 16`. A "depth" is the caller's 32-bit "work/style/color" word (the field
names vary). Its top-byte low nibble picks the font OT slot (only for id >= 100 and for text). Its
low 24 bits are the GS Z, and larger Z is in front (see section 6).

---------------------------------------------------------------------------------------------------
## 0. Queue mechanics

* `PrintFunc[512]` holds `{void(*func)(ctx,int), int param}` entries (8 bytes each) at 0x531A40.
  `pPrintFuncTop` is at 0x4DC5D8 (config/symbols/main.txt:6187,6376).
* `endPrintExtFuncPack` (EPC:436) appends an entry and writes a NULL terminator after it. If the
  top passes `PrintFunc+511` it calls `endPrintInit()`, which **silently discards everything queued
  so far this frame** (EPC:445-447).
* `param` is a **pointer to caller-owned memory**, never a copy. The pointer is read when
  `PrintFlush` runs at end of frame, so the struct holds its end-of-frame values. Several emitters
  write into the struct (PrintSprite01 converts its vertices to GS coords in place, EPC:603-624).
  Snapshot each struct before you call the function.
* `endPrintExtFunc(flags, id, param)` (EPC:1772-1784, matches compiled asm `slt $3,$5,18`):
  * `id < 18`: `endPrintExtFuncPack(func_tbl_4[id], param)`. `flags` is **ignored**.
  * `100 <= id < 107`: `xglFontPrintExtFunc(flags, func_tbl2_5[id-100], param)`. This adds an
    opcode 0x17 "call" record to the **font text queue** in OT slot `(flags>>24)&0xF`
    (src/main/xgl_font.c:87-99, 378-399). The callback runs when the font flush reaches that
    record, with the font cursor (scratchpad 0x70000000) as its ctx (xgl_font.c:1305-1324).
  * Ids 18..106 that are not listed below are dropped.
* `PrintFlush` (EPC:415-434) is queued only through **id 100**:
  `endPrintExtFunc(0 or 0xFFFFFF, 100, 0)`. Call sites: the camp menu loop
  (src/main/window_tex_load.c:646,782), battle windows (src/main/e_battle_win_open.c:151,268,656,759),
  and the file screen (src/main/file.c:3724). It runs these steps:
  `xglFontReloadTexture(ctx,2)` (uploads the window texture), every entry in order,
  `endPrintInit()`, `xglFontReloadTexture(ctx,1)` (re-uploads the kanji pages), then
  `eMessageSpriteReset()`.
  The whole print list therefore draws **inside the font flush**, at the 0x17 record in font slot 0.

### Table id -> function (func_tbl_4 @0x36CFD0, func_tbl2_5 @0x36D030; end_print.data.s)

| id | func | param struct | | id | func (font queue) | param |
|---|---|---|---|---|---|---|
| 0 | PrintLine | PrintPointInfo[] | | 100 (0x64) | PrintFlush | 0 |
| 1 | PrintWindow | PrintWindowInfo | | 101 (0x65) | ScissorSet | PrintRect |
| 2 | PrintSprite00 | PrintSpriteInfo | | 102 (0x66) | ScissorReset | 0 |
| 3 | PrintRibbon | PrintPointInfo[] | | 103 | FontTexChange | WindowTexDirectory** |
| 4 | PrintPoint | PrintPointInfo | | 104 | FontTexReload | 0 |
| 5 | ScissorSet | PrintRect | | 105 | ZScissor | PrintRect |
| 6 | ScissorReset | 0 | | 106 | (table has only 6 entries; reads past the end) | |
| 7 | PrintTagFont | PrintTagFontInfo | | | | |
| 8 | PrintSprite01 | PrintSpriteQuad | | | | |
| 9 | PrintFrame | PrintWindowInfo | | | | |
| 10 | PrintNumber | PrintNumberInfo | | | | |
| 11 | PrintLine2 | PrintLinePoint[] | | | | |
| 12 | ZScissor | PrintRect | | | | |
| 13 | PrintThumbnail | PrintThumbnailInfo | | | | |
| 14 | FontTexChange | WindowTexDirectory** | | | | |
| 15 | FontTexReload | 0 | | | | |
| 16 | PrintEtherLine | EtherLineEndpoint[2] | | | | |
| 17 | PrintCircle | PrintCircleInfo | | | | |
| 18-22 | DrawBackSet, DrawBackReset, ScreenClear, PrintBackSprite, PrintBackSprite2 | **unreachable** (id<18 guard; no other reference found in src/ or port/) | | | | |

Use counts across src/ (from grep): id 2 is the most common, then 3, 0, 10, 7, 5/6, 12, 9, 14/15, 16, 17, 1, 13.

---------------------------------------------------------------------------------------------------
## 1. Per-function reference

### Common GS setup: `endPrintInfoSet(ctx, clut, flag)` (EPC:452-487)
This is one A+D GIF packet with these writes:
* `TEXFLUSH`.
* `ALPHA_1 = 0x44`: (Cs-Cd)*As/128 + Cd, ordinary alpha with 0x80 = opaque.
* `CLAMP_1 = 0x3FFFF0`: WMS/WMT = REPEAT.
* `TEST_1 = 0x5000D`: ATE, ATST=GREATER with AREF=0 (texels with alpha 0 are discarded), ZTE,
  **ZTST=GEQUAL**.
* `TEX0_1`, written only when `flag&1`:
  `0x2000000629343C00 | (clut>>6)<<37` = TBP0 0x3C00 (word 0xF0000), TBW 16 (1024 px),
  **PSMT8**, TW 10/TH 8 (1024x256), TCC=1, TFX=MODULATE, CBP = clut>>6, CPSM=CT32, CSM1, CLD=1.
  When `clut==0` it writes `0x5DC00BC00` instead: TBP0 0x3C00, TBW 2, PSMCT32, 128x128.
Vertex colours modulate the texel, with 0x80 = 1.0.

### PrintSprite00 (id 2), EPC:559 + subPrintSprite EPC:510-556
`PrintSpriteInfo` (0x14 bytes, EPC:135-142):
`+0 s16 x, +2 s16 y, +4 int depth, +8 s16 w, +A s16 h, +C u8 rgba[4], +10 u16 uv, +12 u8 column, +13 u8 row`.
`uv` low byte is the entry index, high byte is the `uv_clut[]` table index. The UV rect is
`(u + tw*column, v + th*row)` with size `(tw, th)` taken from the table, so `column`/`row` step
through animation frames and digits. The rect is drawn **stretched to the destination size (w, h)**.
`endSpriteSet(s, flags)` (EPC:489) fills in defaults: bit 1 sets w,h from the table, bit 2 sets
rgba to 0x80, bit 4 clears column/row.
GIF output is one SPRITE: PRIM 0x156 (TME, ABE, FST/UV), regs RGBAQ, UV, XYZ2, UV, XYZ2, with Z
`depth & 0xFFFFFF`. TEX0 uses `uv_clut[hi].clut`.

### PrintSprite01 (id 8), EPC:585-659: textured gouraud quad (TRISTRIP, PRIM 0x15C)
`PrintSpriteQuad` (0x60 bytes):
`+0 u8 flags (bit0: force all 4 colours to 0x80), +1 s8 coordMode, +2 u16 uv, +4..F unused,
 +10 vertex[4] {int x,y,z,pad} (16 B each), +50 rgba[4][4]`.
* `coordMode 0`: vertex[0] is the top-left. The other corners are generated from the table w/h
  (strip order TL, BL, TR, BR), then converted to GS coords.
* `coordMode 1`: four caller-supplied vertices in screen pixels, converted to GS coords.
* Any other `coordMode` value: the vertices are already GS fixed-point.
* UV corners are (u,v), (u,v+h), (u+w,v), (u+w,v+h). `column`/`row` are not used.
* The function **writes the converted coordinates back into the struct**.

### PrintPoint (id 4), EPC:661
`PrintPointInfo` (12 bytes): `+0 s16 x, +2 s16 y, +4 int depth, +8 rgba`.
Draws one POINT (PRIM 0x40, ABE). No TEX0 write.

### PrintLine (id 0), EPC:688-734, and PrintRibbon (id 3), EPC:833-878
The param is a `PrintPointInfo[]` terminated by an entry whose **depth == 0**. Every vertex uses
`list[0].depth`.
* Line: LINE_STRIP, PRIM 0xCA (IIP gouraud, ABE, AA1).
* Ribbon: TRISTRIP, PRIM 0x14C (gouraud, ABE), untextured.
`eRibbonMain` builds 6 vertices: (x,y), (x,y+h), (x+w/2 or x+w/10, y), (…, y+h), (x+w,y),
(x+w,y+h). This is a two-segment horizontal gradient panel (src/main/e_number_main.c:478-512).
The colours come from `eRibbonSet` types 0-3 (e_number_main.c:530+). The 7th part's depth word
(`unk5c=0`) is the terminator.

### PrintLine2 (id 11), EPC:736-776
`PrintLinePoint` (32 bytes): `+0 int X, +4 int Y, +8 int Z` (**already GS fixed-point**),
`+C int more (nonzero = include this point; the list ends at the first 0), +10 rgba, +14 pad`.
Draws a LINE_STRIP.

### PrintTagFont (id 7), EPC:880-983: bitmap "tag" letters
`PrintTagFontInfo`: `+0 s16 x, +2 u16 y, +4 int depth, +8 rgba, +C char *text` (ASCII).
* TEX0 clut 0xFDB00.
* Letter mapping: `A-Z` -> uv 0x500+n (tag_uv[0..25]), `a-z` -> 0x51A+n (tag_uv[26..51]).
* Symbols: `0-9` -> num_uv[0] with column = digit; `:` 0x704, `/` 0x703, `.` 0x709, `-` 0x706
  (all from num_uv).
* `' '` advances 8 px. Byte 0x03 followed by n advances n px. Any other character re-uses the
  previous uv.
* A leading byte 0x01 means **right-aligned**: the string width is measured first and subtracted.
* Glyphs are bottom-aligned to a 16 px baseline (`y + 16 - h`) and drawn at Z = `depth-1`.
* Each glyph is its own SPRITE inside one entry.
* Quirk (as decompiled): the digit branch `return`s after drawing the **first digit**
  (EPC:948-955).
* Colour: `eTagFontMain` copies the source colour as (c0,c2,c1,c3) (e_number_main.c:801-813).

### PrintNumber (id 10), EPC:1043-1102: digit strip
`PrintNumberInfo` (0x14 bytes): `+0 s16 x, +2 u16 y, +4 int depth, +8 rgba, +C int value,
+10 u16 digits, +12 u16 flags`.
* `flags & 0xF` selects the num_uv entry (glyph style); `flags & 0x10` right-aligns
  (x -= w*digits).
* Exactly `digits` glyphs are always drawn, **zero-padded**, right to left. Each sprite uses
  column = digit.
* A negative value draws `digits` dashes (uv 0x706).
* TEX0 clut 0xFDB00.
* `eNumberMain` (e_number_main.c:56-310) wraps this. It also queues id 2 separators: '/' 0x703,
  ':' 0x704, 0x702, '%'-like 0x118 (others_uv[24]), signs 0x705/0x706. Format 10 queues a tag
  string (id 7) instead.

### PrintWindow (id 1), EPC:1104-1249, and PrintFrame (id 9), EPC:1251-1346
`PrintWindowInfo` (0x10 bytes): `+0 u16 x, +2 u16 y, +4 int depth, +8 u16 w, +A u16 h, +C rgba`.
* TEX0 clut 0xFDE00 (win_uv).
* One RGBAQ applies to every piece, emitted as **(c[0], c[2], c[1], c[3])** (EPC:1151-1154).
  G and B are swapped.
* The pieces are SPRITEs (PRIM 0x156, regs UV, XYZ2, UV, XYZ2).
* The fill is drawn by PrintWindow only, and only when h >= 7: win_uv[8] (0,0 128x128) stretched
  over (x+3, y+3, w-6, h-6), in 128 px tall bands. Each band's V restarts at 0 and its UV height
  is clipped to the remaining height.
* The border is 8 pieces in this order: 0 TL 3x3, 1 top (128x3 stretched to w-6), 2 TR, 3 left
  (3x128 stretched to h-6), 4 right, 5 BL, 6 bottom, 7 BR. They sit at x, x+3, x+w-3 and y, y+3,
  y+h-3 (EPC:1197-1223).
* PrintFrame is the same border without the fill. OpenClose animations queue it as id 9
  (src/main/open_close_main.c:92,148,183).

### ScissorSet (id 5 / 101), EPC:985-1028, and ScissorReset (id 6 / 102), EPC:1030
`PrintRect`: `+0 s16 x, +2 s16 y, +4 int depth (only ZScissor uses it), +8 s16 w, +A s16 h`.
* ScissorSet writes `SCISSOR_1 = [x, x+w-1] x [y, y+h-1]`, clamped to 512x448. If x>=512 or
  y>=448 it writes nothing.
* ScissorReset sets the scissor to (0..sRender+4 - 1, 0..sRender+6 - 1).
* GS state persists, so a scissor set in one list stays in effect for later draws until reset.
* **id 5 clips only print entries.** Text is drawn by the font flush at another point, so callers
  that need clipped text also queue id 101. src/main/file.c:2124-2135 queues 5+101 and 6+102 as
  pairs. src/main/e_battle_win_open.c:1342,1353 (subMWDraw) uses only 5/6 around its
  eMessageMain calls.

### ZScissor (id 12 / 105), EPC:1540-1561
`PrintRect` (as above).
* Draws an untextured SPRITE (PRIM 0x106) with `TEST_1 = 0x32001` (ATST NEVER, AFAIL=ZB_ONLY,
  ZTST ALWAYS). This writes Z = `rect.depth` (not masked) into the rect and leaves colour alone.
* Later prims there with lower Z are rejected (ZTST GEQUAL). It acts as a depth stencil/mask.
  Seen in src/main/menu_item.c:817,858 and src/main/menu_ether.c:1826,1903.
* UNCERTAIN: how the visual result is used (e.g. hiding list rows under a header).

### PrintThumbnail (id 13), EPC:1348-1365
`PrintThumbnailInfo`: `+0 s16 x, +2 s16 y, +4 int depth, +C const void *image`.
* Closes DIRECT mode, then uploads `image` through `ThumImageEnv_1`: 3586 qwords (a 128x112
  RGBA32 image plus its GIF tag) to TBP 0x3800, TBW 2.
* Draws one SPRITE (no ABE) with TEX0 `0x5DC00B800` (PSMCT32 128x128) and TEST 0x50003
  (ZTST GEQUAL).
* It samples UV (0,8)-(128,102) into screen (x,y)-(x+128,y+94).
* Used for save-file thumbnails (src/main/file.c:1858).

### PrintCircle (id 17), EPC:1367-1431
`PrintCircleInfo` (0x18 bytes): `+0 s16 x, +2 s16 y, +4 int depth (not masked), +8 rgba centre,
+C int radius, +10 int pointCount, +14 rgba rim`.
* TRIFAN, PRIM 0x4D (gouraud, ABE). Rim points are `(x + sin(a)*r, y + cos(a)*r)` with
  `a = 2pi*i/(n-1)`.
* GS state: ALPHA 0x44, TEST 0x5200D (AFAIL ZB_ONLY, ZTST GEQUAL). No texture.
* `endPrintDirectCircle` draws the same shape immediately (see section 5).

### PrintEtherLine (id 16), EPC:1670-1766
Param: 2 x `{float x, y, depth; pad; u8 rgba @+0x10; pad}` (32 bytes each).
* GS state: ALPHA 0x44, TEST 0x5000D.
* Draws a line from p0 to p1, then 8 glow ribbons offset by ±i px, with alpha halving each step.
* Used by the Ether tree (src/main/ether_tree.c:1102,1397).

### FontTexChange (id 14 / 103), EPC:1446-1477, and FontTexReload (id 15 / 104), EPC:1433-1444
* FontTexChange: `param = &ptr`, where `ptr` points to an xtx directory. It issues TEXFLUSH,
  closes DIRECT, uploads **every entry of that directory into VRAM** (section 2), and re-opens
  DIRECT. **From that point the same TEX0 0x3C00 / uv tables show different art.**
* FontTexReload issues TEXFLUSH, then `xglFontReloadTexture(ctx,2)`, which re-uploads the window
  texture (`FS+4` = WindowImage, i.e. menu01/cfwin). It also re-sends `TestEnv_11` (ALPHA_1=0,
  TEX1=0, CLAMP=5) and `TestEnv_12/13` (ZBUF 0x31000000; TEST 0x7000D or 0x70000, ZTST GREATER)
  (src/main/xgl_font.c:1519-1597).
* Pairs seen: menu_item.c:2428/2623 (`segment->texture = WindowTexAddrGet(2)`),
  menu_top_command_check.c:1535/1591, ether_tree.c:1610/1617,
  ov02/tsk_umn_mail_pas.c:809/865,1271/1289.
* **Track the active texture set per entry.** It is window (menu01) by default and menu02 between
  a 14 and a 15.

### Unreachable table tail (ids 18-22), EPC:1479-1668
* DrawBackSet/Reset: switches FRAME_1 to `sRender+0x14` / `+0x20` (FBW 8) and ZBUF ZMSK.
* ScreenClear: a full-screen sprite with rgba 0, TEST 0x31001.
* PrintBackSprite: STQ tristrip from TBP0 = `sRender+0x14 << 5`, PSMCT32 512x512, bilinear.
* PrintBackSprite2: UV sprite from that same TBP0.
These look like render-to-texture helpers that no caller in src/ reaches.

### endPrint* direct routines (not queued; they write into the current packet immediately)
* `endPrintDirectLine` (EPC:1813): PrintLinePoint list. The terminator is Z==0 (field +8).
  TEST 0x31001 (no Z test or write).
* `endPrintDirectRibbon` (EPC:778): PrintPointInfo list.
* `endPrintDirectCircle` (EPC:1418).
* `endPrintDirectFrameCopy` (EPC:1786): a framebuffer->texture copy template.
* `endPrintJpeg` (EPC:1885): uploads two 28672-qword halves of a 512x448 image and draws two
  sprites. It has **no callers**.

---------------------------------------------------------------------------------------------------
## 2. Textures

### UI texture (all uv_clut tables)
* VRAM base: word 0xF0000 (TBP0 0x3C00, byte 0x3C0000).
* Format: **PSMT8 1024x256, TBW 16**, CLUT PSMCT32 CSM1. It occupies the last 256 KiB of VRAM.
* The CLUTs (256 x 32-bit = 0x100 words each) sit **inside** that region, at word addresses
  0xFD600..0xFEF00 (CBP 0x3F58..0x3FBC).
* Uploaded by:
  * `endPrintWinTexLoad` (EPC:392, no callers found);
  * `xglFontReloadTexture(ctx,2)` (xgl_font.c:1541-1556), from FS+4;
  * `FontTexChange` (EPC:1446).
  All three walk the same xtx directory:
  ```
  dir +0x08 int count, +0x0C int entriesOffset
  entry (0x14 B): +0 u32 (DBW<<16)|RRW, +4 u32 RRH, +8 u32 vramWordOffset (DBP=(off+0xF0000)>>6),
                  +C int qwords, +10 int dataOffset (from dir)
  ```
  The upload is BITBLTBUF DPSM=**PSMCT32** + TRXPOS 0 + TRXREG + TRXDIR, then a REF of the data
  (ePrintEnv_0, Env_3, WinTexEnv_10). The 8-bit texels are therefore uploaded as 32-bit words and
  rely on the GS swizzle. Decode them from the emulated GS VRAM, not from the file. port/gpu/native.cpp
  already decodes by TEX0 (`debug.dump_tex`). UNCERTAIN: whether `data` begins with its own GIF
  IMAGE tag (it probably does).
* Files (`file_name_0` @0x36C170): slot 0 `data\endou\cfwin.xtx` (field), slot 1
  `data\endou\menu01.xtx` (menus; both go to `MenuWinAddr = WindowImage` @0x8FC200), slot 2
  `data\endou\menu02.xtx` (goes to `Menu02Tex` @0x4E0100, 0x40800 B). See
  src/main/window_tex_load.c:139-180.
  `MainMenu` loads slots 1 and 2 (window_tex_load.c:604-605) and restores slot 0 on exit (line 659).
* The window texture **shares VRAM with kanji font page 2** (TBP 0x3C00). That is why PrintFlush
  reloads type 2 before the list and type 1 after it.

### `uv_clut[26]` (@0x36CD18; `{const SpriteUv *tbl; int clutWordAddr}`)
`SpriteUv` = `{s16 u, v, w, h}` (EPC:232). Sprite uv = (index << 8) | entry.

| idx | table | clut | entries (u,v wxh) |
|---|---|---|---|
| 0 | cur_uv | FDE00 | 4: [0]0,192 16x16 [1]64,160 [2]0,176 [3]64,176 (cursor; column = blink frame) |
| 1 | others_uv | FDE00 | 25 misc: [6]143,217 47x10, [9..22] 29x20 / 22x22 buttons, [11]209,194 43x62, [24]176,80 8x8 |
| 2 | pad_uv | FDE00 | 8: [0-3] 22x24 at y208 (pad glyphs), [4-7] 29x20 |
| 3 | icom_uv | FDF00 | 47 item/command icons 20x24 at u388-508 v67-211 and u256-356 v162-186; [43]209,232 32x24 |
| 4 | face_puti_uv | FEF00 | 10 small faces 20x24 at u896-1016 |
| 5 | tag_uv | FDB00 | 52 letters: A-Z at v0 h16, a-z at v16 h11, u from 253 |
| 6 | win_uv | FDE00 | window pieces 0-7 (see PrintWindow), [8]0,0 128x128 fill, [9]154,208 44x19, [10]316,187 20x24, [11]512,186 165x24 |
| 7 | num_uv | FDB00 | [0]88,227 11x16 [1]88,243 10x13 [2]199,227 8x16 [3]200,243 7x13 [4]188,243 10x13 [5..8] 11x16 at v211 [9]143,211 4x4 |
| 8 | pad2_uv | FDF00 | 22 icons 22x24 at u256-366 v67-139 |
| 9 | face_agws_uv | FEE00 | 14 AGWS faces 63x48 / 63x32 at u768-960 |
| 10 | name_uv | FDB00 | [0]256,210 105x24 |
| 11 | others2_uv | FDF00 | [0]0,208 384x48 [1]0,201 500x7 [2]230,56 10x72 |
| 12-16 | face00..04_uv | FE300, FE600, FE700, FEA00, FEB00 | 2 each, 64x93 portraits at u512-832 v0/93 |
| 17 | thumnail_uv | 0 (CT32 TEX0) | [0]0,0 128x112 |
| 18 | ether_uv | FDE00 | [0-2]38x48, [3]160,0 13x16, [4]114,0 46x56 |
| 19 | seg_uv | FDB00 | 24 Ether/segment art (e.g. [21]256,0 88x169, [22]512,0 240x48) |
| 20 | umn_uv | FDE00 | [0-3]102x128 quads, [4-7]20x24, [8-10]38x48, [11]512,0 511x96 |
| 21 | btl_msg_uv | FDA00 | 23 icons 22x24 at u256-366 v47-119 |
| 22 | btl_msg_uv2 | FD700 | [0-3]22x24 at v143, [4-7]18x46 |
| 23 | btl_msg_uv3 | FD600 | [0-2]20x24, [3-5] ~10x10 |
| 24 | umn2_uv | FDF00 | 4 entries ~38x40 at u370/408 |
| 25 | umn3_uv | FDB00 | 4 entries 22x26 at u448/470 |

Which tables refer to menu02 art rather than menu01: UNCERTAIN, so determine it from the 14/15
state at draw time. seg_uv/ether_uv/umn_uv sit inside ether_tree/menu_item/UMN FontTexChange
brackets.

### Font texture (text only)
* Kanji pages: TBP 0x3820 and 0x3C00, **PSMT4**, TBW 10, TW/TH 1024, CLUT CBP 0x3800/0x3801
  (KanjiTex0Env_8/KanjiTex1Env_9/KanjiClutEnv @0x490A80/0x4907E0).
* The glyph sprite TEX0 is built in `xglFontFlushSub` (xgl_font.c:752-756): `attr&2` selects the
  page, `attr&1` selects the CLUT.
* Glyph cells:
  * kanji: 20x24 (size 0x1418);
  * ASCII/kana: 8x8 cells, drawn 2x (16x16) when attr bit 0x10 is set;
  * proportional: (right-left) x 24.

---------------------------------------------------------------------------------------------------
## 3. Text

**Text never enters PrintFunc** except PrintTagFont/PrintNumber (bitmap Latin letters and digits)
and inline icons.

* Every menu message goes `eMessageMain` -> `eMessageDrawType01` (src/main/e_message.c:188-503,
  507-578). In the menu TUs there are no direct `xglFontPrint` calls; grep counted 0 in every
  `menu_*.c`, file.c and e_battle_win_open.c. The message is then built as follows.
  * It builds one control stream in the shared buffer `moji` (@0x530900) and calls
    `xglFontPrint(msg.x+text_x_offset, msg.y+text_y_offset-1, msg.draw_parameter, moji)`
    (e_message.c:487-488). That is **one font record per message box**, with all its lines.
  * When `flags&1`, the stream starts with the `otb` prefix (@0x36C370):
    `0B` reset; `15 02 01 0C` line height; `0C r g b` colour scaled by msg.color/128;
    `0D 02` effect=2 (drop shadow); `0E 02 02 00 00 00` shadow offset 2,2 in black;
    `0F 44 00 a` ALPHA reg 0x44 and alpha; `18 00`; `19 03`.
    After the prefix come `15 02 02 04` (default width) and `15 03 03 hi lo` (wrap width =
    `wrap_width_half*2`, and the font engine wraps at it).
  * Line advance is 24 px (`yh += 0x18`).
  * Typewriter mode (`flags&0x10`) truncates the stream after `frame` glyphs.
  * Pages are separated by 0x1F, and `page_index` skips pages.
  * Inline icon `1E k` becomes a PrintSprite00 entry (id 2) taken from `msg_spr[16]` (@0x531900),
    centred at `(x+xw-w/2+10, y+yh-h/2+12)`.
    The kind mapping: k<4 uses the D_004DA920 table, 4..0x1A -> btl_msg_uv, 0x1B..0x22 ->
    btl_msg_uv2, 0x23..0x39 -> pad2_uv, 0x3A..0x4D -> btl_msg_uv3.
    The text stream gets a 20 px placeholder (`19 00 c0 c1 19 ctl`). See e_message.c:404-449.
  * A next-page cursor is drawn through eCursolMain, with id 2 and table 0 (e_message.c:489-499).
* **Encoding** (font engine, xgl_font.c:964-1374; arg sizes in `spcode_0` @0x490990):
  * `01-03 lo` set x = (code<<8|lo)-0x100; `04-05 lo` set y = (code<<8|lo)-0x400;
    `06 zz zz zz` sets depth; `08 mask …` is the extended x/y/depth form; `09` is a tab to 64 px;
    `0A` is CRLF; `0B` resets.
  * `0C r g b` colour; `0D e` effect; `0E dx dy r g b` effect params; `0F pf pm a` ALPHA/alpha;
    `10/11` hex/decimal/float numbers; `12 sx sy` scale (16 = 1.0); `13` ?;
    `15 len id …` settings; `17 f f f a a a a` callback; `18 b` kana mode;
    `19 b` (bit0 = proportional, bit1 = route ASCII through the EUC table); `1B c` symbol glyph.
  * Bytes 0x20-0x7F are ASCII. A byte >= 0x80 starts an **EUC-JP pair**: kana 0xA4/0xA5, symbols
    0xA1/0xA3, kanji from 0xB0.
  * e_message itself handles `1E` (icon) and `1F` (wait-key/page).
  * Debug-mode positions are absolute; otherwise there is an offset of (0x700, 0x720).
* Font queue: 16 OT slots (`D_008811A0`). `xglFontFlush` (xgl_font.c:1631-1686) walks slots 0..15,
  and records within a slot in insertion order. Each record is one `xglFontPrint` string; each
  glyph is emitted as its own SPRITE by `xglFontFlushSub` (xgl_font.c:705-880). Glyph Z is the
  record depth. TEST for text is 0x7000D: ATE GREATER, **ZTST GREATER**, Z write on.
* **Best hooks.**
  1. `eMessageDrawType01` gives semantic whole messages: box x/y, offsets, wrap width, colour,
     draw_parameter (depth), raw game text, page, and typewriter count.
  2. For every string (EW widgets, seisan, debug), use `xglFontPrint`/`xglFontPrintf` (x, y, ot
     word, stream). Parse the stream with the table above.
  3. For final positions after wrapping and proportional widths, use `xglFontFlushSub` per glyph
     (cursor at 0x70000000 has x, y, depth, rgb, alpha, scale, effect), grouped by the record that
     `xglFontFlushCore` is processing.
  Bitmap tags/numbers come from the PrintTagFont/PrintNumber params (ASCII text / int value).

---------------------------------------------------------------------------------------------------
## 4. Widget -> entries (for semantic tagging)

* **WindowDXMain** (src/main/e_battle_win_open.c:912-1028); defaults from `WindowDXSet`
  (:852, colour 0x80,0x80,0x80 alpha 0x60):
  * State 1 initialises the title ribbon (`rb`), the inner ribbon (`rb2`), and the cell colours.
  * State 2 runs OpenCloseMain, which emits id 9 PrintFrame animation frames
    (open_close_main.c:50-190).
  * State 3 is steady and emits id 1 PrintWindow for `r20` (the body). If `tag` is set, it also
    emits a title ribbon with id 3 at (x, y-13, w-2, 14) and an id 7 PrintTagFont at
    (x+8, y-14, z+2). Unless `ribbon` is set, it emits an inner gradient ribbon with id 3 at
    (x+3, y+3, w-6, h-6).
  * The callback `cb` can add more entries.
* **eWindowMain** (open_close_main.c:237-281): id 1 with rgba (0x80,0x80,0x80,0x40). The opening
  animation uses id 9.
* **eCursolMain** (open_close_main.c:347-418): id 2, table 0 (cur_uv), entry = cursor width/kind
  0..3, column = blink frame. The "open" mode stretches h.
* **eSpriteMain** (e_number_main.c:362-373): id 2 with an arbitrary uv (art/icons).
* **eRibbonMain**: id 3 (gradient bars and highlight strips).
* **eLineMain** (e_number_main.c:687-764) only animates points. Callers queue them; menus mostly
  use id 0 with PrintPointInfo lists (menu_top_command_check.c:1367-1388,1797,1888;
  menu_item.c:498,2534,2605).
* **eTagFontMain**: id 7. **eNumberMain**: ids 10 and 2 (and 7 for format 10).
* **eMessageMain**: text goes to the font queue, icons to id 2, the page cursor to id 2 (table 0).
* Tagging heuristics:
  * id 1/9 = window/frame;
  * id 2 with uv>>8 == 0 = cursor;
  * id 2 with uv>>8 in {2,3,8,21,22,23} = icon;
  * 4/9/12-16 = face; 6 = window art; 18/19/20/24/25 = Ether/UMN art;
  * id 3 = ribbon/highlight; id 0/11/16 = lines; id 5/6/12 = clip state.

---------------------------------------------------------------------------------------------------
## 5. Other draw paths (not in PrintFunc)

* **Font queue text** and font-queue callbacks (`xglFontPrintExtFunc`):
  * PauseMenu `DrawShadow`/`DrawCredit` (src/main/game_pause_disp.c:6-62);
  * `EW_sendPacket` (ew_sprt_set_cursor_uv.c:694-722);
  * `DrawUmnInterface2` (ov02/umn_interface2.c:258);
  * tya_uml (ov02/tya_uml.c:450-457);
  * endou_test.
* **EW_* widgets / twsys dialog windows**: their own sprite, frame, label and mask packets
  (`sprt_put` ew_sprt_set_cursor_uv.c:863-924, `frame_put` :985, `mask_put` :735, `set_clip` :926)
  with their own draw env (`EW_setDrawEnv` :331, TEX0 `sprt_base_register`, TEST 0x31001). Their
  text uses `xglFontPrint` (:615-655). The port already reroutes the dialog lines (`xsg_ui_dialog_lines`).
* **Battle HUD/command ring** (src/ov01/menu.c): `menuStatSprite*` -> `grPutSpr`, through the GR
  packet system (menu.c:3459-3530, `grGpInit`/`grPacketSend`/`menuTexTrans`), with its own
  texture and Z 16777212.0. The port already has rebuilt hooks (`xsg_ui_battle_cmd`,
  `xsg_ui_kg_op`). The battle *windows* (item/ether/skill lists, `eBattleWinOpen*`,
  `WindowSPMain`/`subMWDraw`) do use PrintFunc and the font queue.
* **Immediate end_print direct writes**:
  * `endPrintDirectLine`: the formation grid in `tskMenuTai`
    (menu_top_command_check.c:617-660) and menu_para_pt_rate_get.c:4334,4350;
  * `endPrintDirectCircle` (menu_para_pt_rate_get.c);
  * `endPrintDirectRibbon` (seisan_count_init1.c:1486);
  * `endPrintDirectFrameCopy` + `endBackTexDraw` (file.c:3543-3591): the menu background is the
    frozen game frame, drawn as a full-screen sprite. Used by MainMenu, the shop (menu_shop.c:4403-4502),
    file (file.c:3631-3638) and seisan.
* **3D**: MenuModel/nml character and item models in the camp menu and shop
  (window_tex_load.c:646-650; menu_shop.c has 28 MenuModel/nml references).

Coverage per screen:
* Camp menu (MainMenu/TopMenu/Item/Ether/Tec/Skill/System/Agws), shop, and file/save screen:
  2D UI = PrintFunc + font queue (eMessage) only. On top of that: background frame copy,
  3D models, the formation grid lines (direct), and save thumbnails (id 13, still in PrintFunc).
* UMN (ov02) adds font-queue callbacks.
* No `menu_*.c`, file.c or e_battle_win_open.c contains direct `sceVif1Pk*`/`xglPrim*` calls
  except endBackTexDraw (file.c) and 2 frame-copy calls in menu_shop.c.

---------------------------------------------------------------------------------------------------
## 6. Ordering / z-order rules for the redraw

1. Within one frame, the GS draws in this order: direct packets (at call time) -> font flush
   slots 0..15. In slot 0, the PrintFunc list runs at its id-100 record, in queue order. Text in
   slot 0 queued before that record draws first.
2. Depth decides visibility. Print entries use ZTST **GEQUAL** and write Z; text uses ZTST
   **GREATER** and writes Z. All are alpha-tested (alpha > 0) and blended with ALPHA 0x44.
   Reproduce this by a stable sort on Z (low first) with queue order as the tie-break. At equal Z,
   text loses to an earlier print entry (GREATER) and later print entries win (GEQUAL).
   ZScissor rects punch Z.
3. Z is `depth & 0xFFFFFF`, except for PrintCircle, ZScissor, PrintThumbnail and the BackSprites,
   which do not mask it. PrintTagFont uses depth-1. Typical callers pass `windowDepth + n`.
4. Scissor state (ids 5/6 for entries, 101/102 for text) and texture state (ids 14/15) are
   **stateful** and must be replayed in order while you walk the list.
