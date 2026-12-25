"""The controller the older tools talk to (autoplay.Ctl, once a server on a Unix socket), on top of a WinGame in the
same process: nav.py, sneak.py, drill.py and flags.py run on the Windows game with it.

    c = Ctl(g);  nav.go_to(c, x, z)
"""
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))


class Ctl:
    def __init__(self, g):
        self.g = g

    def state(self):
        g = self.g
        return {"frame": g.frame, "scene": g.scene, "map": g.map, "mode": g.mode(), "player": g.player_pos()}

    def raw(self, addr, n):
        """More than the agent answers in one line (agent.c do_peek)."""
        addr = self.g.addr(addr)
        return b"".join(self.g.peek(addr + i, min(0x8000, n - i)) for i in range(0, n, 0x8000))

    def __call__(self, op, **c):
        g = self.g
        if op == "peek":
            return {"hex": self.raw(g.addr(c["addr"]) + c.get("off", 0), c.get("n", 4)).hex()}
        if op == "poke":
            g.poke(g.addr(c["addr"]) + c.get("off", 0), bytes.fromhex(c["hex"]))
            return {"ok": True}
        if op == "sym":
            return {"addr": g.sym.addr.get(c["name"])}
        if op == "shot":
            return {"path": g.shot(c["path"])}
        if op == "step":
            g.step(c.get("buttons", 0), c.get("lx", 128), c.get("ly", 128), c.get("rx", 128), c.get("ry", 128), c.get("n", 1))
        elif op == "press":
            for _ in range(c.get("times", 1)):
                g.press(c["buttons"], c.get("hold", 2), c.get("gap", 4))
        elif op == "idle":
            g.idle(c.get("n", 1))
        elif op != "state":
            raise ValueError(op)
        return self.state()


def flag(g, bit, count=1):
    """A story flag (xgl_flags.c xglFlagsGet: SaveData + 0x74, bit-addressed)."""
    n = (count + (bit & 7) + 7) >> 3
    v = int.from_bytes(g.peek(g.addr("SaveData") + 0x74 + (bit >> 3), n), "little")
    return v >> (bit & 7) & ((1 << count) - 1)


def place(g, x, y, z, angle=None):
    """The player there, now; angle: where she looks (atan2(dx, dz))."""
    me = g.u32("GameLoopState", 4)
    g.poke(me + 0x10, struct.pack("<3f", x, y, z))
    g.poke(me + 0x4C8, bytes(8))        # the floor of her last step (Undulate.c UnduParamInit): with the old one she never walks again
    if angle is not None:
        g.poke(me + 0x54, struct.pack("<f", angle))
        g.poke(me + 0x9E4, struct.pack("<f", angle))        # what it turns to (look_at_player.c)
