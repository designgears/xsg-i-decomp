"""The lockstep controller (xsgagent.py) without a window, on Windows, Linux and the Mac: launch, drive and photograph the game.

    from wingame import WinGame
    with WinGame.room("menu_items", ui="modern") as g:    # headless, own settings and memory card
        g.shot("items.png")                                # the finished picture, UI included
        g.press("DOWN")

Every run writes its own settings.ini and log under .work/runs/<name> (Linux: runs/ in the build folder), so the player's settings and
memory card are never touched; its saves, pictures (screenshots, photo mode), data (mods, the texture dump, achievements) and
settings folders are the run's own as well (data/, config/, home/, pictures/; on Windows APPDATA), the caches .work/run_cache.  XSG_WIN_DIR names the folder with xsg.exe (default .work/out), which
also holds xsg.sym (nm of the unstripped xsg.dll: the DLL's base is fixed, so its addresses are final).
On Linux it names the build folder (port/build/x32, the 64-bit game, when it is built; port/build with XSG_X32=0), and nm reads
xsg itself (the 64-bit game: gen/x32.map).  On the Mac (only the 64-bit game) XSG_WIN_DIR names its folder.
XSG_GAME_EXE starts another program than XSG_WIN_DIR's xsg (a packaged one), with that folder's symbols and runs.
"""
import ctypes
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

WINDOWS = os.name == "nt"
MAC = sys.platform == "darwin"   # the 64-bit game on the Mac (X32.md): no systemd, no processor masks there
# The 64-bit game (port/docs/X32.md) in port/build/x32 when it is built there, as it is the game on Linux; its symbols are
# in gen/x32.map.  XSG_X32=0 the 32-bit one, to compare; XSG_X32=1 insists on the 64-bit one.
X32 = (os.environ["XSG_X32"] != "0" if os.environ.get("XSG_X32") else
       not WINDOWS and os.path.exists(os.path.join(ROOT, "port", "build", "x32", "xsg")))
WIN = os.environ.get("XSG_WIN_DIR", os.path.join(ROOT, ".work", "out") if WINDOWS else
                     os.path.join(ROOT, "port", "build", "x32") if X32 else os.path.join(ROOT, "port", "build"))
RUNS = os.path.join(ROOT, ".work", "runs") if WINDOWS else os.path.join(WIN, "runs")   # of this checkout: several share .work
# the program to start, when it is not WIN's (Linux, the Mac): a packaged one, e.g. the Mac app's Contents/MacOS/xsg, with
# WIN the build it was linked from, for its symbols and the runs (nothing may be written into a signed app)
EXE = os.environ.get("XSG_GAME_EXE") or os.path.join(WIN, "xsg")
ISO = os.environ.get("XSG_ISO_PATH", "")
if not ISO and os.path.exists(os.path.join(ROOT, ".work", "iso.txt")):
    ISO = open(os.path.join(ROOT, ".work", "iso.txt"), encoding="utf-8").read().strip()


sys.path.insert(0, os.path.join(ROOT, ".work", "tools"))
from lock import hold as _hold   # .work/tools/lock.py: first come, first served

RUN_SLOTS = 5 if WINDOWS else 2 if MAC else 8   # the Mac mini is small and shared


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


TEST_GB = float(os.environ.get("XSG_TEST_GB", "8"))
if WINDOWS:
    _cap_memory(TEST_GB)


def _die_with_parent():
    """Linux: the game ends with the script that started it, however that ends."""
    ctypes.CDLL(None).prctl(1, 9)       # PR_SET_PDEATHSIG, SIGKILL


def _slots():
    """How many games may run at once: one while something is full screen (somebody plays), or while memory is
    short; a run needs about 1.3 GB."""
    slots = int(os.environ.get("XSG_TEST_SLOTS", str(RUN_SLOTS)))
    if MAC:
        return slots
    if not WINDOWS:
        free = next(int(l.split()[1]) for l in open("/proc/meminfo") if l.startswith("MemAvailable"))
        return 1 if free < 4 << 20 else slots
    state = ctypes.c_int(0)
    ctypes.windll.shell32.SHQueryUserNotificationState(ctypes.byref(state))
    m = (ctypes.c_ulonglong * 8)()          # MEMORYSTATUSEX: length + load, total, available, ...
    ctypes.cast(m, ctypes.POINTER(ctypes.c_uint32))[0] = 64
    ctypes.windll.kernel32.GlobalMemoryStatusEx(m)
    if state.value in (2, 3, 4) or m[2] < 4 << 30:
        return 1
    return slots


def machine_lock(limit=3600):
    """A slot to run a game in, shared by every test on this PC -> (the lock, its number)."""
    held = _hold("run", [f"run{n or ''}" for n in range(RUN_SLOTS)], _slots, limit)
    _end_in_time()
    return held


