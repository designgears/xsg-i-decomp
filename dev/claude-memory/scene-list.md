---
name: scene-list
description: "Every cf/ev scene the disc has, decoded from XENOSAGA.00's path tree; list file and how it was made"
metadata:
  node_type: memory
  type: reference
  originSessionId: b5bae6d5-581d-409e-a5e2-7cd152b2abdd
  modified: 2026-12-03T05:49:59.299Z
---

The disc's file directory is XENOSAGA.00 (170 KB, in the ISO; `bsdtar -xf ISO XENOSAGA.00`).
It is a prefix-compressed path tree, walked by `xglCdGetFilePosSub` (src/main/xgl_cd.c). Emulating
that walk from byte 1 lists all 8573 files.

- Output: .work/iso/files.txt (all paths), .work/iso/scenes.txt (568 cf/ev scene scripts: ~190 ev, ~380 cf).
- Use it to pick jump targets for [[scene-jump]] instead of guessing scene numbers.
- Record format: b&0x80 = directory (len b&0x3f - 2, back-distance next byte); else a file name of
  len (b&0x3f) - 1, then 7 bytes (lbn 3, size 4), plus 3 more when b&0x40.
