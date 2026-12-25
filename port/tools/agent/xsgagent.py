"""Lockstep controller for the PC port ([debug] agent, port/runtime/agent.c).

    from xsgagent import Game
    g = Game.launch("play.ini")          # starts the game on Hyprland workspace 9
    g.step()                             # one pad read with nothing held
    g.press("CIRCLE")                    # hold, then release
    x, y, z = g.player_pos()

The game sends a header at every pad read of port 0 and waits; `step` sends the pad for the
next N reads.  Memory is read by host address (the game is a non-PIE 32-bit executable with the
PS2 memory mapped at the PS2 addresses): `sym` resolves a game global through nm.
"""
import os
import socket
import struct
import subprocess
import time

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", "..", ".."))
BIN = os.path.join(ROOT, "port", "build", "xsg")

BUTTONS = {
    "SELECT": 0x0100, "L3": 0x0200, "R3": 0x0400, "START": 0x0800,
    "UP": 0x1000, "RIGHT": 0x2000, "DOWN": 0x4000, "LEFT": 0x8000,
    "L2": 0x0001, "R2": 0x0002, "L1": 0x0004, "R1": 0x0008,
    "TRIANGLE": 0x0010, "CIRCLE": 0x0020, "CROSS": 0x0040, "SQUARE": 0x0080,
}


def mask_of(buttons):
    if isinstance(buttons, int):
        return buttons
    m = 0
    for b in buttons.replace("|", "+").split("+"):
        b = b.strip().upper()
        if b:
            m |= BUTTONS[b]
    return m


class Symbols:
    def __init__(self, binary=BIN):
        self.addr = {}
        out = subprocess.run(["nm", "-C", "--defined-only", binary], capture_output=True, text=True).stdout
        for line in out.splitlines():
            p = line.split(None, 2)
            if len(p) == 3:
                self.addr.setdefault(p[2], int(p[0], 16))

    def __getitem__(self, name):
        return self.addr[name]


class Link:
    """The connection to the game: lines are read in large pieces (Python's unbuffered file takes one system call a byte, which
    was most of the time a test took) and written at once."""

    def __init__(self, s):
        self.write = s.sendall
        self.readline = s.makefile("rb", buffering=1 << 16).readline


