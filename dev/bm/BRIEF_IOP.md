# IOP initialized data: define it in the owning C files

PS2 decomp (Xenosaga Ep. I), IOP sound driver modules SSD.IRX / RSSD.IRX (`src/audio/ssd/*.c`,
`src/audio/rssd/*.c`, compiler gcc 2.8 IOP, built by `tools/iop_build.py`). All IOP functions match.
The IRX `.data` is still provided by an original-bytes scaffold: no C file defines it. Goal: the owning
C files define their initialized globals so the objdiff report measures them at 100%, while both IRXs
stay byte-identical.

## Ownership (from the IRX's ECOFF EXTR records; addresses are module addresses)
- `ssd_init.c`  : `Module` .data 0xe730 (16 bytes? up to 0xe740)
- `ssd_trap.c`  : `SsdSeqFuncTrap` .data 0xe740–0xe940 (function-pointer table)
- `ssd_lfo.c`   : `WaveformTable` .data 0xe940–0xe980
- `ssd_midi.c`  : `SsdMidiControlChangeTable` .data 0xe980–0xeb80
- `ssd_dbg.c`   : `SsdSpuMem*Text` strings and `SsdSpuMemTypeTextTable` .data 0xeb80–0xec20
- `rssdinit.c` (RSSD): `Module` .data 0x3040
- NOT yours: 0xec20–0x108a0 (`SpuReverbWorkSize`, `drverr_*`, `SsdVolumeTable`, `SsdRegistedNoteTable`,
  `SsdAllKeyTable`, `SsdSeqFuncLength`, `SsdAllPitchTable`, `SsdCopyright`) belongs to a data-only
  source file with no functions; leave it.
Read exact bytes with `.work/toolchains/ee-binutils/bin/mips64r5900el-ps2-elf-objdump -s -j .data
game/extracted-iso/IOP/SSD.IRX` (and `-r`/`readelf -r` for which words are relocated pointers).

## How (proven on SsdWork, commit "IOP: SsdWork defined in C and mapped")
1. In the owning `.c`, turn `extern T name;` into a definition with the exact initializer (real types;
   pointers as `&func`/`"str"`/`&obj`; strings as literals; byte-exact). Sizes must equal the original.
2. In `config/iop-build.json`, in that source's group, add to `generated_data` ONE contiguous span per
   section covering the file's objects: `{"offset": <module addr>, "section": ".data", "size": N,
   "sha256": <sha256 of the original bytes of that range>}`; keep existing entries for other sections.
   Also update the group's `"source_sha256"` to the new file's sha256. Keep JSON formatting (indent 2).
   String literals the C emits into `.rodata` must also be covered by that group's `.rodata` span (one
   span per section) — check what's unattributed: `build/objdiff/iop_ssd/unattributed-data/reference-proof.json`.
3. Verify with `.work/bm/report.sh iop_ssd/ssd_trap ...` (≈60 s). It runs the IOP build; failures show
   as `IOP build failed: {...error...}`. For "compiler emission or original symbol/data identity failed"
   check the compiled object (`find .work/iop-verify-* -name candidate.o` newest; readelf -sW) for size,
   binding, and section of your objects vs `readelf -sW game/extracted-iso/IOP/SSD.IRX`. For "IRX gate
   failed" the bytes/extent differ.
4. Target: each TU's `.data` (and `.rodata`) section 100% in the printed report line, gate passing.

## Rules
- Checkout `/srv/projects/xsg-i-decomp-bm-a`, branch `bm-iop` (current head); start every command with
  `cd /srv/projects/xsg-i-decomp-bm-a && source scripts/env.sh >/dev/null && ...`.
- Honest C only: no padding objects, no inline asm data, no weak. Don't edit `tools/`.
- Commit after each TU that passes (`git add src config && git commit -q -m "..." -m "Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>"`). Don't push.
- Report: TUs done, any blocked (exact error), last commit, measures line.
