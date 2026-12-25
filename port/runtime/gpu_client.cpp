/*
 * Stage 9: game side of the shared-memory ring to xsg-gpu (protocol in
 * gpu_ipc.h, design in port/docs/STAGE9_GPU.md).
 *
 * GIF data is appended in place into an open GPU_MSG_GIF message (up to
 * kChunk bytes reserved contiguously in the ring); the message is closed and
 * published when the path changes, when it is full, or before any other
 * message.  So the consumer sees exactly the order of the producer's calls,
 * and the data is copied out of game memory at the time of the DMA kick.
 */
#include "gpu_client.h"
#include "xsg_settings.h"
#include "gpu_ipc.h"

#include <emmintrin.h>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <csignal>
#include <algorithm>
#include <cstring>
#include <strings.h>
#include <ctime>
#include <fcntl.h>
#include <string>
#include <unistd.h>
#include <vector>
#ifdef _WIN32
#include "xsg_win32_ipc.h"   /* Windows: named events for the shared words, a file mapping */
#else
#include <linux/futex.h>
#include <spawn.h>
#include <sys/mman.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#endif

extern "C" {
#include "xsg_rt.h"
}

#ifndef _WIN32
extern char** environ;
#else
extern "C" const char* xsg_w32_exe_path(void);   /* win32/platform_win32.c */
#endif

extern "C" void pm_save_finish(void);   // pcmenu/pm_save.c