_timer = None
_games = set()   # the games this script started and has not ended: the time limit ends them too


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
        for p in list(_games):   # os._exit runs no cleanup, and only Linux ends a child with its parent (prctl)
            try:
                p.kill()
            except OSError:
                pass
        os._exit(3)
    _timer = threading.Timer(float(n), end)
    _timer.daemon = True
    _timer.start()


BASE = {
    "display": {"ui": "modern", "aspect": "4:3", "widescreen": "1", "present": "mailbox", "window_scale": "2"},
    "renderer": {"gs": "gpu", "native_scale": "2", "resolution": "exact"},
    # no scene autosave unless a test asks: a test that loads the newest save would otherwise get the last scene's
    "game": {"movies": "0", "fps_limit": "60", "autosave_scenes": "0"},
    "audio": {"enabled": "0"},
    "gamepad": {"layout": "xbox"},
    # disc_race: every run also looks for disc reads landing over memory in use (port/docs/DISC_RACES.md; its [race]
    # lines are reported at the end, _log_check); about 0.3 % of a core in a fight
    "debug": {"headless": "1", "timeout": "600", "disc_race": "1"},
}


class WinSymbols:
    def __init__(self):
        self.addr = {}
        x32 = os.path.join(WIN, "gen", "x32.map")   # the 64-bit game: offsets in its 4 GB window, which the agent reads
        lines = open(os.path.join(WIN, "xsg.sym")) if WINDOWS else open(x32) if os.path.exists(x32) else subprocess.run(
            ["nm", "--defined-only", os.path.join(WIN, "xsg")], capture_output=True, text=True, check=True).stdout.splitlines()
        for line in lines:
            p = line.split()
            if len(p) == 3:
                name = p[2][1:] if WINDOWS and p[2].startswith("_") else p[2]
                self.addr.setdefault(name, int(p[0], 16))

    def __getitem__(self, name):
        return self.addr[name]