class Game:
    def __init__(self, sock_path, proc=None, log=None):
        self.proc = proc
        self.log = log
        self.sym = Symbols()
        self.s = None
        deadline = time.time() + 120
        while time.time() < deadline:
            try:
                s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
                s.connect(sock_path)
                self.s = s
                break
            except OSError:
                time.sleep(0.2)
        if not self.s:
            raise RuntimeError("the game did not open " + sock_path)
        self.f = Link(self.s)
        self.frame = 0
        self.scene = "-"
        self.map = "-"
        self._header()

    # ---- launching -------------------------------------------------------------------
    @classmethod
    def launch(cls, cfg, sock_path=None, workspace=9):
        """Start the game with XSG_CONFIG=cfg ([debug] agent must name sock_path) on a
        Hyprland workspace, and connect."""
        cfg = os.path.abspath(cfg)
        if sock_path is None:
            sock_path = cls.cfg_value(cfg, "agent")
        if os.path.exists(sock_path):
            os.unlink(sock_path)
        log = cfg + ".log"
        open(log, "w").close()
        cmd = (f"[workspace {workspace} silent] systemd-run --user --scope --quiet -p MemoryMax=4G -p MemorySwapMax=0 -p CPUQuota=400% "
               f"env XSG_CONFIG={cfg} {BIN} > {log} 2>&1")   # capped: never push the desktop into OOM
        # one game at a time: an earlier agent game (any config under .work/agent) goes first
        subprocess.run(["sh", "-c", "for p in $(/srv/projects/xsg-i-decomp/.work/tools/agent_pids.sh); do kill $p; done; sleep 1"])
        # a lockstep game stops answering the compositor between commands: no "not responding" dialog
        subprocess.run(["hyprctl", "eval", "hl.config({ misc = { enable_anr_dialog = false } })"], capture_output=True)
        subprocess.run(["hyprctl", "dispatch", f'hl.dsp.exec_cmd("{cmd}")'], capture_output=True)
        return cls(sock_path, log=log)

    @staticmethod
    def cfg_value(cfg, key):
        for line in open(cfg):
            k, _, v = line.partition("=")
            if k.strip() == key:
                return v.strip()
        raise KeyError(key)

    def shot(self, path):
        """Screenshot of the game window (grim, any workspace)."""
        import json
        cl = json.loads(subprocess.run(["hyprctl", "clients", "-j"], capture_output=True, text=True).stdout)
        w = [c for c in cl if c["class"] == "xsg-gpu"]
        # the agent's own game window (another game may be open): the xsg-gpu whose parent xsg
        # runs with the agent's config
        ours = subprocess.run(["/srv/projects/xsg-i-decomp/.work/tools/agent_pids.sh"],
                              capture_output=True, text=True).stdout.split()
        mine = [c for c in w if str(c["pid"]) in ours]
        w = mine or w
        if not w:
            raise RuntimeError("no game window")
        subprocess.run(["grim", "-T", w[0]["stableId"], path], check=True)
        return path

    def kill(self):
        try:
            self.s.close()
        except OSError:
            pass
        subprocess.run(["pkill", "-f", "port/build/xsg$"], capture_output=True)

    # ---- protocol ------------------------------------------------------------------
    def _line(self):
        l = self.f.readline()
        if not l:
            raise EOFError("the game went away")
        return l.decode().rstrip("\n")

    def _header(self):
        l = self._line()
        p = l.split()
        assert p[0] == "F", l
        self.frame = int(p[1])
        self.scene = p[2]
        self.map = p[3]

    def step(self, buttons=0, lx=128, ly=128, rx=128, ry=128, n=1):
        """Hold the pad for n pad reads, then wait for the next header."""
        self.f.write(f"g {mask_of(buttons):x} {lx} {ly} {rx} {ry} {max(1, n)}\n".encode())
        self._header()

    def press(self, buttons, hold=2, gap=2):
        self.step(buttons, n=hold)
        self.step(0, n=gap)

    def idle(self, n=1):
        self.step(0, n=n)

    def peek(self, addr, n):
        self.f.write(f"p {addr:x} {n}\n".encode())
        l = self._line()
        if l == "e":
            raise MemoryError(f"cannot read {n} bytes at {addr:#x}")
        return bytes.fromhex(l[2:])

    def poke(self, addr, data):
        self.f.write(f"w {addr:x} {data.hex()}\n".encode())
        if self._line() != "k":
            raise MemoryError(f"cannot write at {addr:#x}")

    # ---- typed reads -----------------------------------------------------------------
    def addr(self, a):
        return self.sym[a] if isinstance(a, str) else a

    def u8(self, a, off=0): return self.peek(self.addr(a) + off, 1)[0]
    def u16(self, a, off=0): return struct.unpack("<H", self.peek(self.addr(a) + off, 2))[0]
    def s16(self, a, off=0): return struct.unpack("<h", self.peek(self.addr(a) + off, 2))[0]
    def u32(self, a, off=0): return struct.unpack("<I", self.peek(self.addr(a) + off, 4))[0]
    def f32(self, a, off=0): return struct.unpack("<f", self.peek(self.addr(a) + off, 4))[0]
    def vec(self, a, off=0, n=3): return struct.unpack(f"<{n}f", self.peek(self.addr(a) + off, 4 * n))

    # ---- game state -----------------------------------------------------------------
    def mode(self):
        """GameLoopState.kind: 0 start, 1 pause, 2 field, 3 event (game.c)."""
        return self.u16("GameLoopState", 0x0c)

    def player_pos(self):
        p = self.u32("GameLoopState", 4)
        return self.vec(p, 0x10) if p else None
