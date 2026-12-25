"""The game's stream to xsg-gpu, recorded and played back (Windows).

    with gpustream.record("field.gpu"):           # every pad read of the wingame.WinGame started inside
        g = WinGame.room("field") ...
    r = gpustream.Player(exe, "field.gpu", name)  # xsg-gpu alone, fed the same bytes: no game running
    r.play(to=1200, hz=60)

The recorder reads the shared memory (gpu_ipc.h) of the running pair, so neither program has code for it.  Playing one recording into two builds of xsg-gpu.exe
compares pictures and costs without the game's timing in between.

A recording: per vsync a record <4sIIII> = b"VSYN", vblank, ring bytes, changed pages, flags, then the ring bytes
(whole messages, GPU_MSG_PAD left out) and the changed 4 KB pages of the header and menu blocks (<I> index, 4096
bytes each); the file is one zstd stream (Python 3.14).
"""
import contextlib
import ctypes
import ctypes.wintypes as w
import os
import struct
import subprocess
import threading
import time
from compression import zstd

import numpy as np

import procstat

k32 = ctypes.WinDLL("kernel32", use_last_error=True)
k32.OpenProcess.restype = w.HANDLE
k32.CreateFileMappingW.restype = w.HANDLE
k32.CreateFileMappingW.argtypes = [w.HANDLE, ctypes.c_void_p, w.DWORD, w.DWORD, w.DWORD, w.LPCWSTR]
k32.MapViewOfFile.restype = ctypes.c_void_p
k32.MapViewOfFile.argtypes = [w.HANDLE, w.DWORD, w.DWORD, w.DWORD, ctypes.c_size_t]
k32.UnmapViewOfFile.argtypes = [ctypes.c_void_p]
k32.CreateEventA.restype = w.HANDLE
k32.CreateEventA.argtypes = [ctypes.c_void_p, w.BOOL, w.BOOL, ctypes.c_char_p]
k32.SetEvent.argtypes = [w.HANDLE]
k32.WaitForSingleObject.argtypes = [w.HANDLE, w.DWORD]
k32.CloseHandle.argtypes = [w.HANDLE]
k32.DuplicateHandle.argtypes = [w.HANDLE, w.HANDLE, w.HANDLE, ctypes.POINTER(w.HANDLE), w.DWORD, w.BOOL, w.DWORD]
k32.GetCurrentProcess.restype = w.HANDLE
k32.QueryProcessCycleTime.argtypes = [w.HANDLE, ctypes.POINTER(ctypes.c_uint64)]

HDR, REPLY, AUDIO, PM = 256 << 10, 4 << 20, 256 << 10, 2 << 20
MAGIC, VERSION = 0x55504758, 11
# byte offsets in GpuShm
O_WPOS, O_WWAIT, O_VBLANK, O_RPOS, O_RWAIT, O_REPLY_SEQ, O_READY, O_DONE = 64, 68, 72, 128, 132, 192, 200, 204
PAD, GIF, PRIV, VSYNC, READ_VRAM, READ_FIFO, QUIT, NATIVE, SETUP, THUMB = 0, 1, 2, 3, 4, 5, 6, 7, 10, 13
_C, _D = zstd.CompressionParameter, zstd.DecompressionParameter
# a frame repeats most of the last one's 5-10 MB: a long window makes a minute of play ~100 MB
PACK = {_C.compression_level: 1, _C.window_log: 27, _C.enable_long_distance_matching: 1, _C.nb_workers: 2}
UNPACK = {_D.window_log_max: 27}


def layout(version):
    """Where things are in the shared memory of that gpu_ipc.h version.  (Recordings have their pages as in 10.)"""
    global RING, SIZE, PM_OFF, PM_MOVED, PAGES
    RING = 32 << 20 if version >= 11 else 64 << 20
    PM_OFF = HDR + RING + REPLY + AUDIO
    SIZE = PM_OFF + PM + (2 << 20 if version >= 13 else 0)   # 13 adds the achievements block, not recorded
    PM_MOVED = (64 << 20) - RING
    PAGES = list(range(0, HDR, 4096)) + list(range(PM_OFF, PM_OFF + PM, 4096))


layout(VERSION)


def _view(handle):
    p = k32.MapViewOfFile(handle, 0xF001F, 0, 0, 0)
    if not p:
        raise OSError(ctypes.get_last_error(), "MapViewOfFile")
    return p, np.ctypeslib.as_array((ctypes.c_uint8 * SIZE).from_address(p))


def _walk(buf, pos=0):
    """Offsets of the messages in a run of ring bytes -> (offset, type, bytes incl. header)."""
    n = len(buf)
    u32 = buf[:n & ~3].view(np.uint32)
    while pos < n:
        t, ln = int(u32[pos >> 2]), int(u32[(pos >> 2) + 1])
        yield pos, t, 16 + ln
        pos += 16 + ln


