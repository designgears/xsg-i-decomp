"""Where a process's memory and CPU time go (no tools to install).  On Linux only memory, cpu, machine, child
and sample, from /proc.

    import procstat
    procstat.regions(pid)      # committed memory by type and by region size: which allocations are big
    procstat.resident(pid)     # the working set by region: which of them are in RAM, and what is only reserved
    procstat.sample(pid, 5)    # CPU % (of one core) over 5 s, per thread, and the working set
"""
import collections
import ctypes
import ctypes.wintypes as w
import os
import time

if os.name == "nt":
    k32 = ctypes.WinDLL("kernel32", use_last_error=True)
    psapi = ctypes.WinDLL("psapi")
    k32.OpenProcess.restype = w.HANDLE
    k32.OpenThread.restype = w.HANDLE


class MBI(ctypes.Structure):
    _fields_ = [("BaseAddress", ctypes.c_uint64), ("AllocationBase", ctypes.c_uint64), ("AllocationProtect", w.DWORD),
                ("p1", w.DWORD), ("RegionSize", ctypes.c_uint64), ("State", w.DWORD), ("Protect", w.DWORD),
                ("Type", w.DWORD), ("p2", w.DWORD)]


class PMC(ctypes.Structure):
    _fields_ = [("cb", w.DWORD), ("PageFaultCount", w.DWORD)] + [(n, ctypes.c_size_t) for n in (
        "PeakWorkingSet", "WorkingSet", "QPP", "QP", "QPNP", "QNP", "Pagefile", "PeakPagefile", "Private")]


class THREADENTRY32(ctypes.Structure):
    _fields_ = [("dwSize", w.DWORD), ("cntUsage", w.DWORD), ("tid", w.DWORD), ("pid", w.DWORD), ("pri", w.LONG),
                ("delta", w.LONG), ("flags", w.DWORD)]


def _open(pid):
    h = k32.OpenProcess(0x0410, False, pid)
    if not h:
        raise OSError(ctypes.get_last_error(), "OpenProcess")
    return w.HANDLE(h)


def memory(pid):
    """(working set MB, private MB)"""
    m = PMC(cb=ctypes.sizeof(PMC))
    h = _open(pid)
    psapi.GetProcessMemoryInfo(h, ctypes.byref(m), m.cb)
    k32.CloseHandle(h)
    return m.WorkingSet / 1e6, m.Private / 1e6


def cpu(pid):
    """Seconds of CPU time so far"""
    h = _open(pid)
    f = [w.FILETIME() for _ in range(4)]
    k32.GetProcessTimes(h, *[ctypes.byref(x) for x in f])
    k32.CloseHandle(h)
    return sum(x.dwHighDateTime << 32 | x.dwLowDateTime for x in f[2:]) / 1e7


def machine():
    """(seconds its processors were busy, seconds there were), all of them added up, so far"""
    f = [w.FILETIME() for _ in range(3)]
    k32.GetSystemTimes(*[ctypes.byref(x) for x in f])
    idle, kernel, user = [(x.dwHighDateTime << 32 | x.dwLowDateTime) / 1e7 for x in f]
    return kernel + user - idle, kernel + user          # (the kernel's time has the idle time in it)


def regions(pid, top=14):
    h = _open(pid)
    addr, m = 0, MBI()
    kinds, allocs = collections.Counter(), collections.Counter()
    k32.VirtualQueryEx.argtypes = [w.HANDLE, ctypes.c_uint64, ctypes.POINTER(MBI), ctypes.c_size_t]
    while k32.VirtualQueryEx(h, addr, ctypes.byref(m), ctypes.sizeof(m)):
        if m.State == 0x1000:   # MEM_COMMIT
            kind = {0x20000: "private", 0x40000: "mapped", 0x1000000: "image"}.get(m.Type, "?")
            if m.Protect & 0x400:
                kind += " wc"
            kinds[kind] += m.RegionSize
            allocs[(m.AllocationBase, kind)] += m.RegionSize
        addr = m.BaseAddress + m.RegionSize
    k32.CloseHandle(h)
    out = ["by type: " + ", ".join(f"{k} {v / 1e6:.0f} MB" for k, v in kinds.most_common())]
    sizes = collections.Counter()
    for (_, kind), n in allocs.items():
        sizes[(kind, n)] += 1
    out += [f"  {c:4} x {n / 1e6:9.2f} MB {kind:10} = {c * n / 1e6:8.1f} MB"
            for (kind, n), c in sorted(sizes.items(), key=lambda x: -x[0][1] * x[1])[:top]]
    return "\n".join(out)


