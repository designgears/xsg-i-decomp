---
name: local-build-setup
description: How the xsg-i-decomp toolchain/build was bootstrapped on this machine (2026-11-02) and quirks
metadata:
  node_type: memory
  type: project
  originSessionId: d5b79b35-7520-4435-a01c-9119693c1548
  modified: 2026-11-08T12:04:23.338Z
---

Toolchain bootstrapped 2026-11-02 under `.work/toolchains` (sources in `.work/src`), game extracted to `game/extracted-iso` (ISO at `game/iso/`, 8 GB). `source scripts/env.sh` then configure/ninja work; all images byte-identical.
- ee-as 2.9 (both variants) must be built out-of-tree with `CC="gcc -m32" --host=i686-linux-gnu --build=i686-linux-gnu`, CFLAGS `-O2 -std=gnu89 -fcommon -w`.
- cc1 patches: `old`/`new` may be `0x..` strings; apply sorted by offset, writing `new` even when an earlier overlapping patch changed `old` — result hash matches.
- Baseline `ninja gate` fails only main mapcheck (6 `X.N` local-static symbol names), bytes identical.
- Upstream remote `upstream` = OpokXeno/xsg-i-decomp (master); ports go function by function via try_fn/integrate.
- IOP toolchain (2026-11-03): rebuilt from eetc/iop (gcc-2.8.1 `make xgcc cc1 cpp specs`, binutils-2.9.1 gas only, both `-m32` i686 out-of-tree) + ps2dev binutils `--target=mipsel-none-elf` ld. gas needs tc-mips.c memcpy->memmove (line ~11006) or `la` HI16 gets addiu opcode. Pins re-committed (47be37a); `.work/src/repin.py` re-chains config hashes.
- `config/gnu-nested-functions.json` is gitignored; copy from upstream/master or main mapcheck fails.
- ByteMatch reached 100% code/functions/data/complete on 2026-11-08 (branch bytematch-100 @206b560, pushed). Data-ownership workflow + tools: tools/dataown/ (README). Report measures BSS honestly (labels sized both sides); "complete" = every section+function measured at 100%.
- ByteMatch upload body limit ~1 MiB (nginx 413): send `gzip -9c build/report.json` with header `Content-Encoding: gzip` (accepted, 2026-11-07). Work branch `bytematch-100` (worktree /srv/projects/xsg-i-decomp-bm, pipeline `.work/bm/report.sh`, helpers in main `.work/bm/`).
- ByteMatch: no CI; upload build/report.json via POST /api/v1/projects/designgears/xsg-i-decomp/reports?version=SLUS_204.69&commit=SHA with Bearer token (user enters via secret prompt). Pipeline: tools/tu/verify_report.py --begin, `.venv/bin/python -B configure.py --quiet` (there is no ./configure; it fails silently), ninja gate, verify_report --finish, OBJDIFF_CLI=.work/toolchains/objdiff-cli tools/objdiff_report.py -o build/report.json, coverage_report --write. Report scripts exist only on decomp-work (not pc-port): upload from a detached worktree of decomp-work, and verify_report refuses symlinks, so the worktree needs a real `.work/` dir with real copies of `toolchains`+`ref` (other entries can be symlinks), plus a real `game/extracted-iso/IOP/` with SSD.IRX and RSSD.IRX copied in (2026-11-07).
- Matching tools: decomp-permuter cloned to .work/decomp-permuter (pip pycparser toml Levenshtein); set TRY_FN_BUDGET=0 for long try_fn searches. Never bulk-delete build/**/*.bin: assets/elf_*.bin are splat outputs (configure.py regenerates).
- PC port (pc-port branch): Stage 3 = port/build/xsg (cmake -S port -B port/build). Builds WITHOUT game files since 2026-11-18 (port/data skeleton, bytes filled from the ISO at boot, port/docs/DATA.md); after a decomp change run port/scripts/gen_data.sh (needs build/<unit>/ from configure.py) and commit port/data. Debug with XSG_TIMEOUT=N + addr2line; never link -rdynamic (ld.so SIGFPE). ptrace attach is blocked (yama); run under gdb instead. Don't `pkill -f port/build/xsg` (kills own shell). See port/docs/STAGE3_BOOT.md.
