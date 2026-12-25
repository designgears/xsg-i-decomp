"""What the player sees outside the menus, as data: the block the game publishes for xsg-gpu (port/runtime/hud_shared.h),
read from the running game.  The layout is taken from the header itself.

    see = Hud(g).read()     {"text": {...}, "battle": {...}, ...}: the parts on the screen now, each as nested dicts
"""
import os
import re
import struct

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", "..", ".."))
HEADER = os.path.join(ROOT, "port", "runtime", "hud_shared.h")
BUILT = os.path.join(os.environ.get("XSG_WIN_DIR", ""), "hud_shared.h")     # a copy kept beside a build, for when the header has gone on
FRESH = 4                   # vblanks a part stays on the screen after it was last published
GLYPHS = {c: n for c, n in enumerate("CIRCLE CROSS SQUARE TRIANGLE L1 R1 L2 R2 START SELECT UP DOWN LEFT RIGHT DPAD LSTICK RSTICK".split(), 0xE001)}


class Header:
    """The enums and structs of a header made of the sized integers, char arrays and structs of them."""

    def __init__(self, path):
        src = re.sub(r"/\*.*?\*/", "", open(path, encoding="utf-8").read(), flags=re.S)
        self.const, self.types = {}, {"int32_t": ("i", 4), "uint32_t": ("I", 4), "int16_t": ("h", 2), "uint16_t": ("H", 2), "uint8_t": ("B", 1),
                                    "float": ("f", 4)}
        for n, v in re.findall(r"#define (\w+) (\d+)\s", src):
            self.const[n] = int(v)
        for body in re.findall(r"enum \{(.*?)\};", src, re.S):
            k = -1
            for item in filter(str.strip, body.split(",")):
                n, _, v = item.partition("=")
                # a number, or arithmetic on the names before it (HUD_CA_PICTURES + 16): our own header, so eval is safe
                k = eval(v, {"__builtins__": {}}, self.const) if v.strip() else k + 1
                self.const[n.strip()] = k
        for body, name in re.findall(r"typedef struct \{(.*?)\n\} (\w+);", src, re.S):
            self.types[name] = self.struct(body)

    def struct(self, body):
        fields, at, wide = [], 0, 1
        body = re.sub(r"struct \{([^}]*)\}\s*(\w+)", lambda m: self.inner(m[1], m[2]), body)
        for decl in filter(str.strip, body.split(";")):
            decl = " ".join(decl.replace("volatile", "").split())
            kind, rest = decl.split(" ", 1)
            for one in rest.split(","):
                name, *dims = re.findall(r"\w+", one)
                dims = [int(d) if d.isdigit() else self.const[d] for d in dims]
                if kind == "char":
                    size, count = dims[-1], dims[:-1]
                    typ = ("s", size)
                else:
                    typ, count = self.types[kind], dims
                    size = typ[1]
                n = 1
                for d in count:
                    n *= d
                need = 1 if kind == "char" else size if isinstance(typ[0], str) else 4
                at = -(-at // need) * need
                wide = max(wide, need)
                fields.append((name, typ, count, at))
                at += size * n
        return fields, -(-at // wide) * wide

    def inner(self, body, name):
        self.types["_" + name] = self.struct(body)
        return f"_{name} {name}"

    def read(self, typ, raw, at=0):
        form, size = typ
        if form == "s":
            return raw[at:at + size].split(b"\0")[0].decode("utf-8", "replace")
        if isinstance(form, str):
            return struct.unpack_from("<" + form, raw, at)[0]
        return {n: self.array(t, c, raw, at + o) for n, t, c, o in form}

    def array(self, typ, count, raw, at):
        if not count:
            return self.read(typ, raw, at)
        step = typ[1]
        for d in count[1:]:
            step *= d
        return [self.array(typ, count[1:], raw, at + i * step) for i in range(count[0])]


class Hud:
    def __init__(self, g):
        self.g, self.h = g, Header(BUILT if os.path.exists(BUILT) else HEADER)
        ipc = open(os.path.join(ROOT, "port", "runtime", "gpu_ipc.h"), encoding="utf-8").read()
        self.off = int(re.search(r"#define XSG_GPU_HUD_OFF (\d+)u", ipc)[1])
        self.parts = [(n, t, o) for n, t, c, o in self.h.types["HudShared"][0] if isinstance(t[0], list) and t[0][0][0] == "h"]
        self.size = self.h.types["HudShared"][1]
        self.shm = None

    def base(self):
        if not self.shm:
            sym = next(k for k in self.g.sym.addr if re.fullmatch(r".*xsggpu.*3shmE", k))
            self.shm = self.g.u32(sym)
        return self.shm + self.off if self.shm else 0

    def raw(self):
        b = self.base()
        return b"".join(self.g.peek(b + i, min(0x8000, self.size - i)) for i in range(0, self.size, 0x8000)) if b else b""

    def read(self):
        """The parts published within the last vblanks."""
        g, b = self.g, self.base()
        out = {}
        if not b:
            return out
        now = g.u32("xsg_frame")
        for name, typ, off in self.parts:
            seq, frame = struct.unpack("<2I", g.peek(b + off, 8))
            if frame and now - frame <= FRESH:
                raw = b"".join(g.peek(b + off + i, min(0x8000, typ[1] - i)) for i in range(0, typ[1], 0x8000))
                out[name] = self.h.read(typ, raw)
        return out

    def look(self, part, *names):
        """A few plain fields of one part (None when it is not on the screen), for what is asked many times in a fight: the
        whole of the battle part is some thousand values."""
        g, b = self.g, self.base()
        if not b:
            return None
        typ, off = next((t, o) for n, t, o in self.parts if n == part)
        frame, = struct.unpack("<I", g.peek(b + off + 4, 4))
        if not frame or g.u32("xsg_frame") - frame > FRESH:
            return None
        at = {n: (t, o) for n, t, c, o in typ[0] if not c}
        return tuple(self.h.read(at[n][0], g.peek(b + off + at[n][1], at[n][0][1])) for n in names)


def plain(s):
    """A text with its buttons spelled out"""
    return "".join(f"[{GLYPHS[ord(c)]}]" if ord(c) in GLYPHS else c for c in s)
