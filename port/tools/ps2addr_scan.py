#!/usr/bin/env python3
"""PS2 addresses the host keeps as plain numbers: the game's data words that hold an address but were not relocated.

The executable's data is a skeleton (port/data, gen_host_data.py --skeleton) whose runs of the game's own bytes are
copied from the disc at start-up (datafill.c). Words splat named are relocations and get the host's address; a word
splat left as a number is copied as is. When that number is really an address (SaveWork in mini_g.c held 0x4A6940,
SaveData + 0x15190), the host follows it to the PS2 address, which is nothing of the game's on the PC.

This lists every 4-byte aligned word inside a filled run whose value falls in the game's memory (main's or an
overlay's text, data or bss), with the label it sits in, what lies at the address, and how the C code declares the
label (a pointer, a struct, a number): those whose address holds nothing of main's file first (the host reads zeros
or an overlay's bytes there), then the rest, most likely pointers first. Words the port already sets right are
"fixed": port/runtime/ps2_image.c's table, and SaveWork (src/ov11/mini_g.c).

  port/tools/ps2addr_scan.py [--iso game/iso/xenosaga1.iso] [--all] [--unit ov11]
Each row: kind, what the host reads there (copy / stale / other, see reads()), unit, vram, label, value, target.
Kinds: pointer (declared one), table (beside relocated words), ? (no declaration found), fixed, then with --all struct,
number, pair (two small u16), gs (a GS register's value in an A+D packet), text.
Reads port/data and the disc image; writes nothing. Run it again after gen_host_data.py or a src/ change."""
import argparse
import bisect
import os
import re
import struct
import subprocess
import sys

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
FILES = {"main": "SLUS_204.69", "ov01": "OV01.OVL", "ov02": "OV02.OVL", "ov10": "OV10.OVL", "ov11": "OV11.OVL",
         "ov12": "OV12.OVL"}
LABEL_RE = re.compile(r"^([A-Za-z_.$][\w.$]*):\s*$")
VRAM_RE = re.compile(r"(?:^|_)([0-9A-F]{8})(?:$|_)")
sys.path.insert(0, os.path.join(ROOT, "port", "scripts"))
from audit_data_relocs import GS_REGS  # noqa: E402  (the GS registers that carry packed numbers)
from gen_host_data import NO_RELOC_LABELS  # noqa: E402  (labels known to hold numbers only)


