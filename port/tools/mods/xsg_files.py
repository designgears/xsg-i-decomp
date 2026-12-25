#!/usr/bin/env python3
"""The game's own files, from the player's disc image: list them, copy them out.

The disc holds a few big archives; XENOSAGA.00, .10 and .20 are their indexes: every
file's path, where it starts and how big it is.  The game looks in them in that order.  This walks that index the way the game does (src/main/xgl_cd.c
xglCdGetFilePosSub) and unpacks ARX-compressed files the way xglArxExtract does
(src/main/xgl_timer0.c), so a modder sees exactly the paths and bytes a mod
replaces (port/docs/MODS.md).

  xsg_files.py list   ISO [PATTERN]          path, size, packed or not
  xsg_files.py get    ISO PATH OUT           one file, unpacked
  xsg_files.py getall ISO PATTERN OUTDIR     every match, unpacked, folders kept

PATTERN is a shell-style pattern on the path (fnmatch, case-insensitive), e.g.
'*\\BGM\\*' or '*.CSV'.  A CHD image is not read: point it at an .iso.
Nothing here is written into the repository; OUT goes where you say.
"""
import fnmatch
import os
import struct
import sys

SECTOR = 2048


class Iso:
    def __init__(self, path):
        self.f = open(path, "rb")
        self.size = os.path.getsize(path)
        self.layer1 = 0
        self.roots = [self._pvd(0)]
        vol = self._volume(0)
        if vol > 16 and vol * SECTOR < self.size:
            try:
                self.roots.append(self._pvd(vol - 16))
                self.layer1 = vol - 16
            except ValueError:
                pass

    def read(self, lsn, nbytes):
        self.f.seek(lsn * SECTOR)
        return self.f.read(nbytes)

    def _volume(self, base):
        s = self.read(base + 16, SECTOR)
        return struct.unpack_from("<I", s, 80)[0]

    def _pvd(self, base):
        s = self.read(base + 16, SECTOR)
        if s[0] != 1 or s[1:6] != b"CD001":
            raise ValueError("no ISO9660 volume at %d" % base)
        lsn, size = struct.unpack_from("<I", s, 156 + 2)[0], struct.unpack_from("<I", s, 156 + 10)[0]
        return base, lsn + base, size

    def find_root(self, name, layer):
        """lsn, size of a file in the root directory of a layer (None when absent)"""
        if layer >= len(self.roots):
            return None
        base, lsn, size = self.roots[layer]
        d = self.read(lsn, size)
        off = 0
        while off < size:
            n = d[off]
            if n == 0:
                off = (off // SECTOR + 1) * SECTOR
                continue
            nl = d[off + 32]
            fname = d[off + 33:off + 33 + nl].split(b";")[0].decode("latin-1")
            if fname.upper() == name.upper():
                return struct.unpack_from("<I", d, off + 2)[0] + base, struct.unpack_from("<I", d, off + 10)[0]
            off += n
        return None


def walk_index(data):
    """(path, lbn offset, stored bytes, unpacked bytes or None) per file, as xglCdGetFilePosSub reads them"""
    out = []
    stack = [""]
    i = 0
    p = 1
    while p < len(data) and data[p]:
        b = data[p]
        n = b & 0x3F
        if b & 0x80:                    # a folder: pop `dist` levels, then push this one
            dist = data[p + 1]
            name = data[p + 2:p + n].decode("latin-1")
            p += n
            i -= dist
            folder = stack[i] + name + "\\"
            i += 1
            del stack[i:]
            stack.append(folder)
        else:                           # a file in the current folder
            name = data[p + 1:p + n].decode("latin-1")
            p += n
            lbn = data[p] | data[p + 1] << 8 | data[p + 2] << 16
            stored = data[p + 3] | data[p + 4] << 8 | data[p + 5] << 16 | data[p + 6] << 24
            p += 7
            full = None
            if b & 0x40:
                full = data[p] | data[p + 1] << 8 | data[p + 2] << 16
                p += 3
            out.append((stack[i] + name, lbn, stored, full))
    return out


def arx_unpack(src):
    """xglArxExtract: ARX\\0, unpacked size, packed size, 0, a 30-word table, then the bit stream"""
    magic, size, packed, zero = struct.unpack_from("<4I", src, 0)
    if magic != 0x585241 or zero != 0:
        return src
    table = struct.unpack_from("<30I", src, 16)
    words = struct.unpack_from("<%dI" % ((len(src) - 0x88) // 4), src, 0x88)
    out = []
    want = size // 4
    pos = 0
    value = 0
    count = 0

    def bit():
        nonlocal value, count, pos
        if count == 0:
            value = words[pos]
            pos += 1
            count = 32
        count -= 1
        b = value >> 31
        value = (value << 1) & 0xFFFFFFFF
        return b

    def bits(n):
        r = 0
        for _ in range(n):
            r = r << 1 | bit()
        return r

    while len(out) < want:
        if bit() == 0:
            out.append(words[pos])
            pos += 1
        else:
            n, k = 1, 0
            while bit():
                k += 1 << n
                n += 1
            out.append(table[k + bits(n)])
    return struct.pack("<%dI" % len(out), *out)[:size]


class Disc:
    def __init__(self, path):
        self.iso = Iso(path)
        self.files = {}
        for idx in ("XENOSAGA.00", "XENOSAGA.10", "XENOSAGA.20"):   # as the game looks in them (xglCdArcInit)
            loc = self.iso.find_root(idx, 0) or self.iso.find_root(idx, 1)
            if not loc:
                continue
            head = self.iso.read(loc[0], SECTOR)
            data = self.iso.read(loc[0], max(1, head[0]) * SECTOR)
            for path, lbn, stored, full in walk_index(data):
                self.files.setdefault(path, (loc[0] + lbn, stored, full))

    def raw(self, path):
        lsn, stored, _ = self.files[path]
        return self.iso.read(lsn, stored)

    def get(self, path):
        return arx_unpack(self.raw(path))


def lookup(disc, path):
    want = path.replace("/", "\\").upper()
    for p in disc.files:
        if p.upper() == want:
            return p
    sys.exit("not on the disc: " + path)


def main(argv):
    if len(argv) < 3:
        sys.exit(__doc__)
    cmd, disc = argv[1], Disc(argv[2])
    if cmd == "list":
        pat = argv[3].upper() if len(argv) > 3 else "*"
        for p, (_, stored, full) in sorted(disc.files.items()):
            if fnmatch.fnmatchcase(p.upper(), pat):
                print("%-48s %10d%s" % (p, full or stored, "  packed" if full else ""))
    elif cmd == "get" and len(argv) == 5:
        with open(argv[4], "wb") as f:
            f.write(disc.get(lookup(disc, argv[3])))
    elif cmd == "getall" and len(argv) == 5:
        pat = argv[3].upper()
        for p in sorted(disc.files):
            if fnmatch.fnmatchcase(p.upper(), pat):
                out = os.path.join(argv[4], *p.split("\\"))
                os.makedirs(os.path.dirname(out), exist_ok=True)
                with open(out, "wb") as f:
                    f.write(disc.get(p))
                print(p)
    else:
        sys.exit(__doc__)


if __name__ == "__main__":
    main(sys.argv)
