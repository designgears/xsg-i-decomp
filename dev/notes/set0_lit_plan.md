# Set-0 lit loops in the native renderer: research + plan

Status: research only, no code changed. Disassembly is from
`python3 -I port/tools/vu_disasm.py --set 0 --start A --end B` and
`port/tools/vu1_features.py --set 0 --entries ...`, both run from the repo root because
`vu_disasm.py` opens the blob through a relative path.

## 1. Set 0: entries, loops, and what each does

Program selection. Type 2 = set 0 is the default `s_nProgType` (src/main/nml_packet_add.c:733).
It is chosen at :784-800 when render_status has none of 0x8000/0x800/0x80000/0x2001000 and
`render_flags & 1` is clear. The slot is chosen at nml_packet_add.c:1901-1927:
* `material_flags & 0x10` set: slot 0 (0x0bd8, strip) or, with `render_flags & 0x10`, slot 1 (0x0de0).
* `material_flags & 0x10` clear: the **lit** slots:
  * slot 2: 0x1418, plain lit.
  * slot 3: 0x16f8, lit + spec. Needs flag 8, and also flag 0x800 or `render_level & 1`.
  * slot 4: 0x1b08, two-pass spec. Needs flag 8 without either of those.
  * slot 5: 0x1f60, env. Needs `material_flags & 0x1000` and (not `render_level & 0x10`, or an eye material).

Entry tables (decimal) are in the header witness
tools/header_inputs/config/header-owner-witnesses/d343.../src/main/nml_packet_add.c:
* `s_aUcodeAdr` (:137) = {0xbd8, 0xde0, 0x1418, 0x16f8, 0x1b08, 0x1f60}
* `s_aUcodeFaceAdr` (:113) = {0xf90, 0x11e0, 0x1648, 0x1a58, 0x1eb0, 0x2398}
* `s_aUcodeBackAdr` (:127) = {0x12d8, 0x1320, 0x16a0 x4}

| entry | loop (vi15) | stop/resume | what it does (static scan) | native? |
|---|---|---|---|---|
| 0x0bd8 | 0x0c18 | 0x160 / MSCNT 0x170 | unlit pre-coloured textured tstrip, fog 1007 | YES: `GPU_NATIVE_SET0_STRIP` |
| 0x0f90, 0x12d8 | 0x0fd0 | 0x170 | strip + facing ADC (Face/Back) | ref only (vu1_set0.c:272). gs_bridge rejects it (gs_bridge.cpp:299 checks 0xc18), so it goes to the interpreter |
| 0x0de0 | ? | header 0x408 | rigid strip, no morph | no ref, no native |
| 0x11e0, 0x1320 | ? | 0x408 + subs 0x888 / 0x900 / 0x9f8 | per-vertex subroutine form | no |
| **0x1418** | **0x1458** | **0x5d8 / MSCNT ~0x5e8** | **lit, 1 kick, fog 1007** (vu_disasm 0x1418-0x1640) | **no** |
| 0x1648 / 0x16a0 | (into a lit loop) | | Face/Back stubs: set 995.y / swap 1013-1016 | no |
| 0x16f8 | 0x1738 (UNCERTAIN: entry+0x40) | 0x5d8 | lit + specular power loop, renormalise, fog 1007 + fog word 998 | no |
| 0x1b08 | 0x1b48 (UNCERTAIN) | 0x5d8 | lit + spec, 2 kicks (second GIF tag, pass 2 in context 2) | no |
| **0x1f60** | **0x1fa0** | **0x5d8** | **lit + spec + env map, 6 kicks**, fog word 998 | **no** |
| 0x1a58, 0x1eb0, 0x2398 | | | Face/Back stubs (call 0x50 twice) | no |

The data has a texture in every case (ST is written). Every loop is a tstrip using GIF tag 1011.
The env loop also uses tag 1010.

Frequency. VU1_PROGRAMS.md:128-131 says none of the lit entries ran in the captured frames:
the hangar cutscene (1300-1700) and the tutorial field (6001). So we have no counts for battle.
The numbers have to come from a new capture in cf9002 (see 5). UNCERTAIN: the guess is that
only a few models use them (KOS-MOS weapon parts, face patches): a handful of batches per
frame, but they are visible ones.

