# Wave 5: the last initialized data — including fixing wrong split boundaries

PS2 matching decomp (Xenosaga Ep. I). Code is 100%; BSS is nearly done; initialized data (`.data`,
`.rodata`, `.sdata`, `.lit4`) is at ~93% for its bytes. Your TUs are the rest. Earlier waves stopped at
two kinds of blocker you are now ALLOWED to fix (the owner approved changing the split; we are not
bound by upstream):

1. **Wrong split boundary** — data the split assigned to TU A is really TU B's (only B's code uses it;
   e.g. strings A's neighbour B prints, or a table only B points into). Fix it by moving the boundary.
2. **Anonymous literals declared as `D_` externs** — strings/floats with NO symbol in the original are
   literals in the original source; write them as literals.

Also read `/srv/projects/xsg-i-decomp/.work/bm/BRIEF3.md` (objective, tools, honesty rules — all still
apply) and `/srv/projects/xsg-i-decomp/.work/bm/BRIEF2.md` (lessons: emission order, local static
names, float round-trips, gate checks).

## New tools (run from your checkout root, after `source scripts/env.sh >/dev/null`)
- `python3 /srv/projects/xsg-i-decomp/.work/bm/move_boundary.py SECTION PREV NEXT NEW_VA`
  Moves the boundary between two ADJACENT TUs in one section. MAIN: TU stems (`look_at_player
  res_get_path`), updates config/split/main.yaml + config/objects/main.objects.json. Overlays: full
  names (`ov10/card_view_proc ov10/card_disp`), updates config/split/<ovl>.yaml +
  config/objects/<ovl>.layout.json. Then: `.venv/bin/python -B configure.py --quiet`, re-carve BOTH TUs
  (`python3 .work/bm/tu_data.py carve UNIT/STEM`), `.work/bm/report.sh A B`.
- `python3 /srv/projects/xsg-i-decomp/.work/bm/inline_strs.py UNIT/STEM` — for every string item of
  the TU that is anonymous in the original (MAIN: absent from the original symtab) and declared
  `extern const char D_x[];`, deletes the extern and writes the literal at each use (decodes strings
  splat mis-read as `.word sym + off`). GCC emits table-initializer strings in reverse index order and
  merges duplicates, which reproduces the original layout when the tables reference them that way.
  Review the diff; re-carve; report.sh.
- Worked example: commit `e384ab3` (`git show e384ab3 --stat`): look_at_player/res_get_path — ~800
  strings moved to the TU that uses them and written as literals; both TUs 100%.

## How to decide a boundary
- Who references the item? `grep -rnw LABEL src/` and the asm data of other TUs
  (`grep -rln LABEL build/*/asm`). Data used only by B belongs to B. A TU's own items usually sit at the
  START of its section (strings its functions print in order), others' at the edges.
- The boundary must fall on an item boundary and keep sections adjacent; never reorder TUs.
- Alignment: a TU section whose 16-aligned item lands at 8 mod 16 is a sign its start is wrong.
- After moving, BOTH TUs must keep (or reach) 100% and the gate must pass.

## Out of scope / report instead
- Pointers stored in the original as RAW NUMBERS (no relocation; e.g. `.word 0x004CB150` where the C
  writes `&x`): list them (TU, section, offset) — the lead fixes the report for this case.
- Data-only TUs with no `.c` (main/maptbl, main/debug): skip; list.
- Function-code changes beyond declarations/definitions: not allowed (code must stay byte-identical).

## Process
- Checkout and branch given in your prompt. Start every command with
  `cd <checkout> && source scripts/env.sh >/dev/null && ...`. Run `.work/bm/report.sh` once first.
- Commit after each improvement with the gate passing:
  `git add src include config && git add -f config/tu/data-carves.json && git commit -q -m "..." -m "Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>"`.
  Never commit a failing gate; don't push; don't edit `tools/`.
- If you move a boundary into a TU that is NOT in your list, that's fine (it's adjacent) — mention it
  in your report so the lead can merge carefully.
- Final report, short: TUs at 100%; boundaries moved (section, A|B, old->new); remaining (reason);
  raw-number pointers found; last commit; measures line.
