---
name: bench-hill-climb
description: "Repeatable CPU benchmark for the port (.work/tools/bench.sh, Elsa chain) and the traps found while hill-climbing with it"
metadata:
  node_type: memory
  type: project
  originSessionId: b5bae6d5-581d-409e-a5e2-7cd152b2abdd
  modified: 2026-12-04T23:11:25.843Z
---

`.work/tools/bench.sh [INI=bench] [PERF=game|gpu]` runs save 18 -> ev2110..ev2130 uncapped under the
lockstep agent and prints instructions and cycles (perf stat) for the game and xsg-gpu. With PERF it
records a flat profile of that process's busiest thread instead (.work/agent/bench_{game,gpu}.data).

- **Metric:** instruction counts repeat within ~0.5 %; CPU ticks and cycles swing 5-40 % with machine
  load (this box often has load 12+ from other projects). Compare instructions, min of 2 runs.
- **Instructions miss time-bound work** (cache misses, dead copies): also read `perf report --sort sym`
  and `--sort srcline` (works, slow) before and after. `perf annotate` gave nothing here.
- perf: only `-t TID` attach works (no `-p`, no call graphs). `perf stat --per-thread -t ...` splits threads.
- **Verify exactness in-process:** keep the old code under a temporary `#ifdef`, run both for the whole
  chain, count mismatches, log, then delete. Screenshots can't be compared exactly (start frame varies by a few).
- A stray `find /` (bfs) of mine ran for 2 h holding 3,000+ dir fds: it made `perf report` hang
  (perf stats every process's fds) and inflated the load. Never search from `/`; check `pgrep -af bfs`.
- State after 2026-12-04: game 579 -> 550 G instr, xsg-gpu 864 -> 680 G. Left on xsg-gpu's main thread:
  the two GIF parsers (fx ~12 %, native ~10 %), paraLLEl-GS's own parse (~6 %), large memcpys (~10 %).
  The structural cost is the CPU decode of the GS frame + the ownership GS on a second Vulkan device
  (forces a GPU->CPU read-back every frame); fixing that is a redesign, see [[perf-testing]].
