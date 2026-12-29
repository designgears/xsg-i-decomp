/* host_win_mem.c: the window on Windows (port/docs/X32.md, host_win.h).
 *
 * Linux maps anything anywhere in the window with MAP_FIXED.  Windows only lets a mapping go to a
 * fixed address inside a reservation through placeholders (VirtualAlloc2, MapViewOfFile3: Windows
 * 10 1803 and later): the whole window is one placeholder at first; a mapping splits a piece of
 * exactly its size off and replaces it with private memory or a view of a section, and an unmap
 * turns it back into a placeholder.  Each piece is one Windows allocation, kept in a sorted table;
 * pieces start and end on the 64 KB allocation granularity, so lengths are rounded up to it.
 * Private memory a request covers only partly is committed and decommitted in place. */
#include "host_win.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef MEM_RESERVE_PLACEHOLDER
#define MEM_RESERVE_PLACEHOLDER 0x00040000
#endif
#ifndef MEM_REPLACE_PLACEHOLDER
#define MEM_REPLACE_PLACEHOLDER 0x00004000
#endif
#ifndef MEM_PRESERVE_PLACEHOLDER
#define MEM_PRESERVE_PLACEHOLDER 0x00000002
#endif
#ifndef MEM_COALESCE_PLACEHOLDERS
#define MEM_COALESCE_PLACEHOLDERS 0x00000001
#endif

#define GUARD_BELOW (2ll << 30)   /* x32 lower adds signed offsets to a pointer */
#define GUARD_ABOVE (4ll << 30)
#define GRAN 0x10000ull

/* kernelbase.dll's, looked up at run time: an older Windows gets a clear message, not a loader error */
typedef void *(WINAPI *VirtualAlloc2_t)(HANDLE, void *, SIZE_T, ULONG, ULONG, void *, ULONG);
typedef void *(WINAPI *MapViewOfFile3_t)(HANDLE, HANDLE, void *, ULONG64, SIZE_T, ULONG, ULONG, void *, ULONG);
typedef BOOL(WINAPI *UnmapViewOfFile2_t)(HANDLE, void *, ULONG);
static VirtualAlloc2_t va2;
static MapViewOfFile3_t mv3;
static UnmapViewOfFile2_t uv2;

enum { HOLE, PRIV, VIEW };
struct piece {
    int64_t off;        /* from x32_base; the guards are pieces too */
    uint64_t len;
    int kind;
    HANDLE sec;         /* VIEW: its section */
};
static struct piece *pc;
static int npc, cappc;
static SRWLOCK wmu = SRWLOCK_INIT;

static char *at(int64_t off) { return x32_base + off; }
static uint64_t gran_up(uint64_t n) { return (n + GRAN - 1) & ~(GRAN - 1); }

static void pc_insert(int i, struct piece p)
{
    if (npc == cappc) {
        cappc = cappc ? 2 * cappc : 64;
        pc = realloc(pc, sizeof *pc * (size_t)cappc);
        if (!pc) host_fatal("no memory for the window's table");
    }
    memmove(&pc[i + 1], &pc[i], sizeof *pc * (size_t)(npc - i));
    pc[i] = p;
    npc++;
}

static void pc_remove(int i, int n)
{
    memmove(&pc[i], &pc[i + n], sizeof *pc * (size_t)(npc - i - n));
    npc -= n;
}

static int pc_find(int64_t off)   /* the piece holding off */
{
    int lo = 0, hi = npc - 1;
    while (lo < hi) {
        int m = (lo + hi + 1) / 2;
        if (pc[m].off <= off) lo = m; else hi = m - 1;
    }
    return lo;
}

int hw_window_reserve(void)
{
    HMODULE k = GetModuleHandleA("kernelbase.dll");
    va2 = k ? (VirtualAlloc2_t)(void (*)(void))GetProcAddress(k, "VirtualAlloc2") : NULL;
    mv3 = k ? (MapViewOfFile3_t)(void (*)(void))GetProcAddress(k, "MapViewOfFile3") : NULL;
    uv2 = k ? (UnmapViewOfFile2_t)(void (*)(void))GetProcAddress(k, "UnmapViewOfFile2") : NULL;
    if (!va2 || !mv3 || !uv2) return -1;
    uint64_t len = GUARD_BELOW + (4ull << 30) + GUARD_ABOVE;
    char *r = va2(GetCurrentProcess(), NULL, len, MEM_RESERVE | MEM_RESERVE_PLACEHOLDER, PAGE_NOACCESS, NULL, 0);
    if (!r) {
        hw_log("VirtualAlloc2 of %llu GB: error %lu", (unsigned long long)(len >> 30), GetLastError());
        return -1;
    }
    x32_base = r + GUARD_BELOW;
    pc_insert(0, (struct piece){-GUARD_BELOW, len, HOLE, NULL});
    return 0;
}