Note: these lit set-0 loops are set 2's `rigid_lit*` group (vu1_set2_rigid.c:4, :283) with
the bone step removed. P and N are already in object space. M962 is object to clip, and
973-975 is normal to light, both in object space. The lighting, specular, two-pass and env
code is the same instruction pattern. That is the core of the plan: reuse the set-2 path.

## 2. Loop 0x1458 (entry 0x1418, "lit")

* No C reference. vu1_set0.c:15-16 says so; vu1_set0.c:270-272 returns `VU1REF_UNSUPPORTED`
  for any loop other than 0xc18/0xfd0, and has no case for pc 0x1418 or the 0x5d8 resume.
* Entry 0x1418 does `jalr 0x50` (constants, as in `init_0050`, vu1_set0.c:43-60). Then it does
  `jalr 0xbb*8 = 0x5d8`, which sets vi15 = 0x1458. 0x5d8 is `nop[E]` (a stop). An MSCNT resumes
  after it (UNCERTAIN: 0x5e8 by analogy with 0x160 -> 0x170; check with vu1cap_stats).
* Batch header 0x5e8-0x878 (vu_disasm):
  * TOP.y == 0x4000: register batch. It kicks A+D from TOP+0xf3 (copies at 983/985) and
    loops back to 0x5d8. TOP.z == 0x4000 also reloads 970/1008.x/vf25/vf24 (material).
  * Streams, with n = TOP.x & 0x7fff:
    * vi2 = P at TOP+1 (xyz, w = S)
    * vi3 = N at +1+n (normal xyz, w = T)
    * vi4 = C at +1+2n (colour, used as float, **no ITOF here**, unlike the 0x170 header)
    * vi10 = facing normal at +1+3n
    * morph keys at +1+6n (write over P, or over C when 1008.w == 2)
  * TOP.z > 0: copies C[0] over the first z entries (constant colour fill).
  * The output packet goes at TOP+0xf3 (1017.x) with tag 1011 and NLOOP = TOP.x. vf24 = 969 at the end.
  * UNCERTAIN: the C UNPACK format (V4-32 float vs V4-8). The loop multiplies C as a float
    with no conversion. Check the `UPK` records in a capture.
* Per vertex (0x14d8-0x1630):
  * `L = max(vf17..19 . N, 0)`
  * `col.xyz = vf23 + (vf20..22 . L) * vf25`, `col.w = vf25.w`
  * `col *= C`, then `min(xyz, 255)`, `min(w, 128)`, `ftoi0`
  * vf25 = 968 x 971 (init_0050). vf20-23 = 977-980 light colours + ambient.
  * `clip = M962 . (P, 1)`. ADC = CLIP flags of this vertex (fcand 0x3f -> 999/1000.w) OR'd with
    the facing word from the 0xaf0 subroutine. 0xaf0 is only active when 995.y != 0:
    `dot(976 - P, Nf) < 0` picks 1013/1015.w.
  * `STQ = (P.w + 972.x, N.w + 972.y, 1) * q`
  * fog = clamp(1007.z + 1007.w*q, 1007.x, 1007.y), packed into XYZF2.w as in strip
    (VU1_PROGRAMS.md:180-188).
  * Output per vertex: ST, RGBAQ, XYZF2. Kick: `b 0x1438 ; xgkick vi1` (1017.x).

## 3. Loop 0x1fa0 (entry 0x1f60, "lit_spec_env", 6 kicks)

* No C reference (same reason). Same entry shape and the same 0x5d8 header/streams as 0x1458.
* Per batch (0x1fa0-0x1fe8): the second packet starts at vi11 = vi8 + 3n with GIF tag 1010
  and NLOOP = n. 1008.z = renormalise flag.
* Per vertex (0x2010-0x2318):
  * If 1008.z, normalise N (erleng).
  * E = 976 - P (eye), normalised. The reflection vector R = 2(N.E)N - E comes from the
    mula/madda/msub sequence (UNCERTAIN on the exact form). Check it against set-2 rigid_lit_spec_6k.
  * diffuse as in 0x1458.
  * spec: `S = max(vf17..19 . R, 0)`, squared 1008.x times. It is then lit by the light
    columns (vf20..22), times 970 x 1008.y, times 128, and added to the diffuse.
    The sum is clamped to 255 and passed through `ftoi0`.
  * env ST:
    * `e = M(1004-1006) . (vf17..19 . R)` (1004-1006 env rotation)
    * `st = ((e.xy + 1) * 0.5) * (969.y, 969.w) + (969.x, 969.z)`, then times q
    * This matches the set-2 shader at native_skin.vert:154.
  * Pass-2 RGBA is the constant 1009. XYZF2 is the same in both packets.
  * fog comes from 998.w (constant fog word), not from 1007.