def resident(pid, top=24):
    """The working set, by module and by region size."""
    h = _open(pid)
    addr, m, regs = 0, MBI(), []
    k32.VirtualQueryEx.argtypes = [w.HANDLE, ctypes.c_uint64, ctypes.POINTER(MBI), ctypes.c_size_t]
    while k32.VirtualQueryEx(h, addr, ctypes.byref(m), ctypes.sizeof(m)):
        if m.State == 0x1000 and not m.Protect & 0x101:   # committed; not PAGE_NOACCESS / PAGE_GUARD
            regs.append((m.BaseAddress, m.RegionSize, m.AllocationBase, m.Type, bool(m.Protect & 0x400)))
        addr = m.BaseAddress + m.RegionSize
    psapi.QueryWorkingSetEx.argtypes = [w.HANDLE, ctypes.c_void_p, w.DWORD]
    n = 65536
    buf = (ctypes.c_uint64 * (2 * n))()
    committed, here, shared = collections.Counter(), collections.Counter(), collections.Counter()
    for base, size, alloc, kind, wc in regs:
        key = alloc, {0x20000: "private", 0x40000: "mapped", 0x1000000: "image"}.get(kind, "?") + (" wc" if wc else "")
        committed[key] += size
        for at in range(base, base + size, n * 4096):
            k = min(n, (base + size - at) // 4096)
            for i in range(k):
                buf[2 * i] = at + i * 4096
            psapi.QueryWorkingSetEx(h, buf, 16 * k)
            for v in buf[1:2 * k:2]:
                if v & 1:
                    here[key] += 4096
                    shared[key] += 4096 * (v >> 15 & 1)
    names = {}
    psapi.GetMappedFileNameW.argtypes = [w.HANDLE, ctypes.c_uint64, ctypes.c_wchar_p, w.DWORD]
    for (alloc, kind) in committed:
        b = ctypes.create_unicode_buffer(1024)
        if kind in ("image", "mapped") and psapi.GetMappedFileNameW(h, alloc, b, 1024):
            names[alloc] = b.value.split("\\")[-1]
    k32.CloseHandle(h)
    kinds = collections.Counter()
    for (_, kind), v in here.items():
        kinds[kind] += v
    out = [f"working set {sum(here.values()) / 1e6:.0f} MB ({sum(shared.values()) / 1e6:.0f} shareable): "
           + ", ".join(f"{k} {v / 1e6:.0f}" for k, v in kinds.most_common())]
    rows = collections.defaultdict(lambda: [0, 0, 0])
    for key, size in committed.items():
        r = rows[(key[1], names.get(key[0]) or f"{size / 1e6:.2f} MB")]
        r[0] += 1
        r[1] += here[key]
        r[2] += size
    out += [f"  {r[1] / 1e6:7.1f} MB in RAM of {r[2] / 1e6:7.1f}  {r[0]:4} x {name} {kind}"
            for (kind, name), r in sorted(rows.items(), key=lambda x: -x[1][1])[:top]]
    return "\n".join(out)


def _threads(pid):
    snap = k32.CreateToolhelp32Snapshot(4, 0)
    t, out = THREADENTRY32(dwSize=ctypes.sizeof(THREADENTRY32)), {}
    ok = k32.Thread32First(snap, ctypes.byref(t))
    while ok:
        if t.pid == pid:
            h = w.HANDLE(k32.OpenThread(0x0040 | 0x0800, False, t.tid))
            if h:
                f = [w.FILETIME() for _ in range(4)]
                k32.GetThreadTimes(h, *[ctypes.byref(x) for x in f])
                out[t.tid] = sum((x.dwHighDateTime << 32 | x.dwLowDateTime) for x in f[2:]) / 1e7
                k32.CloseHandle(h)
        ok = k32.Thread32Next(snap, ctypes.byref(t))
    k32.CloseHandle(snap)
    return out


def sample(pid, seconds=5.0, during=None, top=8):
    """CPU over an interval; `during` runs the game meanwhile (a lockstep game stands still otherwise)."""
    a, t0 = _threads(pid), time.time()
    during(seconds) if during else time.sleep(seconds)
    b, dt = _threads(pid), time.time() - t0
    use = sorted(((b[t] - a.get(t, 0)) / dt * 100, t) for t in b)[::-1]
    ws, priv = memory(pid)
    return (f"CPU {sum(u for u, _ in use):.0f} % of a core, working set {ws:.0f} MB, private {priv:.0f} MB; threads: "
            + ", ".join(f"{u:.0f}" for u, _ in use[:top] if u >= 0.5))


def child(pid, name):
    """The pid of pid's child process with that image name (a console host is a child too)."""
    import subprocess
    q = f"ParentProcessId={pid} AND Name='{name}'"
    out = subprocess.run(["powershell", "-NoProfile", "-Command",
                          f'(Get-CimInstance Win32_Process -Filter "{q}").ProcessId'], capture_output=True, text=True).stdout
    return int(out.split()[0])


if os.name != "nt":
    _TICK = os.sysconf("SC_CLK_TCK")

    def _stat(path):
        """The fields of a /proc stat file after the name in brackets (a name may hold spaces)"""
        with open(path) as f:
            return f.read().rsplit(")", 1)[1].split()

    def memory(pid):
        """(resident MB, private MB)"""
        with open(f"/proc/{pid}/smaps_rollup") as f:
            kb = {l.split(":")[0]: int(l.split()[1]) for l in f if l.split()[-1:] == ["kB"]}
        return kb["Rss"] / 1e3, (kb["Private_Clean"] + kb["Private_Dirty"]) / 1e3

    def cpu(pid):
        """Seconds of CPU time so far"""
        f = _stat(f"/proc/{pid}/stat")
        return (int(f[11]) + int(f[12])) / _TICK

    def machine():
        """(seconds its processors were busy, seconds there were), all of them added up, so far"""
        with open("/proc/stat") as f:
            t = [int(v) for v in f.readline().split()[1:8]]
        return (sum(t) - t[3] - t[4]) / _TICK, sum(t) / _TICK

    def _threads(pid):
        out = {}
        for t in os.listdir(f"/proc/{pid}/task"):
            try:
                f = _stat(f"/proc/{pid}/task/{t}/stat")
            except OSError:
                continue
            out[int(t)] = (int(f[11]) + int(f[12])) / _TICK
        return out

    def child(pid, name):
        """The pid of pid's child process with that name (".exe" left off)"""
        name = name.removesuffix(".exe")[:15]
        for d in os.listdir("/proc"):
            if d.isdigit():
                try:
                    with open(f"/proc/{d}/stat") as f:
                        s = f.read()
                except OSError:
                    continue
                if s[s.index("(") + 1:s.rindex(")")] == name and int(s.rsplit(")", 1)[1].split()[1]) == pid:
                    return int(d)
        raise IndexError(name)
