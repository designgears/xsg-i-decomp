# dev/: working scripts, test configs and notes

The day-to-day tooling that lived in the untracked `.work/` directory, kept here so it
survives a reinstall. None of it is needed to build the decomp or the PC port. The scripts
use absolute paths under `/srv/projects/xsg-i-decomp/.work/`. To use them again, copy each
folder back to the place it came from:

| here | was | what |
|---|---|---|
| `tools/` | `.work/tools/` | agent-driven repro and benchmark scripts: `restart_cfg.sh CFG` (relaunch the agent game), `load_save.py N` / `go_load.py N` (load a memory-card save), `jump_ev2110.py` (scene jump), `ladder_scan.py`, `church_walk.py` (#3 door repro), `bench.sh`, `perf_run.sh`, ... |
| `flick/bin/`, `flick/runs/` | `.work/flick/bin/`, `.work/flick/runs/ws/` | `wsshot.sh` / `ptrshot.sh` (capture the game window on workspace 9) and the rebuilt-UI test configs (`room = ...`) |
| `agent/` | `.work/agent/` | agent game configs (`[debug] agent`), issue analysis notes (`c3_v047.md` ...) |
| `bm/` | `.work/bm/` | ByteMatch report pipeline scripts and briefs |
| `notes/` | `.work/*.md`, `.work/iso/*.txt` | plans (widescreen, minigames, set-0 lighting, UI inventory) and the disc's scene / file lists (`scenes.txt`: every cf/ev scene) |
| `toolchain/` | `.work/src/` | how the EE / IOP toolchains were built here: `build_binutils.sh`, `b29.sh`, `build_iop.sh`, `la29.diff`, `repin.py`, and the two ee-gcc source tarballs. The README's "The toolchain" section is the reference. |
| `claude-memory/` | `~/.claude/projects/-srv-projects-xsg-i-decomp/memory/` | Claude Code's notes for this project (testing tricks and traps). Copy back to restore them. |

Not kept here (too large, or game data): the built toolchains (`.work/toolchains`), the disc
image and extracted files, memory-card saves (`.work/agent/mc_*`), captures and logs.