class _PROCESSENTRY32(ctypes.Structure):
    _fields_ = [("size", w.DWORD), ("usage", w.DWORD), ("pid", w.DWORD), ("heap", ctypes.c_void_p), ("module", w.DWORD),
                ("threads", w.DWORD), ("parent", w.DWORD), ("pri", w.LONG), ("flags", w.DWORD), ("name", w.WCHAR * 260)]


def _child(pid, name):
    snap = w.HANDLE(k32.CreateToolhelp32Snapshot(2, 0))
    e = _PROCESSENTRY32(size=ctypes.sizeof(_PROCESSENTRY32))
    ok, found = k32.Process32FirstW(snap, ctypes.byref(e)), 0
    while ok and not found:
        if e.parent == pid and e.name.lower() == name:
            found = e.pid
        ok = k32.Process32NextW(snap, ctypes.byref(e))
    k32.CloseHandle(snap)
    return found


def _command_line(pid):
    h = w.HANDLE(k32.OpenProcess(0x1000, False, pid))
    buf = ctypes.create_string_buffer(8192)
    n = w.ULONG()
    st = ctypes.WinDLL("ntdll").NtQueryInformationProcess(h, 60, buf, 8192, ctypes.byref(n))   # ProcessCommandLineInformation
    k32.CloseHandle(h)
    if st:
        raise OSError(st, "NtQueryInformationProcess")
    return ctypes.wstring_at(ctypes.c_void_p.from_buffer(buf, 8).value, ctypes.c_ushort.from_buffer(buf).value // 2)


class Recorder:
    def __init__(self, pid, path):
        """pid: the game's, as soon as it is started."""
        end = time.time() + 10
        while not (gpu := _child(pid, "xsg-gpu.exe")):
            if time.time() > end:
                raise RuntimeError("no xsg-gpu.exe")
            time.sleep(0.005)
        self.gpu = gpu
        value = int(_command_line(gpu).split('"')[-1].split()[0])
        src = w.HANDLE(k32.OpenProcess(0x0040, False, self.gpu))
        h = w.HANDLE()
        if not k32.DuplicateHandle(src, w.HANDLE(value), k32.GetCurrentProcess(), ctypes.byref(h), 0, False, 2):
            raise OSError(ctypes.get_last_error(), "DuplicateHandle")
        k32.CloseHandle(src)
        head = k32.MapViewOfFile(h, 0xF001F, 0, 0, 4096)
        layout(ctypes.c_uint32.from_address(head + 4).value)   # (the build's own: an older one has another ring)
        k32.UnmapViewOfFile(head)
        self.p, self.m = _view(h)
        self.u32 = self.m[:HDR].view(np.uint32)
        magic, version = int(self.u32[0]), int(self.u32[1])
        if magic != MAGIC or (32 << 20 if version >= 11 else 64 << 20) != RING:
            raise RuntimeError(f"this build's shared memory is version {version}: call layout({version}) first")
        self.pos = 0
        if int(self.u32[O_WPOS >> 2]) >= RING:
            raise RuntimeError("the ring has wrapped already: record from the start")
        self.last = {}
        self.f = zstd.open(path, "wb", options=PACK)
        self.bytes = 0
        self.held = []

    def poll(self):
        end = int(self.u32[O_WPOS >> 2])
        n = (end - self.pos) & 0xffffffff
        if n >= RING:
            raise RuntimeError("more than a ring of data between two polls")
        chunk = []
        while n:
            at = self.pos & (RING - 1)
            t, ln = (int(x) for x in self.m[HDR + at:HDR + at + 8].view(np.uint32))
            size = RING - at if t == PAD else 16 + ln
            if size > n:        # never past what was written: it would go round for ever and take all the memory there is
                raise RuntimeError(f"not a message at {self.pos:#x}: type {t}, {ln} bytes, {n} left")
            if t != PAD:
                chunk.append(self.m[HDR + at:HDR + at + size].tobytes())
            self.pos = (self.pos + size) & 0xffffffff
            n -= size
            if t == VSYNC:
                self._write(chunk)
                chunk = []
        self.held += chunk

    def _write(self, chunk):
        chunk = self.held + chunk
        self.held = []
        vblank = struct.unpack_from("<I", chunk[-1], 8)[0]
        ring = b"".join(chunk)
        pages = []
        for o in PAGES:
            b = self.m[o:o + 4096].tobytes()
            if self.last.get(o) != b:
                self.last[o] = b
                pages.append(struct.pack("<I", o if o < HDR else o + PM_MOVED) + b)
        self.f.write(struct.pack("<4sIIII", b"VSYN", vblank, len(ring), len(pages), 0) + ring + b"".join(pages))
        self.bytes += len(ring) + 4100 * len(pages)

    def close(self):
        self.f.close()


@contextlib.contextmanager
def record(path):
    """Records the game started inside: from a thread until its controller is connected (the boot fills the
    ring more than once before the first pad read), then at every pad read."""
    from wingame import WinGame
    init, step, box = WinGame.__init__, WinGame.step, {}

    def new_init(self, port, proc, log, d):
        ready = threading.Event()

        def early():
            r = Recorder(proc.pid, path)
            while not ready.is_set():
                r.poll()
                time.sleep(0.002)
            box["rec"] = r
        t = threading.Thread(target=early)
        t.start()
        try:
            init(self, port, proc, log, d)
            ready.set()
            t.join()
            self.recorder = box["rec"]   # (KeyError: the thread failed, its traceback is above)
        except BaseException:            # the caller has no game to close yet
            proc.kill()
            raise
        finally:
            ready.set()

    def new_step(self, buttons=0, lx=128, ly=128, rx=128, ry=128, n=1):
        for _ in range(n):
            step(self, buttons, lx, ly, rx, ry, 1)
            self.recorder.poll()
    WinGame.__init__, WinGame.step = new_init, new_step
    try:
        yield
    finally:
        WinGame.__init__, WinGame.step = init, step
        if "rec" in box:
            box["rec"].close()


class Player:
    """xsg-gpu.exe started the way the game starts it (gpu_client.cpp), fed from a recording."""

    def __init__(self, exe, path, log, cfg, version=VERSION, skip=(), slot=0):
        class SA(ctypes.Structure):
            _fields_ = [("n", w.DWORD), ("sd", ctypes.c_void_p), ("inherit", w.BOOL)]
        layout(version)
        sa = SA(ctypes.sizeof(SA), None, True)
        h = k32.CreateFileMappingW(w.HANDLE(-1), ctypes.byref(sa), 4, 0, SIZE, None)
        if not h:
            raise OSError(ctypes.get_last_error(), "CreateFileMapping")
        self.h = w.HANDLE(h)
        self.p, self.m = _view(self.h)
        self.u32 = self.m[:HDR].view(np.uint32)
        for o, v in ((0, MAGIC), (4, version), (8, RING), (12, REPLY), (O_REPLY_SEQ, 0xffffffff)):
            self.u32[o >> 2] = v
        self.skip = set(skip)
        self.pm = version >= 10
        self.ev = {}
        self.wpos, self.seq, self.frame, self.fed = 0, 0, 0, 0
        self.f = zstd.open(path, "rb", options=UNPACK)
        self.log = open(log, "wb")
        self.exe = exe
        t0 = time.perf_counter()
        flags = 0x08000000 | 0x40   # no console, idle priority
        self.proc = subprocess.Popen(f'"{exe}" {h} --parent={os.getpid()}', cwd=os.path.dirname(os.path.dirname(exe)),
                                     env={**os.environ, "XSG_CONFIG": cfg}, stdin=subprocess.DEVNULL, stdout=self.log,
                                     stderr=subprocess.STDOUT, creationflags=flags, close_fds=False)
        # on the CPUs a wingame.WinGame of that slot would get
        n, c = os.cpu_count() or 4, int(os.environ.get("XSG_TEST_CPUS", "4"))
        if c:
            c = min(c, n)
            k32.SetProcessAffinityMask(w.HANDLE(int(self.proc._handle)), ctypes.c_size_t(((1 << c) - 1) << max(0, n - c * (slot + 1))))
        while not self.u32[O_READY >> 2]:
            self._wait(O_READY, 50)
            self.alive()
        if self.u32[O_READY >> 2] != 1:
            raise RuntimeError("xsg-gpu did not start: " + log)
        self.start_s = time.perf_counter() - t0
        self.pid = self.proc.pid
        self.late = 0
        self.times = []

    def __enter__(self):
        return self

    def __exit__(self, *a):
        self.close()

    def close(self):
        if self.proc.poll() is None:
            self.proc.kill()
            self.proc.wait()
        self.log.close()
        self.f.close()
        del self.m, self.u32
        k32.UnmapViewOfFile(self.p)
        k32.CloseHandle(self.h)
        for e in self.ev.values():
            k32.CloseHandle(e)

    def alive(self):
        if self.proc.poll() is not None:
            raise RuntimeError(f"xsg-gpu exited with {self.proc.returncode} at vblank {self.frame}; log {self.log.name}")

    def _event(self, off):
        if off not in self.ev:
            self.ev[off] = w.HANDLE(k32.CreateEventA(None, False, False, f"Local\\xsg-gpu-{os.getpid()}-{off:x}".encode()))
        return self.ev[off]

    def _wait(self, off, ms):
        k32.WaitForSingleObject(self._event(off), ms)

    def _reserve(self, n):
        while RING - ((self.wpos - int(self.u32[O_RPOS >> 2])) & 0xffffffff) < n:
            self.late += 1
            self._publish()
            self.u32[O_RWAIT >> 2] = 1
            if RING - ((self.wpos - int(self.u32[O_RPOS >> 2])) & 0xffffffff) < n:
                self._wait(O_RPOS, 50)
                self.alive()
            self.u32[O_RWAIT >> 2] = 0

    def _publish(self):
        self.u32[O_WPOS >> 2] = self.wpos
        if self.u32[O_WWAIT >> 2]:
            k32.SetEvent(self._event(O_WPOS))

    def send(self, data):
        """Whole messages, as recorded."""
        a = np.frombuffer(data, np.uint8)
        while len(a):
            tail = RING - (self.wpos & (RING - 1))
            cut = len(a)
            if cut > tail:            # up to the last message that fits, then the padding message
                cut = 0
                for pos, _, size in _walk(a):
                    if pos + size > tail:
                        break
                    cut = pos + size
            for at in range(0, cut, 16 << 20):   # (the ring may be smaller than what is queued)
                part = a[at:min(cut, at + (16 << 20))]
                self._reserve(len(part))
                o = HDR + (self.wpos & (RING - 1))
                self.m[o:o + len(part)] = part
                self.wpos = (self.wpos + len(part)) & 0xffffffff
            a = a[cut:]
            if len(a):
                tail = RING - (self.wpos & (RING - 1))
                self._reserve(tail)
                if tail < RING:
                    o = HDR + (self.wpos & (RING - 1))
                    self.m[o:o + 16] = np.frombuffer(struct.pack("<IIII", PAD, 0, 0, 0), np.uint8)
                    self.wpos = (self.wpos + tail) & 0xffffffff
        self._publish()

    def msg(self, t, a=0, b=0, payload=b""):
        payload += b"\0" * (-len(payload) % 16)
        self.send(struct.pack("<IIII", t, len(payload), a, b) + payload)

    def vram(self):
        """The 4 MB of GS memory now."""
        self.seq = (self.seq + 1) | 0x40000000
        self.msg(READ_VRAM, self.seq)
        while int(self.u32[O_REPLY_SEQ >> 2]) != self.seq:
            self._wait(O_REPLY_SEQ, 50)
            self.alive()
        return self.m[HDR + RING:HDR + RING + REPLY].copy()

    def drain(self):
        while int(self.u32[O_RPOS >> 2]) != self.wpos:
            time.sleep(0.001)
            self.alive()

    def next(self):
        """The next vsync's record -> (vblank, ring bytes, [(offset, page)]), or None at the end."""
        head = self.f.read(20)
        if len(head) < 20:
            return None
        _, vblank, n, np_, _ = struct.unpack("<4sIIII", head)
        ring = self.f.read(n)
        pages = [self.f.read(4100) for _ in range(np_)]
        if self.skip or not self.pm:
            a = np.frombuffer(ring, np.uint8)
            ring = b"".join(ring[p:p + s] for p, t, s in _walk(a) if t not in self.skip)
        return vblank, ring, pages

    def feed(self, rec):
        vblank, ring, pages = rec
        for pg in pages:
            o = struct.unpack_from("<I", pg)[0]
            if o == 0:                       # the header page: the ring's own counters stay ours
                self.m[256:1024] = np.frombuffer(pg, np.uint8, 768, 4 + 256)
                self.m[2560:4096] = np.frombuffer(pg, np.uint8, 1536, 4 + 2560)
            elif o < HDR or self.pm:
                o -= PM_MOVED if o >= HDR else 0
                self.m[o:o + 4096] = np.frombuffer(pg, np.uint8, 4096, 4)
        self.u32[O_VBLANK >> 2] = vblank
        self.frame = vblank
        self.fed += 1
        self.send(ring)

    def play(self, to=None, hz=0, ahead=1, each=None):
        """Feed vsyncs until vblank `to`; hz: real time, else as fast as xsg-gpu takes them, `ahead` queued."""
        t = time.perf_counter()
        while to is None or self.frame < to:
            rec = self.next()
            if rec is None:
                return False
            self.feed(rec)
            if hz:
                t += 1 / hz
                d = t - time.perf_counter()
                if d > 0:
                    time.sleep(d)
                elif d < -0.25:
                    t = time.perf_counter()
            else:
                want = self.fed - ahead
                while int(self.u32[O_DONE >> 2]) < want:
                    time.sleep(0.0005)
                    self.alive()
            if each:
                each(self)
        return True

    def cycles(self):
        c = ctypes.c_uint64()
        k32.QueryProcessCycleTime(w.HANDLE(int(self.proc._handle)), ctypes.byref(c))
        return c.value