def iso_files(path):
    """name -> bytes for the files in the image's root directory (ISO 9660, 2048-byte sectors)"""
    with open(path, "rb") as f:
        def read(lba, n):
            f.seek(lba * 2048)
            return f.read(n)
        pvd = read(16, 2048)
        root = pvd[156:190]
        lba, size = struct.unpack_from("<I", root, 2)[0], struct.unpack_from("<I", root, 10)[0]
        d, out, i = read(lba, size), {}, 0
        while i < len(d):
            n = d[i]
            if n == 0:
                i = (i // 2048 + 1) * 2048
                continue
            flba, fsize = struct.unpack_from("<I", d, i + 2)[0], struct.unpack_from("<I", d, i + 10)[0]
            name = d[i + 33:i + 33 + d[i + 32]].decode("latin-1").split(";")[0]
            if name in FILES.values():
                out[name] = read(flba, fsize)
            i += n
    return out


def parse_skeleton(path):
    """[(label, label_pos, end)], runs {n: (start, end)} by byte position from the file's start, and the fill table"""
    labels, starts, ends, table, relocs, pos, sec = [], {}, {}, [], set(), 0, ""
    for raw in open(path):
        line = raw.split("#")[0].strip()
        if not line:
            continue
        m = LABEL_RE.match(line)
        if m:
            name = m.group(1)
            if sec == "xsgft":
                continue
            if name.startswith(".Lxs"):
                starts[int(name[4:])] = pos
            elif name.startswith(".Lxe"):
                ends[int(name[4:])] = pos
            elif not name.startswith(".L"):
                labels.append([name, pos, None])
            continue
        op, _, arg = line.partition(" ")
        arg = arg.strip()
        if op == ".section":
            sec = "xsgft" if arg.startswith("xsgft") else arg
        elif sec == "xsgft":
            if op == ".long":
                p = [a.strip() for a in arg.split(",")]
                if p[0].startswith(".Lxs"):
                    table.append((int(p[0][4:]), int(p[1], 0), int(p[2], 0)))
        elif op == ".balign":
            a = int(arg, 0)
            pos = (pos + a - 1) // a * a
        elif op in (".skip", ".space"):
            pos += int(arg.split(",")[0], 0)
        elif op == ".long":
            for i, w in enumerate(arg.split(",")):
                if not re.match(r"^\s*-?(0x[0-9A-Fa-f]+|\d+)\s*$", w):
                    relocs.add(pos + 4 * i)
            pos += 4 * len(arg.split(","))
        elif op == ".size":
            name = arg.split(",")[0].strip()
            for lab in reversed(labels):
                if lab[0] == name:
                    lab[2] = pos
                    break
    runs = {n: (starts[n], ends[n]) for n in starts if n in ends}
    return labels, runs, table, relocs


def fixed_words():
    """(label, byte offset) of the words the port sets right: ps2_image.c's table, SaveWork in C (MiniG_Init)"""
    out = {("SaveWork", 0)}
    src = open(os.path.join(ROOT, "port", "runtime", "ps2_image.c")).read()
    for m in re.finditer(r"\{(\w+)(?:\s*\+\s*(\d+))?,\s*0x[0-9A-Fa-f]{8},", src):
        out.add((m.group(1), int(m.group(2) or 0)))
    return out


def c_kind(name, cache={}):
    """how src/ and include/ declare the label: 'pointer', 'struct', 'number' or '?' (and the line)"""
    if name in cache:
        return cache[name]
    try:
        out = subprocess.run(["grep", "-rhwE", "--include=*.c", "--include=*.h", f"{re.escape(name)}(\\[.*\\])?\\s*(=|;|\\[)",
                              os.path.join(ROOT, "src"), os.path.join(ROOT, "include")],
                             capture_output=True, text=True).stdout.splitlines()
    except OSError:
        out = []
    decl = [l.strip() for l in out if re.search(rf"\b{re.escape(name)}\b", l) and not l.strip().startswith(("//", "/*", "*"))]
    decl = [l for l in decl if re.match(r"^(extern\s+|static\s+|const\s+|volatile\s+|unsigned\s+|signed\s+|struct\s+|[A-Za-z_]\w*\s*\**\s*)", l)]
    kind, line = "?", decl[0] if decl else ""
    for l in decl:
        head = l.split(name)[0]
        if "*" in head or "(*" in l:
            kind, line = "pointer", l
            break
        if re.search(r"\b(struct|union)\b|\b[A-Z]\w*\b", head) and kind == "?":
            kind, line = "struct", l
        elif kind == "?":
            kind, line = "number", l
    cache[name] = (kind, line[:110])
    return cache[name]


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--iso", default=os.path.join(ROOT, "game", "iso", "xenosaga1.iso"))
    ap.add_argument("--data", default=os.path.join(ROOT, "port", "data"))
    ap.add_argument("--unit", help="only this unit (main, ov01, ...)")
    ap.add_argument("--all", action="store_true", help="also words the C code declares as numbers")
    a = ap.parse_args()
    if not os.path.exists(a.iso):
        sys.exit(f"no disc image at {a.iso} (--iso)")
    disc = iso_files(a.iso)

    # each unit's skeletons; a label named by its PS2 address ties a file offset to vram
    units = {}
    for unit in FILES:
        d = os.path.join(a.data, unit)
        for fn in sorted(os.listdir(d)) if os.path.isdir(d) else []:
            if fn.endswith(".s"):
                units.setdefault(unit, []).append((fn, *parse_skeleton(os.path.join(d, fn))))
    delta, syms = {}, []      # unit -> vram - disc offset; (vram, name, unit) of every label placed
    for unit, files in units.items():
        votes = {}
        for fn, labels, runs, table, relocs in files:
            for n, off, ln in table:
                if n not in runs:
                    continue
                s, e = runs[n]
                for name, p, _ in labels:
                    m = VRAM_RE.search(name)
                    if m and s <= p < e:
                        dv = int(m.group(1), 16) - (off + p - s)
                        votes[dv] = votes.get(dv, 0) + 1
        if votes:
            delta[unit] = max(votes, key=votes.get)
    for unit, files in units.items():
        for fn, labels, runs, table, relocs in files:
            # a file's base vram: from a label named by its address, else from a run and the unit's delta
            base = None
            for name, p, _ in labels:
                m = VRAM_RE.search(name)
                if m:
                    base = int(m.group(1), 16) - p
                    break
            if base is None:
                m = VRAM_RE.search(fn)
                if m:
                    base = int(m.group(1), 16)
                elif table and unit in delta and table[0][0] in runs:
                    n, off, _ = table[0]
                    base = off + delta[unit] - runs[n][0]
            if base is None:
                continue
            for name, p, e in labels:
                syms.append((base + p, name, unit, (e - p) if e is not None else 0))
    syms.sort()
    lo = min(s[0] for s in syms)
    hi = max(s[0] + s[3] for s in syms)
    # every unit's memory from its ELF's loadable segments (the overlays are ELF files too)
    ranges, image = [], []   # image: main's bytes from the file, which xsg_load_main_image puts at their PS2 addresses
    for unit, name in FILES.items():
        elf = disc.get(name)
        if not elf or elf[:4] != b"\x7fELF":
            continue
        phoff, phnum = struct.unpack_from("<I", elf, 28)[0], struct.unpack_from("<H", elf, 44)[0]
        for i in range(phnum):
            t, off, va, pa, fs, ms = struct.unpack_from("<6I", elf, phoff + 32 * i)
            if t == 1 and ms:
                ranges.append((va, va + ms, unit))
                if unit == "main":
                    image.append((va, va + fs))
    lo = min(r[0] for r in ranges)
    hi = max(r[1] for r in ranges)
    addrs = [s[0] for s in syms]

    def at(v):
        i = bisect.bisect_right(addrs, v) - 1
        if i < 0:
            return "?"
        s = syms[i]
        return s[1] if v == s[0] else f"{s[1]}+{v - s[0]:#x}"

    def reads(v):
        """what the host finds at the PS2 address: 'copy' (main's file bytes, right while nobody writes them), 'stale'
        (main's bss: zeros, the game's live copy is elsewhere), 'other' (an overlay's place: ov02's bytes or nothing)"""
        if any(a0 <= v < a1 for a0, a1 in image):
            return "copy"
        return "stale" if where(v) == "main" else "other"

    def where(v):
        for r0, r1, u in ranges:
            if r0 <= v < r1:
                return u
        return "-"

    def shape(data, o, vram, v):
        """what the word looks like when it is not an address: 'gs', 'text', 'pair', else ''"""
        q = o - (vram & 15)   # the quadword it sits in (PS2 alignment)
        if (vram & 15) < 8 and q >= 0 and q + 16 <= len(data):
            reg, hi_ = struct.unpack_from("<II", data, q + 8)
            if reg in GS_REGS and hi_ == 0:
                return "gs"   # A+D data: a GS register's value (CLAMP_1 0x7FFFF0 read as an address)
        b = v.to_bytes(4, "little")
        if sum(32 <= c < 127 for c in b) >= 3:
            return "text"
        if (v & 0xFFFF) < 0x400 and (v >> 16) < 0x400:
            return "pair"   # two small u16 (positions, sizes)
        return ""

    rows, fixed = [], fixed_words()
    for unit, files in units.items():
        if a.unit and unit != a.unit:
            continue
        data = disc.get(FILES[unit])
        if data is None or unit not in delta:
            continue
        for fn, labels, runs, table, relocs in files:
            for n, off, ln in table:
                if n not in runs:
                    continue
                s, e = runs[n]
                first = (-(off + delta[unit])) % 4
                for k in range(first, ln - 3, 4):
                    v = struct.unpack_from("<I", data, off + k)[0]
                    if not (lo <= v < hi) or where(v) == "-":
                        continue
                    p = s + k
                    lab = next(((nm, lp, le) for nm, lp, le in reversed(labels) if lp <= p), (fn, 0, None))
                    vram = off + k + delta[unit]
                    kind, decl = c_kind(lab[0])
                    looks = shape(data, off + k, vram, v)
                    end = lab[2] if lab[2] is not None else lab[1] + 4
                    if any(lab[1] <= r < end for r in relocs):
                        kind = "table"   # its label holds relocated words too: a pointer splat did not name
                    if looks and kind not in ("pointer", "table"):
                        kind = looks
                    if lab[0] in NO_RELOC_LABELS and kind != "table":
                        kind = looks or "number"
                    if (lab[0], p - lab[1]) in fixed:
                        kind = "fixed"
                    rows.append((kind, unit, vram, f"{lab[0]}+{p - lab[1]:#x}", v, where(v), at(v), decl, reads(v)))
    order = {"pointer": 0, "table": 1, "?": 2, "fixed": 3, "struct": 4, "number": 5, "pair": 6, "gs": 7, "text": 8}
    rows.sort(key=lambda r: (r[8] == "copy", order[r[0]], r[1], r[2]))
    shown = 0
    for kind, unit, vram, lab, v, wu, target, decl, got in rows:
        if order[kind] > 3 and not a.all:
            continue
        print(f"{kind:7} {got:5} {unit:4} {vram:08X} {lab:34} {v:08X} -> {wu}:{target:34} {decl}")
        shown += 1
    counts = {k: sum(1 for r in rows if r[0] == k) for k in order}
    print(f"# {len(rows)} words in the game's memory range, shown {shown}: " +
          ", ".join(f"{k} {n}" for k, n in counts.items()), file=sys.stderr)


if __name__ == "__main__":
    main()
