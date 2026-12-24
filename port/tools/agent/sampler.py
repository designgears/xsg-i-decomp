"""A sampling profiler for the two port processes on Windows (nothing to install).

    python sampler.py PID SYMBOLS [seconds] [--64 IMAGE_BASE_IN_FILE]
SYMBOLS: nm output (.work/out/xsg.sym, xsg-gpu.sym).  Each thread is suspended for a few microseconds at
~400 Hz; the report is each function's share of the thread's CPU time.  A sample inside a waiting system call
(WAITS) is the thread off the CPU and is not counted; system DLLs show their nearest export and, after "<", the
function of ours that called them.
"""
import bisect
import collections
import ctypes
import ctypes.wintypes as w
import sys
import time

k32 = ctypes.WinDLL("kernel32", use_last_error=True)
psapi = ctypes.WinDLL("psapi")
k32.OpenThread.restype = w.HANDLE
k32.OpenProcess.restype = w.HANDLE


class CTX32(ctypes.Structure):   # WOW64_CONTEXT
    _fields_ = [("ContextFlags", w.DWORD), ("dr", w.DWORD * 6), ("fs", ctypes.c_ubyte * 112), ("seg", w.DWORD * 4),
                ("Edi", w.DWORD), ("Esi", w.DWORD), ("Ebx", w.DWORD), ("Edx", w.DWORD), ("Ecx", w.DWORD), ("Eax", w.DWORD),
                ("Ebp", w.DWORD), ("Eip", w.DWORD), ("SegCs", w.DWORD), ("EFlags", w.DWORD), ("Esp", w.DWORD),
                ("SegSs", w.DWORD), ("ext", ctypes.c_ubyte * 512)]


class CTX64(ctypes.Structure):   # CONTEXT (amd64), 16-byte aligned
    _pack_ = 16
    _fields_ = [("home", ctypes.c_uint64 * 6), ("ContextFlags", w.DWORD), ("mx", w.DWORD), ("seg", w.WORD * 6),
                ("EFlags", w.DWORD), ("dr", ctypes.c_uint64 * 6), ("regs", ctypes.c_uint64 * 16), ("Rip", ctypes.c_uint64),
                ("rest", ctypes.c_ubyte * (1232 - 256))]


class Symbols:
    def __init__(self, path, slide=0, strip=True):
        s = []
        for line in open(path, errors="replace"):
            p = line.split(None, 2)
            if len(p) == 3 and p[1] in "tTwW":
                n = p[2].strip()
                s.append((int(p[0], 16) + slide, n[1:] if strip and n.startswith("_") else n))
        s.sort()
        self.a, self.n = [x[0] for x in s], [x[1] for x in s]
        self.lo, self.hi = self.a[0], self.a[-1] + 0x4000

    def __call__(self, ip):
        if not self.lo <= ip < self.hi:
            return None
        return self.n[bisect.bisect_right(self.a, ip) - 1]


WAITS = {"NtWaitForSingleObject", "NtWaitForMultipleObjects", "NtWaitForAlertByThreadId", "NtDelayExecution",
         "NtRemoveIoCompletion", "NtRemoveIoCompletionEx", "NtWaitForWorkViaWorkerFactory", "NtWaitForKeyedEvent",
         "NtSignalAndWaitForSingleObject", "NtUserMsgWaitForMultipleObjectsEx", "NtUserGetMessage",
         "NtGdiDdDDIWaitForSynchronizationObjectFromCpu"}


def exports(path):
    """(rva, name) of a DLL's exports, sorted."""
    try:
        b = open(path, "rb").read()
    except OSError:
        return []

    def u16(o):
        return int.from_bytes(b[o:o + 2], "little")

    def u32(o):
        return int.from_bytes(b[o:o + 4], "little")
    pe = u32(0x3C)
    opt = pe + 24
    d = opt + (112 if u16(opt) == 0x20B else 96)
    first = opt + u16(pe + 20)
    secs = [(u32(o + 12), max(u32(o + 8), u32(o + 16)), u32(o + 20)) for o in range(first, first + 40 * u16(pe + 6), 40)]

    def off(rva):
        return next((rva - a + r for a, n, r in secs if a <= rva < a + n), None)
    e = off(u32(d))
    if not u32(d) or e is None:
        return []
    fn, nm, od = off(u32(e + 28)), off(u32(e + 32)), off(u32(e + 36))
    out = []
    for i in range(u32(e + 24)):
        o = off(u32(nm + 4 * i))
        out.append((u32(fn + 4 * u16(od + 2 * i)), b[o:b.index(0, o)].decode("latin-1")))
    return sorted(out)


