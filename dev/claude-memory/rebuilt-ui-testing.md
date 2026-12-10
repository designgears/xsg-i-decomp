---
name: rebuilt-ui-testing
description: "How to visually test the rebuilt (ImGui) game UI: test rooms + windowed capture on workspace 9, and its traps"
metadata:
  node_type: memory
  type: project
  originSessionId: d5b79b35-7520-4435-a01c-9119693c1548
  modified: 2026-11-08T10:18:28.412Z
---

The rebuilt UI ([display] ui = rebuilt) is drawn by xsg-gpu's ImGui layer, so headless GS shots (debug.shot / play.py) never show it. Test it windowed on workspace 9 with `.work/flick/bin/wsshot.sh CONFIG.ini SECONDS OUT.png SCENE` (launches via hyprctl, waits for "[room] vblank N scene SCENE", captures with grim -T, kills only that instance).

Configs live in `.work/flick/runs/ws/*.ini` (copy kg.ini, set `room = <name>`; rooms in port/runtime/rooms.c: battle_*, menu_*, shop*, save*).

**Traps (each cost real time, 2026-11-08):**
- `fps_limit = uncapped` lets the game run ~100 vblanks ahead of the renderer, so a capture shows the past; keep test configs at `fps_limit = 60`.
- The camp-menu 3D model (Characters page) loads ~10 s after the page opens; a missing model at 15 s is timing, not a bug.
- Game process (32-bit) and xsg-gpu (64-bit) share gpu_ipc.h structs: no uint64_t members (i386 aligns them to 4); static_asserts guard the layout.

**Mouse tests (2026-11-09):** no ydotool here and warping the user's pointer is intrusive; drive it with `menu_test_set = V:MOVE=x/y;V:CLICK=x/y/btn` (game 512x448 coords), `XSG_MOUSE_LOG=1` in the hyprctl exec env (native mouse: port/docs/MOUSE.md), and grim the window after each logged "test: mouse" line (`.work/flick/bin/ptrshot.sh CFG PREFIX "n1 n2"` grims the window of that config only, so parallel runs are safe). The menu's SHOT key does NOT capture the ImGui UI. Room menus open ~600 vblanks after the room's scene line (MENU = "+600:TRIANGLE"). Never `pkill -f` a pattern that appears in your own command line.

Related: [[local-build-setup]]

**Window placement (2026-11-12):** the user's hyprland.lua used to have `o.window("xsg-gpu", { workspace = "special:xsg silent" })`; it hid the user's own launches (the AppImage's setup screen "never popped up") and was removed at their request's implication. Test runs place themselves with `[workspace 9 silent]` in the exec dispatch; never add a class-wide window rule for xsg-gpu again.