/* a piece back to a placeholder */
static int to_hole(int i)
{
    struct piece *p = &pc[i];
    BOOL ok = p->kind == VIEW ? uv2(GetCurrentProcess(), at(p->off), MEM_PRESERVE_PLACEHOLDER)
                              : VirtualFree(at(p->off), p->len, MEM_RELEASE | MEM_PRESERVE_PLACEHOLDER);
    if (!ok) {
        hw_log("cannot unmap window 0x%llx+0x%llx (kind %d): error %lu", (unsigned long long)p->off,
               (unsigned long long)p->len, p->kind, GetLastError());
        return -1;
    }
    p->kind = HOLE;
    p->sec = NULL;
    return 0;
}

/* [off, off+len) made one placeholder of exactly that size: its index, or -1 (a mapping there
 * that the range covers only partly, which Windows cannot split) */
static int carve(int64_t off, uint64_t len)
{
    int64_t end = off + (int64_t)len;
    int i = pc_find(off), j = pc_find(end - 1);
    for (int k = i; k <= j; k++)
        if (pc[k].kind != HOLE && (pc[k].off < off || pc[k].off + (int64_t)pc[k].len > end)) {
            host_set_errno(12);
            hw_log("window 0x%llx+0x%llx: a mapping there is covered only partly", (unsigned long long)off,
                   (unsigned long long)len);
            return -1;
        }
    for (int k = i; k <= j; k++)
        if (pc[k].kind != HOLE && to_hole(k)) return -1;
    for (; j > i; j--) {   /* neighbouring placeholders into one, two at a time: what VirtualFree documents */
        int64_t s = pc[i].off, e = pc[i + 1].off + (int64_t)pc[i + 1].len;
        if (!VirtualFree(at(s), (SIZE_T)(e - s), MEM_RELEASE | MEM_COALESCE_PLACEHOLDERS)) return hw_fail();
        pc[i].len = (uint64_t)(e - s);
        pc_remove(i + 1, 1);
    }
    if (pc[i].off < off) {   /* split off what lies before, then what lies after */
        int64_t s = pc[i].off;
        if (!VirtualFree(at(s), (SIZE_T)(off - s), MEM_RELEASE | MEM_PRESERVE_PLACEHOLDER)) return hw_fail();
        uint64_t rest = pc[i].len - (uint64_t)(off - s);
        pc[i].len = (uint64_t)(off - s);
        pc_insert(++i, (struct piece){off, rest, HOLE, NULL});
    }
    if (pc[i].len > len) {
        if (!VirtualFree(at(off), len, MEM_RELEASE | MEM_PRESERVE_PLACEHOLDER)) return hw_fail();
        pc_insert(i + 1, (struct piece){end, pc[i].len - len, HOLE, NULL});
        pc[i].len = len;
    }
    return i;
}

static DWORD win_prot(int p)   /* Linux PROT_* */
{
    switch (p & 7) {
    case 0: return PAGE_NOACCESS;
    case 1: return PAGE_READONLY;
    case 4: return PAGE_EXECUTE;
    case 5: return PAGE_EXECUTE_READ;
    case 6: case 7: return PAGE_EXECUTE_READWRITE;
    default: return PAGE_READWRITE;
    }
}

/* the part of a private piece: fresh zero pages, as a Linux MAP_FIXED anonymous mapping gives */
static int priv_inplace(int64_t off, uint64_t len, int prot)
{
    VirtualFree(at(off), len, MEM_DECOMMIT);
    if (prot & 7) return VirtualAlloc(at(off), len, MEM_COMMIT, win_prot(prot)) ? 0 : hw_fail();
    return 0;
}

