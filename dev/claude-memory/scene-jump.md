---
name: scene-jump
description: Jump the running game straight to any cf/ev scene through the agent (poke args_jump + jthreadResetFunc) instead of navigating to it
metadata:
  node_type: memory
  type: reference
  originSessionId: b5bae6d5-581d-409e-a5e2-7cd152b2abdd
  modified: 2026-12-02T12:04:33.414Z
---

To reach a scene for a repro, load any field save, then poke two host symbols over the agent socket:
- `args_jump` = struct.pack('<Ii', dest, -1)
- `jthreadResetFunc` = address of `scriptReset_jump` (from `op=sym`).

`JTHREAD_cntl` (jthread.c) calls the hook on the next script tick, which runs `Java_xeno_util_Runtime_jump_sub`.

- dest is the scene number: cf scenes as is (cf1800 = 1800); ev scenes OR 0x10000000 (ev2110 = 0x1000083E). See `RES_getScenePath`.
- Story flags may not match the save, which is fine for rendering and performance tests.
- Script: .work/tools/jump_ev2110.py (ev2110 -> ev2130 chain with shots).
- Saves: .work/agent/mc_dock (JavaNoob's card). Load with .work/tools/load_save.py N --go; the menu needs slow presses (hold 4, gap 45).
- Use it before spending time on navigation ([[rebuilt-ui-testing]], [[reporter-data-first]]).
- Keep scratch files under .work, not /tmp: /tmp/iss was wiped mid-session.

**Traps (2026-12-10):**
- agentd serves one controller connection at a time: a script holding `Ctl()` while it runs load_save.py as a subprocess deadlocks. Open Ctl after the subprocesses. Python output redirected to a file is buffered; use PYTHONUNBUFFERED=1.
- With `ui = rebuilt` the title already has Continue selected (rows: New Game / Continue / Settings), so load_save.py's DOWN opens the settings menu and the game input goes neutral. Skip that DOWN for rebuilt-UI configs.
- `.work/tools/restart_cfg.sh CFG` restarts the agent game with any config; `go_load.py N` presses UP N times from the load list and loads; `ladder_scan.py cfNNNN` jumps and lists ladder-attribute floor triangles; `church_walk.py` is the #3 side-door repro (save No.32).
