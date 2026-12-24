"""Read files off the player's own disc image: the ISO9660 root and the game's archive (XENOSAGA.00 is a
prefix-compressed path tree, walked as xgl_cd.c xglCdGetFilePosSub does).  For looking at the game's data
while working on the port; nothing it reads belongs in the repository.

    python disc.py ISO list [SUBSTRING]
    python disc.py ISO get PATH... -o DIR
"""
import argparse
import os
import struct


class Disc:
    def __init__(self, iso):
        self.f = open(iso, "rb")
        pvd = self._sec(16, 1)
        lba, size = struct.unpack_from("<I", pvd, 158)[0], struct.unpack_from("<I", pvd, 166)[0]
        self.root = {}
        d, at = self._sec(lba, (size + 2047) // 2048), 0
        while at < size:
            n = d[at]
            if not n:
                at = (at // 2048 + 1) * 2048
                continue
            name = d[at + 33:at + 33 + d[at + 32]].decode("latin-1").split(";")[0]
            self.root[name] = struct.unpack_from("<I", d, at + 2)[0], struct.unpack_from("<I", d, at + 10)[0]
            at += n
        self.arc = {}
        for i, arc in enumerate(sorted(n for n in self.root if n.startswith("XENOSAGA."))):
            if arc.endswith(".00") or i == 0:
                self._tree(self.read_root(arc))
        self.data = sorted((n for n in self.root if n.startswith("XENOSAGA.") and not n.endswith(".00")),
                           key=lambda n: self.root[n][0])

    def _sec(self, lba, n):
        self.f.seek(lba * 2048)
        return self.f.read(n * 2048)

    def read_root(self, name):
        lba, size = self.root[name]
        return self._sec(lba, (size + 2047) // 2048)[:size]

    def _tree(self, t):
        src, i, ptrs, path = 1, 0, {0: 0}, bytearray(512)
        while src < len(t) and t[src]:
            b = t[src]
            n = b & 0x3f
            if b & 0x80:
                i -= t[src + 1]
                src += 2
                n = (n - 2) & 0xff
                at = ptrs[i]
                path[at:at + n] = t[src:src + n]
                src += n
                path[at + n] = 0x5c
                i += 1
                ptrs[i] = at + n + 1
            else:
                src += 1
                n = (n - 1) & 0xff
                at = ptrs[i]
                name = bytes(path[:at]) + t[src:src + n]
                src += n
                lbn = t[src] | t[src + 1] << 8 | t[src + 2] << 16
                size = struct.unpack_from("<I", t, src + 3)[0]
                self.arc[name.decode("latin-1").lower()] = (lbn, size)
                src += 7 + (3 if b & 0x40 else 0)

    def read(self, path):
        lbn, size = self.arc[path.lower().replace("/", "\\")]
        return self._sec(lbn + self.base(), (size + 2047) // 2048)[:size]

    def base(self):
        """The archive's sector numbers count from its first data file (or from the disc: 0)."""
        if not hasattr(self, "_base"):
            lbn, _ = self.arc["title.jpg"]
            cands = [0] + [self.root[n][0] for n in self.root if n.startswith("XENOSAGA.")]
            self._base = next(c for c in cands if self._sec(c + lbn, 1)[:2] == b"\xff\xd8")
        return self._base


if __name__ == "__main__":
    a = argparse.ArgumentParser()
    a.add_argument("iso")
    a.add_argument("cmd", choices=["list", "get", "root"])
    a.add_argument("paths", nargs="*")
    a.add_argument("-o", default=".")
    o = a.parse_args()
    d = Disc(o.iso)
    if o.cmd == "root":
        for n, (l, s) in d.root.items():
            print(l, s, n)
    elif o.cmd == "list":
        for n, (l, s) in sorted(d.arc.items()):
            if not o.paths or any(p in n for p in o.paths):
                print(f"{s:10} {n}")
    else:
        for p in o.paths:
            for n in [x for x in d.arc if x == p.lower().replace("/", "\\") or p.endswith("*") and x.startswith(p[:-1].lower())]:
                out = os.path.join(o.o, n.replace("\\", "/"))
                os.makedirs(os.path.dirname(out) or ".", exist_ok=True)
                open(out, "wb").write(d.read(n))
                print(n, d.arc[n][1])
