#!/usr/bin/env python3
"""The game's 3D models as glTF (.glb), from the player's own disc, and back.

A model is three files: NAME.lex (its parts as the VU1 programs take them, src/main/nml_model_set.c),
NAME.xtx (its pictures, as they are put in the GS's memory) and NAME.jnt (its skeleton, src/main/jnt.c).

  xsg_models.py list   ISO [PATTERN]                the models (.lex) on the disc
  xsg_models.py export ISO MODEL OUT.glb [BODY]     one model as glTF binary
  xsg_models.py import ISO MODEL IN.glb MOD [BODY]  a glTF model in place of MODEL, written into the mod's files/ folder

BODY is for a face only.  A face's pictures are in its body's .xtx; each body the game shows it on has its own copy of
them (char\\pc\\shion_h_face: char\\pc\\shion_h, shion1_h ... shion6_h).  export writes those of BODY, import tells by them
which pictures are still the disc's; without it, those of the body named like the face (shion_h_face: shion_h).  New
pictures of a face are written into the .xtx of every body it is shown on.

MODEL is the path without the extension, e.g. 'char\\pc\\shion'.  How to edit one in Blender: port/docs/MODS.md.
Nothing here is written into the repository; OUT and MOD go where you say.
"""
import fnmatch
import json
import math
import os
import re
import struct
import sys
import zlib

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import xsg_files  # noqa: E402

AREA = 0x3800                 # the model's texture area in the GS's memory, in blocks (sRender's base; nmlPacketAddTextureParam)
AREA_BLOCKS = 0x800           # it runs to the end of the memory: 512 KB
BONE0 = 732                   # VU1 memory of the first bone matrix (VU1_PROGRAMS.md)


def u32(b, o):
    return struct.unpack_from("<I", b, o)[0]


def i32(b, o):
    return struct.unpack_from("<i", b, o)[0]


def f32(b, o):
    return struct.unpack_from("<f", b, o)[0]


def asf(u):
    return struct.unpack("<f", struct.pack("<I", u & 0xFFFFFFFF))[0]


def cstr(b):
    return b.split(b"\0")[0].decode("latin-1")


# ---- the GS's memory: where a pixel of a picture is (port/third_party/ps2-port-engine-gs/src/gs_memory.cpp) ----

BLOCK32 = ((0, 1, 4, 5, 16, 17, 20, 21), (2, 3, 6, 7, 18, 19, 22, 23), (8, 9, 12, 13, 24, 25, 28, 29), (10, 11, 14, 15, 26, 27, 30, 31))
BLOCK16 = ((0, 2, 8, 10), (1, 3, 9, 11), (4, 6, 12, 14), (5, 7, 13, 15), (16, 18, 24, 26), (17, 19, 25, 27), (20, 22, 28, 30), (21, 23, 29, 31))
COLUMN32 = ((0, 1, 4, 5, 8, 9, 12, 13), (2, 3, 6, 7, 10, 11, 14, 15), (16, 17, 20, 21, 24, 25, 28, 29), (18, 19, 22, 23, 26, 27, 30, 31),
            (32, 33, 36, 37, 40, 41, 44, 45), (34, 35, 38, 39, 42, 43, 46, 47), (48, 49, 52, 53, 56, 57, 60, 61), (50, 51, 54, 55, 58, 59, 62, 63))
COLUMN16 = ((0, 2, 8, 10, 16, 18, 24, 26, 1, 3, 9, 11, 17, 19, 25, 27), (4, 6, 12, 14, 20, 22, 28, 30, 5, 7, 13, 15, 21, 23, 29, 31),
            (32, 34, 40, 42, 48, 50, 56, 58, 33, 35, 41, 43, 49, 51, 57, 59), (36, 38, 44, 46, 52, 54, 60, 62, 37, 39, 45, 47, 53, 55, 61, 63),
            (64, 66, 72, 74, 80, 82, 88, 90, 65, 67, 73, 75, 81, 83, 89, 91), (68, 70, 76, 78, 84, 86, 92, 94, 69, 71, 77, 79, 85, 87, 93, 95),
            (96, 98, 104, 106, 112, 114, 120, 122, 97, 99, 105, 107, 113, 115, 121, 123),
            (100, 102, 108, 110, 116, 118, 124, 126, 101, 103, 109, 111, 117, 119, 125, 127))
COLUMN8 = ((0, 4, 16, 20, 32, 36, 48, 52, 2, 6, 18, 22, 34, 38, 50, 54), (8, 12, 24, 28, 40, 44, 56, 60, 10, 14, 26, 30, 42, 46, 58, 62),
           (33, 37, 49, 53, 1, 5, 17, 21, 35, 39, 51, 55, 3, 7, 19, 23), (41, 45, 57, 61, 9, 13, 25, 29, 43, 47, 59, 63, 11, 15, 27, 31),
           (96, 100, 112, 116, 64, 68, 80, 84, 98, 102, 114, 118, 66, 70, 82, 86), (104, 108, 120, 124, 72, 76, 88, 92, 106, 110, 122, 126, 74, 78, 90, 94),
           (65, 69, 81, 85, 97, 101, 113, 117, 67, 71, 83, 87, 99, 103, 115, 119), (73, 77, 89, 93, 105, 109, 121, 125, 75, 79, 91, 95, 107, 111, 123, 127))
COLUMN4 = ((0, 8, 32, 40, 64, 72, 96, 104, 2, 10, 34, 42, 66, 74, 98, 106, 4, 12, 36, 44, 68, 76, 100, 108, 6, 14, 38, 46, 70, 78, 102, 110),
           (16, 24, 48, 56, 80, 88, 112, 120, 18, 26, 50, 58, 82, 90, 114, 122, 20, 28, 52, 60, 84, 92, 116, 124, 22, 30, 54, 62, 86, 94, 118, 126),
           (65, 73, 97, 105, 1, 9, 33, 41, 67, 75, 99, 107, 3, 11, 35, 43, 69, 77, 101, 109, 5, 13, 37, 45, 71, 79, 103, 111, 7, 15, 39, 47),
           (81, 89, 113, 121, 17, 25, 49, 57, 83, 91, 115, 123, 19, 27, 51, 59, 85, 93, 117, 125, 21, 29, 53, 61, 87, 95, 119, 127, 23, 31, 55, 63),
           (192, 200, 224, 232, 128, 136, 160, 168, 194, 202, 226, 234, 130, 138, 162, 170, 196, 204, 228, 236, 132, 140, 164, 172, 198, 206, 230, 238, 134, 142, 166, 174),
           (208, 216, 240, 248, 144, 152, 176, 184, 210, 218, 242, 250, 146, 154, 178, 186, 212, 220, 244, 252, 148, 156, 180, 188, 214, 222, 246, 254, 150, 158, 182, 190),
           (129, 137, 161, 169, 193, 201, 225, 233, 131, 139, 163, 171, 195, 203, 227, 235, 133, 141, 165, 173, 197, 205, 229, 237, 135, 143, 167, 175, 199, 207, 231, 239),
           (145, 153, 177, 185, 209, 217, 241, 249, 147, 155, 179, 187, 211, 219, 243, 251, 149, 157, 181, 189, 213, 221, 245, 253, 151, 159, 183, 191, 215, 223, 247, 255))
CT32, CT24, CT16, T8, T4 = 0, 1, 2, 19, 20


def page(bp, per_row, px, py):
    return bp + 32 * (py * (per_row or 1) + px)