* Kicks, in order (0x2320-0x2390). If every vertex is ADC'd (vi12 test), only the first
  packet goes. Otherwise the order is:
  1. pass-1 packet (1017.x)
  2. 0x3fa (A+D env state)
  3. 0x3da (A+D)
  4. pass-2 packet (vi8)
  5. 0x3d5 (restore)
  6. 0x3fd (restore)

  This is the same 6-kick shape as set-2 env (gs_bridge.cpp:434, :486-489: `GPU_NATIVE_SET2_ENV`
  goes before kick 3).

## 4. Implementation plan (follow GPU_NATIVE_SET0_STRIP / NativeSkin end to end)

How the existing path works:
* gs_bridge.cpp:289 `NativeStrip`: matches the pc and the micro signature, runs the C
  reference in place, builds `GpuNativeBatch` (gpu_ipc.h:71-89), calls
  `xsggpu::Native(GPU_NATIVE_SET0_STRIP, ...)`, then `KickRef` so paraLLEl-GS still gets the
  bytes.
* `RunVu1` dispatches it at gs_bridge.cpp:500.
* native.cpp:1419-1432 stores it as `Stored` + `Snap` + `Push` and draws it with
  native.vert/frag.
* Set 2 goes through `NativeSkin` (gs_bridge.cpp:387-492), `GpuNativeSkin` (gpu_ipc.h:95-128),
  native.cpp:1393-1417 -> `xsgskin::Message` (native_skin.cpp:189), and native_skin.vert.

Steps:

1. **C reference** `port/render/vu1_ref/vu1_set0_lit.c`: copy vu1_set2_rigid.c and drop the
   bone transform (`rigid_xform`, :24). Then:
   * Add cases to `vu1_ref_set0` (vu1_set0.c:253): entries 0x1418/0x16f8/0x1b08/0x1f60 and
     their Face/Back stubs (0x1648/0x16a0/0x1a58/0x1eb0/0x2398). Each one runs init_0050 and sets
     vi15 = loop, vi14 = 0xbb.
   * Add a resume case for 0x5e8 (UNCERTAIN pc) that runs a `header_05d8` and then the loop
     selected by vi15 (modes: lit / spec / spec2pass / env6).
   * Handle the header's register-batch and material-reload paths exactly. The set-2
     equivalent is `set2_header_0188`, vu1_set2.c:58.
   * Handle the 0xaf0 facing subroutine.
   * Validate bit-exact: `port/build-wt/test_vu1_ref /tmp/vu1cap/vu1cap_*.bin`
     (VU1_PROGRAMS.md:266-273). First you need a capture with these loops, from step 0 in section 5.
2. **Game side** (gs_bridge.cpp): add `NativeSet0Lit(pc, top, itop)`, or extend `NativeSkin`
   with a set-0 branch.
   * Gate: `(pc & 0x3ff8) == 0x5e8`, plus a CRC of set-0 micro (0x2458 bytes, as is_set2 does
     at :404-407; the 16-byte signature at :294 is too weak for 4 loops), plus vi15 in
     {0x1458, 0x1738, 0x1b48, 0x1fa0}.
   * Run the ref with `R->set = 0`. Build a `GpuNativeSkin` exactly as at :450-485:
     * stream offsets: P +1, N +1+n, C +1+2n
     * zero b[]/w[]
     * lmat/lcol/diffuse/env from vf17-25 after the run
     * eye 976, 970, 1008, 1004-1006, 1009, tags 1010/1011/1012
     * ADC bits from the output XYZF2 at 1017.x + 1 + 3i + 2
   * Add `fog[4]` = qw 1007, plus a new field or flag `set0 = 1` (use `GpuNativeSkin.pad`).
     Either send it as `GPU_NATIVE_SET2` with the set flag, or add a `GPU_NATIVE_SET0_LIT = 6`
     kind (gpu_ipc.h:59-63) that shares the struct. The second is cleaner.
     The two loop sets do not collide, though.
   * Skip the palette message. Send `GPU_NATIVE_SET2_ENV` before kick 3 for loop 0x1fa0.
   * Add it to the `RunVu1` chain at :500.
