---
name: alias-symbols-o2
description: Splat D_XXXXXXXX symbols that are really fields of a neighbouring struct break at -O2 on the host (stale reads)
metadata:
  node_type: memory
  type: project
  originSessionId: b5bae6d5-581d-409e-a5e2-7cd152b2abdd
  modified: 2026-11-20T15:07:29.738Z
---

A splat `D_00A57B5C`-style symbol can be a field of a struct symbol just before it (e.g. `scenarioPtr + 4`). The host .bss lays them out contiguously, so the addresses match, but GCC -O2 assumes two different symbols never alias and reads stale values. Found 2026-11-20: enemies never died in battle because `scenarioBatEnd` reset the index via `D_00A57B5C` and then read `scenarioPtr.index`.

**Why:** a whole class of host-only logic bugs that look like game bugs and only show up when the code path runs.
**How to apply:** when a host bug involves a `D_` global, check `config/symbols/*.txt` for a named symbol a few bytes below it. Fix by `#define`-ing the D_ name to the struct field under `PORT_HOST` (see src/ov01/battle_init.c). Related: [[perf-testing]].