def address(bp, bw, x, y, psm):
    """byte address of pixel (x, y) and whether it is the high nibble (Memory::AddressReference)"""
    mask = (4 << 20) - 1
    if psm in (CT32, CT24):
        blk = page(bp, bw, x // 64, y // 32) + BLOCK32[y % 32 // 8][x % 64 // 8]
        return (blk * 256 + COLUMN32[y % 8][x % 8] * 4) & mask, 0
    if psm == CT16:
        blk = page(bp, bw, x // 64, y // 64) + BLOCK16[y % 64 // 8][x % 64 // 16]
        return (blk * 256 + COLUMN16[y % 8][x % 16] * 2) & mask, 0
    if psm == T8:
        blk = page(bp, bw // 2, x // 128, y // 64) + BLOCK32[y % 64 // 16][x % 128 // 16]
        row = y % 16
        return (blk * 256 + COLUMN8[row % 8][x % 16] + (128 if row >= 8 else 0)) & mask, 0
    if psm == T4:
        blk = page(bp, bw // 2, x // 128, y // 128) + BLOCK16[y % 128 // 16][x % 128 // 32]
        row = y % 16
        index = COLUMN4[row % 8][x % 32] + (256 if row >= 8 else 0)
        return (blk * 256 + index // 2) & mask, index & 1
    raise ValueError("picture format %d" % psm)


class Vram:
    """the texture area and what follows it, block 0 = the area's start (TEX0 in a .lex is relative to it)"""

    def __init__(self):
        self.mem = bytearray(4 << 20)
        self.used = set()

    def upload(self, data, dbp, dbw, w, h, psm):
        """a picture as the GS takes it from an image transfer (rows of w pixels)"""
        mem = self.mem
        if psm == CT32:
            for y in range(h):
                for x in range(w):
                    a = address(dbp, dbw, x, y, CT32)[0]
                    o = 4 * (y * w + x)
                    mem[a:a + 4] = data[o:o + 4]
                    self.used.add(a >> 8)
        elif psm == T8:
            for y in range(h):
                for x in range(w):
                    a = address(dbp, dbw, x, y, T8)[0]
                    mem[a] = data[y * w + x]
                    self.used.add(a >> 8)
        elif psm == T4:
            for y in range(h):
                for x in range(w):
                    a, hi = address(dbp, dbw, x, y, T4)
                    i = y * w + x
                    v = data[i >> 1] >> (4 * (i & 1)) & 15
                    mem[a] = (mem[a] & 0x0F) | v << 4 if hi else (mem[a] & 0xF0) | v
                    self.used.add(a >> 8)
        else:
            raise ValueError("upload format %d" % psm)

    def picture(self, t, x0=0, y0=0, w=None, h=None):
        """RGBA8 rows (alpha as the GS has it, 0x80 = opaque) of a TEX0's picture, or a window of it"""
        w = w or 1 << t["tw"]
        h = h or 1 << t["th"]
        mem, psm, tbp, tbw = self.mem, t["psm"], t["tbp"], max(1, t["tbw"])
        clut = []
        if psm in (T8, T4):
            for i in range(256 if psm == T8 else 16):
                if psm == T8:
                    p = (i & 0xE7) | (i & 0x08) << 1 | (i & 0x10) >> 1
                    cx, cy = p % 16, p // 16
                else:
                    cx, cy = i % 8, i // 8
                if t["cpsm"] == CT16:
                    a = address(t["cbp"], 1, cx, cy, CT16)[0]
                    clut.append(rgb16(mem[a] | mem[a + 1] << 8))
                else:
                    a = address(t["cbp"], 1, cx, cy, CT32)[0]
                    clut.append(bytes(mem[a:a + 4]) if t["cpsm"] == CT32 else bytes(mem[a:a + 3]) + b"\x80")
        out = bytearray(4 * w * h)
        for y in range(h):
            for x in range(w):
                a, hi = address(tbp, tbw, x0 + x, y0 + y, psm)
                if psm == CT32:
                    c = mem[a:a + 4]
                elif psm == CT24:
                    c = bytes(mem[a:a + 3]) + b"\x80"
                elif psm == CT16:
                    c = rgb16(mem[a] | mem[a + 1] << 8)
                elif psm == T8:
                    c = clut[mem[a]]
                else:
                    c = clut[mem[a] >> 4 if hi else mem[a] & 15]
                o = 4 * (y * w + x)
                out[o:o + 4] = c
        return out


def rgb16(c):
    return bytes(((c & 31) << 3, (c >> 5 & 31) << 3, (c >> 10 & 31) << 3, 0x80 if c & 0x8000 else 0))


def tex0(v):
    return {"tbp": v & 0x3FFF, "tbw": v >> 14 & 63, "psm": v >> 20 & 63, "tw": v >> 26 & 15, "th": v >> 30 & 15, "tcc": v >> 34 & 1,
            "tfx": v >> 35 & 3, "cbp": v >> 37 & 0x3FFF, "cpsm": v >> 51 & 15, "csm": v >> 55 & 1, "csa": v >> 56 & 31, "cld": v >> 61 & 7}


def relative(v):
    """a TEX0 a part sets itself (in the texture area) as the .lex's own are written: relative to the area"""
    tbp, cbp = v & 0x3FFF, v >> 37 & 0x3FFF
    v &= ~(0x3FFF | 0x3FFF << 37)
    return v | (tbp - AREA) | (cbp - AREA if cbp >= AREA else cbp) << 37


def clamp(v):
    return {"wms": v & 3, "wmt": v >> 2 & 3, "minu": v >> 4 & 0x3FF, "maxu": v >> 14 & 0x3FF, "minv": v >> 24 & 0x3FF, "maxv": v >> 34 & 0x3FF}


def window(t, c):
    """the part of a TEX0's picture a CLAMP shows: x, y, w, h, and whether it repeats (u, v)"""
    out = []
    for wm, lo, hi, size in ((c["wms"], c["minu"], c["maxu"], 1 << t["tw"]), (c["wmt"], c["minv"], c["maxv"], 1 << t["th"])):
        if wm == 3 and lo + 1 & lo == 0 and hi & lo == 0:      # REGION_REPEAT with a mask of 2^k - 1: a tile at hi
            out.append((hi, lo + 1, True))
        elif wm == 2 and hi >= lo:                              # REGION_CLAMP
            out.append((lo, hi - lo + 1, False))
        else:
            out.append((0, size, wm != 1))
    (x, w, ru), (y, h, rv) = out
    return x, y, w, h, ru, rv


# ---- PNG (RGBA8) ----

def png_write(w, h, rgba):
    rows = b"".join(b"\0" + bytes(rgba[4 * w * y:4 * w * (y + 1)]) for y in range(h))

    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data) & 0xFFFFFFFF)
    return b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 6, 0, 0, 0)) + chunk(b"IDAT", zlib.compress(rows, 9)) + chunk(b"IEND", b"")


SIDE_MAX = 4096         # the largest side of a picture read (the new graphics engine draws them up to this)


def png_read(data):
    """w, h, RGBA8 of a PNG (8-bit grey, grey+alpha, RGB, RGBA or palette; not interlaced)"""
    if data[:8] != b"\x89PNG\r\n\x1a\n":
        raise ValueError("not a PNG picture")
    p, idat, plte, trns = 8, b"", b"", b""
    while p < len(data):
        n = struct.unpack_from(">I", data, p)[0]
        kind, body = data[p + 4:p + 8], data[p + 8:p + 8 + n]
        p += 12 + n
        if kind == b"IHDR":
            w, h, depth, ctype, _, _, lace = struct.unpack(">IIBBBBB", body)
        elif kind == b"IDAT":
            idat += body
        elif kind == b"PLTE":
            plte = body
        elif kind == b"tRNS":
            trns = body
    if not (0 < w <= SIDE_MAX and 0 < h <= SIDE_MAX):
        raise ValueError("pictures are read up to %d x %d pixels; this one is %d x %d" % (SIDE_MAX, SIDE_MAX, w, h))
    if depth != 8 or lace:
        raise ValueError("PNG pictures are read with 8 bits per channel and not interlaced (this one has %d bits%s)" % (depth, ", interlaced" if lace else ""))
    bpp = {0: 1, 2: 3, 3: 1, 4: 2, 6: 4}[ctype]
    raw = zlib.decompress(idat)
    stride = w * bpp
    prev = bytearray(stride)
    out = bytearray(4 * w * h)
    p = 0
    for y in range(h):
        f = raw[p]
        line = bytearray(raw[p + 1:p + 1 + stride])
        p += 1 + stride
        for i in range(stride):
            a = line[i - bpp] if i >= bpp else 0
            b = prev[i]
            c = prev[i - bpp] if i >= bpp else 0
            if f == 1:
                line[i] = line[i] + a & 255
            elif f == 2:
                line[i] = line[i] + b & 255
            elif f == 3:
                line[i] = line[i] + (a + b >> 1) & 255
            elif f == 4:
                pa, pb, pc = abs(b - c), abs(a - c), abs(a + b - 2 * c)
                line[i] = line[i] + (a if pa <= pb and pa <= pc else b if pb <= pc else c) & 255
        prev = line
        for x in range(w):
            o = 4 * (y * w + x)
            if ctype == 6:
                out[o:o + 4] = line[4 * x:4 * x + 4]
            elif ctype == 2:
                out[o:o + 4] = line[3 * x:3 * x + 3] + b"\xff"
            elif ctype == 0:
                out[o:o + 4] = bytes((line[x],) * 3) + b"\xff"
            elif ctype == 4:
                out[o:o + 4] = bytes((line[2 * x],) * 3) + line[2 * x + 1:2 * x + 2]
            else:
                k = line[x]
                out[o:o + 4] = plte[3 * k:3 * k + 3] + bytes((trns[k] if k < len(trns) else 255,))
    return w, h, out


# ---- the VIF code of a part: what the VU1 program finds in its memory (port/gpu/engine/eg_mesh.cpp ParseMesh) ----

def vif_batches(geo):
    """('regs', [(register, value)...]) or ('strip', n, keys, fill, memory, reach) for each program start in a part's VIF
    code; reach: the end of what the batch's own unpacks wrote (memory past it holds an earlier batch's)"""
    mem = [[0, 0, 0, 0] for _ in range(1024)]
    wl, mask, row, col, reach = 1, 0, [0] * 4, [0] * 4, 0
    words = struct.unpack_from("<%dI" % (len(geo) // 4), geo)
    i, end, out = 0, len(words), []
    while i < end:
        code = words[i]
        i += 1
        cmd, imm, num = code >> 24 & 0x7F, code & 0xFFFF, code >> 16 & 0xFF or 256
        if cmd >= 0x60:
            vn, vl, usn, masked = cmd >> 2 & 3, cmd & 3, code >> 14 & 1, cmd >> 4 & 1
            size = 2 if vn == 3 and vl == 3 else (4 >> vl) * (vn + 1)
            at, cycle, base = code & 0x3FF, 0, 4 * i
            for k in range(num):
                q = base + k * size
                v = [0, 0, 0, 0]
                for c in range(4):
                    if vn == 3 and vl == 3:
                        h = struct.unpack_from("<H", geo, q)[0]
                        v[c] = (h >> 15) << 7 if c == 3 else (h >> 5 * c & 31) << 3
                        continue
                    fr = c if vn else 0
                    if fr > vn:
                        continue
                    if vl == 0:
                        v[c] = words[q // 4 + fr]
                    elif vl == 1:
                        h = struct.unpack_from("<H", geo, q + 2 * fr)[0]
                        v[c] = h if usn or h < 0x8000 else (h - 65536) & 0xFFFFFFFF
                    else:
                        h = geo[q + fr]
                        v[c] = h if usn or h < 0x80 else (h - 256) & 0xFFFFFFFF
                o, m = mem[at & 1023], min(cycle, 3)
                for c in range(4):
                    s = mask >> (8 * m + 2 * c) & 3 if masked else 0
                    o[c] = v[c] if s == 0 else row[c] if s == 1 else col[m] if s == 2 else o[c]
                at += 1
                cycle = 0 if cycle + 1 == wl else cycle + 1
            reach = max(reach, at)
            i += (num * size + 3) // 4
            continue
        if cmd == 0x01:
            wl = max(1, imm >> 8 & 0xFF)
        elif cmd == 0x20:
            mask = words[i]
            i += 1
        elif cmd == 0x30:
            row = list(words[i:i + 4])
            i += 4
        elif cmd == 0x31:
            col = list(words[i:i + 4])
            i += 4
        elif cmd == 0x4A:
            i += num * 2
        elif cmd in (0x50, 0x51):
            i += (imm or 65536) * 4
        elif cmd in (0x14, 0x15, 0x17):
            head, got, reach = mem[0], reach, 0
            if head[1] & 0xFFFF == 0x4000:
                out.append(("regs", [(mem[k][2] & 0xFF, mem[k][0] | mem[k][1] << 32) for k in (2, 3, 4)]))
                continue
            n, keys = head[0] & 0x7FFF, head[3] & 0xFFFF
            if 3 <= n <= 160:
                out.append(("strip", n, keys, head[2] & 0xFFFF, [list(mem[k & 1023]) for k in range(1 + 6 * n + (2 * n * (keys + 1) if keys else 0))], got))
    return out


IDENT = [1.0 if r == c else 0.0 for c in range(4) for r in range(4)]


# ---- a model's files ----

class Model:
    """a .lex with its .jnt and .xtx (src/main/nml_model_set.h NmlModel, NmlModelBlock)"""

    def __init__(self, lex, jnt=None, xtx=None):
        self.lex, self.jnt, self.xtx = lex, jnt, xtx
        if u32(lex, 0) != 0x78656C:
            raise ValueError("not a .lex model")
        self.parts, self.nblocks, self.samples = i32(lex, 0x40), i32(lex, 0x44), i32(lex, 0x48)
        self.mat_at, self.comb_at, self.inv_at = i32(lex, 0x50), i32(lex, 0x58), i32(lex, 0x5C)
        self.comb0 = (self.comb_at - self.mat_at) // 64       # matrix id - 1 of the first joint's (joint x inverse bind)
        self.blocks = [i32(lex, 0xB0 + 4 * b) for b in range(self.nblocks)]

    def block(self, b):
        lex, o = self.lex, self.blocks[b]
        ids = struct.unpack_from("<32H", lex, o + 0x30)
        ids = ids[:ids.index(0)] if 0 in ids else ids
        go, gs = i32(lex, o + 0x24), i32(lex, o + 0x28)
        return {"at": o, "name": cstr(lex[o:o + 32]), "flags": u32(lex, o + 0x20), "part": i32(lex, o + 0x2C), "ids": list(ids),
                "matfl": u32(lex, o + 0xC0), "tex0": struct.unpack_from("<Q", lex, o + 0x120)[0], "clamp": struct.unpack_from("<Q", lex, o + 0x130)[0],
                "texname": cstr(lex[o + 0x150:o + 0x170]), "matname": cstr(lex[o + 0x170:o + 0x190]), "geo": lex[o + go:o + go + gs],
                "colour_keys": lex[o + 0x16F] == 2}

    def part_matrix(self, ids):
        """the matrix a part without joints is drawn with (the first of its ids; nml_model_set.c weightedMatrices): for a
        model with joints its place when the joints stand as bound, as the .lex has it"""
        if not ids or not 0 < ids[0] <= self.comb0:
            return IDENT
        return list(struct.unpack_from("<16f", self.lex, self.mat_at + 64 * (ids[0] - 1)))

    def inverse_binds(self):
        return [struct.unpack_from("<16f", self.lex, self.inv_at + 64 * j) for j in range(self.samples)]

    def joint_parents(self):
        """each joint's parent joint (-1: none): the nearest joint up the .jnt's tree (its type-2 elements are the joints, in order)"""
        if not self.jnt or self.jnt[:2] != b"JN":
            return [-1] * self.samples
        count = struct.unpack_from("<H", self.jnt, 6)[0]
        base = 0x10 + u32(self.jnt, 0x10)
        kind = [struct.unpack_from("<H", self.jnt, base + 64 * e)[0] for e in range(count)]
        parent = [struct.unpack_from("<H", self.jnt, base + 64 * e + 14)[0] for e in range(count)]
        joints = [e for e in range(count) if kind[e] == 2]
        if len(joints) != self.samples:
            return [-1] * self.samples
        which = {e: j for j, e in enumerate(joints)}
        out = []
        for e in joints:
            p, seen = parent[e], 0
            while p not in which and p != 0 and seen < count:
                p, seen = parent[p], seen + 1
            out.append(which.get(p, -1))
        return out

    def vram(self):
        """the GS's memory as it is when the model is drawn: the .xtx's pictures, then the .lex's own"""
        v = Vram()
        x = self.xtx
        if x and x[:3] == b"XTX":
            n, table = u32(x, 8), u32(x, 12)
            for k in range(n):
                wd, h, _, dbp, qw, at = struct.unpack_from("<IHHIII", x, table + 20 * k)
                w = wd & 0xFFFF
                dbw = (w + 63) >> 6 if wd == w else wd >> 16
                v.upload(x[at + 32:at + qw * 16], dbp >> 6, dbw, w, h, CT32)
        own = i32(self.lex, 0x6C)
        if own:
            s = self.lex[own:]
            for k in range(i32(s, 0)):
                im = s[i32(s, 0x30 + 4 * k):]
                w, h, psm, dbw, dbp, size = struct.unpack_from("<6I", im, 0)
                v.upload(im[0x40 + 32:0x40 + size], dbp, dbw, w, h, psm)
        return v


NORMAL_TABLE = 0x004D2910    # s_aNormalTbl (config/symbols/main.txt): 114 unit normals some parts without joints name by number
NORMALS = []                 # ... as read from the disc's program by model_files (empty: not read)


def program(disc):
    """the disc's program: a function (address, bytes) that reads its memory as it is loaded, or None"""
    loc = disc.iso.find_root("SLUS_204.69", 0)
    elf = disc.iso.read(loc[0], loc[1]) if loc else b""
    if elf[:4] != b"\x7fELF":
        return None
    phoff, = struct.unpack_from("<I", elf, 0x1C)
    phnum, = struct.unpack_from("<H", elf, 0x2C)
    segments = [struct.unpack_from("<5I", elf, phoff + i * 32) for i in range(phnum)]

    def read(at, n):
        for _, off, vaddr, _, filesz in segments:
            if vaddr <= at < vaddr + filesz:
                return elf[off + at - vaddr:off + min(at - vaddr + n, filesz)]
        raise ValueError("the disc's program (SLUS_204.69) is not the one the tool knows")
    return read


def normal_table(disc):
    """the table at NORMAL_TABLE in the disc's program (VU1 memory 0x350 for the programs of render types 3 and 5)"""
    read = program(disc)
    return [struct.unpack("<3f", read(NORMAL_TABLE + 16 * k, 12)) for k in range(114)] if read else []


def plain_layout(blk):
    """how a part without joints (kind 0: VU1 set 0, batch headers 0170 and 05e8) has its vertices, from its first batch:
    "ints" colours as integers (else floats), "second" what the xyz of the stream holding T are ("normal" floats, "index"
    a number into NORMALS in each, "copy" T again, "zero"), "facing" normals after the colours, "y0" a header's y of 0;
    "indexed" when P's w are addresses (the 0418 program: positions from a table), "keys" when the part has shapes"""
    for b in vif_batches(blk["geo"]):
        if b[0] != "strip":
            continue
        _, n, keys, fill, mem, reach = b
        P, S = mem[1:1 + n], mem[1 + n:1 + 2 * n]
        C = [mem[1 + 2 * n] if k < fill else mem[1 + 2 * n + k] for k in range(n)]
        if all(s[:3] == [0, 0, 0] for s in S):
            second = "index" if blk["matfl"] & 0x10000 else "zero"
        elif all(s[0] == s[1] == s[2] == s[3] for s in S):
            second = "copy"
        elif all(s[0] == s[1] == s[2] < 114 for s in S):
            second = "index"
        else:
            second = "normal"
        return {"ints": all(c <= 0xFFFF for v in C for c in v), "second": second, "facing": reach >= 1 + 4 * n,
                "y0": mem[0][1] & 0xFFFF == 0, "indexed": all(0 < p[3] < 1024 for p in P), "keys": keys > 0}
    return None


def face_normals(pos):
    """the normal of the triangle each vertex of a strip ends (the first two: the first triangle's), turned as the strip
    turns; a triangle of no area takes the one before it"""
    out, last = [], None
    for k in range(2, len(pos)):
        a, b, c = pos[k - 2], pos[k - 1], pos[k]
        e1, e2 = [b[i] - a[i] for i in range(3)], [c[i] - a[i] for i in range(3)]
        x = [e1[1] * e2[2] - e1[2] * e2[1], e1[2] * e2[0] - e1[0] * e2[2], e1[0] * e2[1] - e1[1] * e2[0]]
        if k % 2 == 0:
            x = [-v for v in x]
        if any(x):
            last = x
        out.append(last)
    first = next((x for x in out if x), [0.0, 0.0, 0.0])
    out = [x or first for x in out]
    return [out[0] if out else first] * min(2, len(pos)) + out


def shapes_of(n, keys, mem, colours):
    """each vertex's shapes 0 .. keys as a batch has them after its streams (+1+6n): per vertex keys+1 quadwords of
    places (xyz, w = S), then as many of normals (w = T, or 0); or, where the part's material says so (colour_keys),
    of colours only.  The game draws a part between two of them by a weight (VU1 qw 734.w: the part's matrix's
    [2][3], from a joint the motion moves, act_2.c nmlModelSetShapeId, or the part's own cycle)"""
    if not keys:
        return None
    k1, at = keys + 1, 1 + 6 * n
    if colours:
        return [[[asf(c) for c in mem[at + i * k1 + s]] for s in range(k1)] for i in range(n)]
    return [[([asf(c) for c in mem[at + i * k1 + s][:3]], [asf(c) for c in mem[at + (n + i) * k1 + s][:3]]) for s in range(k1)]
            for i in range(n)]


def strips(m, blk):
    """each strip of a part: its vertices (place, normal, uv, colour, bones, weights), the TEX0, CLAMP it is drawn with,
    its number of shapes past the first and the shapes (shapes_of)"""
    t0, cl = blk["tex0"], blk["clamp"]
    f = blk["flags"]
    ids = blk["ids"]
    out, skipped = [], 0
    lay = plain_layout(blk) if not f & 7 else None

    def joint(addr):
        k = ((addr & 0xFFFF) - BONE0) // 4
        if k < 0 or k >= len(ids):
            return None
        j = ids[k] - 1 - m.comb0
        return j if 0 <= j < m.samples else None
    for b in vif_batches(blk["geo"]):
        if b[0] == "regs":
            t0, cl = regs_picture(b[1], t0, cl)
            continue
        _, n, keys, fill, mem, _ = b
        vs = []
        if not f & 7:
            # no joints: positions in the part's own space (its matrix places it), colours as integers or floats
            pos = [[asf(c) for c in mem[1 + k][:3]] for k in range(n)]
            faces = face_normals(pos)
            for k in range(n):
                S, C = mem[1 + n + k], mem[1 + 2 * n] if k < fill else mem[1 + 2 * n + k]
                if lay["second"] == "normal":
                    nrm = [asf(c) for c in S[:3]]
                elif lay["second"] == "index" and S[0] < len(NORMALS):
                    nrm = list(NORMALS[S[0]])
                else:
                    nrm = faces[k]
                vs.append((pos[k], nrm, (asf(mem[1 + k][3]), asf(S[3])), [float(c) if lay["ints"] else asf(c) for c in C], [], []))
            out.append((vs, t0, cl, keys, shapes_of(n, keys, mem, blk["colour_keys"])))
            continue
        for k in range(n):
            P, N = mem[1 + k], mem[1 + n + k]
            C = mem[1 + 2 * n] if k < fill else mem[1 + 2 * n + k]
            B, W = mem[1 + 4 * n + k], mem[1 + 5 * n + k]
            js, ws = [], []
            if f & 2:
                js, ws = [joint(B[0])], [1.0]
            elif f & 4:
                js, ws = [joint(B[0])], [asf(B[2])]
                if B[1] & 0xFFFF:
                    js.append(joint(B[1]))
                    ws.append(asf(B[3]))
            elif f & 1:
                for s in range(4):
                    if s and not B[s] & 0xFFFF:
                        break
                    js.append(joint(B[s]))
                    ws.append(asf(W[s]))
            if None in js or not js:
                skipped += 1
                js, ws = [0], [1.0]
            vs.append(([asf(c) for c in P[:3]], [asf(c) for c in N[:3]], (asf(P[3]), asf(N[3])), [asf(c) for c in C], js, ws))
        out.append((vs, t0, cl, keys, shapes_of(n, keys, mem, blk["colour_keys"])))
    return out, skipped


# ---- glTF ----

class Glb:
    def __init__(self):
        self.bin = bytearray()
        self.doc = {"asset": {"version": "2.0", "generator": "xsg_models.py"}, "scene": 0, "scenes": [{"nodes": []}], "nodes": [], "meshes": [],
                    "accessors": [], "bufferViews": [], "buffers": [], "materials": [], "textures": [], "images": [], "samplers": [], "skins": []}

    def view(self, data, target=None):
        while len(self.bin) % 4:
            self.bin.append(0)
        v = {"buffer": 0, "byteOffset": len(self.bin), "byteLength": len(data)}
        if target:
            v["target"] = target
        self.bin += data
        self.doc["bufferViews"].append(v)
        return len(self.doc["bufferViews"]) - 1

    def accessor(self, fmt, ctype, kind, rows, target=None, minmax=False, normalized=False):
        width = {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4, "MAT4": 16}[kind]
        data = b"".join(struct.pack("<%d%s" % (width, fmt), *r) if width > 1 else struct.pack("<" + fmt, r) for r in rows)
        a = {"bufferView": self.view(data, target), "componentType": ctype, "count": len(rows), "type": kind}
        if normalized:
            a["normalized"] = True
        if minmax:
            a["min"] = [min(r[c] for r in rows) for c in range(width)]
            a["max"] = [max(r[c] for r in rows) for c in range(width)]
        self.doc["accessors"].append(a)
        return len(self.doc["accessors"]) - 1

    def write(self, path):
        doc = {k: v for k, v in self.doc.items() if v != []}
        doc["buffers"] = [{"byteLength": len(self.bin)}]
        js = json.dumps(doc, separators=(",", ":")).encode()
        js += b" " * (-len(js) % 4)
        while len(self.bin) % 4:
            self.bin.append(0)
        body = struct.pack("<II", len(js), 0x4E4F534A) + js + struct.pack("<II", len(self.bin), 0x004E4942) + self.bin
        with open(path, "wb") as f:
            f.write(struct.pack("<III", 0x46546C67, 2, 12 + len(body)) + body)


def unit(n, other=(0.0, 1.0, 0.0)):
    """a normal of length 1 (other where it has none)"""
    ln = math.sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]) or 1.0
    return (n[0] / ln, n[1] / ln, n[2] / ln) if ln > 1e-6 else tuple(other)


def matmul(a, b):
    """4x4, column-major as glTF and the VU1 have them"""
    return [sum(a[k * 4 + r] * b[c * 4 + k] for k in range(4)) for c in range(4) for r in range(4)]


def inverse(m):
    a = [[m[c * 4 + r] for c in range(4)] + [1.0 if r == c else 0.0 for c in range(4)] for r in range(4)]
    for c in range(4):
        p = max(range(c, 4), key=lambda r: abs(a[r][c]))
        if abs(a[p][c]) < 1e-12:
            raise ValueError("a joint's matrix has no inverse")
        a[c], a[p] = a[p], a[c]
        d = a[c][c]
        a[c] = [x / d for x in a[c]]
        for r in range(4):
            if r != c and a[r][c]:
                k = a[r][c]
                a[r] = [x - k * y for x, y in zip(a[r], a[c])]
    return [a[r][4 + c] for c in range(4) for r in range(4)]


def uv_scale(t0, cl):
    """what a part's S, T are multiplied by to be the uv of the picture its CLAMP shows"""
    t = tex0(t0)
    _, _, w, h, _, _ = window(t, clamp(cl))
    return (1 << t["tw"]) / w, (1 << t["th"]) / h


def picture(vram, t0, cl):
    """w, h, RGBA8 (alpha 0..255) of the picture a part's TEX0 and CLAMP show, and whether it repeats (u, v)"""
    t = tex0(t0)
    x, y, w, h, ru, rv = window(t, clamp(cl))
    rgba = vram.picture(t, x, y, w, h)
    for i in range(3, len(rgba), 4):
        rgba[i] = min(255, rgba[i] * 2) if t["tcc"] else 255
    return w, h, rgba, ru, rv


def texture_key(t, c):
    """the TEX0 and CLAMP bits that make a picture (what a material is named after)"""
    keep = 0x3FFF | 63 << 14 | 63 << 20 | 15 << 26 | 15 << 30 | 1 << 34 | 0x3FFF << 37 | 15 << 51 | 1 << 55 | 31 << 56
    return "t%016x_%011x" % (t & keep, c & (1 << 44) - 1)


BRIGHT = "_XSG_COLOR"    # a vertex colour of up to 2.0 (the game's 255; 1.0 is 128, the picture as it is): many maps' light is
                        # brighter than COLOR_0 may be. Where COLOR_0 is still this one cut to 1.0, the import takes this one.


def export(m, out, log=print):
    g = Glb()
    doc = g.doc
    inv = m.inverse_binds()
    parents = m.joint_parents()
    world = [inverse(list(x)) for x in inv]
    if m.samples:
        # the skeleton: joints under one node, their own matrices relative to their parents
        root = len(doc["nodes"])
        doc["nodes"].append({"name": "skeleton", "children": []})
        first = len(doc["nodes"])
        for j in range(m.samples):
            p = parents[j]
            local = world[j] if p < 0 else matmul(inverse(world[p]), world[j])
            doc["nodes"].append({"name": "j%02d" % j, "matrix": [round(x, 7) for x in local]})
        for j in range(m.samples):
            p = parents[j]
            (doc["nodes"][first + p].setdefault("children", []) if p >= 0 else doc["nodes"][root]["children"]).append(first + j)
        doc["scenes"][0]["nodes"].append(root)
        doc["skins"].append({"joints": list(range(first, first + m.samples)), "skeleton": root,
                             "inverseBindMatrices": g.accessor("f", 5126, "MAT4", [tuple(x) for x in inv])})
    vram = m.vram()
    materials, pictures = {}, {}

    def material(t0, cl, textured):
        # (a part drawn "with a picture" of TEX0 0 gets no picture, but keeps the name: the import draws it so again)
        key = texture_key(t0, cl) if textured or t0 == 0 and blk["matfl"] & 1 else "plain"
        if key in materials:
            return materials[key]
        mat = {"name": key, "pbrMetallicRoughness": {"metallicFactor": 0.0, "roughnessFactor": 1.0}, "doubleSided": True}
        if textured:
            t = tex0(t0)
            w, h, rgba, ru, rv = picture(vram, t0, cl)
            alpha = set(rgba[3::4])
            if t["tcc"] and alpha - {255}:
                mat["alphaMode"] = "MASK" if alpha <= {0, 255} else "BLEND"
            img = len(doc["images"])
            doc["images"].append({"name": key, "mimeType": "image/png", "bufferView": g.view(png_write(w, h, rgba))})
            doc["samplers"].append({"magFilter": 9729, "minFilter": 9987, "wrapS": 10497 if ru else 33071, "wrapT": 10497 if rv else 33071})
            doc["textures"].append({"source": img, "sampler": len(doc["samplers"]) - 1})
            mat["pbrMetallicRoughness"]["baseColorTexture"] = {"index": len(doc["textures"]) - 1}
            pictures[key] = (w, h)
        materials[key] = len(doc["materials"])
        doc["materials"].append(mat)
        return materials[key]

    total = morphs = lost = 0
    for b in range(m.nblocks):
        blk = m.block(b)
        ss, skipped = strips(m, blk)
        lost += skipped
        place = m.part_matrix(blk["ids"]) if not blk["flags"] & 7 else None
        if place and m.samples:
            # a part without joints in a model with them: where its matrix puts it, on the joint that stands there
            tie = min(range(m.samples), key=lambda j: sum(abs(a - c) for a, c in zip(place, world[j])))
            ss = [([(apply(place, v[0]), apply(place, v[1], 0.0), v[2], v[3], [tie], [1.0]) for v in vs], t0, cl, keys,
                   shp and [x if blk["colour_keys"] else [(apply(place, p_), apply(place, n_, 0.0)) for p_, n_ in x] for x in shp])
                  for vs, t0, cl, keys, shp in ss]
        # the shapes as glTF morph targets (Blender's shape keys) shape1 ... shapeK: what each shape adds to the first. The
        # game goes from the first to shape1 as the part's weight goes from 0 to 1, on to shape2 from 1 to 2 ...; a strip
        # with fewer shapes stays at its last
        nkeys = max(st[3] for st in ss) if ss else 0
        morphs += nkeys > 0
        prims = {}
        for vs, t0, cl, keys, shp in ss:
            textured = blk["matfl"] & 1 and t0 != 0
            mi = material(t0, cl, textured)
            su, sv = uv_scale(t0, cl) if textured else (1.0, 1.0)
            p = prims.setdefault(mi, {"v": [], "seen": {}, "i": []})
            idx = []
            for k, (pos, nrm, uv, col, js, ws) in enumerate(vs):
                js4 = (js + [0, 0, 0])[:4]
                ws4 = (ws + [0.0, 0.0, 0.0])[:4]
                s = sum(ws4) or 1.0
                ws4 = [w_ / s for w_ in ws4]
                adds = []
                for key in range(1, nkeys + 1):
                    x = shp[k][min(key, keys)] if keys else None
                    if blk["colour_keys"]:
                        adds.append(tuple(x[c] / 128.0 - col[c] / 128.0 for c in range(4)) if x else (0.0,) * 4)
                    else:
                        adds.append((tuple(x[0][c] - pos[c] for c in range(3)), tuple(a - b_ for a, b_ in zip(unit(x[1], unit(nrm)), unit(nrm))))
                                    if x else ((0.0,) * 3, (0.0,) * 3))
                vert = (tuple(pos), tuple(nrm), (uv[0] * su, uv[1] * sv), tuple(min(1.0, max(0.0, c / 128.0)) for c in col), tuple(js4), tuple(ws4),
                        tuple(max(0.0, c / 128.0) for c in col), tuple(adds))
                k = p["seen"].get(vert)
                if k is None:
                    k = p["seen"][vert] = len(p["v"])
                    p["v"].append(vert)
                idx.append(k)
            for k in range(2, len(idx)):
                a, b_, c_ = idx[k], idx[k - 2], idx[k - 1]
                tri = (a, c_, b_) if k & 1 else (a, b_, c_)
                if len(set(tri)) == 3:
                    p["i"].extend(tri)
        if not prims:
            continue
        mesh = {"name": "b%02d_%s" % (b, blk["name"]), "primitives": []}
        for mi, p in prims.items():
            vs = p["v"]
            total += len(p["i"]) // 3
            norms = [unit(v[1]) for v in vs]
            attrs = {"POSITION": g.accessor("f", 5126, "VEC3", [v[0] for v in vs], 34962, minmax=True),
                     "NORMAL": g.accessor("f", 5126, "VEC3", norms, 34962),
                     "TEXCOORD_0": g.accessor("f", 5126, "VEC2", [v[2] for v in vs], 34962),
                     "COLOR_0": g.accessor("f", 5126, "VEC4", [v[3] for v in vs], 34962)}
            if any(c > 1.0 for v in vs for c in v[6]):      # brighter than glTF's colours go: as the game has them (BRIGHT)
                attrs[BRIGHT] = g.accessor("f", 5126, "VEC4", [v[6] for v in vs], 34962)
            if m.samples:
                attrs["JOINTS_0"] = g.accessor("B", 5121, "VEC4", [v[4] for v in vs], 34962)
                attrs["WEIGHTS_0"] = g.accessor("f", 5126, "VEC4", [v[5] for v in vs], 34962)
            big = len(vs) > 65535
            ind = g.accessor("I" if big else "H", 5125 if big else 5123, "SCALAR", p["i"], 34963)
            mesh["primitives"].append({"attributes": attrs, "indices": ind, "material": mi})
            if nkeys:
                mesh["primitives"][-1]["targets"] = [
                    {"COLOR_0": g.accessor("f", 5126, "VEC4", [v[7][key] for v in vs], 34962)} if blk["colour_keys"] else
                    {"POSITION": g.accessor("f", 5126, "VEC3", [v[7][key][0] for v in vs], 34962, minmax=True),
                     "NORMAL": g.accessor("f", 5126, "VEC3", [v[7][key][1] for v in vs], 34962)} for key in range(nkeys)]
        if nkeys:
            mesh["weights"] = [0.0] * nkeys
            mesh["extras"] = {"targetNames": ["shape%d" % (key + 1) for key in range(nkeys)]}
        doc["meshes"].append(mesh)
        if m.samples:
            doc["nodes"].append({"name": mesh["name"], "mesh": len(doc["meshes"]) - 1, "skin": 0})
        else:           # in its own space, placed by its matrix
            doc["nodes"].append({"name": mesh["name"], "mesh": len(doc["meshes"]) - 1, "matrix": [round(x, 7) for x in place]})
        doc["scenes"][0]["nodes"].append(len(doc["nodes"]) - 1)
    g.write(out)
    log("%s: %d parts, %d triangles, %d joints, %d pictures" % (out, len(doc["meshes"]), total, m.samples, len(pictures)))
    if morphs:
        log("  %d parts move by shapes (morphs): written as shape keys shape1 ..." % morphs)
    if lost:
        log("  %d vertices name no joint of the skeleton; they are tied to joint j00" % lost)


# ---- glTF in ----

class Gltf:
    """a .glb, or a .gltf with its buffers and pictures beside it or inside"""

    def __init__(self, path):
        data = open(path, "rb").read()
        self.dir = os.path.dirname(os.path.abspath(path))
        self.bins = []
        if data[:4] == b"glTF":
            p, chunks = 12, []
            while p + 8 <= len(data):
                n, kind = struct.unpack_from("<II", data, p)
                chunks.append((kind, data[p + 8:p + 8 + n]))
                p += 8 + n
            glb = [c for k, c in chunks if k == 0x004E4942]
        else:
            chunks, glb = [(0, data)], []
        try:
            self.doc = json.loads(chunks[0][1]) if chunks else None
        except ValueError:
            self.doc = None
        if not isinstance(self.doc, dict):
            raise ValueError("%s is not a glTF file (.glb, or .gltf with its JSON)" % path)
        for i, b in enumerate(self.doc.get("buffers", [])):
            self.bins.append(self.uri(b["uri"]) if "uri" in b else glb[0] if glb else b"")
        self.parent = {}
        for i, n in enumerate(self.doc.get("nodes", [])):
            for c in n.get("children", []):
                self.parent[c] = i
        self.worlds = {}

    def uri(self, u):
        if u.startswith("data:"):
            import base64
            return base64.b64decode(u.split(",", 1)[1])
        from urllib.parse import unquote
        return open(os.path.join(self.dir, unquote(u)), "rb").read()

    def view(self, i):
        v = self.doc["bufferViews"][i]
        o = v.get("byteOffset", 0)
        return self.bins[v["buffer"]][o:o + v["byteLength"]], v.get("byteStride", 0)

    def accessor(self, i):
        a = self.doc["accessors"][i]
        width = {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4, "MAT4": 16}[a["type"]]
        fmt, scale = {5120: ("b", 127.0), 5121: ("B", 255.0), 5122: ("h", 32767.0), 5123: ("H", 65535.0), 5125: ("I", 1.0), 5126: ("f", 1.0)}[a["componentType"]]
        size = struct.calcsize(fmt) * width

        def rows(view, o, count, f=fmt, w=width, values=True):
            data, stride = self.view(view)
            out = []
            for k in range(count):
                r = struct.unpack_from("<%d%s" % (w, f), data, o + (stride or struct.calcsize(f) * w) * k)
                if a.get("normalized") and values:
                    r = tuple(max(-1.0, x / scale) for x in r)
                out.append(r)
            return out
        # (without a bufferView all zeros; sparse: some rows given apart, as Blender writes shape keys)
        out = rows(a["bufferView"], a.get("byteOffset", 0), a["count"]) if "bufferView" in a else [(0.0 if fmt == "f" else 0,) * width] * a["count"]
        if "sparse" in a:
            sp = a["sparse"]
            ix = sp["indices"]
            at = rows(ix["bufferView"], ix.get("byteOffset", 0), sp["count"], {5121: "B", 5123: "H", 5125: "I"}[ix["componentType"]], 1, False)
            for (k,), r in zip(at, rows(sp["values"]["bufferView"], sp["values"].get("byteOffset", 0), sp["count"])):
                out[k] = r
        return out

    def local(self, i):
        n = self.doc["nodes"][i]
        if "matrix" in n:
            return list(n["matrix"])
        x, y, z, w = n.get("rotation", (0, 0, 0, 1))
        sx, sy, sz = n.get("scale", (1, 1, 1))
        tx, ty, tz = n.get("translation", (0, 0, 0))
        r = [1 - 2 * (y * y + z * z), 2 * (x * y + z * w), 2 * (x * z - y * w), 0,
             2 * (x * y - z * w), 1 - 2 * (x * x + z * z), 2 * (y * z + x * w), 0,
             2 * (x * z + y * w), 2 * (y * z - x * w), 1 - 2 * (x * x + y * y), 0]
        return [r[0] * sx, r[1] * sx, r[2] * sx, 0, r[4] * sy, r[5] * sy, r[6] * sy, 0, r[8] * sz, r[9] * sz, r[10] * sz, 0, tx, ty, tz, 1]

    def world(self, i):
        if i not in self.worlds:
            m = self.local(i)
            self.worlds[i] = matmul(self.world(self.parent[i]), m) if i in self.parent else m
        return self.worlds[i]

    def image(self, i):
        im = self.doc["images"][i]
        data = self.view(im["bufferView"])[0] if "bufferView" in im else self.uri(im["uri"])
        return png_read(data)


def apply(m, v, w=1.0):
    return [m[r] * v[0] + m[4 + r] * v[1] + m[8 + r] * v[2] + m[12 + r] * w for r in range(3)]


def near(a, b, eps):
    return all(abs(x - y) <= eps for x, y in zip(a, b))


def triangles(mode, idx):
    if mode == 4:
        return [tuple(idx[k:k + 3]) for k in range(0, len(idx) - 2, 3)]
    if mode == 5:
        return [(idx[k], idx[k + 1], idx[k + 2]) if k % 2 == 0 else (idx[k + 1], idx[k], idx[k + 2]) for k in range(len(idx) - 2)]
    if mode == 6:
        return [(idx[0], idx[k], idx[k + 1]) for k in range(1, len(idx) - 1)]
    return []


# ---- strips and the VIF code of a part ----

MAX_BATCH = 33         # vertices in one batch: the most the disc's models have (what the VU1 program's buffer is laid out for)
MAX_BATCH_TWO = 17     # ... for the specular and shiny programs, which write two strips: from the upper buffer (qw 366 + 0xf3)
                       # more would run into the bone matrices at qw 732 (the disc's models keep these at 17)
MAX_JOINTS = 30        # joints one part names besides its own matrix: nmlPacketAddParts compares 31 ids to keep the last part's


def stripify(tris):
    """triangle strips (lists of vertex numbers) covering the triangles, each turning as the game's do (ParseMesh)"""
    edges = {}
    for t, (a, b, c) in enumerate(tris):
        for e in ((a, b), (b, c), (c, a)):
            edges.setdefault(e, []).append(t)
    used = [False] * len(tris)

    def grow(s, taken):
        while True:
            e = (s[-2], s[-1]) if len(s) % 2 == 0 else (s[-1], s[-2])
            nxt = next((t for t in edges.get(e, ()) if not used[t] and t not in taken), None)
            if nxt is None:
                return s, taken
            taken.add(nxt)
            s.append(next(v for v in tris[nxt] if v not in e))
    out = []
    for start in range(len(tris)):
        if used[start]:
            continue
        used[start] = True
        a, b, c = tris[start]
        # the third vertex ends the first triangle: (c, a, b) turns as (a, b, c); of its three turns, the one that goes on longest
        s, taken = max((grow(r, set()) for r in ([a, b, c], [b, c, a], [c, a, b])), key=lambda st: len(st[0]))
        for t in taken:
            used[t] = True
        out.append(s)
    return out


def two_strips(material_flags):
    """the material is drawn by a program writing two strips (nml_packet_add.c: 0x1000 the shiny one, 8 without 0x800
    the specular one in two passes)"""
    return bool(material_flags & 0x1000 or material_flags & 0x808 == 8)


def batches(strips_, most=MAX_BATCH):
    """the strips as batches of at most `most` vertices: one strip each (as on the disc; a batch's header costs less than
    the vertices that would join two), a long one cut where the next goes on with its last two"""
    out = []
    for s in strips_:
        pos = 0
        while pos < len(s):
            cur = [] if pos == 0 else [s[pos - 2], s[pos - 1]] if pos % 2 == 0 else [s[pos - 2], s[pos - 2], s[pos - 1]]
            take = s[pos:pos + most - len(cur)]
            out.append(cur + take)
            pos += len(take)
    return out


def fbits(x):
    return struct.unpack("<I", struct.pack("<f", x))[0]


SKIN, RIGID, BLEND = 1, 3, 5     # a part's kind (its record's flags & 7): the program that draws it (nml_packet_add.c, slot 2, 3, 4)


def kind_for(verts, was):
    """the part's kind: the disc's part's own where its vertices allow it, else the least that holds them"""
    most = max(sum(j is not None for j in v[4]) for v in verts)
    need = RIGID if most == 1 else BLEND if most == 2 else SKIN
    return was if (was, need) in ((SKIN, BLEND), (SKIN, RIGID), (BLEND, RIGID)) or was == need else need


def shape(v, key):
    """a vertex's shape `key` (0 the first, its own place, normal and colour; past the file's last: that one)"""
    return (v[0], v[1], v[3]) if not key or not v[6] else v[6][min(key, len(v[6])) - 1]


KEYS_ROOM = 1 + 6 * MAX_BATCH    # a batch's quadwords, its shapes with it: no more than the disc's largest batches take


def keys_most(most, keys, colours):
    """the most vertices of a batch with `keys` shapes past the first"""
    if not keys:
        return most
    room = (KEYS_ROOM - 1) // (6 + (keys + 1) * (1 if colours else 2))
    if room < 4:
        raise ValueError("a part moves by too many shapes to be written (%d)" % keys)
    return min(most, room)


def encode_keys(vs, keys, colours, second):
    """a batch's shapes (shapes_of), unpacked after its streams: per vertex keys+1 places with S, then as many normals
    with `second` (T, or 0 where the strip's second stream holds no normals); or the colours"""
    n = len(vs)
    rows = [shape(v, k)[2] for v in vs for k in range(keys + 1)] if colours else \
        [tuple(shape(v, k)[0]) + (v[2][0],) for v in vs for k in range(keys + 1)] + \
        [tuple(shape(v, k)[1]) + (second(v),) for v in vs for k in range(keys + 1)]
    w = [0x6C008000 | (len(rows) & 0xFF) << 16 | (1 + 6 * n)]
    for r in rows:
        w += [fbits(x) for x in r]
    return w


def encode(verts, seq, kind, keys=0, colours=False):
    """one batch as the disc's parts have it (VU1 set 2): header, P, N; C; then B, W for skin_lit; B alone for blend_lit
    (two bones, their weights in its z, w) and rigid_lit (one bone, in its x); then its shapes"""
    n = len(seq)
    vs = [verts[i] for i in seq]
    w = [0x01000101, 0x6C008000 | (1 + 2 * n) << 16, n | 0x8000, n // 4 + 1, 0, keys]
    for v in vs:
        w += [fbits(v[0][0]), fbits(v[0][1]), fbits(v[0][2]), fbits(v[2][0])]
    for v in vs:
        w += [fbits(v[1][0]), fbits(v[1][1]), fbits(v[1][2]), fbits(v[2][1])]
    w.append(0x6C008000 | n << 16 | (1 + 2 * n))
    for v in vs:
        w += [fbits(c) for c in v[3]]
    if kind == RIGID:
        w.append(0x6C008000 | n << 16 | (1 + 4 * n))
        for v in vs:
            w += [BONE0 + 4 * v[4][0], 0, 0, 0]
    elif kind == BLEND:              # (one bone: named twice, as the disc's are)
        w.append(0x6C008000 | n << 16 | (1 + 4 * n))
        for v in vs:
            b = v[4]
            w += [BONE0 + 4 * b[0], BONE0 + 4 * (b[1] if b[1] is not None else b[0]), fbits(v[5][0]), fbits(v[5][1])]
    else:
        w.append(0x6C008000 | (2 * n) << 16 | (1 + 4 * n))
        for v in vs:
            w += [BONE0 + 4 * k if k is not None else 0 for k in v[4]]
        for v in vs:
            w += [fbits(x) for x in v[5]]
    if keys:
        w += encode_keys(vs, keys, colours, lambda v: v[2][1])
    w.append(0x17000000)
    return w


OTHER_AREA = 0xE00      # a part's register batches name each picture twice: in the texture area, and this much lower (the
                        # header 05e8 kicks the second when qw 967's w is set)


def register_batch(t0, cl, disc_geo):
    """a batch that sets a part's picture (CLAMP, TEX0 twice), as the disc's parts have them between their strips; with the
    fog and colour constants of the part's own first such batch where it has one"""
    def area(v, base):
        pal = v >> 20 & 63 in (T8, T4)
        return v & ~(0x3FFF | 0x3FFF << 37) | (v & 0x3FFF) + base | ((v >> 37 & 0x3FFF) + base if pal else v >> 37 & 0x3FFF) << 37
    consts = None
    for code, at in vif_codes(disc_geo):
        if code >> 24 & 0x7F == 0x6C and code >> 16 & 0xFF == 9 and u32(disc_geo, at + 4) == 0x4000 and u32(disc_geo, at + 8) == 0x4000:
            consts = struct.unpack_from("<16I", disc_geo, at + 16 * 5)
            break
    a, b = area(t0, AREA), area(t0, AREA - OTHER_AREA)
    w = [0x01000101, 0x6C008000 | (9 if consts else 5) << 16, 0x8003, 0x4000, 0x4000 if consts else 0, 0,
         0x8002, 0x10000000, 0xE, 0, cl & 0xFFFFFFFF, cl >> 32, 0x08, 0, a & 0xFFFFFFFF, a >> 32, 0x06, 0, b & 0xFFFFFFFF, b >> 32, 0x06, 0]
    return w + list(consts or ()) + [0x17000000]


def vif_codes(geo):
    """each VIF code of a part and where its data starts"""
    i, end = 0, len(geo) // 4
    while i < end:
        code = u32(geo, 4 * i)
        i += 1
        cmd, num = code >> 24 & 0x7F, code >> 16 & 0xFF or 256
        yield code, 4 * i
        if cmd >= 0x60:
            vn, vl = cmd >> 2 & 3, cmd & 3
            i += (num * (2 if vn == 3 and vl == 3 else (4 >> vl) * (vn + 1)) + 3) // 4
        elif cmd == 0x20:
            i += 1
        elif cmd in (0x30, 0x31):
            i += 4
        elif cmd == 0x4A:
            i += num * 2
        elif cmd in (0x50, 0x51):
            i += (code & 0xFFFF or 65536) * 4


def same_shape(m, b, sections, back, keys=0):
    """the file's part b is the disc's first shape of it, unchanged (its places and uv; and its shapes 1 .. keys, where
    the file has shape keys): the disc's part is kept as it is, with the shapes it moves by"""
    colours = m.block(b)["colour_keys"]

    def key(pos, uv, more=()):      # (to a thousandth, as port/runtime/mods_glb.c has it)
        return (tuple(math.floor(x * 1000 + 0.5) for x in pos), math.floor(uv[0] * 1000 + 0.5), math.floor(uv[1] * 1000 + 0.5),
                tuple(tuple(math.floor(x * 1000 + 0.5) for x in val) for val in more))
    disc, pics = set(), set()
    for vs, t0, cl, ks, shp in strips(m, m.block(b))[0]:
        su, sv = uv_scale(t0, cl) if m.block(b)["matfl"] & 1 and t0 else (1.0, 1.0)
        for k, v in enumerate(vs):
            more = [(shp[k][min(s, ks)] if colours else shp[k][min(s, ks)][0]) if ks else (v[3] if colours else v[0]) for s in range(1, keys + 1)]
            disc.add(key(v[0], (v[2][0] * su, v[2][1] * sv), more))
        pics.add(texture_key(t0, cl) if m.block(b)["matfl"] & 1 and t0 else None)
    def ours_key(pic):
        if pic and pic[0] == "new":
            return "new"
        return texture_key(pic[1], pic[2]) if pic and pic[1] else None
    if any(ours_key(pic) not in pics for pic, _ in sections):
        return False
    ours = {key(apply(back, v[0]), v[2], [shape(v, s)[2] if colours else apply(back, shape(v, s)[0]) for s in range(1, keys + 1)])
            for _, tris in sections for t in tris for v in t}
    return ours == disc


def plain_default(material_flags):
    """the layout of a part without joints that has no batch on the disc to copy (plain_layout): integer colours for
    the unlit programs (material 0x10: the 0170 header turns them into floats), floats for the lit"""
    return {"ints": bool(material_flags & 0x10), "second": "normal", "facing": True, "y0": False, "indexed": False, "keys": False}


def nearest_normal(nrm):
    if not NORMALS:
        raise ValueError("the disc's program (SLUS_204.69) was not read: its table of normals is needed for this map's parts")
    return max(range(len(NORMALS)), key=lambda k: sum(a * b for a, b in zip(NORMALS[k], nrm)))


def encode0(verts, seq, lay, keys=0, colours=False):
    """one batch of a part without joints, laid out as the disc's part has its (plain_layout) and in its unpack formats:
    the header and P (w = S); T in the next stream's w (its xyz a normal, a number into NORMALS, T again or 0); C as
    bytes or floats; the facing normals of the strip's triangles; then its shapes"""
    n = len(seq)
    vs = [verts[i] for i in seq]
    w = [0x01000101, 0x6C008000 | (1 + n) << 16, n | 0x8000, 0 if lay["y0"] else n // 4 + 1, 0, keys]
    for v in vs:
        w += [fbits(v[0][0]), fbits(v[0][1]), fbits(v[0][2]), fbits(v[2][0])]
    if lay["second"] in ("copy", "index"):
        w.append(0x60008000 | n << 16 | (1 + n))                    # V1-32: T in all four
        w += [fbits(v[2][1]) for v in vs]
        if lay["second"] == "index":                                 # V1-8 into xyz, w kept (MASK)
            w += [0x20000000, 0xC0C0C0C0, 0x72008000 | n << 16 | (1 + n)]
            nums = bytes(nearest_normal(v[1]) for v in vs)
            nums += b"\0" * (-len(nums) % 4)
            w += list(struct.unpack("<%dI" % (len(nums) // 4), nums))
    else:
        w.append(0x6C008000 | n << 16 | (1 + n))
        for v in vs:
            nrm = v[1] if lay["second"] == "normal" else (0.0, 0.0, 0.0)
            w += [fbits(nrm[0]), fbits(nrm[1]), fbits(nrm[2]), fbits(v[2][1])]
    if lay["ints"]:                                                  # V4-8 unsigned
        w.append(0x6E00C000 | n << 16 | (1 + 2 * n))
        w += [struct.unpack("<I", bytes(min(255, max(0, round(c))) for c in v[3]))[0] for v in vs]
    else:
        w.append(0x6C008000 | n << 16 | (1 + 2 * n))
        for v in vs:
            w += [fbits(c) for c in v[3]]
    if lay["facing"]:                                                # V3-32
        w.append(0x68008000 | n << 16 | (1 + 3 * n))
        for x in face_normals([v[0] for v in vs]):
            w += [fbits(c) for c in x]
    if keys:
        w += encode_keys(vs, keys, colours, lambda v: 0.0)
    w.append(0x17000000)
    return w


# ---- a model from glTF ----

SIGN_TAG = 0x7873          # a VIF NOP's immediate in an upload this tool added ('xs'), the next NOP's names the model


def name_tag(name):
    return zlib.crc32(name.upper().encode()) & 0xFFFF


class Uploads:
    """the .xtx's pictures and where in the texture area there is room for more"""

    def __init__(self, xtx, model, disc=None):
        """xtx without what this tool put in it for the model named; disc: the disc's, whose uploads count when xtx has no
        others (some may have made room for pictures before)"""
        self.entries = [e for e in self.read(xtx) if e[4] != name_tag(model)]       # (wd, h, dbp, data with its 32 bytes in front, tag)
        plain_ = [e for e in self.entries if e[4] is None]
        whole = [e for e in self.read(disc) if e[4] is None]
        if len(plain_) < len(whole) and all(e in whole for e in plain_):
            self.entries = whole + [e for e in self.entries if e[4] is not None]

    @staticmethod
    def read(xtx):
        out = []
        if xtx and xtx[:3] == b"XTX":
            n, table = u32(xtx, 8), u32(xtx, 12)
            for k in range(n):
                wd, h, _, dbp, qw, at = struct.unpack_from("<IHHIII", xtx, table + 20 * k)
                data = bytes(xtx[at:at + qw * 16])
                out.append((wd, h, dbp, data, u32(data, 4) if u32(data, 0) == SIGN_TAG else None))
        return out

    def unpack(self):
        """the texture area with the pictures in it, and the blocks each upload writes"""
        self.blocks = []
        v = Vram()
        for wd, h, dbp, data, _ in self.entries:
            w = wd & 0xFFFF
            bw = (w + 63) >> 6 if wd == w else wd >> 16
            v.upload(data[32:], dbp >> 6, bw, w, h, CT32)
            self.blocks.append({address(dbp >> 6, bw, x, y, CT32)[0] >> 8 for y in range(0, h, 8) for x in range(0, w, 8)})
        self.vram = v

    def release(self, needed, log):
        """room where no picture still in use lies (needed): the tool's uploads come after the disc's, so they overwrite
        what the disc's put there; a disc upload left with nothing read is taken out.  Another model's pictures this tool
        put in (a face's) stay"""
        ours = set().union(*[bl for e, bl in zip(self.entries, self.blocks) if e[4] is not None])
        free = set(range(AREA_BLOCKS)) - needed - ours
        if free <= self.free:
            return
        keep = [k for k, e in enumerate(self.entries) if e[4] is not None or self.blocks[k] & needed]
        log("  %d KB of the texture area that neither this model nor its faces read any more are used for new pictures%s" % (
            len(free - self.free) // 4, "" if len(keep) == len(self.entries) else
            "; %d of the disc's uploads are left out" % (len(self.entries) - len(keep))))
        self.entries = [self.entries[k] for k in keep]
        self.blocks = [self.blocks[k] for k in keep]
        self.free = free

    @staticmethod
    def place(free, w, h):
        """the first block of free (a number, a bit for each block) a w x h CT32 picture fits at and what is left, or None"""
        bw = (w + 63) // 64
        shape_ = sum(1 << 32 * (y // 32 * bw + x // 64) + BLOCK32[y % 32 // 8][x % 64 // 8] for y in range(0, h, 8) for x in range(0, w, 8))
        for b in range(AREA_BLOCKS - shape_.bit_length() + 1):
            if free >> b & shape_ == shape_:
                return b, free & ~(shape_ << b)
        return None

    def add(self, model, dbp, w, h, rgba):
        qw = w * h // 4
        head = struct.pack("<4I", SIGN_TAG, name_tag(model), 0, 0x50000000 | (qw + 1)) + struct.pack("<QQ", qw | 1 << 15 | 2 << 58, 0)
        self.entries.append((w | (w + 63) // 64 << 16, h, dbp << 6, head + bytes(rgba), name_tag(model)))

    def write(self, room):
        """the .xtx, in two (Split) when it is bigger than room: the disc's uploads, then each model's, by the models' tags"""
        self.entries.sort(key=lambda e: -1 if e[4] is None else e[4])
        table = 16
        at = (table + 20 * len(self.entries) + 15) & ~15
        out, body = bytearray(), bytearray()
        for wd, h, dbp, data, _ in self.entries:
            out += struct.pack("<IHHIII", wd, h, 0, dbp, len(data) // 16, at + len(body))
            body += data
            body += b"\0" * (-len(body) % 16)
        if at + len(body) <= room:
            head = struct.pack("<4I", 0x585458, at + len(body), len(self.entries), table)
            return Split(bytes(head + out + b"\0" * (at - table - len(out)) + body))
        head = struct.pack("<4I", 0x585458, at, len(self.entries), table)
        return Split(bytes(head + out + b"\0" * (at - table - len(out))), bytes(body),
                     [table + 20 * k + 16 for k in range(len(self.entries))])


def footprint(t0, cl):
    """the blocks of the texture area a TEX0 and CLAMP read: the picture's window and its colour table"""
    t = tex0(t0)
    x0, y0, w, h, _, _ = window(t, clamp(cl))
    tbw = max(1, t["tbw"])
    bx, by = {T4: (32, 16), T8: (16, 16), CT16: (16, 8)}.get(t["psm"], (8, 8))
    out = {address(t["tbp"], tbw, x, y, t["psm"])[0] >> 8 for y in range(y0 // by * by, y0 + h, by) for x in range(x0 // bx * bx, x0 + w, bx)}
    if t["psm"] in (T8, T4):
        cw, ch = (16, 16) if t["psm"] == T8 else (8, 2)
        out |= {address(t["cbp"], 1, x, y, t["cpsm"] if t["cpsm"] == CT16 else CT32)[0] >> 8 for y in range(0, ch, 8) for x in range(0, cw, 8)}
    return {b for b in out if b < AREA_BLOCKS}


def regs_picture(regs, t0, cl):
    """the picture (TEX0, CLAMP) a register batch changes to (its second TEX0 is for the other area)"""
    for reg, val in regs:
        if reg == 0x08:
            cl = val
        elif reg == 0x06 and AREA <= val & 0x3FFF < AREA + AREA_BLOCKS:
            t0 = relative(val)
    return t0, cl


def reads(m):
    """the blocks of the texture area a model reads: each part's picture and those its register batches change to"""
    seen = set()
    for blk in map(m.block, range(m.nblocks)):
        t0, cl = blk["tex0"], blk["clamp"]
        seen.add((t0, cl))
        for b in vif_batches(blk["geo"]):
            if b[0] == "regs":
                t0, cl = regs_picture(b[1], t0, cl)
            else:
                seen.add((t0, cl))
    return set().union(*[footprint(t0, cl) for t0, cl in seen if t0])


def pow2(x, most):
    """the side of 8, 16 ... most pixels nearest to x"""
    return min(most, max(8, 1 << round(math.log2(max(1, x)))))


def resize(w, h, rgba, nw, nh):
    """a picture at another size: the average of the pixels each new one covers (or the nearest, larger)"""
    if (nw, nh) == (w, h):
        return bytes(rgba)
    out = bytearray(4 * nw * nh)
    for y in range(nh):
        y0, y1 = y * h // nh, max(y * h // nh + 1, (y + 1) * h // nh)
        for x in range(nw):
            x0, x1 = x * w // nw, max(x * w // nw + 1, (x + 1) * w // nw)
            s = [0, 0, 0, 0]
            for yy in range(y0, y1):
                for xx in range(x0, x1):
                    o = 4 * (yy * w + xx)
                    for c in range(4):
                        s[c] += rgba[o + c]
            k = (y1 - y0) * (x1 - x0)
            out[4 * (y * nw + x):4 * (y * nw + x) + 4] = bytes((s[c] + k // 2) // k for c in range(4))
    return bytes(out)


def import_model(m, name, path, up, log=print, others=None, room_only=None):
    """the .lex of a glTF model put in the place of model m, as a Split, and whether it has new pictures: these are put in
    up, the Uploads of its .xtx.  others: the blocks of the texture area other models need of it (a body's faces), when
    the disc's pictures nobody reads may make room for new ones (None: none may).  room_only: a face's, the blocks its new
    pictures may lie in, free on every body it is shown on; up is then one of those bodies', left with the new ones alone"""
    gl = Gltf(path)
    doc = gl.doc
    nodes = doc.get("nodes", [])
    inv = m.inverse_binds()
    gworld = [inverse(list(x)) for x in inv]
    errors = []

    # which of the file's nodes are the model's joints: by name (j00, j01 ...) or, for a skin of as many joints, in order
    joint_of = {}
    for i, nd in enumerate(nodes):
        mm = re.match(r"j(\d+)$", nd.get("name", ""))
        if mm and int(mm.group(1)) < m.samples:
            joint_of[i] = int(mm.group(1))
    if not joint_of:
        for sk in doc.get("skins", []):
            if len(sk["joints"]) == m.samples:
                joint_of = {n: k for k, n in enumerate(sk["joints"])}
                log("  the skeleton's joints have other names; they are taken in order")
                break

    def game_joint(i):
        while i is not None and i not in joint_of:
            i = gl.parent.get(i)
        return joint_of.get(i) if i is not None else None
    moved = [j for i, j in joint_of.items() if not near(gl.world(i)[12:15], gworld[j][12:15], 0.01)]
    if moved:
        log("  joints %s are not where the model's are (more than 1 cm off); the game moves its own joints, so what hangs "
            "on them is drawn as far off" % ", ".join("j%02d" % j for j in sorted(moved)))
    strangers = set()

    # the textures: kept where a picture is the disc's own, else new pictures in free room of the texture area
    up.unpack()
    own_reads = reads(m) if room_only is not None else None
    pictures = {}               # material -> ("keep", tex0, clamp) / ("new", tex0, clamp) / None (no texture)
    used = {pr.get("material") for nd in nodes if "mesh" in nd for pr in doc["meshes"][nd["mesh"]]["primitives"]}
    for mi, mat in enumerate(doc.get("materials", [])):
        tex = mat.get("pbrMetallicRoughness", {}).get("baseColorTexture")
        if mi not in used or not tex:
            km = re.match(r"t0{16}_([0-9a-f]{11})$", re.sub(r"\.\d+$", "", mat.get("name", "")))
            pictures[mi] = ("keep", 0, int(km.group(1), 16)) if km and not tex else None
            continue
        t = doc["textures"][tex["index"]]
        w, h, rgba = gl.image(t["source"])
        key = re.sub(r"\.\d+$", "", mat.get("name", ""))
        km = re.match(r"t([0-9a-f]{16})_([0-9a-f]{11})$", key)
        if km:
            t0, cl = int(km.group(1), 16), int(km.group(2), 16)
            if own_reads is None or footprint(t0, cl) <= own_reads:     # (a face's own are on every body it is shown on, no others)
                ow, oh, orgba, _, _ = picture(up.vram, t0, cl)
                if (ow, oh) == (w, h) and bytes(orgba) == bytes(rgba):
                    pictures[mi] = ("keep", t0, cl)
                    continue
        smp = doc.get("samplers", [])[t["sampler"]] if "sampler" in t else {}
        pictures[mi] = ["new", w, h, rgba, smp.get("wrapS", 10497) != 33071, smp.get("wrapT", 10497) != 33071, mat.get("name", "material %d" % mi)]
    news = [mi for mi, p in pictures.items() if p and p[0] == "new"]
    if news and others is None and room_only is None:
        raise ValueError("the game loads no pictures with this model, so its materials can have none")
    if news:
        # the blocks still read: the disc's pictures this model keeps, and what the others need
        needed = set(others or ()).union(*[footprint(*p[1:]) for p in pictures.values() if p and p[0] == "keep" and p[1]])
        up.free = (set(range(AREA_BLOCKS)) - up.vram.used if room_only is None else set(room_only)) - needed
        if room_only is not None:
            up.entries, others = [], None
        sizes = {mi: [pow2(pictures[mi][1], 512), pow2(pictures[mi][2], 512)] for mi in news}
        while True:
            free = sum(1 << b for b in up.free)
            spots = {}
            for mi in sorted(news, key=lambda k: -sizes[k][0] * sizes[k][1]):
                got = up.place(free, *sizes[mi])
                if got is None:
                    break
                spots[mi], free = got
            if len(spots) == len(news):
                break
            if others is not None:      # once, before any picture is made smaller: the disc's no longer read
                up.release(needed, log)
                others = None
                continue
            big = max(news, key=lambda k: sizes[k][0] * sizes[k][1])
            if sizes[big] == [8, 8]:
                raise ValueError("no room for the pictures in the model's texture area")
            sizes[big] = [max(8, sizes[big][0] // 2), max(8, sizes[big][1] // 2)] if sizes[big][0] == sizes[big][1] else \
                [max(8, sizes[big][0] // 2), sizes[big][1]] if sizes[big][0] > sizes[big][1] else [sizes[big][0], max(8, sizes[big][1] // 2)]
        copies = []             # (size, the small copy, what it is made of)
        for mi in news:
            _, w, h, rgba, ru, rv, mname = pictures[mi]
            nw, nh = sizes[mi]
            if (nw, nh) != (w, h):
                log("  picture of %s: %dx%d is drawn at %dx%d (%s)" % (mname, w, h, nw, nh,
                    "sides of 2, 4 ... 512 pixels" if nw >= min(w, 512) and nh >= min(h, 512) else "the texture area is full"))
            px = bytearray(resize(w, h, rgba, nw, nh))
            for i in range(3, len(px), 4):
                px[i] = (px[i] + 1) // 2
            # the new engine tells pictures by their small copies: one the same as another picture's gets a texel changed a little
            mat = doc["materials"][mi]
            pbr = mat["pbrMetallicRoughness"]
            made_of = [doc["textures"][pbr["baseColorTexture"]["index"]]["source"]] + [
                t["index"] if t else -1 for t in (mat.get("normalTexture"), pbr.get("metallicRoughnessTexture"))]
            for k in range(nw * nh):
                if not any(c[0] == (nw, nh) and c[1] == px and c[2] != made_of for c in copies):
                    break
                px[4 * k] ^= 1
            copies.append(((nw, nh), px, made_of))
            up.add(name, spots[mi], nw, nh, px)
            tw, th = nw.bit_length() - 1, nh.bit_length() - 1
            t0 = spots[mi] | max(1, nw // 64) << 14 | tw << 26 | th << 30 | 1 << 34
            pictures[mi] = ("new", t0, (0 if ru else 1) | (0 if rv else 1) << 2)

    # the triangles, by part of the disc's model (named bNN_...) and material
    groups = {}
    for ni, nd in enumerate(nodes):
        if "mesh" not in nd:
            continue
        mesh = doc["meshes"][nd["mesh"]]
        label = nd.get("name") or mesh.get("name") or "mesh %d" % nd["mesh"]
        bm = re.match(r"b(\d+)_", label) or re.match(r"b(\d+)_", mesh.get("name", ""))
        tb = int(bm.group(1)) if bm and int(bm.group(1)) < m.nblocks else None
        skin = doc["skins"][nd["skin"]] if "skin" in nd and m.samples else None
        rigid = None
        if "skin" in nd and not m.samples:
            log("  %s: the model has no joints; its skin is not used, the part stands where its object is" % label)
        if skin is None and m.samples:
            rigid = game_joint(ni)
            if rigid is None:
                errors.append("%s has no skin and hangs on no joint: give it the skeleton's vertex groups, or parent it to a joint (bone)" % label)
                continue
        binds = None
        if skin:
            ibm = gl.accessor(skin["inverseBindMatrices"]) if "inverseBindMatrices" in skin else [tuple(inverse([1.0 if r == c else 0.0 for c in range(4) for r in range(4)]))] * len(skin["joints"])
            binds = [matmul(gl.world(jn), list(ibm[k])) for k, jn in enumerate(skin["joints"])]
            ident = [1.0 if r == c else 0.0 for c in range(4) for r in range(4)]
            if all(near(b, ident, 1e-4) for b in binds):
                binds = None
            wm = None
        else:
            wm = gl.world(ni)
        for pr in mesh["primitives"]:
            at = pr["attributes"]
            if "POSITION" not in at:
                continue
            P = gl.accessor(at["POSITION"])
            N = gl.accessor(at["NORMAL"]) if "NORMAL" in at else None
            T = gl.accessor(at["TEXCOORD_0"]) if "TEXCOORD_0" in at else [(0.0, 0.0)] * len(P)
            C = gl.accessor(at["COLOR_0"]) if "COLOR_0" in at else None
            if C and BRIGHT in at:
                C = [x if all(abs(min(1.0, b) - a) < 0.003 for a, b in zip(c, x)) else c for c, x in zip(C, gl.accessor(at[BRIGHT]))]
            mi = pr.get("material")
            mat = doc["materials"][mi] if mi is not None else {}
            factor = mat.get("pbrMetallicRoughness", {}).get("baseColorFactor", [1, 1, 1, 1])
            Js, Ws = [], []
            for s in range(4):
                if "JOINTS_%d" % s in at and "WEIGHTS_%d" % s in at:
                    Js.append(gl.accessor(at["JOINTS_%d" % s]))
                    Ws.append(gl.accessor(at["WEIGHTS_%d" % s]))
            if skin and not Js:
                errors.append("%s has a skin but no joints on its vertices" % label)
                continue
            # the shape keys (morph targets): what each adds to the places, normals and colours
            targets = [[gl.accessor(t[a]) if a in t else None for a in ("POSITION", "NORMAL", "COLOR_0")] for t in pr.get("targets", [])]
            idx = [i[0] for i in gl.accessor(pr["indices"])] if "indices" in pr else list(range(len(P)))
            tris = triangles(pr.get("mode", 4), idx)
            if not tris:
                continue
            given = N is not None
            if N is None:
                N = [[0.0, 0.0, 0.0] for _ in P]
                for a, b, c in tris:
                    e1 = [P[b][k] - P[a][k] for k in range(3)]
                    e2 = [P[c][k] - P[a][k] for k in range(3)]
                    fn = (e1[1] * e2[2] - e1[2] * e2[1], e1[2] * e2[0] - e1[0] * e2[2], e1[0] * e2[1] - e1[1] * e2[0])
                    for v in (a, b, c):
                        for k in range(3):
                            N[v][k] += fn[k]
            verts = []
            many = 0
            for v in range(len(P)):
                weights = {}
                if skin:
                    for js, ws in zip(Js, Ws):
                        for jk, wk in zip(js[v], ws[v]):
                            if wk <= 0:
                                continue
                            node = skin["joints"][int(jk)]
                            g = game_joint(node)
                            if node not in joint_of:
                                strangers.add(nodes[node].get("name", "node %d" % node))
                            if g is None:
                                g = 0
                            weights[g] = weights.get(g, 0.0) + wk
                    if binds:
                        tot = [0.0] * 16
                        for js, ws in zip(Js, Ws):
                            for jk, wk in zip(js[v], ws[v]):
                                if wk > 0:
                                    b = binds[int(jk)]
                                    tot = [x + wk * y for x, y in zip(tot, b)]
                        s = sum(sum(ws[v]) for ws in Ws) or 1.0
                        bm_ = [x / s for x in tot]
                    else:
                        bm_ = None
                elif m.samples:
                    weights = {rigid: 1.0}
                    bm_ = wm
                else:
                    bm_ = wm
                if not weights and m.samples:
                    weights = {0: 1.0}
                top = sorted(weights.items(), key=lambda kv: -kv[1])
                top = top[:1] + [jw for jw in top[1:] if jw[1] >= 0.01]        # (a joint of less than 1% moves nothing one sees)
                if len(top) > 4:
                    many += 1
                    top = top[:4]
                s = sum(w_ for _, w_ in top) or 1.0
                pos, nrm = list(P[v]), list(N[v])
                if bm_:
                    pos, nrm = apply(bm_, pos), apply(bm_, nrm, 0.0)
                ln = math.sqrt(sum(x * x for x in nrm)) or 1.0
                col0 = C[v] if C else (1.0, 1.0, 1.0, 1.0)
                col = [min(2.0, max(0.0, (col0[k] if k < len(col0) else 1.0) * factor[k])) * 128.0 for k in range(4)]
                shapes = []
                for tp, tn, tc in targets:
                    sp = [P[v][k] + (tp[v][k] if tp else 0.0) for k in range(3)]
                    sn = [N[v][k] + (tn[v][k] if tn and given else 0.0) for k in range(3)]
                    if bm_:
                        sp, sn = apply(bm_, sp), apply(bm_, sn, 0.0)
                    sl = math.sqrt(sum(x * x for x in sn)) or 1.0
                    sc = [min(2.0, max(0.0, ((col0[k] if k < len(col0) else 1.0) + (tc[v][k] if tc and k < len(tc[v]) else 0.0)) * factor[k])) * 128.0
                          for k in range(4)]
                    shapes.append((tuple(sp), tuple(x / sl for x in sn), tuple(sc)))
                verts.append((pos, [x / ln for x in nrm], T[v][:2], col, [j for j, _ in top], [w_ / s for _, w_ in top], tuple(shapes)))
            if many:
                log("  %s: %d vertices hang on more than four joints; the four strongest are kept" % (label, many))
            g = groups.setdefault((tb, mi), {"label": label, "tris": []})
            for a, b, c in tris:
                if len({a, b, c}) == 3:
                    g["tris"].append((verts[a], verts[b], verts[c]))
    if strangers:
        log("  joints the game does not have (%s): their vertices go to the nearest of the model's joints above them; the game moves only its own" % ", ".join(sorted(strangers)))
    if errors:
        for e in errors:
            log("  " + e)
    if not groups:
        raise ValueError("nothing to draw: no mesh of the file could be used")

    # parts: each group cut where it would name more than MAX_JOINTS joints
    blocks = {b: [] for b in range(m.nblocks)}
    extra, plain = [], {}
    tri_total = 0
    for (tb, mi), g in groups.items():
        pic = pictures.get(mi) if mi is not None else None
        base = tb
        if base is None:
            js = {}
            for t in g["tris"]:
                for v in t:
                    if v[4]:
                        js[v[4][0]] = js.get(v[4][0], 0) + 1
            if js:
                main = max(js, key=js.get)
                cands = [b for b in range(m.nblocks) if m.comb0 + 1 + main in m.block(b)["ids"]]
            else:       # (no joints: any part drawn with a picture, or without, as this one is)
                cands = [b for b in range(m.nblocks) if bool(m.block(b)["matfl"] & 1) == (pic is not None)]
            base = next((b for b in cands if m.block(b)["matfl"] & 1), cands[0] if cands else 0)
            log("  %s is a new part; it is drawn as part %d (%s) is" % (g["label"], base, m.block(base)["name"]))
        if not m.block(base)["flags"] & 7:
            plain.setdefault(base, []).append((pic, g["tris"]))
            tri_total += len(g["tris"])
            continue
        chunks, cur, cj = [], [], set()
        for t in g["tris"]:
            tj = {j for v in t for j in v[4]}
            if len(cj | tj) > MAX_JOINTS:
                chunks.append((cur, cj))
                cur, cj = [], set()
            cur.append(t)
            cj |= tj
        if cur:
            chunks.append((cur, cj))
        for tris, js in chunks:
            tri_total += len(tris)
            part = (base, [(pic, tris)], sorted(js))
            if tb is not None and not blocks[tb]:
                blocks[tb].append(part)
            else:
                extra.append(part)
    for b, sections in plain.items():
        # a part without joints keeps all its pictures, one after another (register batches, as the disc's parts change
        # theirs); the record's own first. One drawn without a picture is a part of its own.
        own = texture_key(m.block(b)["tex0"], m.block(b)["clamp"])
        textured = sorted((sc for sc in sections if sc[0]), key=lambda sc: texture_key(sc[0][1], sc[0][2]) != own)
        bare = [t for pic, tris in sections if not pic for t in tris]
        for part in ([(b, textured, [])] if textured else []) + ([(b, [(None, bare)], [])] if bare else []):
            (blocks[b] if not blocks[b] else extra).append(part)
    out_blocks = [(b, blocks[b][0] if blocks[b] else None) for b in range(m.nblocks)] + [(p[0], p) for p in extra]
    return write_lex(m, out_blocks, tri_total, log), bool(news)


def radius(ctr, hi):
    """the distance of the bounds' corner from their centre, summed in order (math.dist adds otherwise)"""
    return math.sqrt(sum((a - b) * (a - b) for a, b in zip(ctr, hi)))


def write_lex(m, out_blocks, tri_total, log):
    lex = m.lex
    first = min(m.blocks)
    last = m.blocks.index(max(m.blocks))
    lo = m.block(last)
    tail_at = lo["at"] + i32(lex, lo["at"] + 0x24) + i32(lex, lo["at"] + 0x28)
    rows = i32(lex, 0xA0)                       # some maps: 16 bytes for each part after the last part's geometry
    if rows and rows != tail_at:
        raise ValueError("this model has a table of its parts where the tool does not expect it; it is not written")
    tail = lex[tail_at + (16 * m.nblocks if rows else 0):]     # then the name the game looks for (nmlModelLexDataCheck)
    if i32(lex, 0x6C):
        raise ValueError("this model keeps its own pictures inside the .lex; the tool does not write such a model yet")
    nb = len(out_blocks)
    table = b"".join(lex[rows + 16 * b:rows + 16 * b + 16] for b, _ in out_blocks) if rows else b""  # (a new part: its base's)
    mid_at = min(i32(lex, o) for o in range(0x50, 0x70, 4) if 0xB0 <= i32(lex, o) <= first)
    shift = max(0, (0xB0 + 4 * nb + 15 & ~15) - mid_at)
    head = bytearray(lex[:0xB0])
    for o in range(0x50, 0x70, 4):
        if mid_at <= i32(lex, o) <= first:
            struct.pack_into("<i", head, o, i32(lex, o) + shift)
    struct.pack_into("<i", head, 0x44, nb)
    struct.pack_into("<i", head, 0x4C, tri_total)
    body = bytearray(head) + b"\0" * (mid_at + shift - 0xB0) + lex[mid_at:first]
    body += b"\0" * (-len(body) % 16)
    lo_all, hi_all = [1e30] * 3, [-1e30] * 3
    parts = []
    for b, part in out_blocks:
        rec = bytearray(lex[m.blocks[b]:m.blocks[b] + 0x190])
        geo = []
        if part:
            _, sections, js = part
            ids = m.block(b)["ids"]
            plain = not u32(rec, 0x20) & 7
            back = IDENT
            if plain:           # drawn with the disc's part's matrix: the vertices into its space, their joints not named
                back = inverse(m.part_matrix(ids))
                lay = plain_layout(m.block(b)) or plain_default(u32(rec, 0xC0))
                if lay["indexed"]:
                    raise ValueError("part %d (%s) takes its positions from a table (VU1 program 0418); the tool cannot write those"
                                     % (b, m.block(b)["name"]))
            keys = max([s[3] for s in strips(m, m.block(b))[0]] + [0])     # the shapes the game moves the part by, past the first
            colours = m.block(b)["colour_keys"]
            shaped = max([len(v[6]) for _, tris in sections for t in tris for v in t] + [0])    # the file's shape keys
            if keys:
                if same_shape(m, b, sections, back, keys if shaped else 0):     # its shapes kept: the disc's part as it is
                    parts.append((rec, m.block(b)["geo"] + b"\0" * (-len(m.block(b)["geo"]) % 16)))
                    pts = [v[0] for _, tris in sections for t in tris for v in t]
                    lo_all = [min([a] + [p[k] for p in pts]) for k, a in enumerate(lo_all)]
                    hi_all = [max([a] + [p[k] for p in pts]) for k, a in enumerate(hi_all)]
                    continue
                if not shaped:
                    log("  part %d (%s) moves by shapes on the disc (an eye, a room's moving part); changed and without shape keys, "
                        "it keeps its first shape" % (b, m.block(b)["name"]))
                    keys = 0
                elif shaped > keys:
                    log("  part %d (%s): the game moves it by %d shape key%s; the file's first %s written" % (
                        b, m.block(b)["name"], keys, "s" if keys > 1 else "", "are" if keys > 1 else "is"))
            elif shaped:
                log("  part %d (%s) does not move by shapes in the game; its shape keys are left out" % (b, m.block(b)["name"]))
            if plain:
                js = []
            elif not set(m.comb0 + 1 + j for j in js) <= set(ids[1:]):   # (the disc's part's list where it holds them all)
                ids = [ids[0]] + [m.comb0 + 1 + j for j in js]
            slot = {j: ids.index(m.comb0 + 1 + j, 1) for j in js}
            most = keys_most(MAX_BATCH_TWO if two_strips(u32(rec, 0xC0)) else MAX_BATCH, keys, colours)
            pts = []
            for si, (pic, tris) in enumerate(sections):
                if pic is None:
                    t0, cl, su, sv = 0, 0, 1.0, 1.0
                    struct.pack_into("<I", rec, 0xC0, u32(rec, 0xC0) & ~1)
                else:
                    t0, cl = pic[1], pic[2]
                    su, sv = (1.0, 1.0) if pic[0] == "new" else uv_scale(t0, cl)
                    t0 = t0 & ~(7 << 61) | 1 << 61  # CLD 1 (palette loaded with it), as the disc's records have it
                    struct.pack_into("<I", rec, 0xC0, u32(rec, 0xC0) | 1)
                    if not struct.unpack_from("<Q", rec, 0x128)[0]:
                        struct.pack_into("<Q", rec, 0x128, 0x60)
                if si == 0:
                    struct.pack_into("<Q", rec, 0x120, t0)
                    struct.pack_into("<Q", rec, 0x130, cl)
                else:
                    geo += register_batch(t0, cl, m.block(b)["geo"])
                pts += [v[0] for t in tris for v in t]
                if keys and not colours:     # (the bounds hold every shape)
                    pts += [shape(v, k)[0] for t in tris for v in t for k in range(1, keys + 1)]
                if plain:
                    tris = [[(apply(back, v[0]), apply(back, v[1], 0.0), v[2], v[3], (), (),
                              tuple((apply(back, p_), apply(back, n_, 0.0), c_) for p_, n_, c_ in v[6])) for v in t] for t in tris]
                index, verts, tri_idx = {}, [], []
                for t in tris:
                    tri = []
                    for v in t:
                        key = (tuple(v[0]), tuple(v[1]), (v[2][0] / su, v[2][1] / sv), tuple(v[3]), tuple(v[4]), tuple(v[5]),
                               tuple((tuple(p_), tuple(n_), tuple(c_)) for p_, n_, c_ in v[6]) if keys else ())
                        if key not in index:
                            index[key] = len(verts)
                            verts.append((key[0], key[1], key[2], key[3], tuple((list(slot[j] for j in key[4]) + [None] * 3)[:4]),
                                          tuple((list(key[5]) + [0.0] * 3)[:4]), key[6]))
                        tri.append(index[key])
                    if len(set(tri)) == 3:      # (two of the file's vertices the same one here: a triangle of no area)
                        tri_idx.append(tuple(tri))
                if plain:
                    kind = 0
                    for seq in batches(stripify(tri_idx), most):
                        geo += encode0(verts, seq, lay, keys, colours)
                else:
                    kind = kind_for(verts, u32(rec, 0x20) & 7)
                    for seq in batches(stripify(tri_idx), most):
                        geo += encode(verts, seq, kind, keys, colours)
            lo_all = [min([a] + [p[k] for p in pts]) for k, a in enumerate(lo_all)]
            hi_all = [max([a] + [p[k] for p in pts]) for k, a in enumerate(hi_all)]
            if plain:           # (the part's bounds in its own space, as the game tests them with its matrix)
                pts = [apply(back, p) for p in pts]
            lo_ = [min(p[k] for p in pts) for k in range(3)]
            hi_ = [max(p[k] for p in pts) for k in range(3)]
            ctr = [(a + b_) / 2 for a, b_ in zip(lo_, hi_)]
            struct.pack_into("<4f4f4f", rec, 0x70, *hi_, 1.0, *lo_, 1.0, *ctr, radius(ctr, hi_))
            struct.pack_into("<I", rec, 0x20, u32(rec, 0x20) & ~7 | kind)
            struct.pack_into("<32H", rec, 0x30, *(ids + [0] * (32 - len(ids))))     # (ending with a 0; the bounds follow)
        geo += [0] * (-len(geo) % 4)
        parts.append((rec, struct.pack("<%dI" % len(geo), *geo)))
    ctr = [(a + b_) / 2 for a, b_ in zip(lo_all, hi_all)]
    struct.pack_into("<4f4f4f", body, 0x70, *hi_all, 0.0, *lo_all, 0.0, *ctr, radius(ctr, hi_all))
    size = len(body) + sum(0x190 + len(g) for _, g in parts) + len(tail)
    if size <= len(lex):
        # as the disc's: each part's record with its geometry after it
        for k, (rec, g) in enumerate(parts):
            struct.pack_into("<i", body, 0xB0 + 4 * k, len(body))
            struct.pack_into("<ii", rec, 0x24, 0x190, len(g))
            body += rec + g
        if table:
            struct.pack_into("<i", body, 0xA0, len(body))
        body += table + tail
        log("  %d parts, %d triangles, %d bytes (the disc's: %d)" % (nb, tri_total, len(body), len(lex)))
        return Split(bytes(body))
    # more than the room the game keeps for it: the records here, the geometry in the rest (Split)
    at = len(body) + 0x190 * len(parts)
    rest, fix = bytearray(), []
    for k, (rec, g) in enumerate(parts):
        struct.pack_into("<i", body, 0xB0 + 4 * k, len(body))
        struct.pack_into("<ii", rec, 0x24, at + len(rest) - len(body), len(g))
        fix.append(len(body) + 0x24)
        body += rec
        rest += g
    if table:
        struct.pack_into("<i", body, 0xA0, at + len(rest))
        fix.append(0xA0)
    rest += table + tail
    log("  %d parts, %d triangles, %d bytes, of them %d in the game's room (the disc's file: %d)" % (
        nb, tri_total, len(body) + len(rest), len(body), len(lex)))
    return Split(bytes(body), bytes(rest), fix)


class Split:
    """a file the game is handed in two when it is bigger than the room it keeps for the disc's: the first part (headers,
    records) goes there, the rest (geometry, pictures) into the port's own memory (port/runtime/mods_game.c rest_open).
    fix: the places in the first part of offsets that reach into the rest as if it came right after the first."""

    def __init__(self, first, rest=b"", fix=()):
        self.first, self.rest, self.fix = first, rest, list(fix)

    @staticmethod
    def read(data, parts=False):
        """a file as one again (its offsets already reach the rest as if right after the first part), or as a Split"""
        if data[-8:] != b"XSGRELOC":
            return Split(data) if parts else data
        first, n = struct.unpack_from("<II", data, len(data) - 16)
        end = len(data) - 16 - 4 * n
        if parts:
            return Split(data[:first], data[first:end], struct.unpack_from("<%dI" % n, data, end))
        return data[:end]

    def file(self):
        if not self.rest:
            return self.first
        return self.first + self.rest + struct.pack("<%dI" % len(self.fix), *self.fix) + \
            struct.pack("<II", len(self.first), len(self.fix)) + b"XSGRELOC"


# ---- the disc ----

MODEL_TABLE, FACE_TABLE = 0x00365DB0, 0x003663E8     # model, faceTbl (config/symbols/main.txt): the models by number, the faces' numbers
FACE_ROOM = 512                 # the most blocks a face's new pictures get: a quarter of the texture area


class Faces:
    """which face the game shows on which body (src/main/res_get_path.c RES_GetMdlFileName, id | 0x10000), and the part of the
    texture area each face's new pictures go into"""

    def __init__(self, disc):
        self.disc = disc
        self.pairs = []         # (a body's .lex, its face's), as the disc spells them
        self.known = {}         # a .lex -> the blocks it reads
        read = program(disc)
        if not read:
            return

        def word(at):
            return struct.unpack("<I", read(at, 4))[0]

        def text(at):
            return read(at, 200).split(b"\0")[0].decode("latin-1")

        def converted(i):
            at = FACE_TABLE
            while struct.unpack("<H", read(at + 4, 2))[0]:
                if struct.unpack("<H", read(at + 6, 2))[0] == i & 0x7F00:
                    return struct.unpack("<H", read(word(at) + 2 * (i & 0xFF), 2))[0] or i
                at += 8
            return i
        names = {}              # a model's number -> its folder and names
        top = MODEL_TABLE
        while word(top):
            sub = word(top + 4)
            while word(sub):
                one = word(sub + 4)
                while word(one):
                    names[(top - MODEL_TABLE) // 12 << 12 | (sub - word(top + 4)) // 12 << 8 | (one - word(sub + 4)) // 4 + 1] = (
                        text(word(top + 8)) + text(word(sub + 8)), text(word(one)))
                    one += 4
                sub += 12
            top += 12
        have = {p.lower(): p for p in disc.files}
        for i, (folder, name) in names.items():
            face = names.get(converted(i))
            if not face:
                continue
            pair = [have.get(x) or have.get("data\\" + x) for x in (
                (folder + (name.split(",", 1)[1] if name[:1] == "+" else name) + ".lex").lower(),
                (face[0] + face[1].lstrip("+").split(",")[0] + "_face.lex").lower())]
            if all(pair) and tuple(pair) not in self.pairs:
                self.pairs.append(tuple(pair))

    def of(self, body):
        """the faces shown on a body"""
        return [f for b, f in self.pairs if b == body]

    def bodies(self, face):
        """the bodies a face is shown on; one the game's table does not have: the body it is named after"""
        out = [b for b, f in self.pairs if f == face]
        own = face[:face.lower().rfind("_face")] + ".lex"
        out.sort(key=lambda b: b.lower() != own.lower())            # (that one first)
        return out or [p for p in self.disc.files if p.lower() == own.lower()]

    def reads(self, lex):
        if lex not in self.known:
            self.known[lex] = reads(Model(self.disc.get(lex)))
        return self.known[lex]

    def room(self, face):
        """the blocks for a face's new pictures: from the top of the texture area down, those that none of its bodies and no
        other face shown on these reads, shared with these faces.  It depends on the disc alone, so that a face and its
        bodies, made apart or by different mods, agree"""
        bodies = self.bodies(face)
        others = {f for b in bodies for f in self.of(b)} - {face}
        free = set(range(AREA_BLOCKS)).difference(*[self.reads(p) for p in bodies + sorted(others)])
        n = min(FACE_ROOM, len(free) // (1 + len(others)))
        for f in others:
            if f.lower() < face.lower():
                free -= self.room(f)
        return set(sorted(free, reverse=True)[:n])


def find_file(disc, path, ext):
    """the disc's file of a .lex's name with another ending, or None"""
    return next((q for q in disc.files if q.lower() == path[:-4].lower() + ext), None)


def model_files(disc, name, body=None, faces=None):
    """the .lex, .jnt and .xtx of a model and their paths; a face's pictures are in its body's .xtx (src/main/look_at_player.c):
    body's, else those of the first body it is shown on (faces.bodies)"""
    path = xsg_files.lookup(disc, name + ".lex")
    if body and "_FACE" not in path.upper():
        raise ValueError("a body is given only for a face (a model whose name ends in _face)")
    jnt, xtx = find_file(disc, path, ".jnt"), find_file(disc, path, ".xtx")
    if not xtx and "_FACE" in path.upper():
        owners = [xsg_files.lookup(disc, body + ".lex")] if body else (faces or Faces(disc)).bodies(path)
        xtx = next(filter(None, (find_file(disc, p, ".xtx") for p in owners)), None)
    if not NORMALS:
        NORMALS[:] = normal_table(disc)
    return {"lex": disc.get(path), "jnt": jnt and disc.get(jnt), "xtx": xtx and disc.get(xtx), "lex_path": path, "xtx_path": xtx}


def faces_need(faces, mod, body):
    """the blocks of a body's texture area its faces need: what each reads, on the disc and as the mod has it, and the room
    for its new pictures.  A body leaves them alone though the mod has no such face: another mod may"""
    out = set()
    for f in faces.of(body):
        out |= faces.reads(f) | faces.room(f)
        mine = mod_path(mod, f)
        if os.path.exists(mine):
            out |= reads(Model(Split.read(open(mine, "rb").read())))
    return out


def mod_path(mod, path):
    """where a mod's file stands for the disc's (port/docs/MODS.md: files/, without data\\)"""
    parts = path.split("\\")
    if parts[0].upper() == "DATA":
        parts = parts[1:]
    return os.path.join(mod, "files", *[p.lower() for p in parts])


PACKS = "yamamoto\\pc\\"      # a fight's characters: each a pack of its .lex, .xtx, .jnt, face .lex and face .jnt


def write_packs(disc, mod, log=print):
    """the fights' packs of characters (PACKS) again, with the mod's files in place of those of the disc they hold"""
    ours = {}               # the disc's bytes of each of the mod's model files -> the mod's
    for p in disc.files:
        if p.upper().endswith((".LEX", ".XTX", ".JNT")) and os.path.exists(mod_path(mod, p)):
            ours[disc.get(p)] = Split.read(open(mod_path(mod, p), "rb").read(), True)
    for pack in sorted(p for p in disc.files if p.lower().startswith(PACKS) or p.lower().startswith("data\\" + PACKS)):
        if not pack.lower().endswith(".bin"):
            continue
        data = disc.get(pack)
        n = u32(data, 0)
        if not 0 < n < 16:
            continue
        offs = [u32(data, 8 + 4 * k) for k in range(n)] + [len(data)]
        parts = [ours.get(data[a:b]) or Split(data[a:b]) for a, b in zip(offs, offs[1:])]
        out = mod_path(mod, pack)
        if not any(data[a:b] in ours for a, b in zip(offs, offs[1:])):
            continue
        first = bytearray((8 + 4 * n + 15) & ~15)
        at = []
        for sp in parts:
            at.append(len(first))
            first += sp.first + b"\0" * (-len(sp.first) % 16)
        rest, fix = bytearray(), []
        for sp, e in zip(parts, at):
            # an offset to this part's rest reached it right after the part's first; now the rest is after the pack's first
            move = len(first) + len(rest) - (e + len(sp.first))
            for f in sp.fix:
                struct.pack_into("<i", first, e + f, i32(first, e + f) + move)
                fix.append(e + f)
            rest += sp.rest + b"\0" * (-len(sp.rest) % 16)
        struct.pack_into("<II", first, 0, n, len(first) + (0 if fix else len(rest)))
        struct.pack_into("<%dI" % n, first, 8, *at)
        os.makedirs(os.path.dirname(out), exist_ok=True)
        with open(out, "wb") as o:
            o.write(Split(bytes(first), bytes(rest), fix).file() if fix else bytes(first + rest))
        log("  " + out)


def plain(e):
    """an error as a sentence: what a damaged or unusual file makes the tool trip over"""
    if isinstance(e, KeyError):
        return "the file has no %s where glTF puts one" % e
    if isinstance(e, IndexError):
        return "the file names an item (node, mesh, accessor, picture ...) it does not have"
    if isinstance(e, (TypeError, AttributeError, struct.error, RecursionError)):
        return "the file is damaged or not laid out as glTF says (%s)" % e
    return str(e) or type(e).__name__


def main(argv):
    try:
        run(argv)
    except (ValueError, KeyError, IndexError, TypeError, AttributeError, OSError, struct.error, zlib.error, RecursionError) as e:
        sys.exit("  not done: %s" % plain(e))


def run(argv):
    if len(argv) < 3:
        sys.exit(__doc__)
    cmd, disc = argv[1], xsg_files.Disc(argv[2])
    if cmd == "list":
        pat = (argv[3] if len(argv) > 3 else "*").upper()
        pat = pat if pat.endswith(".LEX") or pat.endswith("*") else pat + ".LEX"
        for p in sorted(disc.files):
            if p.upper().endswith(".LEX") and fnmatch.fnmatchcase(p.upper(), pat):
                print(p[:-4])
    elif cmd == "export" and len(argv) in (5, 6):
        f = model_files(disc, argv[3], argv[5] if len(argv) == 6 else None)
        export(Model(f["lex"], f["jnt"], f["xtx"]), argv[4])
    elif cmd == "import" and len(argv) in (6, 7):
        faces = Faces(disc)
        f = model_files(disc, argv[3], argv[6] if len(argv) == 7 else None, faces)
        mod, path = argv[5], f["lex_path"]
        name = path[:-4]

        def pictures(xtx):
            """an .xtx as the mod has it, else the disc's; the pictures put in before for other models (faces) stay"""
            mine = mod_path(mod, xtx)
            return Uploads(Split.read(open(mine, "rb").read()) if os.path.exists(mine) else disc.get(xtx), name, disc.get(xtx))
        print("%s <- %s" % (path, argv[4]))
        face = bool(f["xtx_path"]) and f["xtx_path"][:-4].lower() != name.lower()
        try:
            up = pictures(f["xtx_path"]) if f["xtx_path"] else Uploads(None, name)
            lex, new = import_model(Model(f["lex"], f["jnt"], f["xtx"]), name, argv[4], up,
                                    others=faces_need(faces, mod, path) if f["xtx_path"] and not face else None,
                                    room_only=faces.room(path) if face else None)
        except (ValueError, KeyError, IndexError, TypeError, AttributeError, OSError, struct.error, zlib.error, RecursionError) as e:
            sys.exit("  not written: %s" % plain(e))
        # the .xtx its pictures go into: its own, or a face's: that of every body it is shown on
        written = {mod_path(mod, path): lex}
        for x in filter(None, (find_file(disc, b, ".xtx") for b in faces.bodies(path))) if face else [f["xtx_path"]] if new and f["xtx_path"] else []:
            to = up
            if face:
                to = pictures(x)
                to.entries += up.entries if new else []
            if new or os.path.exists(mod_path(mod, x)):
                written[mod_path(mod, x)] = to.write(len(disc.get(x)))
        for out, data in written.items():
            os.makedirs(os.path.dirname(out), exist_ok=True)
            with open(out, "wb") as o:
                o.write(data.file())
            print("  " + out)
        write_packs(disc, mod)
        ini = os.path.join(mod, "mod.ini")
        if not os.path.exists(ini):
            with open(ini, "w") as o:
                o.write("[mod]\nname = %s\nauthor =\nversion = 1.0\ndescription = New models.\n" % os.path.basename(os.path.abspath(mod)))
    else:
        sys.exit(__doc__)


if __name__ == "__main__":
    main(sys.argv)