class Dll:
    def __init__(self, base, end, name, path):
        self.base, self.end, self.name, self.path, self.e = base, end, name, path, None

    def __call__(self, ip):
        if self.e is None:
            x = exports(self.path)
            self.e = [r for r, _ in x], [n for _, n in x]
        i = bisect.bisect_right(self.e[0], ip - self.base) - 1
        return self.e[1][i] if i >= 0 and len(self.e[0]) > 50 else ""


def modules(pid):
    h = w.HANDLE(k32.OpenProcess(0x0410, False, pid))
    arr = (ctypes.c_void_p * 512)()
    need = w.DWORD()
    psapi.EnumProcessModulesEx(h, arr, ctypes.sizeof(arr), ctypes.byref(need), 3)
    out = []
    for m in arr[:min(512, need.value // 8)]:
        name = ctypes.create_unicode_buffer(260)
        info = (ctypes.c_uint64 * 3)()
        full = ctypes.create_unicode_buffer(1024)
        psapi.GetModuleBaseNameW(h, ctypes.c_void_p(m), name, 260)
        psapi.GetModuleFileNameExW(h, ctypes.c_void_p(m), full, 1024)
        psapi.GetModuleInformation(h, ctypes.c_void_p(m), ctypes.byref(info), 24)
        out.append((info[0], info[0] + (info[1] & 0xFFFFFFFF), name.value, full.value))
    k32.CloseHandle(h)
    return sorted(out)


def profile(pid, sym, seconds=6.0, bits=32, during=None, top=16):
    import threading

    import procstat
    if during:
        t = threading.Thread(target=during, args=(seconds + 0.5,))
        t.start()
    before = procstat._threads(pid)
    hs = {tid: w.HANDLE(k32.OpenThread(0x004A, False, tid)) for tid in before}
    mods = [Dll(*m) for m in modules(pid)]
    hits = {tid: collections.Counter() for tid in hs}
    raw = (ctypes.c_ubyte * (1232 + 16))()
    base = ctypes.addressof(raw)
    c64 = CTX64.from_address((base + 15) & ~15)
    c32 = CTX32()
    get32, get64 = k32.Wow64GetThreadContext, k32.GetThreadContext
    stack = ctypes.create_string_buffer(4096)
    st32, st64 = (ctypes.c_uint32 * 1024).from_buffer(stack), (ctypes.c_uint64 * 512).from_buffer(stack)
    hp = w.HANDLE(k32.OpenProcess(0x0410, False, pid))
    end = time.perf_counter() + seconds
    while time.perf_counter() < end:
        for tid, h in hs.items():
            if k32.SuspendThread(h) == 0xFFFFFFFF:
                continue
            if bits == 32:
                c32.ContextFlags = 0x00010001
                ok = get32(h, ctypes.byref(c32))
                ip = c32.Eip
            else:
                c64.ContextFlags = 0x00100001
                ok = get64(h, ctypes.byref(c64))
                ip = c64.Rip
            caller = 0
            if ok and not sym.lo <= ip < sym.hi:   # in a DLL: the nearest return address of ours on the stack
                sp = c32.Esp if bits == 32 else c64.regs[4]
                if k32.ReadProcessMemory(hp, ctypes.c_void_p(sp), stack, 4096, None):
                    for v in (st32 if bits == 32 else st64):
                        if sym.lo <= v < sym.hi:
                            caller = v
                            break
            k32.ResumeThread(h)
            if ok:
                hits[tid][(ip, caller)] += 1
        time.sleep(0.002)
    after = procstat._threads(pid)
    if during:
        t.join()
    lines = []
    for tid in sorted(hs, key=lambda t: -(after.get(t, 0) - before[t])):
        cpu = (after.get(tid, 0) - before[tid]) / seconds * 100
        if cpu < 1:
            continue
        fn, off = collections.Counter(), 0
        for (ip, caller), n in hits[tid].items():
            name = sym(ip)
            if name is None:
                m = next((x for x in mods if x.base <= ip < x.end), None)
                f = m(ip).replace("Zw", "Nt", 1) if m else ""
                if f in WAITS:
                    off += n
                    continue
                name = f"[{m.name}{'!' + f if f else ''}]" if m else "[?]"
                if caller:
                    name += " < " + sym(caller)
            fn[name] += n
        tot = sum(fn.values()) or 1
        lines.append(f"thread {tid}: {cpu:.0f} % of a core, waiting in {off / (off + tot) * 100:.0f} % of the samples")
        lines += [f"    {n / tot * 100:5.1f} %  {f}" for f, n in fn.most_common(top)]
    return "\n".join(lines)


if __name__ == "__main__":
    pid = int(sys.argv[1])
    print(profile(pid, Symbols(sys.argv[2]), float(sys.argv[3]) if len(sys.argv) > 3 else 6.0))
