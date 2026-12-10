---
name: perf-testing
description: "How to find frame drops / stalls in the PC port (xsg-gpu + game), and the perf/gdb tricks that work on this machine"
metadata:
  node_type: memory
  type: project
  originSessionId: d5b79b35-7520-4435-a01c-9119693c1548
  modified: 2026-11-23T02:50:43.914Z
---

Recipe (2026-11-08): test rooms windowed on ws9 (see [[rebuilt-ui-testing]]) with `[debug] gpu_prof = 1` and `fps = 60`.
- xsg-gpu logs `[prof] slow vsync N: ... native/gs/menu-ui/present` (>12 ms), `slow message type T` (>8 ms), `slow live pass on the GPU`, `[ui] [prof]` art decodes; the game logs `[pace] vblank N: K of 600 late, worst X ms`.
- "300 over 20 ms" in xsg-gpu's 600-vsync line is an artefact (30 fps game sends its two vsyncs back to back); look at `[pace]` instead.
- Keep kg.ini's `pad`/`fast_until` lines or the room never starts (it sits in the title loop).

perf: attaching (-p) and plain -g fail (perf_event_paranoid 2). What works: run xsg-gpu under perf via `[debug] gpu_bin = wrapper.sh` with `perf record -e cpu-clock -c 1000000 --user-callchains --call-graph dwarf,8192 -m 16`; stop it by killing the xsg-gpu child of perf (not the game) so the file is finalised. For waits (off-CPU), sample stacks with `gdb -batch -p PID -ex "thread 1" -ex "bt 14"`.

Image A/B for renderer changes: headless run with `native_shot = v1,v2` + `native_dir`, compare `native_*_live_4x.png` (the old path stays reachable by a debug switch, e.g. `[debug] fx_batch = 0`). The game is deterministic: same config twice = 0 differing pixels. **But with `fast_until`, the game state at a given vsync depends on the renderer's speed**: a pure speed-up showed ~6% differing pixels even in `gs_1x` (2026-11-22). For A/B of anything that changes xsg-gpu speed, drop `fast_until` (or confirm a diff also shows with it off). Also: `perf record -p/-t PID -- sleep 20` (attach for a fixed window) does work now and finalises the file cleanly; a `timeout -s INT` around perf left truncated data.

Scene reach (no jump): new game with `movies = 0`, pad `300:START,1100:START,1200:CROSS,1600:START*6@100` plays ev1010 (MC_VOK23 fire, ~1200-1700 replay sprites). `jump = ev1020` + `skip_events = jump` + `1500:CIRCLE*1000@20` reaches cf0230 at vsync ~9077 (direct jump to cf0230 never lands). Field cost there is the character soft-edge pass (~204 frame reads/frame; `renderer.native_edge_fx = 0` drops replay 4.4 -> 0.75 ms on a 5090).

Trap: native_fx's replay program uses a hand-written Vulkan::ResourceLayout (not reflection); a new shader binding must be added there or it reads a null descriptor (zeros).

**Max-settings run (2026-11-12):** configs `.work/flick/runs/ws/perf_{fx,bt,field}.ini` (native_scale 8, ssaa 16, perpixel, shadows 100, widescreen; `gpu_prof` toggled). Bottleneck is xsg-gpu's single main thread (GPU ~28 %), not the GPU. `gpu_prof = 1` itself costs ~10 % (clock_gettime per Scope); measure speed with it off. The pipeline cache lives in ~/.cache/xsg/pipeline_cache.bin (first run after a shader change stalls ~30 ms per new pipeline). Concurrent runs on ws9 resize each other's windows (swapchain rebuild = 130 ms spikes): don't trust spikes from overlapping runs. Audio: `[debug] sound_clock = auto` (real time, holds only for starving streams) — the old `game` default chopped whenever the game ran slow.
