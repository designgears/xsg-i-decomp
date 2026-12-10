---
name: host-debug-logging
description: "Temporary debug prints in src/ game code on the host build — use xsg_logf, not printf/dprintf; and PS2-harmless overruns corrupt host neighbours"
metadata:
  node_type: memory
  type: feedback
  originSessionId: b5bae6d5-581d-409e-a5e2-7cd152b2abdd
  modified: 2026-12-02T08:21:10.693Z
---

For temporary logging inside decomp C (src/main/*.c) in the PC port, call `extern void xsg_logf(const char *, ...);` (port/runtime/host_main.c, flushes every line into the game log).

**Why:** `printf` goes to a buffered stdout that a crash discards (an earlier "no overflow logged" result was false), and the game defines its own `dprintf` symbol, so `dprintf(2, …)` calls game code and crashes at boot.

**How to apply:** wrap in `#ifdef PORT_HOST`, mark it TEMP, and `git checkout` the files before committing.

Related: the host lays out each unit's .bss/.sbss differently from the PS2, so an overrun the original game survives can corrupt host state. Example: archeader (64 words) overrun by CF1800.A's 102-entry header hit arcno/arcfileaddr (commit 88af6e24, Dock train crash). When a crash moves around between runs after one action, compare `nm -S -n port/build/xsg` neighbours with config/symbols/main.txt. Repro driver for saves: .work/tools/dock_menu.py (agent, [[rebuilt-ui-testing]]).