class WinGame(xsgagent.Game):
    @classmethod
    def start(cls, name, port=47010, mc=None, keep_saves=False, fallback_ok=False, **sections):
        """sections: display={...}, game={...}, ... over BASE.  mc: the memory card folder.  keep_saves: go on
        with the saves an earlier run of this name left (else the title has nothing to continue).  fallback_ok: the run
        may go on when the new engine gives way to the PS2 graphics chip (else that is an error at the next step)."""
        lock, slot = machine_lock()
        port += slot
        if not WINDOWS:                   # the game listens on a socket file there
            port = os.path.join(os.environ.get("XDG_RUNTIME_DIR", "/tmp"), f"xsg-agent-{port}.sock")
            if os.path.exists(port):
                os.remove(port)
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
        ini["game"].setdefault("screenshot_dir", os.path.join(d, "pictures"))   # screenshots and photo mode
        ini["game"].setdefault("hints", "0")      # the first-time control hints would lie over a test's pictures
        ini["debug"]["agent"] = str(port)
        cfg = os.path.join(d, "settings.ini")
        with open(cfg, "w", encoding="utf-8") as f:
            for sec, kv in ini.items():
                f.write(f"[{sec}]\n" + "".join(f"{k} = {v}\n" for k, v in kv.items()) + "\n")
        # the game writes xsg.log, next to its settings, itself; what it prints besides would land in the middle of it
        log = open(os.path.join(d, "stdout.txt"), "wb")
        flags = 0x08000000 | 0x00000040   # no console window, idle priority (xsg-gpu inherits it)
        cmd, how = [os.path.join(WIN, "xsg.exe")], {"creationflags": flags}
        if MAC:
            cmd, how = ["nice", "-n", "19", EXE], {}
        elif not WINDOWS:                 # a scope of its own caps the memory; systemd-run becomes the game, so the pid is its
            cmd = ["systemd-run", "--user", "--scope", "--quiet", "-p", f"MemoryMax={TEST_GB:g}G", "-p", "MemorySwapMax=0",
                   "nice", "-n", "19", EXE]
            how = {"preexec_fn": _die_with_parent}
        env = {**os.environ, "XSG_CONFIG": cfg}
        # Never the player's folders: the game finds its data (mods, the texture dump, achievements' login), settings and
        # caches through these names, and HOME behind them.  The run's own folders, the caches shared by the test runs (the
        # Vulkan pipelines take a while); a test may name others before it starts, but only under .work or the runs.
        home = {"XDG_DATA_HOME": os.path.join(d, "data"), "XDG_CONFIG_HOME": os.path.join(d, "config"), "HOME": os.path.join(d, "home"),
                "XDG_CACHE_HOME": os.path.join(ROOT, ".work", "run_cache")}
        if WINDOWS:   # %APPDATA%\xsg the data, %LOCALAPPDATA%\xsg the caches; the shell's Pictures and Saved Games are set above
            home = {"APPDATA": home["XDG_DATA_HOME"], "LOCALAPPDATA": home["XDG_CACHE_HOME"]}
        ours = [os.path.realpath(p) + os.sep for p in (os.path.join(ROOT, ".work"), RUNS)]
        for k, v in home.items():
            if not (os.path.realpath(env.get(k, "/")) + os.sep).startswith(tuple(ours)):
                env[k] = v
            os.makedirs(env[k], exist_ok=True)
        proc = subprocess.Popen(cmd, cwd=WIN, env=env,
                                stdout=log, stderr=subprocess.STDOUT, stdin=subprocess.DEVNULL, **how)
        _games.add(proc)
        # a test run stays out of the way of whatever else the machine is doing: the last XSG_TEST_CPUS
        # (4) logical processors only; the renderer inherits the mask (0: all of them)
        cpus = int(os.environ.get("XSG_TEST_CPUS", "4"))
        if cpus and not MAC:
            n = os.cpu_count() or 4
            cpus = min(cpus, n)
            first = max(0, n - cpus * (slot % (n // cpus) + 1))
            if WINDOWS:
                mask = ((1 << cpus) - 1) << first
                ctypes.windll.kernel32.SetProcessAffinityMask(ctypes.c_void_p(int(proc._handle)), ctypes.c_size_t(mask))
            else:
                os.sched_setaffinity(proc.pid, range(first, first + cpus))
        # (Linux: no xsg.log, the game logs to stderr, which is stdout.txt)
        g = cls(port, proc, os.path.join(d, "xsg.log" if WINDOWS else "stdout.txt"), d)
        g.lock = lock
        g.fallback_ok = fallback_ok or ini.get("debug", {}).get("gpu_crash", "0") not in ("", "0")   # (crashes on purpose)
        return g

    @classmethod
    def room(cls, room, ui="modern", port=47010, name=None, **sections):
        """A test room (port/runtime/rooms.c): enter_room() then presses through the title, and the room's scene runs."""
        with open(os.path.join(ROOT, "port", "runtime", "rooms.c"), encoding="utf-8") as f:
            if f'{{"{room}", "' not in f.read():
                raise ValueError(f"no test room {room!r}: rooms.c lists them by name (battle, field, ...), not by scene")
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
                if WINDOWS:
                    self.s = socket.create_connection(("127.0.0.1", port), timeout=1)
                else:
                    s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
                    s.connect(port)
                    self.s = s
                break
            except OSError:
                time.sleep(0.1)
        if not self.s:
            self.kill()
            raise RuntimeError(f"no agent on port {port}; log {log}\n" + self.tail())
        self.s.settimeout(120)
        self.f = xsgagent.Link(self.s)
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
        _games.discard(self.proc)
        lock, self.lock = getattr(self, "lock", None), None
        if lock:
            lock.close()
        said, self._said = getattr(self, "_said", False), True
        self._log_check(final=True)
        if self.races and not said:
            sys.stderr.write(f"\n*** DISC RACE: {len(self.races)} [race] line(s) in {self.dir} (port/docs/DISC_RACES.md), "
                             f"the first:\n*** {self.races[0]}\n\n")

    # ---- driving -------------------------------------------------------------------
    FALLBACK = re.compile(r"PS2 graphics chip draws")      # gpu_client.cpp Relaunch, eg_card.cpp Check
    RACE = re.compile(r"^\[race\] (?!disc race check on).*", re.M)   # disc_race.c
    fallback_ok, _read, _next_look, races = True, None, 0.0, ()      # (start() sets fallback_ok)

    def step(self, buttons=0, lx=128, ly=128, rx=128, ry=128, n=1):
        super().step(buttons, lx, ly, rx, ry, n)
        if time.time() >= self._next_look:
            self._next_look = time.time() + 0.5
            self._log_check()

    def _log_check(self, final=False):
        """The new engine crashed three times at its start, or cannot run on this card: the PS2 graphics chip then draws
        the rest of the run, and a test of the engine's picture would pass on pictures it never drew (films, 2026-12-25).
        A disc race (DISC_RACES.md) is said at once and again when the run ends (kill), but does not end the run: it is a
        finding to look into, and a long leg is not thrown away for it."""
        self._read, self.races = self._read or {}, self.races or []
        for f in dict.fromkeys((self.log, os.path.join(self.dir, "stdout.txt"))):
            try:
                with open(f, "rb") as h:
                    h.seek(self._read.get(f, 0))
                    new = h.read()
            except OSError:
                continue
            new = new[:new.rfind(b"\n") + 1]         # whole lines only: the rest is read again next time
            self._read[f] = self._read.get(f, 0) + len(new)
            text = new.decode(errors="replace")
            for m in self.RACE.finditer(text):
                if m.group(0) not in self.races:
                    self.races.append(m.group(0))
                    sys.stderr.write(f"*** DISC RACE ({os.path.basename(self.dir)}): {m.group(0)}\n")
            if final or self.fallback_ok or not self.FALLBACK.search(text):
                continue
            lines = open(f, errors="replace").read().splitlines()
            why = next(l for l in lines if self.FALLBACK.search(l))
            first = next((i for i, l in enumerate(lines) if "xsg-gpu crashed" in l), None)
            crash = "\n".join(lines[max(0, first - 3):first + 1]) if first is not None else "(no crash: the card)"
            where = "" if WINDOWS or MAC else "\n(where it crashed: coredumpctl info xsg-gpu)"
            raise RuntimeError(f"the new engine gave way to the PS2 graphics chip, so this run tests nothing of it "
                               f"(start(..., fallback_ok=True) if that is meant); log {f}\n{why}\n{crash}{where}")

    def run_to(self, vblank, buttons=0):
        while self.frame < vblank:
            self.step(buttons, n=max(1, min(30, (vblank - self.frame) // 2)))

    def until(self, cond, limit=3600, buttons=0, n=2):
        end = self.frame + limit
        for _ in range(limit // n + 1):         # the frame stands still while the system screen or photo mode is open
            if self.frame >= end:
                break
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
        target = self.room_scene()
        try:   # with them skipped the boot's events race by, and a held button could reach the scene itself
            fast = self.cfg_value(os.path.join(self.dir, "settings.ini"), "skip_events") != "0"
        except KeyError:
            fast = False
        film = lambda g: not fast and g.scene.startswith("ev") and g.scene != target   # noqa: E731
        for _ in range(12):         # a busy disc: the logos took longer, and those presses went to them
            if self.until(lambda g: g.u32("xsg_room_frame") or film(g), limit=1200) and self.u32("xsg_room_frame"):
                break
            if film(self):          # a film on the way (without skip_events = jump): skipped as a player does, TRIANGLE
                self.step("TRIANGLE", n=45)   # held ([game] skip); START would only open the pause card
                self.step(0, n=30)
            elif self.scene == "-":   # still the title
                if self.pm_screen() == 4:   # with saves its focus is on Continue, and START opened Load
                    from hudview import Hud
                    hud = Hud(self)
                    self.ui("back")       # the title comes back on Continue: New game is the row above
                    self.until(lambda g: (hud.read().get("title") or {}).get("fade") == 0, limit=600, n=10)
                    self.step("UP", n=4)
                    self.step(0, n=10)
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

    def room_scene(self):
        """The scene the [debug] room (rooms.c's table) or jump goes to; "" for neither."""
        cfg = os.path.join(self.dir, "settings.ini")
        for key in ("room", "jump"):
            try:
                name = self.cfg_value(cfg, key)
            except KeyError:
                continue
            if key == "jump":
                return name.split(":")[0]
            src = open(os.path.join(ROOT, "port", "runtime", "rooms.c"), encoding="utf-8").read()
            m = re.search(r'\{"' + re.escape(name) + r'", "(\w+)"', src)
            return m.group(1) if m else ""
        return ""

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

    def shot(self, path, wait=30, at=()):
        """at: moments between the game's last two steps (0 the older, 1 the newer, up to 2 on to the next): one shot each, PATH_t.png,
        all of the same two steps, laid out as a screen faster than the game shows them then (the new renderer)."""
        path = os.path.abspath(path).replace("\\", "/")
        os.makedirs(os.path.dirname(path), exist_ok=True)
        paths = [f"{path[:-4]}_{t:g}.png" for t in at] or [path]
        for p, t in zip(paths, list(at) or [None]):
            if os.path.exists(p):
                os.remove(p)
            self.f.write((f"s {p}|{t:g}\n" if t is not None else f"s {p}\n").encode())
            assert self._line() == "k"
        end = time.time() + wait
        while not all(os.path.exists(p) for p in paths):
            # one step brings them to xsg-gpu; then the game waits while they are made, as its HUD is read as it is then, not from the ring
            self.step(0, n=1)
            begun = time.time() + 1
            while not all(os.path.exists(p) for p in paths) and (time.time() < begun or any(
                    os.path.exists(p) or os.path.exists(p + ".part") for p in paths)) and time.time() < end:
                time.sleep(0.02)
            if time.time() > end:
                raise RuntimeError("no shot: " + path + "\n" + self.tail())
        return paths if at else path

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