static int map_priv_locked(int64_t off, uint64_t len, int prot)
{
    int k = pc_find(off);
    if (pc[k].kind == PRIV && pc[k].off + (int64_t)pc[k].len >= off + (int64_t)len &&
        (pc[k].off != off || pc[k].len != len))
        return priv_inplace(off, len, prot);
    int i = carve(off, len);
    if (i < 0) return -1;
    if (!va2(GetCurrentProcess(), at(off), len, MEM_RESERVE | MEM_REPLACE_PLACEHOLDER, PAGE_NOACCESS, NULL, 0))
        return hw_fail();
    pc[i].kind = PRIV;
    if ((prot & 7) && !VirtualAlloc(at(off), len, MEM_COMMIT, win_prot(prot))) return hw_fail();
    return 0;
}

static int map_view_locked(int64_t off, uint64_t len, int prot, HANDLE sec, uint64_t secoff)
{
    int i = carve(off, len);
    if (i < 0) return -1;
    DWORD wp = (prot & 2) ? PAGE_READWRITE : PAGE_READONLY;
    if (!mv3(sec, GetCurrentProcess(), at(off), secoff, len, MEM_REPLACE_PLACEHOLDER, wp, NULL, 0)) return hw_fail();
    pc[i].kind = VIEW;
    pc[i].sec = sec;
    return 0;
}

int host_commit(uint32_t off, uint32_t len)
{
    AcquireSRWLockExclusive(&wmu);
    int r = map_priv_locked(off, gran_up(len), 3);
    ReleaseSRWLockExclusive(&wmu);
    return r;
}

void host_decommit(uint32_t off, uint32_t len)
{
    int64_t s = off, e = (int64_t)off + (int64_t)gran_up(len);
    AcquireSRWLockExclusive(&wmu);
    for (int k = pc_find(s); k < npc && pc[k].off < e; k++) {
        struct piece *p = &pc[k];
        int64_t pe = p->off + (int64_t)p->len;
        if (p->kind == HOLE) continue;
        if (p->off >= s && pe <= e) {
            to_hole(k);
        } else if (p->kind == PRIV) {
            int64_t a = p->off > s ? p->off : s, b = pe < e ? pe : e;
            VirtualFree(at(a), (SIZE_T)(b - a), MEM_DECOMMIT);
        } else {
            hw_log("munmap of part of a view at 0x%llx: left mapped", (unsigned long long)p->off);
        }
    }
    ReleaseSRWLockExclusive(&wmu);
}

/* Still committed; the contents may go.  MEM_RESET takes every page it touches, so only the pages wholly inside
 * [off, off+len) (the heap's blocks start and end mid-page, beside live ones), and one call per piece of private
 * memory, as one call cannot cross two of VirtualAlloc's allocations. */
void host_discard(uint32_t off, uint32_t len)
{
    int64_t s = ((int64_t)off + 4095) & ~(int64_t)4095, e = ((int64_t)off + len) & ~(int64_t)4095;
    if (s >= e) return;
    AcquireSRWLockShared(&wmu);
    for (int k = pc_find(s); k < npc && pc[k].off < e; k++) {
        struct piece *p = &pc[k];
        int64_t pe = p->off + (int64_t)p->len, a = p->off > s ? p->off : s, b = pe < e ? pe : e;
        if (p->kind == PRIV && a < b) VirtualAlloc(at(a), (SIZE_T)(b - a), MEM_RESET, PAGE_READWRITE);
    }
    ReleaseSRWLockShared(&wmu);
}

/* ---- mmap ------------------------------------------------------------------------------------ */
#define L_MAP_FIXED 0x10
#define L_MAP_ANONYMOUS 0x20
#define L_MAP_FIXED_NOREPLACE 0x100000

