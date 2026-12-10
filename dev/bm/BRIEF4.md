# Wave 4: uninitialized data (.bss / .sbss) owned by the C, measured honestly

PS2 matching decomp (Xenosaga Ep. I). All code is matched C; initialized data is mostly done. The
objdiff report now measures BSS honestly: a TU's `.bss`/`.sbss` section scores 100% only when its C
object defines objects at the original offsets with the original sizes (labels on both sides are sized
to the next label; the last one to the section end, word-rounded). Your job: for each TU in your list,
make the C define its BSS and hand the section to the C object, keeping the build byte-identical.

## Facts
- Nearly every TU BSS object is FILE-LOCAL in the original (`static T x;` at file scope, or a
  function-local `static T x;` — GCC names those `x.N`). Globals live in a separate COMMON pool, not
  in TUs. For MAIN, check: `.work/toolchains/ee-binutils/bin/mips64r5900el-ps2-elf-nm -S build/main/orig/SLUS_204.69 | grep -w NAME`
  (`b` = local BSS, `s`/`S` small; size column when present). Overlays have no symbol table: use names/usage.
- cc1 (`-G8` main, `-G0` overlays) emits an uninitialized `static` as `.lcomm`: objects ≤ 8 bytes go to
  `.sbss` under `-G8`, larger to `.bss`. **Emission order = definition order** in the file, at the point of
  definition; function-local statics where the function's body declares them. Alignment follows the type
  (arrays ≥ 8 bytes are 8-aligned; use `__attribute__((aligned(16)))` where the original object is 16-aligned).
- Splat's BSS file for the TU: main `build/main/asm/main/data/<stem>.bss.s` / `.sbss.s`; overlays
  `build/<ovl>/asm/data/<ovl>/<stem>.bss.s`. Each item: `nonmatching NAME, SIZE` + `dlabel NAME` + `.space N`
  (N includes alignment fill to the next item). Splat names `x_3` correspond to GCC's `x.3`.
- The C usually already declares these as `extern T name;` (often with real types). Turn each into a
  `static` definition (same type), placed so the definition order is the original address order, and
  before its first use. Keep the original local-static names: `static T v __asm__("name.N");` is fine.
- Sizes must be the original sizes: an `extern T x[];` needs its real dimension. If the code only shows a
  partial struct view, give the type its full original size (pad tail field), as was done for GameLoopState.

## Hand-off and verify
- `python3 /srv/projects/xsg-i-decomp/.work/bm/own_bss.py UNIT/STEM .bss` (and/or `.sbss`) switches the
  section to the C object (main: `owners` in config/objects/main.objects.json; overlays: splat type
  `bss` -> `.bss` in config/split/<ovl>.yaml). Only hand over a section when the C defines ALL its objects.
- `.work/bm/report.sh UNIT/STEM` (≈50 s): gate + verification + report; prints the TU's sections. Target:
  `.bss`/`.sbss` 100.0. `GATE FAILED` with mapcheck problems ("original symbol not defined by the C
  object", "misplaced") tells you which object is wrong: read `build/main/build/main.mapcheck.json`
  (main) — it lists symbol, expected address, and what the C defined.
- `python3 .work/bm/secdiff.py UNIT/STEM .bss` shows both objects' BSS symbols (offset, size, name).
- Code must stay byte-identical (the gate checks). Changing `extern` to `static` can change codegen only
  in rare cases (gp-relative vs absolute addressing for small objects); if the gate fails on .text, fix the
  type/placement rather than the code.

## Honesty rules (strict — the lead strips violations)
- No invented objects whose only purpose is padding, no over-sized arrays to swallow gaps, no top-level
  `__asm__` labels/aliases/`.space`/`.lcomm`, no `weak`. If the original has a gap, the real cause is
  alignment or a missing real object — find it.
- `__attribute__((aligned(N)))` and `__attribute__((section(...)))` only to reproduce the original object's
  real alignment/section.
- If an object in this TU's BSS is used by a DIFFERENT TU (a split boundary error) or is global, don't
  fake it: leave that section as asm and report it (name, address, which TU uses it).

## Process
- Work in your checkout only; start every command with `cd <checkout> && source scripts/env.sh >/dev/null && ...`.
- Run `.work/bm/report.sh` once first to build. Largest BSS first (they are usually a few big buffers).
- Commit after each TU that reaches 100% with the gate passing:
  `git add src include config && git commit -q -m "<unit>/<stem>: BSS defined in C" -m "Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>"`.
  Never commit a failing gate. Don't push. Don't edit `tools/`.
- Time-box ~15 min per hard TU; leave it as asm and note why.
- Final report, short: TUs done; TUs left (section, reason: split error / global / unresolved);
  last commit; final measures line from report.sh.
