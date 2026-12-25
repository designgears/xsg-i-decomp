#!/usr/bin/env python3
"""The game's tables as .csv files for a mod's tables/ folder, and what a mod's tables do to the disc's files.

  xsg_tables.py export ISO OUTDIR           items, weapons, ammo, accessories, enemies and shops .csv
  xsg_tables.py apply  ISO OUTDIR CSV...    the disc's files with these .csv put in, as the game builds them

A mod's .csv needs only the columns and rows it changes (the first line names the columns, one of them "id");
an empty cell keeps the value.  Which columns there are, and where they sit in the disc's files, is read from
port/runtime/mods_tables.c, so this tool and the game agree.  The names come from the program (xsg_text.py)
and are only there to read: a mod renames things in text/names.po.  "apply" is there to compare the game's
result with the disc's (an unchanged export must give the disc's bytes back).
"""
import csv
import os
import re
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import xsg_files  # noqa: E402
import xsg_text  # noqa: E402

SRC = open(os.path.join(HERE, "..", "..", "runtime", "mods_tables.c"), encoding="utf-8").read()
FILES = {m.group(1): m.group(2).replace("\\\\", "\\") for m in re.finditer(r'#define (\w+) "([^"]+)"', SRC)}
PARTS = [dict(csv=m.group(1), file=FILES[m.group(2)], header=int(m.group(3), 0), size=int(m.group(4), 0),
              first=int(m.group(5)), prefix=m.group(6))
         for m in re.finditer(r'\{"(\w+\.csv)", (\w+), (-?\w+), (\w+), (\d+), "(\w*)"\}', SRC)]
COLS = [dict(csv=m.group(1), part=int(m.group(2)), name=m.group(3), off=int(m.group(4), 0), type=m.group(5),
             n=int(m.group(6)))
        for m in re.finditer(r'\{"(\w+\.csv)", (\d), "(\w+)", (0x[0-9A-Fa-f]+), \'(\w)\', (\d+)\}', SRC)]
BATDAT_WORDS = int(re.search(r"#define BATDAT_WORDS (\d+)", SRC).group(1))
FMT = {"B": "<B", "b": "<b", "H": "<H", "h": "<h", "i": "<i"}

# the names that go with a table's ids (xsg_text.py TABLES), and with an enemy's drops (pm_umn.c D_004C32F8)
NAMES = {"items.csv": "itmNameTbl", "weapons.csv": "wepNameTbl", "ammo.csv": "bltNameTbl",
         "accessories.csv": "accNameTbl"}
SHOP_KIND = {"items": "itmNameTbl", "character_weapons": "wepNameTbl", "character_accessories": "accNameTbl",
             "character_ammo": "bltNameTbl", "agws_weapons": "wepNameTbl", "agws_accessories": "accNameTbl",
             "agws_ammo": "bltNameTbl", "frames": "frmNameTbl", "engines": "engNameTbl"}


def parts_of(name):
    return [p for p in PARTS if p["csv"] == name]