x32p x32h_mmap(x32p addr, uint32_t len, int prot, int flags, int fd, int64_t off)
{
    uint64_t glen = gran_up(len);
    uint32_t a = addr;
    int fixed = flags & (L_MAP_FIXED | L_MAP_FIXED_NOREPLACE), mine = 0;
    if (!fixed || !a) {
        a = host_region_alloc((uint32_t)glen);
        if (!a) {
            host_set_errno(12);
            return (x32p)-1;
        }
        mine = 1;
    }
    if ((uint64_t)a + glen > (1ull << 32) || (a < W_IMAGE && a + glen > W_TOKENS) || (a & (GRAN - 1)) ||
        (off & (GRAN - 1))) {
        if (mine) host_region_free(a, (uint32_t)glen);
        hw_log("mmap 0x%08x+0x%x at file offset 0x%llx: not on the 64 KB granularity", a, len, (unsigned long long)off);
        host_set_errno(22);
        return (x32p)-1;
    }
    HANDLE sec = NULL;
    uint64_t size = 0;
    if (!(flags & L_MAP_ANONYMOUS) && hw_fd_section(fd, &sec, &size)) {
        if (mine) host_region_free(a, (uint32_t)glen);
        host_set_errno(19);   /* ENODEV: only memfds map here */
        return (x32p)-1;
    }
    if (sec && (uint64_t)off + glen > size) {
        if (mine) host_region_free(a, (uint32_t)glen);
        host_set_errno(22);
        return (x32p)-1;
    }
    if ((flags & L_MAP_FIXED_NOREPLACE) && addr && host_range_owned(a, (uint32_t)glen)) {
        host_set_errno(17);   /* EEXIST: malloc grows into its range later, the region allocator owns its own */
        return (x32p)-1;
    }
    AcquireSRWLockExclusive(&wmu);
    int r = 0;
    if (flags & L_MAP_FIXED_NOREPLACE)
        for (int k = pc_find(a); k < npc && pc[k].off < (int64_t)a + (int64_t)glen; k++)
            if (pc[k].kind != HOLE) {
                host_set_errno(17);
                r = -1;
                break;
            }
    if (!r) r = sec ? map_view_locked(a, glen, prot, sec, (uint64_t)off) : map_priv_locked(a, glen, prot);
    ReleaseSRWLockExclusive(&wmu);
    if (r) {
        if (mine) host_region_free(a, (uint32_t)glen);
        return (x32p)-1;
    }
    if (fixed || sec) hw_log("mapped 0x%08x+0x%x%s", a, len, sec ? " (shared memory)" : "");
    return a;
}

int x32h_munmap(x32p addr, uint32_t len)
{
    if (addr >= W_MAPS && addr < W_MAPS_END)
        host_region_free(addr, len);
    else
        host_decommit(addr, len);
    return 0;
}

int x32h_mprotect(x32p addr, uint32_t len, int prot)
{
    int64_t s = addr, e = (int64_t)addr + (int64_t)((len + 4095) & ~4095u);
    int r = 0;
    AcquireSRWLockShared(&wmu);
    for (int k = pc_find(s); k < npc && pc[k].off < e && !r; k++) {
        struct piece *p = &pc[k];
        int64_t a = p->off > s ? p->off : s, b = p->off + (int64_t)p->len < e ? p->off + (int64_t)p->len : e;
        DWORD old;
        if (p->kind == HOLE) {
            host_set_errno(12);
            r = -1;
        } else if (p->kind == PRIV && (prot & 7) && !VirtualAlloc(at(a), (SIZE_T)(b - a), MEM_COMMIT, win_prot(prot))) {
            r = hw_fail();
        } else if (!VirtualProtect(at(a), (SIZE_T)(b - a), win_prot(prot), &old)) {
            r = hw_fail();
        }
    }
    ReleaseSRWLockShared(&wmu);
    return r;
}

int hw_section_view(HANDLE section, uint32_t *off, uint32_t *len)
{
    int r = -1;
    AcquireSRWLockShared(&wmu);
    for (int k = 0; k < npc; k++)
        if (pc[k].kind == VIEW && pc[k].sec == section) {
            *off = (uint32_t)pc[k].off;
            *len = (uint32_t)pc[k].len;
            r = 0;
            break;
        }
    ReleaseSRWLockShared(&wmu);
    return r;
}

/* the agent's checked access: ReadProcessMemory on itself fails on a page that is not there */
int x32h_mem_read(x32p dst, x32p src, uint32_t n)
{
    SIZE_T got = 0;
    return ReadProcessMemory(GetCurrentProcess(), x32_base + src, x32_base + dst, n, &got) && got == n;
}

int x32h_mem_write(x32p dst, x32p src, uint32_t n)
{
    SIZE_T got = 0;
    return WriteProcessMemory(GetCurrentProcess(), x32_base + dst, x32_base + src, n, &got) && got == n;
}
