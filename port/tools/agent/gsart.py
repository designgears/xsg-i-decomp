"""Decode the game's 2D art off the player's disc image (disc.py): .xtx texture directories uploaded into a
simulated GS memory, then read back as the game's TEX0 would (PSMT8 / PSMT4 + CLUT).  For looking at the art.

    from gsart import Gs, Elf
    gs = Gs(); gs.xtx(disc.read(r"endou\\menu01.xtx"))
    img = gs.t8(tbp=0x3C00, tbw=16, cbp=clut >> 6, x=0, y=0, w=64, h=64)     # RGBA numpy array
"""
import struct

import numpy as np

B32 = np.array([[0, 1, 4, 5, 16, 17, 20, 21], [2, 3, 6, 7, 18, 19, 22, 23], [8, 9, 12, 13, 24, 25, 28, 29],
                [10, 11, 14, 15, 26, 27, 30, 31]])
C32 = np.array([[0, 1, 4, 5, 8, 9, 12, 13], [2, 3, 6, 7, 10, 11, 14, 15]])
C32 = np.vstack([C32 + 16 * i for i in range(4)])
C8a = np.array([[0, 4, 16, 20, 32, 36, 48, 52, 2, 6, 18, 22, 34, 38, 50, 54],
                [8, 12, 24, 28, 40, 44, 56, 60, 10, 14, 26, 30, 42, 46, 58, 62],
                [33, 37, 49, 53, 1, 5, 17, 21, 35, 39, 51, 55, 3, 7, 19, 23],
                [41, 45, 57, 61, 9, 13, 25, 29, 43, 47, 59, 63, 11, 15, 27, 31]])
C8b = np.array([[96, 100, 112, 116, 64, 68, 80, 84, 98, 102, 114, 118, 66, 70, 82, 86],
                [104, 108, 120, 124, 72, 76, 88, 92, 106, 110, 122, 126, 74, 78, 90, 94],
                [65, 69, 81, 85, 97, 101, 113, 117, 67, 71, 83, 87, 99, 103, 115, 119],
                [73, 77, 89, 93, 105, 109, 121, 125, 75, 79, 91, 95, 107, 111, 123, 127]])
C8 = np.vstack([C8a, C8b, C8a + 128, C8b + 128])


def addr32(bp, bw, x, y):
    """word address"""
    page = (y // 32) * bw + x // 64
    return (bp * 64 + page * 2048 + B32[(y % 32) // 8, (x % 64) // 8] * 64 + C32[y % 8, x % 8]) & 0xFFFFF


def addr8(bp, bw, x, y):
    """byte address"""
    page = (y // 64) * (bw // 2) + x // 128
    return (bp * 256 + page * 8192 + B32[(y % 64) // 16, (x % 128) // 16] * 256 + C8[y % 16, x % 16]) & 0x3FFFFF


class Gs:
    def __init__(self):
        self.mem = np.zeros(4 << 20, np.uint8)

    @property
    def words(self):
        return self.mem.view(np.uint32)

    def xtx(self, d, base=0xF0000):
        """a texture directory: +8 count, +0xC first entry {DBW << 16 | RRW, RRH, word offset, qwords, data offset}"""
        n, first = struct.unpack_from("<ii", d, 8)
        out = []
        for i in range(n):
            pos, h, at, qw, off = struct.unpack_from("<IIiii", d, first + i * 20)
            w, bw = pos & 0xFFFF, pos >> 16
            off += (qw - w * h // 4) * 16   # its own VIF / GIF tags come first
            px = np.frombuffer(d, np.uint32, w * h, off)
            yy, xx = np.mgrid[0:h, 0:w]
            self.words[addr32((at + base) >> 6, bw, xx, yy).ravel()] = px
            out.append((hex(at + base), bw, w, h))
        return out

    def clut(self, cbp, n=256):
        yy, xx = np.divmod(np.arange(256), 16)
        if n == 16:
            yy, xx = np.divmod(np.arange(16), 8)
        else:   # CSM1: entries 8..15 and 16..23 of each 32 swap
            i = np.arange(256)
            j = (i & ~0x18) | ((i & 8) << 1) | ((i & 16) >> 1)
            yy, xx = np.divmod(j, 16)
        c = self.words[addr32(cbp, 1, xx, yy)]
        rgba = np.stack([c & 255, c >> 8 & 255, c >> 16 & 255, np.minimum((c >> 24) * 2, 255)], -1).astype(np.uint8)
        return rgba

    def t8(self, tbp, tbw, cbp, x, y, w, h):
        yy, xx = np.mgrid[y:y + h, x:x + w]
        return self.clut(cbp)[self.mem[addr8(tbp, tbw, xx, yy)]]


class Elf:
    """The main program's initialised data by PS2 address (names: config/symbols/main.txt)."""

    def __init__(self, data, symbols):
        self.d = data
        phoff, phnum = struct.unpack_from("<I", data, 28)[0], struct.unpack_from("<H", data, 44)[0]
        self.seg = []
        for i in range(phnum):
            t, off, va, _, fs, ms = struct.unpack_from("<6I", data, phoff + i * 32)
            if t == 1:
                self.seg.append((va, off, fs))
        self.sym = {}
        for line in open(symbols, encoding="utf-8"):
            p = line.replace(";", " ").replace("=", " ").split()
            if len(p) >= 2 and p[1].startswith("0x"):
                self.sym[p[0]] = int(p[1], 16)

    def at(self, a, n):
        a = self.sym[a] if isinstance(a, str) else a
        for va, off, fs in self.seg:
            if va <= a < va + fs:
                return self.d[off + a - va:off + a - va + n]
        raise KeyError(hex(a))