namespace xsggpu {
namespace {

using u8 = std::uint8_t;
using u32 = std::uint32_t;
using u64 = std::uint64_t;

constexpr u32 kMask = XSG_GPU_RING - 1;
constexpr u32 kChunk = 64u << 10;
constexpr u32 kSlack = 1024u << 10;  // a PACKED packet may run past kChunk by this much

GpuShm* shm;
u8* ring;
u8* reply;
#ifdef _WIN32
HANDLE child_h;   /* xsg-gpu.exe; in a kill-on-close job, so it ends with the game */
#else
pid_t child = -1;
#endif
u32 wpos;
bool open_msg;
u32 open_at, open_len;
int open_path;
u32 seq;
u64 priv_sent[0x20];
bool priv_valid[0x20];
u64 stalls;

#ifdef _WIN32
long Futex(volatile u32* a, int op, u32 v, const timespec* ts) { return xsg_w32_futex(a, op, v, ts); }

void CheckChild() {
    DWORD code = 0;
    if (child_h && WaitForSingleObject(child_h, 0) == WAIT_OBJECT_0) {
        GetExitCodeProcess(child_h, &code);
        xsg_logf("[gpu] xsg-gpu exited (status %d); the game stops too\n", int(code));
        pm_save_finish();
        std::_Exit(int(code));
    }
}
#else
long Futex(volatile u32* a, int op, u32 v, const timespec* ts) {
    return syscall(SYS_futex, (u32*)a, op, v, ts, nullptr, 0);
}

/* Steam, and a desktop that logs out, end a game with SIGTERM (or SIGHUP): it goes when a save being written is on the disk,
   and xsg-gpu first writes a settings change it still holds (SDL makes the signal its window's closing). */
volatile sig_atomic_t g_term;
void OnTerm(int) { g_term = 1; }

void CheckChild() {
    int status = 0;
    if (g_term) {
        xsg_logf("[gpu] asked to stop: the game ends\n");
        pm_save_finish();
        if (child > 0) {
            kill(child, SIGTERM);
            for (int i = 0; i < 40 && waitpid(child, &status, WNOHANG) != child; ++i) usleep(50 * 1000);   // 2 s at most
        }
        std::_Exit(0);
    }
    if (child > 0 && waitpid(child, &status, WNOHANG) == child) {
        const int code = WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
        xsg_logf("[gpu] xsg-gpu exited (status %d); the game stops too\n", code);
        pm_save_finish();
        std::_Exit(code);
    }
}
#endif

/* Make the ring up to wpos visible to xsg-gpu.  A full (fenced) publish per
   message was ~3% of the game thread: GIF chunks and native messages publish
   lazily, every 128 KB; control messages (the vsync) and a full ring at once
   (force).  Not at once when the renderer waits, either: it is faster than the
   game, so it waited, and was woken, for nearly every message, and each time cost
   both of them a trip into the kernel. */
u32 published;
void Publish(bool force = false) {
    if (!force && wpos - published < (128u << 10)) return;
    published = wpos;
    __atomic_store_n(&shm->wpos, wpos, __ATOMIC_SEQ_CST);
    if (__atomic_load_n(&shm->wpos_waiting, __ATOMIC_SEQ_CST)) Futex(&shm->wpos, FUTEX_WAKE, 1, nullptr);
}

/* n contiguous free bytes at wpos (padding the ring's tail if needed).
   Blocks while the ring is full: back-pressure, never a drop. */
void Reserve(u32 n) {
    const u32 tail = XSG_GPU_RING - (wpos & kMask);
    const u32 need = n > tail ? n + tail : n;
    for (;;) {
        u32 rpos = __atomic_load_n(&shm->rpos, __ATOMIC_ACQUIRE);
        if (XSG_GPU_RING - (wpos - rpos) >= need) break;
        stalls++;
        Publish(true);   // the renderer must see what is queued to make room
        __atomic_store_n(&shm->rpos_waiting, 1u, __ATOMIC_SEQ_CST);
        rpos = __atomic_load_n(&shm->rpos, __ATOMIC_SEQ_CST);
        if (XSG_GPU_RING - (wpos - rpos) < need) {
            timespec ts = {0, 50 * 1000 * 1000};
            Futex(&shm->rpos, FUTEX_WAIT, rpos, &ts);
            CheckChild();
        }
        __atomic_store_n(&shm->rpos_waiting, 0u, __ATOMIC_SEQ_CST);
    }
    if (n > tail) {
        GpuMsg pad = {GPU_MSG_PAD, 0, 0, 0};
        std::memcpy(ring + (wpos & kMask), &pad, sizeof pad);
        wpos += tail;
        Publish();
    }
}

void Close() {
    if (!open_msg) return;
    open_msg = false;
    GpuMsg h = {GPU_MSG_GIF, open_len, u32(open_path), 0};
    std::memcpy(ring + (open_at & kMask), &h, sizeof h);
    wpos = open_at + 16 + open_len;
    Publish();
}

void Send(u32 type, u32 a, u32 b, const void* payload, u32 len) {
    Close();
    const u32 padded = (len + 15) & ~15u;
    Reserve(16 + padded);
    GpuMsg h = {type, padded, a, b};
    std::memcpy(ring + (wpos & kMask), &h, sizeof h);
    if (len) std::memcpy(ring + ((wpos + 16) & kMask), payload, len);
    wpos += 16 + padded;
    Publish(type != GPU_MSG_NATIVE);
}

void WaitReply(u32 s) {
    for (;;) {
        u32 r = __atomic_load_n(&shm->reply_seq, __ATOMIC_ACQUIRE);
        if (r == s) return;
        timespec ts = {0, 50 * 1000 * 1000};
        Futex(&shm->reply_seq, FUTEX_WAIT, r, &ts);
        CheckChild();
    }
}

#ifdef _WIN32
std::string DefaultBin() {   /* <dir of xsg.exe>\gpu\xsg-gpu.exe */
    std::string s = xsg_w32_exe_path();
    const size_t sl = s.find_last_of("\\/");
    if (sl == std::string::npos) return "gpu\\xsg-gpu.exe";
    return s.substr(0, sl) + "\\gpu\\xsg-gpu.exe";
}

/* The shared memory and the child: an inheritable pagefile-backed mapping whose handle
   value xsg-gpu.exe gets as argv[1] (Linux passes fd 3), and --parent=<pid> for the event
   names (xsg_win32_ipc.h) and its "game went away" check.  The child goes into a job that
   kills it when the game's last handle to the job closes, i.e. when the game exits. */
void* MapShm(HANDLE* out) {
    SECURITY_ATTRIBUTES sa = {sizeof sa, nullptr, TRUE};
    HANDLE h = CreateFileMappingA(INVALID_HANDLE_VALUE, &sa, PAGE_READWRITE, 0, XSG_GPU_SHM_SIZE, nullptr);
    if (!h) { xsg_logf("[gpu] CreateFileMapping: error %lu\n", GetLastError()); return nullptr; }
    void* m = MapViewOfFile(h, FILE_MAP_ALL_ACCESS, 0, 0, XSG_GPU_SHM_SIZE);
    if (!m) { xsg_logf("[gpu] MapViewOfFile of %u bytes: error %lu\n", XSG_GPU_SHM_SIZE, GetLastError()); return nullptr; }
    xsg_w32_ipc_init(m, GetCurrentProcessId());
    *out = h;
    return m;
}

bool SpawnGpu(const std::string& bin, HANDLE map, const char* stream) {
    std::string cmd = "\"" + bin + "\" " + std::to_string((unsigned long long)(uintptr_t)map) +
                      " --parent=" + std::to_string(GetCurrentProcessId());
    if (stream) cmd += std::string(" \"--stream=") + stream + "\"";
    static HANDLE job;
    if (!job) {
        job = CreateJobObjectA(nullptr, nullptr);
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION li = {};
        li.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        if (job) SetInformationJobObject(job, JobObjectExtendedLimitInformation, &li, sizeof li);
    }
    STARTUPINFOA si = {};
    si.cb = sizeof si;
    // xsg-gpu's messages (and its crash report) go to the game's log file when there is one.
    HANDLE log_h = nullptr;
    if (xsg_log_fp && xsg_log_fp != stderr) {
        std::fflush(xsg_log_fp);
        HANDLE h = (HANDLE)_get_osfhandle(_fileno(xsg_log_fp));
        if (h != INVALID_HANDLE_VALUE &&
            DuplicateHandle(GetCurrentProcess(), h, GetCurrentProcess(), &log_h, 0, TRUE, DUPLICATE_SAME_ACCESS)) {
            si.dwFlags = STARTF_USESTDHANDLES;
            si.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
            si.hStdOutput = log_h;
            si.hStdError = log_h;
        }
    }
    PROCESS_INFORMATION pi = {};
    std::vector<char> line(cmd.begin(), cmd.end());
    line.push_back(0);
    if (!CreateProcessA(bin.c_str(), line.data(), nullptr, nullptr, TRUE, CREATE_SUSPENDED, nullptr, nullptr, &si, &pi)) {
        xsg_logf("[gpu] cannot start %s: error %lu ([debug] gpu_bin in settings.ini overrides the path)\n", bin.c_str(),
                 GetLastError());
        if (log_h) CloseHandle(log_h);
        return false;
    }
    if (log_h) CloseHandle(log_h);
    if (job && !AssignProcessToJobObject(job, pi.hProcess))
        xsg_logf("[gpu] could not put xsg-gpu in a job (error %lu): it may outlive a crashed game\n", GetLastError());
    ResumeThread(pi.hThread);
    CloseHandle(pi.hThread);
    child_h = pi.hProcess;
    return true;
}
#else
std::string DefaultBin() {
    char buf[4096];
    ssize_t n = readlink("/proc/self/exe", buf, sizeof buf - 1);
    if (n <= 0) return "xsg-gpu";
    buf[n] = 0;
    std::string s(buf);
    return s.substr(0, s.rfind('/')) + "/gpu/xsg-gpu";
}
#endif

}  // namespace

bool Active() { return shm != nullptr; }

bool Start(const char* stream) {
#ifdef _WIN32
    HANDLE map = nullptr;
    void* m = MapShm(&map);
    if (!m) return false;
#else
    int fd = memfd_create("xsg-gpu-ring", MFD_CLOEXEC);
    if (fd < 0 || ftruncate(fd, XSG_GPU_SHM_SIZE) != 0) {
        xsg_logf("[gpu] memfd: %s\n", std::strerror(errno));
        return false;
    }
    void* m = mmap(nullptr, XSG_GPU_SHM_SIZE, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (m == MAP_FAILED) {
        xsg_logf("[gpu] mmap of %u bytes: %s\n", XSG_GPU_SHM_SIZE, std::strerror(errno));
        return false;
    }
#endif
    GpuShm* s = static_cast<GpuShm*>(m);
    std::memset(s, 0, sizeof *s);
    s->magic = XSG_GPU_MAGIC;
    s->version = XSG_GPU_VERSION;
    s->ring_size = XSG_GPU_RING;
    s->reply_size = XSG_GPU_REPLY;
    s->reply_seq = ~0u;

    // xsg-gpu reads the same settings.ini (XSG_CONFIG is inherited); the
    // live-stream FIFO, which only one process may feed, goes on its command line.
    const char* bin_cfg = xsg_cfg("debug.gpu_bin");
    std::string bin = bin_cfg ? bin_cfg : DefaultBin();
#ifdef _WIN32
    if (!SpawnGpu(bin, map, stream)) return false;
    CloseHandle(map);   /* the child has its own copy; the view keeps the section alive here */
    const int pid = int(GetProcessId(child_h));
#else
    std::string fd_arg = std::to_string(XSG_GPU_FD), stream_arg = std::string("--stream=") + (stream ? stream : "");
    char* argv[] = {&bin[0], &fd_arg[0], stream ? &stream_arg[0] : nullptr, nullptr};
    posix_spawn_file_actions_t fa;
    posix_spawn_file_actions_init(&fa);
    posix_spawn_file_actions_adddup2(&fa, fd, XSG_GPU_FD);
    /* The log goes through a copy above XSG_GPU_FD: the log file itself is often fd 3, which the
       ring has just replaced in the child, and xsg-gpu then wrote its messages into the ring's
       header and crashed at start (seen on Linux, at random, on 2026-12-25). */
    int log_fd = -1;
    if (xsg_log_fp && xsg_log_fp != stderr) {   // xsg-gpu's messages go to the game's log file too
        std::fflush(xsg_log_fp);
        log_fd = fcntl(fileno(xsg_log_fp), F_DUPFD_CLOEXEC, XSG_GPU_FD + 1);
        if (log_fd >= 0) {
            posix_spawn_file_actions_adddup2(&fa, log_fd, 1);
            posix_spawn_file_actions_adddup2(&fa, log_fd, 2);
        }
    }
    pid_t pid;
    std::vector<char*> env;
    for (char** e = environ; *e; ++e) env.push_back(*e);
    env.push_back(nullptr);
    int rc = posix_spawn(&pid, bin.c_str(), &fa, nullptr, argv, env.data());
    posix_spawn_file_actions_destroy(&fa);
    close(fd);
    if (log_fd >= 0) close(log_fd);
    if (rc != 0) {
        xsg_logf("[gpu] cannot start %s: %s ([debug] gpu_bin in settings.ini overrides the path)\n", bin.c_str(), std::strerror(rc));
        return false;
    }
    child = pid;
    std::signal(SIGTERM, OnTerm);
    std::signal(SIGHUP, OnTerm);
#endif
    shm = s;
    ring = static_cast<u8*>(m) + XSG_GPU_HDR;
    reply = ring + XSG_GPU_RING;
    for (int i = 0; i < 400; ++i) {    // up to 20 s for the Vulkan device
        u32 r = __atomic_load_n(&s->ready, __ATOMIC_ACQUIRE);
        if (r == 1) break;
        if (r == 2) { xsg_logf("[gpu] xsg-gpu failed to start its renderer\n"); std::_Exit(1); }
        timespec ts = {0, 50 * 1000 * 1000};
        Futex(&s->ready, FUTEX_WAIT, r, &ts);
        CheckChild();
    }
    if (s->ready != 1) { xsg_logf("[gpu] xsg-gpu did not come up\n"); std::_Exit(1); }
    xsg_logf("[gpu] xsg-gpu pid %d up (%s), ring %u MB\n", int(pid), bin.c_str(), XSG_GPU_RING >> 20);
    return true;
}

/* GIF packet position per path, so a message is only cut where paraLLEl-GS
   copes with it: on a tag boundary or inside IMAGE data.  (Its PACKED fast
   path sizes a batch from the whole call, `size / nreg`, not what is left of
   it, so a call that ends inside a PACKED packet overruns.) */
struct PathState { u32 left = 0; bool image = false; };
PathState pstate[4];

void Track(PathState& ps, u64 lo) {
    // lo is a GIF tag: the body length that follows it.
    const u32 nloop = u32(lo & 0x7fff), flg = u32(lo >> 58) & 3;
    u32 nreg = u32(lo >> 60) & 15;
    if (!nreg) nreg = 16;
    ps.image = flg >= 2;
    ps.left = flg == 0 ? nloop * nreg : flg == 1 ? (nloop * nreg + 1) / 2 : nloop;
}

/* Room for one more qword on `path` in the open message, opening a new one
   if needed.  Returns how many qwords may be appended in one run. */
u32 Room(int path) {
    const PathState& ps = pstate[path & 3];
    const bool can_cut = ps.left == 0 || ps.image;
    const u32 limit = can_cut ? kChunk : kChunk + kSlack;
    if (!open_msg || open_path != path || open_len + 16 > limit) {
        if (open_msg && open_path == path && !can_cut) {
            static bool told;
            if (!told) { told = true; xsg_logf("[gpu] a PACKED GIF packet over %u KB was cut\n", kSlack >> 10); }
        }
        Close();
        Reserve(16 + kChunk + kSlack);
        open_msg = true;
        open_at = wpos;
        open_len = 0;
        open_path = path;
        return kChunk / 16;
    }
    return (limit - open_len) / 16;
}

void Append(const u8* b, u32 k) {
    const u32 at = (open_at + 16 + open_len) & kMask;
    if (k <= 64)   // (most: a batch's packet.  Windows' 32-bit memcpy takes longer to begin than these take)
        for (u32 i = 0; i < k; ++i) _mm_storeu_si128(reinterpret_cast<__m128i*>(ring + at + i * 16), _mm_loadu_si128(reinterpret_cast<const __m128i*>(b + i * 16)));
    else std::memcpy(ring + at, b, size_t(k) * 16);   // Reserve made it contiguous
    open_len += k * 16;
}

void GifBlock(int path, const void* p, u32 n) {
    const u8* b = static_cast<const u8*>(p);
    PathState& ps = pstate[path & 3];
    while (n) {
        u32 room = Room(path);
        if (ps.left == 0) {                 // a tag
            u64 lo;
            std::memcpy(&lo, b, 8);
            Append(b, 1);
            Track(ps, lo);
            b += 16; n--;
            continue;
        }
        u32 k = std::min(std::min(room, n), ps.left);
        if (ps.image) {   // a texture stays in one piece when it can (the GS then copies it once less)
            const u32 all = std::min(n, ps.left);
            if (all > (kChunk + kSlack - open_len) / 16 && all <= (kChunk + kSlack) / 16) { Close(); Room(path); }
            k = std::max(k, std::min(all, (kChunk + kSlack - open_len) / 16));
        }
        Append(b, k);
        ps.left -= k;
        b += size_t(k) * 16;
        n -= k;
    }
}

/* A VU1 program with no triangle left to draw kicks its input batch's header: a tag of 16 PRIM registers, so
   n x 16 quadwords of vertex data are written to PRIM in turn.  Nothing is drawn, and only the last write is
   left when the next tag comes: it goes alone.  (A third of the GIF bytes in the field; xsg-gpu parsed each
   four times.) */
void GifPacket(int path, const void* p, u32 n) {
    u64 q[4];
    std::memcpy(q, p, 16);
    const u32 nloop = u32(q[0] & 0x7fff), nreg = (u32(q[0] >> 60) & 15) ? u32(q[0] >> 60) & 15 : 16;
    const bool prim_only = (nreg == 16 ? q[1] : q[1] & ((1ull << (4 * nreg)) - 1)) == 0;
    if (n > 2 && prim_only && (u32(q[0] >> 58) & 3) == 0 && n == 1 + nloop * nreg && pstate[path & 3].left == 0) {
        q[0] = (q[0] & ~(0x7fffull | 15ull << 60)) | 1 | 1ull << 60;   // NLOOP 1, NREG 1, the rest as it was
        std::memcpy(q + 2, static_cast<const u8*>(p) + size_t(n - 1) * 16, 16);
        GifBlock(path, q, 2);
        return;
    }
    GifBlock(path, p, n);
}

void Gif(int path, u64 lo, u64 hi) {
    u8 q[16];
    std::memcpy(q, &lo, 8);
    std::memcpy(q + 8, &hi, 8);
    GifBlock(path, q, 1);
}

void SyncPriv() {
    // PMODE..BGCOLOR (0x0000-0x00E0) and CSR/IMR/BUSDIR/SIGLBLID (0x1000-0x1080).
    for (u32 i = 0; i < 0x20; ++i) {
        const u32 off = i < 0x10 ? i * 0x10 : 0x1000 + (i - 0x10) * 0x10;
        if (i >= 0x19) break;
        const u64 v = *reinterpret_cast<volatile u64*>(uintptr_t(PS2_GSPRIV_BASE + off));
        if (priv_valid[i] && priv_sent[i] == v) continue;
        priv_valid[i] = true;
        priv_sent[i] = v;
        Send(GPU_MSG_PRIV, off, 0, &v, 8);
    }
}

void Vsync(u32 frame, u32 field) {
    SyncPriv();
    __atomic_store_n(&shm->game_vblank, frame, __ATOMIC_RELEASE);
    Send(GPU_MSG_VSYNC, frame, field, nullptr, 0);
    static u32 n;
    if (++n % 16 == 0) CheckChild();   // the window closed: a menu sends too little to fill the ring and find out there
    if (n % 600 == 0)
        xsg_logf("[gpu] vblank %u: renderer at vsync %u, ring %u KB queued, %llu full-ring stalls\n", frame,
                 __atomic_load_n(&shm->vsyncs_done, __ATOMIC_ACQUIRE),
                 (wpos - __atomic_load_n(&shm->rpos, __ATOMIC_ACQUIRE)) >> 10, (unsigned long long)stalls);
}

const u8* ReadVram() {
    SyncPriv();
    const u32 s = ++seq;
    Send(GPU_MSG_READ_VRAM, s, 0, nullptr, 0);
    WaitReply(s);
    return reply;
}

void ReadFifo(void* dst, u32 qwords) {
    u8* d = static_cast<u8*>(dst);
    while (qwords) {
        const u32 n = std::min(qwords, XSG_GPU_REPLY / 16);
        const u32 s = ++seq;
        Send(GPU_MSG_READ_FIFO, s, n, nullptr, 0);
        WaitReply(s);
        std::memcpy(d, reply, size_t(n) * 16);
        d += size_t(n) * 16;
        qwords -= n;
    }
}

void Flush() { Close(); Publish(true); }

void Native(u32 kind, u32 nvert, const void* payload, u32 len) { Send(GPU_MSG_NATIVE, kind, nvert, payload, len); }
void* NativeBegin(u32 len) {
    Close();
    Reserve(16 + ((len + 15) & ~15u));
    return ring + ((wpos + 16) & kMask);
}
void NativeEnd(u32 kind, u32 nvert, u32 len) {
    const u32 padded = (len + 15) & ~15u;
    GpuMsg h = {GPU_MSG_NATIVE, padded, kind, nvert};
    std::memcpy(ring + (wpos & kMask), &h, sizeof h);
    wpos += 16 + padded;
    Publish();
}

void* EngineBegin(u32 len) { return NativeBegin(len); }
void EngineEnd(u32 kind, u32 id, u32 len) {
    const u32 padded = (len + 15) & ~15u;
    const GpuMsg h = {GPU_MSG_EG, padded, kind, id};
    std::memcpy(ring + (wpos & kMask), &h, sizeof h);
    wpos += 16 + padded;
    Publish();
}

/* Stage 10: a consistent copy of the live pad block (seqlock read). */
int PadRead(unsigned* buttons, unsigned char stick[4], unsigned char press[12]) {
    if (!shm) return 0;
    const GpuPad* p = reinterpret_cast<const GpuPad*>(reinterpret_cast<const u8*>(shm) + XSG_GPU_PAD_OFF);
    for (int tries = 0; tries < 1000; ++tries) {
        const u32 s0 = __atomic_load_n(&p->seq, __ATOMIC_ACQUIRE);
        if (s0 & 1) continue;
        if (!p->active) return 0;
        const u32 b = p->buttons;
        u8 st[4], pr[12];
        for (int i = 0; i < 4; ++i) st[i] = u8(p->stick[i]);
        for (int i = 0; i < 12; ++i) pr[i] = u8(p->press[i]);
        __atomic_thread_fence(__ATOMIC_ACQUIRE);
        if (__atomic_load_n(&p->seq, __ATOMIC_RELAXED) != s0) continue;
        *buttons = b;
        std::memcpy(stick, st, 4);
        std::memcpy(press, pr, 12);
        return 1;
    }
    return 0;
}

}  // namespace xsggpu

namespace xsggpu {
/* In-game menu: a consistent copy of the settings block; 1 when valid. */
int SettingsRead(GpuSettings* out) {
    if (!shm) return 0;
    const GpuSettings* p = reinterpret_cast<const GpuSettings*>(reinterpret_cast<const u8*>(shm) + XSG_GPU_SETTINGS_OFF);
    for (int tries = 0; tries < 1000; ++tries) {
        const u32 s0 = __atomic_load_n(&p->seq, __ATOMIC_ACQUIRE);
        if (s0 & 1) continue;
        if (!p->valid) return 0;
        GpuSettings c;
        std::memcpy(&c, (const void*)p, sizeof c);
        __atomic_thread_fence(__ATOMIC_ACQUIRE);
        if (__atomic_load_n(&p->seq, __ATOMIC_RELAXED) != s0) continue;
        *out = c;
        return 1;
    }
    return 0;
}

/* "Restart now": end xsg-gpu, then exec this program again with the same
   command line; the new run reads settings.ini afresh. */
[[noreturn]] void Restart() {
    xsg_logf("[settings] restart requested by the menu\n");
#ifdef _WIN32
    if (child_h) {
        TerminateProcess(child_h, 0);
        WaitForSingleObject(child_h, 5000);
    }
    STARTUPINFOW si = {};
    si.cb = sizeof si;
    PROCESS_INFORMATION pi = {};
    std::fflush(nullptr);
    std::wstring line = GetCommandLineW();
    if (CreateProcessW(nullptr, &line[0], nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) {
        CloseHandle(pi.hThread);
        WaitForSingleObject(pi.hProcess, INFINITE);   /* stay the parent a console/launcher waits on */
        DWORD code = 0;
        GetExitCodeProcess(pi.hProcess, &code);
        std::_Exit(int(code));
    }
    xsg_logf("[settings] restart failed: error %lu\n", GetLastError());
    std::_Exit(1);
#else
    if (child > 0) {
        kill(child, SIGTERM);
        waitpid(child, nullptr, 0);
    }
    std::vector<std::string> args;
    if (FILE* f = std::fopen("/proc/self/cmdline", "rb")) {
        std::string cur;
        int c;
        while ((c = std::fgetc(f)) != EOF) {
            if (c == 0) { args.push_back(cur); cur.clear(); }
            else cur += char(c);
        }
        std::fclose(f);
    }
    std::vector<char*> argv;
    for (auto& a : args) argv.push_back(&a[0]);
    argv.push_back(nullptr);
    std::fflush(nullptr);
    execv("/proc/self/exe", argv.data());
    xsg_logf("[settings] restart failed: %s\n", std::strerror(errno));
    std::_Exit(1);
#endif
}

/* First-run setup (port/docs/SETUP.md): xsg-gpu shows its setup screen until the user picks a
   valid disc image (saved there as [game] iso) or quits.  Synchronous; the game waits. */
int Setup(unsigned reason, const char* tried, const char* search_dir, char* out, unsigned len) {
    if (!shm) return -1;
    static GpuSetupReq req;
    std::memset(&req, 0, sizeof req);
    req.reason = reason;
    std::snprintf(req.path, sizeof req.path, "%s", tried ? tried : "");
    std::snprintf(req.search_dir, sizeof req.search_dir, "%s", search_dir ? search_dir : "");
    const u32 s = ++seq;
    Send(GPU_MSG_SETUP, s, 0, &req, sizeof req);
    WaitReply(s);   // the window closed: xsg-gpu exits and CheckChild ends the game with it
    const GpuSetupReply* r = reinterpret_cast<const GpuSetupReply*>(reply);
    if (r->ok != 1) return r->ok == 2 ? -2 : 0;   // 2: no window to show it in (headless)
    std::snprintf(out, len, "%.*s", int(sizeof r->path), r->path);
    return 1;
}

}  // namespace xsggpu

/* C entry for disc.c: 1 = a path in out, 0 = the user quit, -1 = no xsg-gpu (soft GS), -2 = xsg-gpu has no window. */
extern "C" int xsg_gpu_setup(unsigned reason, const char* tried, const char* search_dir, char* out, unsigned len) {
    return xsggpu::Setup(reason, tried, search_dir, out, len);
}

/* A PNG of the next vsync's finished picture, the UI included (agent.c). */
extern "C" void xsg_gpu_ui_shot(const char* path) {
    if (!xsggpu::shm || !path) return;
    char buf[1024] = {};
    std::snprintf(buf, sizeof buf, "%s", path);
    xsggpu::Send(GPU_MSG_UI_SHOT, 0, 0, buf, uint32_t((std::strlen(buf) + 16) & ~size_t(15)));
}

/* The native PC menu's block (pcmenu/pm_core.c); null without xsg-gpu. */
extern "C" void* xsg_gpu_pm_base(void) {
    return xsggpu::shm ? reinterpret_cast<uint8_t*>(xsggpu::shm) + XSG_GPU_PM_OFF : nullptr;
}
extern "C" void xsg_gpu_ui_file(const void* data, unsigned size) {
    if (xsggpu::shm && data && size) xsggpu::Send(GPU_MSG_UI_FILE, 0, 0, data, (size + 15) & ~15u);
}
/* The pictures of the U.M.N. text `serial` (pm_core.c); size 0: that one is not there. */
extern "C" void xsg_gpu_ui_doc(uint32_t serial, int n, const void* const* file, const int* size) {
    if (!xsggpu::shm) return;
    std::vector<uint8_t> buf(size_t(n) * 4);
    for (int i = 0; i < n; ++i) {
        std::memcpy(&buf[size_t(i) * 4], &size[i], 4);
        const auto* p = static_cast<const uint8_t*>(file[i]);
        if (size[i] > 0) buf.insert(buf.end(), p, p + size[i]);
        buf.resize((buf.size() + 3) & ~size_t(3));
    }
    xsggpu::Send(GPU_MSG_UI_DOC, serial, uint32_t(n), buf.data(), uint32_t(buf.size()));
}
/* The picture on screen now, without UI, as w x h RGB (w * h * 3 bytes); 0: no xsg-gpu. */
extern "C" int xsg_gpu_thumb(void* rgb, int w, int h) {
    if (!xsggpu::shm || w <= 0 || h <= 0 || uint32_t(w * h * 3) > XSG_GPU_REPLY) return 0;
    const uint32_t s = ++xsggpu::seq;
    xsggpu::Send(GPU_MSG_THUMB, s, uint32_t(w) | uint32_t(h) << 16, nullptr, 0);
    xsggpu::WaitReply(s);
    std::memcpy(rgb, xsggpu::reply, size_t(w) * h * 3);
    return 1;
}

/* The same, without waiting (up to XSG_GPU_PIC_MAX bytes): the seq to take it with; 0: no xsg-gpu. */
extern "C" unsigned xsg_gpu_thumb_ask(int w, int h) {
    if (!xsggpu::shm || w <= 0 || h <= 0 || uint32_t(w * h * 3) > XSG_GPU_PIC_MAX) return 0;
    const uint32_t s = ++xsggpu::seq;
    xsggpu::Send(GPU_MSG_THUMB, s, uint32_t(w) | uint32_t(h) << 16 | GPU_THUMB_LATER, nullptr, 0);
    return s;
}
/* Any thread: waits for it, a second at most.  0: none came. */
extern "C" int xsg_gpu_thumb_take(unsigned seq, void* rgb, int w, int h) {
    if (!seq) return 0;
    const GpuPic* p = reinterpret_cast<const GpuPic*>(reinterpret_cast<const uint8_t*>(xsggpu::shm) + XSG_GPU_PIC_OFF);
    for (int i = 0; __atomic_load_n(&p->seq, __ATOMIC_ACQUIRE) != seq; ++i) {
        if (i == 500) return 0;
        const timespec ts = {0, 2 * 1000 * 1000};
        nanosleep(&ts, nullptr);
    }
    if (int(p->w) != w || int(p->h) != h) return 0;
    std::memcpy(rgb, p->rgb, size_t(w) * h * 3);
    return 1;
}

/* The same picture, blurred, becomes what the native menu is drawn over; no reply. */
extern "C" void xsg_gpu_backdrop(void) {
    if (xsggpu::shm) xsggpu::Send(GPU_MSG_THUMB, 0, 0, nullptr, 0);
}
extern "C" void xsg_gpu_ui_press(const char* what) {
    if (!xsggpu::shm || !what) return;
    char buf[512] = {};
    std::snprintf(buf, sizeof buf, "%s", what);
    xsggpu::Send(GPU_MSG_UI_PRESS, 0, 0, buf, uint32_t((std::strlen(buf) + 16) & ~size_t(15)));
}

/* The shared block (mouse.cpp reads GpuMouse from it); null without xsg-gpu. */
extern "C" void* xsg_gpu_shm_base(void) { return xsggpu::shm; }

/* The game stands still (pcmenu/pm_system.c): what xsg-gpu wants held, and a vsync without a new picture. */
static GpuSettings* SettingsBlock() {
    return reinterpret_cast<GpuSettings*>(reinterpret_cast<uint8_t*>(xsggpu::shm) + XSG_GPU_SETTINGS_OFF);
}
extern "C" unsigned xsg_gpu_hold(void) {
    return xsggpu::shm ? __atomic_load_n(&SettingsBlock()->hold, __ATOMIC_ACQUIRE) : 0;
}
extern "C" void xsg_gpu_tick(unsigned frame) {
    if (!xsggpu::shm) return;
    xsggpu::Send(GPU_MSG_VSYNC, frame, (frame & 1) | GPU_VSYNC_HELD, nullptr, 0);
    xsggpu::CheckChild();
}
/* The width of the picture shown, PS2 pixels; 0: not known. */
extern "C" unsigned xsg_gpu_wide_w(void) {
    return xsggpu::shm ? __atomic_load_n(&SettingsBlock()->wide_w, __ATOMIC_RELAXED) : 0;
}
/* The game's clock: vblank `frame` is over at `ns`, and one lasts `period` ns (0: they are not timed). */
extern "C" void xsg_gpu_clock(unsigned frame, long long ns, unsigned period) {
    if (!xsggpu::shm) return;
    GpuShm& s = *xsggpu::shm;
    const uint64_t at = uint64_t(ns - (long long)frame * period);
    if (period == s.period_ns && uint32_t(at) == s.vblank0_lo && uint32_t(at >> 32) == s.vblank0_hi) return;
    __atomic_store_n(&s.clock_seq, s.clock_seq + 1, __ATOMIC_RELAXED);
    __atomic_thread_fence(__ATOMIC_RELEASE);
    s.period_ns = period;
    s.vblank0_lo = uint32_t(at);
    s.vblank0_hi = uint32_t(at >> 32);
    __atomic_store_n(&s.clock_seq, s.clock_seq + 1, __ATOMIC_RELEASE);
}
/* The renderer wants to know which batch is which (gs_bridge.cpp NativeKey). */
extern "C" unsigned xsg_gpu_draw_keys(void) {
    return xsggpu::shm ? __atomic_load_n(&SettingsBlock()->draw_keys, __ATOMIC_RELAXED) : 0;
}
/* The pad's motors: bits 0-7 the large one's speed, bit 8 the small one on. */
extern "C" void xsg_gpu_rumble(unsigned motors) {
    if (!xsggpu::shm) return;
    GpuPad* p = reinterpret_cast<GpuPad*>(reinterpret_cast<uint8_t*>(xsggpu::shm) + XSG_GPU_PAD_OFF);
    __atomic_store_n(&p->rumble, motors, __ATOMIC_RELAXED);
}

/* Returns 0 when xsg-gpu is not running or publishes no input (headless). */

extern "C" int xsg_gpu_pad_read(unsigned* buttons, unsigned char stick[4], unsigned char press[12]) {
    return xsggpu::PadRead(buttons, stick, press);
}

/* Once per vblank (kernel.c): the menu's live settings.  Returns 1 and fills
   the out values when they changed since the last call (frame_us may be
   XSG_GPU_FRAME_US_KEEP); a restart request does not return. */
extern "C" int xsg_gpu_settings_poll(unsigned* frame_us, int* audio_on, int vol[4]) {
    static GpuSettings last;
    static bool have;
    GpuSettings s;
    if (!xsggpu::SettingsRead(&s)) return 0;
    if (s.restart) xsggpu::Restart();
    if (have && s.frame_us == last.frame_us && s.audio_on == last.audio_on &&
        std::memcmp((const void*)s.vol, (const void*)last.vol, sizeof s.vol) == 0)
        return 0;
    last = s;
    have = true;
    *frame_us = s.frame_us;
    *audio_on = int(s.audio_on);
    for (int i = 0; i < 4; ++i) vol[i] = int(s.vol[i]);
    return 1;
}

/* [game] text_speed (twsys_init.c TWIN_popCF): characters a dialogue window types per frame;
   normal is the PS2's 2, instant -1 (MSG_queuePop: no limit, the rest of the line). */
extern "C" int xsg_text_speed(void) {
    static unsigned gen = ~0u;
    static int n = 2;
    const unsigned g = __atomic_load_n(&xsg_cfg_gen, __ATOMIC_ACQUIRE);
    if (g != gen) {
        gen = g;
        const char* v = xsg_cfg("game.text_speed");
        n = !v || !std::strcmp(v, "normal") ? 2 : !std::strcmp(v, "fast") ? 6 : !std::strcmp(v, "instant") ? -1 : 2;
    }
    return n;
}

/* The modern UI ([display] ui; anything but "original"): the native menus (pcmenu/), and everything outside them that
   hud.c publishes, drawn by xsg-gpu. */
extern "C" int xsg_ui_modern(void) {
    static unsigned gen = ~0u;
    static int on;
    const unsigned g = __atomic_load_n(&xsg_cfg_gen, __ATOMIC_ACQUIRE);
    if (g != gen) {
        gen = g;
        const char* v = xsg_cfg("display.ui");
        on = !v || std::strcmp(v, "original") != 0;
    }
    return on && xsggpu::shm;
}

/* A whole picture (the title screen's): sent once, upscaled by xsg-gpu. */
extern "C" void xsg_ui_image(int id, const void* rgba, int w, int h) {
    if (!xsggpu::shm || !rgba || w <= 0 || h <= 0) return;
    xsggpu::Send(GPU_MSG_UI_IMAGE, uint32_t(id), uint32_t(w) | uint32_t(h) << 16, rgba, uint32_t(w * h * 4));
}

/* The title's Settings choice: ask xsg-gpu to open its settings menu. */
extern "C" void xsg_ui_open_settings(void) {
    if (!xsggpu::shm) return;
    GpuSettings* p = reinterpret_cast<GpuSettings*>(reinterpret_cast<uint8_t*>(xsggpu::shm) + XSG_GPU_SETTINGS_OFF);
    __atomic_add_fetch(&p->open_req, 1u, __ATOMIC_RELEASE);
}

/* The title's Quit: as closing the window. */
extern "C" void xsg_ui_quit(void) {
    if (xsggpu::shm) __atomic_add_fetch(&SettingsBlock()->quit_req, 1u, __ATOMIC_RELEASE);
}

/* Audio ring (gpu_ipc.h GpuAudio): the sound driver's output when xsg-gpu plays the audio
   (iop_sound.c).  Single producer: the IOP audio thread. */
static GpuAudio* AudioRing() {
    return xsggpu::shm ? reinterpret_cast<GpuAudio*>(reinterpret_cast<uint8_t*>(xsggpu::shm) + XSG_GPU_AUDIO_OFF) : nullptr;
}
/* 1 once xsg-gpu is up (the ring exists); marks the ring live at `rate`. */
extern "C" int xsg_audio_ring_open(unsigned rate) {
    GpuAudio* a = AudioRing();
    if (!a) return 0;
    if (!a->on) {
        a->rate = rate;
        __atomic_store_n(&a->on, 1u, __ATOMIC_RELEASE);
        xsg_logf("[audio] output through xsg-gpu (SDL3), %u Hz stereo\n", rate);
    }
    return 1;
}
/* Frames written but not yet taken by the device (-1: no ring). */
extern "C" long xsg_audio_ring_queued(void) {
    GpuAudio* a = AudioRing();
    if (!a) return -1;
    return long(__atomic_load_n(&a->wpos, __ATOMIC_RELAXED) - __atomic_load_n(&a->rpos, __ATOMIC_ACQUIRE));
}
/* Appends what fits; returns the frames written. */
extern "C" long xsg_audio_ring_write(const short* s, unsigned frames) {
    GpuAudio* a = AudioRing();
    if (!a) return 0;
    const uint32_t w = a->wpos, r = __atomic_load_n(&a->rpos, __ATOMIC_ACQUIRE);
    const uint32_t room = XSG_GPU_AUDIO_FRAMES - (w - r);
    const uint32_t n = frames < room ? frames : room;
    for (uint32_t i = 0; i < n;) {
        const uint32_t at = (w + i) & (XSG_GPU_AUDIO_FRAMES - 1), k = std::min(n - i, XSG_GPU_AUDIO_FRAMES - at);
        std::memcpy(const_cast<int16_t*>(a->pcm) + size_t(at) * 2, s + size_t(i) * 2, size_t(k) * 4);
        i += k;
    }
    __atomic_store_n(&a->wpos, w + n, __ATOMIC_RELEASE);
    return long(n);
}
