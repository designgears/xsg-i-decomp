"""The lockstep controller (xsgagent.py) for the Windows build: launch, drive and photograph the game.

    from wingame import WinGame
    with WinGame.room("menu_items", ui="modern") as g:    # headless, own settings and memory card
        g.shot("items.png")                                # the finished picture, UI included
        g.press("DOWN")

Every run writes its own settings.ini and log under .work/runs/<name>, so the player's settings and
memory card are never touched.  XSG_WIN_DIR names the folder with xsg.exe (default .work/out), which
also holds xsg.sym (nm of the unstripped xsg.dll: the DLL's base is fixed, so its addresses are final).
"""
import ctypes
import msvcrt
import os
import re
import shutil
import socket
import struct
import subprocess
import sys
import threading
import time

import xsgagent
from xsgagent import ROOT, mask_of

WIN = os.environ.get("XSG_WIN_DIR", os.path.join(ROOT, ".work", "out"))
RUNS = os.path.join(ROOT, ".work", "runs")
ISO = os.environ.get("XSG_ISO_PATH", "")
if not ISO and os.path.exists(os.path.join(ROOT, ".work", "iso.txt")):
    ISO = open(os.path.join(ROOT, ".work", "iso.txt"), encoding="utf-8").read().strip()


sys.path.insert(0, os.path.join(ROOT, ".work", "tools"))
from lock import hold as _hold   # .work/tools/lock.py: first come, first served

RUN_SLOTS = 5


def _cap_memory(gb):
    """No process of a test, this one and the games it starts, may take more than gb: a tool that ran away once
    took all the memory of the PC, and everything else on it stood still.  Python then gets a MemoryError.
    And the games end with the script that started them, however it ends."""
    k = ctypes.windll.kernel32
    k.CreateJobObjectW.restype = k.GetCurrentProcess.restype = ctypes.c_void_p
    info = (ctypes.c_uint64 * 18)()                         # JOBOBJECT_EXTENDED_LIMIT_INFORMATION, 64 bit
    ctypes.cast(info, ctypes.POINTER(ctypes.c_uint32))[4] = 0x100 | 0x2000     # LimitFlags: PROCESS_MEMORY, KILL_ON_JOB_CLOSE
    info[14] = int(gb * (1 << 30))                          # ProcessMemoryLimit
    job = ctypes.c_void_p(k.CreateJobObjectW(None, None))
    return bool(k.SetInformationJobObject(job, 9, ctypes.byref(info), ctypes.sizeof(info))
                and k.AssignProcessToJobObject(job, ctypes.c_void_p(k.GetCurrentProcess())))


_cap_memory(float(os.environ.get("XSG_TEST_GB", "8")))


def _slots():
    """How many games may run at once: one while something is full screen (somebody plays), or while memory is
    short; a run needs about 1.3 GB."""
    state = ctypes.c_int(0)
    ctypes.windll.shell32.SHQueryUserNotificationState(ctypes.byref(state))
    m = (ctypes.c_ulonglong * 8)()          # MEMORYSTATUSEX: length + load, total, available, ...
    ctypes.cast(m, ctypes.POINTER(ctypes.c_uint32))[0] = 64
    ctypes.windll.kernel32.GlobalMemoryStatusEx(m)
    if state.value in (2, 3, 4) or m[2] < 4 << 30:
        return 1
    return int(os.environ.get("XSG_TEST_SLOTS", str(RUN_SLOTS)))


def machine_lock(limit=3600):
    """A slot to run a game in, shared by every test on this PC -> (the lock, its number)."""
    held = _hold("run", [f"run{n or ''}" for n in range(RUN_SLOTS)], _slots, limit)
    _end_in_time()
    return held


_timer = None


def _end_in_time():
    """Tests stay short: with a number of seconds in .work/test_seconds.txt a script ends, and its games with it, that long
    after its first game may start.  XSG_TEST_SECONDS says otherwise for one script (0: no limit)."""
    global _timer
    f = os.path.join(ROOT, ".work", "test_seconds.txt")
    n = os.environ.get("XSG_TEST_SECONDS") or (open(f).read().strip() if os.path.exists(f) else "0")
    if _timer or not float(n):
        return

    def end():
        print(f"ended: over the {n} seconds a test may take (.work/test_seconds.txt)", flush=True)
        os._exit(3)
    _timer = threading.Timer(float(n), end)
    _timer.daemon = True
    _timer.start()


BASE = {
    "display": {"ui": "modern", "aspect": "4:3", "widescreen": "1", "present": "mailbox", "window_scale": "2"},
    "renderer": {"gs": "gpu", "native": "1", "native_scale": "2"},
    "game": {"movies": "0", "fps_limit": "60"},
    "audio": {"enabled": "0"},
    "gamepad": {"layout": "xbox"},
    "debug": {"headless": "1", "timeout": "600"},
}


class WinSymbols:
    def __init__(self):
        self.addr = {}
        for line in open(os.path.join(WIN, "xsg.sym")):
            p = line.split()
            if len(p) == 3:
                name = p[2][1:] if p[2].startswith("_") else p[2]
                self.addr.setdefault(name, int(p[0], 16))

    def __getitem__(self, name):
        return self.addr[name]