3. **GPU side**, native_skin.cpp:
   * `Variant()` (:131) maps 0x1458->0, 0x1738->1, 0x1b48->2, 0x1fa0->3.
   * `Group()` (:141) returns a new **group 4 = no bone** for set-0 loops. Key the group on the
     set flag, not the address.
   * Skip the bad-bone check (:236-255) for group 4. `Set0Prev`-style motion history already
     works through `g_hist2` (P is object space, and m holds the matrix).
   * native.cpp:1393 accepts the new kind on the same branch, so FxNative, the env pending
     state and the two passes all come for free.
4. **Shader**, native_skin.vert:
   * group 4: `pos = a_p.xyz; nrm = a_n.xyz` (identity bone), next to the group branches at
     :95-120.
   * Fog: set 2 uses a constant `cfg2.z` from 998 (:164; native_skin.cpp:116). Set-0 variants
     0, 1 and 2 use per-vertex 1007 fog, `clamp(z + w*q, x, y)`, as native.vert does for strip.
     Add a flag in `cfg.w` (e.g. 8 = "fog from 1007") and the fog vec4 in SkinConst.
     UNCERTAIN: which fog 0x16f8/0x1b08 really output. The scan shows both 1007 and 998, so read
     the disassembly.
   * Colour: confirm the lit maths already matches: `vf23 + L*vf25`, `* C`, clamp 255/128
     (vu1_set2_rigid.c `lcol` :137). Check per-pixel lighting (cfg.z, native.frag SKIN_PPL)
     works with object-space N.
5. Docs: add the rows to the VU1_PROGRAMS.md table (:97-115) and to NATIVE_RENDERER.md (:61).

Cheaper interim option (no shader work): only steps 1-2, with `GPU_NATIVE_SET0_STRIP`-style
unlit output. Not useful, because the lighting would be lost. Do not bother. Reusing the set-2
path is the cheapest correct route.

## 5. Verification

0. **Find and count the loops.** Capture in the battle room:
   ```
   XSG_VU1_CAPTURE=/tmp/vu1cap_b XSG_VU1_CAPTURE_FROM=<vsync> XSG_VU1_CAPTURE_FRAMES=3 \
   XSG_GS=gpu XSG_AUDIO=0 port/build-wt/xsg   with [debug] room = battle_kosmos
   python3 -I port/tools/vu1cap_stats.py --sets /tmp/vu1cap_b/vu1cap_*.bin
   ```
   * Room: `debug.room = battle_kosmos` (xsg_settings_table.h:99; rooms.c:69 -> cf9002; also
     `battle_kosmos2` cf9003 at :71).
   * The `0x05e8>0x1458` / `>0x1fa0` rows give MSCNT counts, vertices and the UNPACK formats.
     They confirm the resume pc and the C format. UNCERTAIN: which vsync shows KOS-MOS. See
     STAGE12_BATTLE.md:76 (`battle_kosmos_attack.png`) for the pad timing.
1. **Reference:** `test_vu1_ref` on that capture: 0 mismatches, 0 "no reference".
2. **A/B in game:** `renderer.native = 1`. Toggle `debug.native_vu1 = 1` (interpreter, so the
   paraLLEl 1x fallback) against the default, plus a new `debug.native_set0_lit = 0|1` kill
   switch modelled on `debug.native_skin` (gs_bridge.cpp:390-392; xsg_settings_table.h:148).
3. **Shots:** `debug.native_shot = <vsyncs>`, `debug.native_dir = /tmp/ns`
   (NATIVE_RENDERER.md:176, :191). Compare the weapon and face patches at native_scale 2-4:
   they should now be sharp, and match the 1x colours and fog. Use `debug.native_owner` to
   check the composite takes those pixels.
4. Counters: native_skin.cpp:463 prints batch/history stats. Add a set-0-lit count, and log
   once per loop when the reference refuses (gs_bridge.cpp:344 style).