def records(p, data):
    """start, count of a part's records in its file (mods_tables.c records)"""
    start, end = 0, len(data)
    if p["header"] >= 0:
        start, = struct.unpack_from("<I", data, p["header"])
        for w in range(2, BATDAT_WORDS):
            o, = struct.unpack_from("<I", data, w * 4)
            if start < o < end:
                end = o
    return start, max(0, (end - start) // p["size"])


def columns(name):
    """the named columns of a .csv, then a byte column for each byte no named one covers"""
    out = [c for c in COLS if c["csv"] == name]
    for k, p in enumerate(parts_of(name)):
        used = set()
        for c in out:
            if c["part"] == k:
                used.update(range(c["off"], c["off"] + c["n"] * (2 if c["type"] == "L" else struct.calcsize(FMT[c["type"]]))))
        out += [dict(csv=name, part=k, name="%sx%02X" % (p["prefix"], o), off=o, type="B", n=1)
                for o in range(p["size"]) if o not in used]
    return out


class Names:
    def __init__(self, disc):
        self.prog = xsg_text.Program(disc)
        self.cache = {}

    def get(self, table, i):
        """the name of id i (from 1) in a name table of the program"""
        if table not in self.cache:
            addr, size = self.prog.table("ov01", table, None)
            raw = self.prog.at("ov01", addr)
            stride = 4 if table == "enemyNameTbl" else 12
            names = []
            for k in range(size // stride):
                ptr, = struct.unpack_from("<I", raw, k * stride)
                s = self.prog.at("ov01", ptr) if ptr else None
                names.append(xsg_text.decode(s[:s.index(b"\0")]) if s else "")
            self.cache[table] = names
        names = self.cache[table]
        return names[i - 1] if 0 < i <= len(names) else ""


def cell(c, rec, names):
    if c["type"] == "L":
        ids = [v for v in struct.unpack_from("<%dH" % c["n"], rec, c["off"])]
        ids = ids[:ids.index(0)] if 0 in ids else ids
        table = SHOP_KIND.get(c["name"])
        return "; ".join("%d (%s)" % (i, names.get(table, i)) if table else str(i) for i in ids)
    return str(struct.unpack_from(FMT[c["type"]], rec, c["off"])[0])


def export(disc, outdir):
    os.makedirs(outdir, exist_ok=True)
    names = Names(disc)
    files = {}
    for name in dict.fromkeys(p["csv"] for p in PARTS):
        ps = parts_of(name)
        data = files.setdefault(ps[0]["file"], disc.get(ps[0]["file"]))
        spans = [records(p, data) for p in ps]
        first = max(p["first"] for p in ps)
        last = min(p["first"] + n for p, (_, n) in zip(ps, spans))
        cols = columns(name)
        with open(os.path.join(outdir, name), "w", encoding="utf-8", newline="") as f:
            w = csv.writer(f, lineterminator="\n")
            w.writerow(["id", "name"] + [c["name"] for c in cols])
            for i in range(first, last):
                recs = [data[s + (i - p["first"]) * p["size"]:s + (i - p["first"] + 1) * p["size"]]
                        for p, (s, _) in zip(ps, spans)]
                label = names.get(NAMES[name], i) if name in NAMES else names.get("enemyNameTbl", i - 32) \
                    if name == "enemies.csv" else "shop %d" % i
                w.writerow([i, label] + [cell(c, recs[c["part"]], names) for c in cols])
        print("%s: %d rows, %d columns" % (name, last - first, len(cols)))


def put(c, data, at, text):
    if c["type"] == "L":
        ids = [int(x, 0) for x in re.findall(r"\d+", re.sub(r"\([^)]*\)?", "", text))]
        if len(ids) > c["n"]:
            raise ValueError("too many ids: " + text)
        struct.pack_into("<%dH" % c["n"], data, at + c["off"], *(ids + [0] * (c["n"] - len(ids))))
    else:
        struct.pack_into(FMT[c["type"]], data, at + c["off"], int(text, 0))


def apply(disc, outdir, paths):
    os.makedirs(outdir, exist_ok=True)
    out = {}
    for path in paths:
        name = os.path.basename(path).lower()
        ps = parts_of(name)
        if not ps:
            sys.exit("%s: not a table the game reads" % path)
        data = out.setdefault(ps[0]["file"], bytearray(disc.get(ps[0]["file"])))
        by = {c["name"].lower(): c for c in columns(name)}
        with open(path, encoding="utf-8", newline="") as f:
            rows = [r for r in csv.reader(f) if r and not r[0].lstrip().startswith("#")]
        head = [h.strip().lower() for h in rows[0]]
        for r in rows[1:]:
            i = int(r[head.index("id")], 0)
            for h, v in zip(head, r):
                if h in ("id", "name") or not v.strip():
                    continue
                c = by[h]
                p = ps[c["part"]]
                s, n = records(p, data)
                if not p["first"] <= i < p["first"] + n:
                    sys.exit("%s: no id %d in the game's table" % (path, i))
                put(c, data, s + (i - p["first"]) * p["size"], v.strip())
    for file, data in out.items():
        dst = os.path.join(outdir, file.replace("\\", "_"))
        open(dst, "wb").write(data)
        same = bytes(data) == disc.get(file)
        print("%s: %s" % (dst, "the disc's bytes" if same else "changed"))


def main(argv):
    if len(argv) < 4 or argv[1] not in ("export", "apply"):
        sys.exit(__doc__)
    disc = xsg_files.Disc(argv[2])
    xsg_text.load_spcode(disc)
    if argv[1] == "export":
        export(disc, argv[3])
    else:
        apply(disc, argv[3], argv[4:])


if __name__ == "__main__":
    main(sys.argv)
