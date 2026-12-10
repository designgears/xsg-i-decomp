# Wave 3: make every TU data section score 100% in the objdiff report

PS2 matching decomp (Xenosaga Ep. I). All functions are matched C and the build is byte-identical
(`ninja gate`). Goal: each translation unit's (TU's) initialized data sections (`.data`, `.rodata`,
`.sdata`, `.lit4`, `.lit8`; not `.bss`/`.sbss`) score **exactly 100%** in the native objdiff report
(that is what ByteMatch credits — a section counts only at 100%). Wave 1 moved much data into C, but
many sections are at 0–99.99% because the C object's own section is not yet exactly the original
(missing items, wrong sizes/alignment, items still asm, order differences).

## What objdiff compares (per TU, per section)
- `target.o` = the original TU reconstructed from splat asm; `base.nodebug.o` = your C compiled alone.
- The whole section's bytes must be identical over its full length AND every data relocation must
  match (same type, same target section, same resolved address). Symbol names do not need to match.
- So the C object's section must be the original section exactly: every item, in order, with the
  original alignment gaps and sizes. Carving (below) lets the *link* pin C runs at original addresses
  and fill gaps from asm, so the gate can pass while objdiff still fails — **objdiff is the objective;
  the gate is a constraint**.
- "Automatically generated and unreferenced pad" items in splat files are usually alignment the C
  naturally produces (e.g. before a 16-aligned object). They will show as `ASM` in `tu_data.py status`
  forever; that's fine IF the C object reproduces the bytes (check with secdiff). If the pad is not
  alignment (e.g. 12 bytes before an 8-aligned item), the C is missing something: usually the next
  object needs `__attribute__((aligned(16)))`, or a previous object's size is wrong.

## Tools (run from your checkout root after `source scripts/env.sh >/dev/null`)
- `.work/bm/report.sh UNIT/STEM ...` — full pipeline (gate + verification + objdiff report, ~50 s);
  prints overall measures and each named TU's sections with size and match %. Prints `GATE FAILED`
  plus error lines if the build breaks. **This is the verdict.**
- `python3 .work/bm/secdiff.py UNIT/STEM .data` — after report.sh: sizes, symbols of both objects, and
  every differing word/relocation (offset, target bytes+reloc, base bytes+reloc).
- `python3 .work/bm/tu_data.py status UNIT/STEM` — splat data items, `C`/`ASM` ownership in the carve registry.
- `python3 .work/bm/tu_data.py carve UNIT/STEM` — compile the TU, `data_carve.py derive --write`
  (records C-owned runs in `config/tu/data-carves.json`), reconfigure, show status. Run it after every
  source change to a TU's data, before report.sh. Needs `problems: []`.
- Splat data files: main `build/main/asm/main/data/<stem>*.s`; overlays `build/<ovl>/asm/data/<ovl>/<stem>*.s`.
- `tools/tu/data_carve.py` module docstring explains carving. Don't edit `tools/`, `configure.py`, or
  config beyond what `tu_data.py carve` writes. If you believe a tool bug blocks you, describe it
  precisely in your report (file:line, input, failure) instead of editing.

## Lessons from wave 1 (apply them)
- **Gate result**: a failed `ninja gate` leaves a stale `build/gate.json` "pass". Trust report.sh output.
- **Commit**: `config/tu` is gitignored but tracked: `git add src include && git add -f config/tu/data-carves.json && git commit -q -m "..."`.
- **Literal newlines**: never put a raw newline inside a C string (write `\n`). If scripting with
  Python `re.sub`, pass the replacement as a lambda. The verifier rejects unterminated literals.
- **Codegen changes**: a visible definition can change code (GCC folds const contents, switches
  lui/%lo to gp-relative for small `.sdata` objects, reuses literals). Keep the `extern` above users and
  put the definition after the last user when needed; the gate catches code changes.
- **Emission order (GCC 2.96)**: file-scope initialized data is emitted at its definition, but file
  `static`s may come after globals; function-local statics (and strings in their initializers) at their
  declaration inside the function; a function's own string/float literals when the function is
  compiled; string tables in a pointer-array initializer come out in reverse index order.
- **Local static names** must match the original exactly (mapcheck): `name.N` where N is a TU-wide
  counter in declaration order. `static T x __asm__("name.N") = ...;` forces a name when needed.
- **Floats** must round-trip exactly (`0x3EFAE147` is `0.48999998f`, not `0.49f`). `-0.0f` is `0x80000000`.
- **Splat constant artifacts**: words like `.word D_8000 + 0x1` are plain constants (0x8001); the report
  already folds these. Write them as numbers in C.
- **Struct sizes**: a "layout view" struct with `_unmodeled` fields must have the original object's full
  size (`sizeof`) or mapcheck fails ("C symbol differs from original"); add an `_unmodeled` tail.
- **TImode/128-bit initializers** are rejected by cc1: use `u32[4]`/`float[4]` arrays (16-aligned) with
  the original asm name and keep the TImode-typed extern for code.
- **64 KiB+ C `.data`** now carves (decoder fixed); if derive still refuses, report it.
- **Odd-address pads between C runs** break the link (pad piece gets 4-aligned). The real fix for
  objdiff is to own ALL items of the section in C, so no asm pieces remain between runs.
- **kind: data-only TUs with no .c file** (e.g. main/debug, main/maptbl): skip, list them in your report.
- **Strings stored in another TU** (pointer to a string owned elsewhere): use an extern to that TU's
  symbol; if the string's owner is ambiguous, report it.

## Tool state (updated; these are now handled for you)
- Pad items: splat's "Automatically generated and unreferenced pad" items between/after C-owned items are
  now owned by the C run automatically (`tu_data.py carve`); odd/halfword-address scaffold pieces link.
- Report: section fill at the start/end (< 16 zero bytes, unreferenced pad labels only) is not counted;
  `.lit4` and symbol-less sections are measured; same-object pointers (`.data` -> string/object/function in
  this TU, static or global) compare equal to cc1's section-relative form; splat constants read as
  `D_xxx`, `D_xxx + n`, or `sym + off` fold to plain words when the C holds that exact word;
  pointers to static functions resolve. If a section is still < 100%, the C object really differs.
- Remaining known tool/split limits: pointers the original stores as *raw numbers* (no relocation) where C
  writes a relocation; data assigned to the wrong TU by the split (strings used only by another TU). Report these, don't work around them.

## Honesty rules (strict — the lead strips violations)
- NO `__attribute__((weak))` to steer relocations. NO top-level `__asm__` that defines labels, aliases
  (`D_x = sym + n`, `.equ`), or `.space` fill. NO invented variables whose only purpose is padding
  (`short D_xxx = 0; /* pad */`) and NO arrays over-sized to swallow pads. If alignment is the issue, the
  real fix is the following object's alignment/type (`__attribute__((aligned(N)))` where the original
  object is aligned that way) or a missing real item.
- `static T x __asm__("name.N")` to keep an original local-static name is fine (precedent exists).

## Rules
- Type data honestly (real structs where code shows the layout, real strings, float literals, pointers
  as `&sym`/`"str"`); plain `u8`/`u32` arrays only for genuinely opaque blobs.
- Never change function code beyond declarations/definitions; the gate must pass.
- Commit after each TU that improves (gate passing). Never commit a failing gate. Don't push.
- Time-box ~20 min per hard TU; leave it in its best passing state and note why.
- Final report, short: TUs now at 100% in all their data sections; TUs improved but not 100% (section:
  % and the remaining cause); skipped (reason); suspected tool bugs; last commit hash; final report.sh measures line.