class WinGame(xsgagent.Game):
    @classmethod
    def start(cls, name, port=47010, mc=None, keep_saves=False, **sections):
        """sections: display={...}, game={...}, ... over BASE.  mc: the memory card folder.  keep_saves: go on
        with the saves an earlier run of this name left (else the title has nothing to continue)."""
        lock, slot = machine_lock()
        port += slot
        d = os.path.join(RUNS, name)
        os.makedirs(d, exist_ok=True)
        ini = {k: dict(v) for k, v in BASE.items()}
        for sec, kv in sections.items():
            ini.setdefault(sec, {}).update({k: str(v) for k, v in kv.items()})
        ini["game"].setdefault("iso", ISO)
        ini["game"].setdefault("memcard_dir", mc or os.path.join(d, "mc0"))
        if not keep_saves:
            shutil.rmtree(os.path.join(d, "saves"), ignore_errors=True)
        ini["game"].setdefault("save_dir", os.path.join(d, "saves"))
        ini["debug"]["agent"] = str(port)
        cfg = os.path.join(d, "settings.ini")
        with open(cfg, "w", encoding="utf-8") as f:
            for sec, kv in ini.items():
                f.write(f"[{sec}]\n" + "".join(f"{k} = {v}\n" for k, v in kv.items()) + "\n")
        # the game writes xsg.log, next to its settings, itself; what it prints besides would land in the middle of it
        log = open(os.path.join(d, "stdout.txt"), "wb")
        flags = 0x08000000 | 0x00000040   # no console window, idle priority (xsg-gpu inherits it)
        proc = subprocess.Popen([os.path.join(WIN, "xsg.exe")], cwd=WIN, env={**os.environ, "XSG_CONFIG": cfg},
                                stdout=log, stderr=subprocess.STDOUT, stdin=subprocess.DEVNULL, creationflags=flags)
        # a test run stays out of the way of whatever else the machine is doing: the last XSG_TEST_CPUS
        # (4) logical processors only; the renderer inherits the mask (0: all of them)
        cpus = int(os.environ.get("XSG_TEST_CPUS", "4"))
        if cpus:
            n = os.cpu_count() or 4
            cpus = min(cpus, n)
            mask = ((1 << cpus) - 1) << max(0, n - cpus * (slot + 1))
            ctypes.windll.kernel32.SetProcessAffinityMask(ctypes.c_void_p(int(proc._handle)), ctypes.c_size_t(mask))
        g = cls(port, proc, os.path.join(d, "xsg.log"), d)
        g.lock = lock
        return g

    @classmethod
    def room(cls, room, ui="modern", port=47010, name=None, **sections):
        """A test room (port/runtime/rooms.c): the title is skipped by the script, then the scene runs."""
        dbg = {"room": room, "skip_events": "jump", "fast_until": "1600"}
        dbg.update(sections.pop("debug", {}))
        disp = {"ui": ui}
        disp.update(sections.pop("display", {}))
        return cls.start(name or f"{room}_{ui}", port=port, debug=dbg, display=disp, **sections)

    def __init__(self, port, proc, log, d):
        self.proc, self.log, self.dir = proc, log, d
        self.sym = WinSymbols()
        self.s = None
        deadline = time.time() + 90
        while time.time() < deadline:
            if proc.poll() is not None:
                raise RuntimeError(f"the game exited with {proc.returncode}; log {log}\n" + self.tail())
            try:
                self.s = socket.create_connection(("127.0.0.1", port), timeout=1)
                break
            except OSError:
                time.sleep(0.1)
        if not self.s:
            self.kill()
            raise RuntimeError(f"no agent on port {port}; log {log}\n" + self.tail())
        self.s.settimeout(120)
        self.f = self.s.makefile("rwb", buffering=0)
        self.frame, self.scene, self.map = 0, "-", "-"
        self._header()
        if "xsg_pm_pages" in self.sym.addr:       # (a build from before it has 11)
            self.CMD = 4 * (2 + self.u32("xsg_pm_pages"))

    def __enter__(self):
        return self

    def __exit__(self, *a):
        self.kill()

    def tail(self, n=25):
        for f in (self.log, os.path.join(self.dir, "stdout.txt")):
            try:
                return "".join(open(f, errors="replace").readlines()[-n:])
            except OSError:
                pass
        return ""

    def kill(self):
        try:
            self.s and self.s.close()
        except OSError:
            pass
        if self.proc.poll() is None:
            self.proc.kill()   # xsg-gpu goes with it (its kill-on-close job)
            self.proc.wait()
        lock, self.lock = getattr(self, "lock", None), None
        if lock:
            lock.close()

    # ---- driving -------------------------------------------------------------------
    def run_to(self, vblank, buttons=0):
        while self.frame < vblank:
            self.step(buttons, n=max(1, min(30, (vblank - self.frame) // 2)))

    def until(self, cond, limit=3600, buttons=0, n=2):
        end = self.frame + limit
        while self.frame < end:
            if cond(self):
                return True
            self.step(buttons, n=n)
        return False

    def tap(self, buttons, hold=4, gap=14):
        for b in buttons.split():
            self.step(b, n=hold)
            self.step(0, n=gap)

    def enter_room(self, pad=None):
        """From boot into the [debug] room's scene, then its pad steps ("+N:BUTTON*COUNT@EVERY", N vblanks
        from the scene start).  rooms.c feeds them to the pad itself only while no controller is connected."""
        for v, b in ((300, "START"), (1100, "START"), (1200, "CIRCLE")):
            self.run_to(v)
            self.step(b, n=4)
        for _ in range(8):          # a busy disc: the logos took longer, and those presses went to them
            if self.until(lambda g: g.u32("xsg_room_frame"), limit=1200):
                break
            if self.scene == "-":   # still the title
                self.step("START", n=4)
                for _ in range(3):  # the opening film may be on: START ends it, and the title comes up after that
                    self.step(0, n=90)
                    self.step("CIRCLE", n=4)
        else:
            raise RuntimeError("the room's scene never started\n" + self.tail())
        at = self.u32("xsg_room_frame")
        for v, b in self.pad_steps(pad if pad is not None else self.room_pad()):
            self.run_to(at + v)
            self.step(b, n=3)
        return self

    def room_pad(self):
        name = self.cfg_value(os.path.join(self.dir, "settings.ini"), "room")
        src = open(os.path.join(ROOT, "port", "runtime", "rooms.c"), encoding="utf-8").read()
        m = re.search(r'\{"' + re.escape(name) + r'", "\w+", (.*?), "', src)
        t = m.group(1) if m else ""
        t = re.sub(r"MENU_PICK\((\d)\)", r'MENU_ROW(\1) ",+900:CIRCLE"', t)
        t = re.sub(r"MENU_ROW\((\d)\)", r'MENU ",+680:DOWN*\1@12,+800:CIRCLE"', t)
        t = t.replace("MENU", '"+600:TRIANGLE"')
        return "".join(re.findall(r'"([^"]*)"', t))

    @staticmethod
    def pad_steps(pad):
        out = []
        for e in filter(None, pad.split(",")):
            m = re.fullmatch(r"\+(\d+):(\w+)(?:\*(\d+))?(?:@(\d+))?", e.strip())
            v, b, n, every = int(m[1]), m[2], int(m[3] or 1), int(m[4] or 20)
            out += [(v + i * every, b) for i in range(n)]
        return sorted(out, key=lambda x: x[0])

    def shot(self, path, wait=30):
        path = os.path.abspath(path).replace("\\", "/")
        os.makedirs(os.path.dirname(path), exist_ok=True)
        if os.path.exists(path):
            os.remove(path)
        self.f.write(f"s {path}\n".encode())
        assert self._line() == "k"
        end = time.time() + wait
        while not os.path.exists(path):
            self.step(0, n=1)
            if time.time() > end:
                raise RuntimeError("no shot: " + path + "\n" + self.tail())
        return path

    # ---- the native PC menu (port/runtime/pcmenu/pm_shared.h) ------------------------
    CMD, CMD_SIZE, REP_SIZE, RING = 4 * (2 + 11), 4 * 10 + 48, 4 * 26 + 256, 32

    def ui(self, *names, gap=3):
        """Buttons of the menu's UI, as pcui.cpp PreviewPress knows them: "ok", "down", "page=3", "mouse=960/540"."""
        for n in names:
            self.f.write(f"u {n}\n".encode())
            assert self._line() == "k"
            self.step(0, n=gap)

    def pm(self, op, *args, text=""):
        """A command straight to the game, past the UI -> (code, the 24 values, the message)."""
        base = self.u32("xsg_pm_shared")
        seq = self.u32(base) + 1
        args = [a - (1 << 32) if a >= 1 << 31 else a for a in args] + [0] * (8 - len(args))
        raw = struct.pack("<Ii8i48s", seq, op, *args, text.encode()[:47])
        self.poke(base + self.CMD + (seq - 1) % self.RING * self.CMD_SIZE, raw)
        self.poke(base, struct.pack("<I", seq))
        for _ in range(600):
            if self.u32(base + 4) >= seq:
                break
            self.step(0, n=1)
        else:
            raise RuntimeError(f"op {op} was not answered\n" + self.tail())
        r = self.peek(base + self.CMD + self.RING * self.CMD_SIZE + (seq - 1) % self.RING * self.REP_SIZE, self.REP_SIZE)
        v = struct.unpack_from("<Ii24i", r)
        assert v[0] == seq, (v[0], seq)
        return v[1], list(v[2:]), r[104:].split(b"\0")[0].decode()

    def pm_screen(self):
        base = self.u32("xsg_pm_shared")
        return self.u32(base + self.CMD + self.RING * (self.CMD_SIZE + self.REP_SIZE)) if base else 0

    def s32(self, a, off=0):
        return struct.unpack("<i", self.peek(self.addr(a) + off, 4))[0]


__all__ = ["WinGame", "mask_of"]
