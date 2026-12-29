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
#include "crash.h"
#include "xsg_lang.h"
#include "crash_shared.h"
#include "gpu_stop.h"
#include "xsg_lang.h"
#include "xsg_taps.h"

#include <emmintrin.h>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <csignal>
#include <algorithm>
#include <chrono>
#include <cstring>
#include <strings.h>
#include <ctime>
#include <fcntl.h>
#include <string>
#include <thread>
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
extern "C" void xsg_kernel_dump(void);   // kernel.c
extern "C" volatile unsigned xsg_held_ticks;   // pcmenu/pm_system.c

namespace xsggpu {
bool Relaunch(bool crashed);
[[noreturn]] void Stop(const char* why, int code);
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

/* For the watch (Watch): the game's thread came by (each look at the renderer), it ends in order, the player is on the setup
   screen, the watch ended a renderer that hung */
volatile u32 g_beat;
volatile bool g_ending, g_user_wait, g_hung;
bool g_outside;   /* the last xsg-gpu was ended from outside (Outside) */

/* xsg-gpu, up and running, ended without saying it ends (GpuShm::bye) and not by a fault or a lost card: SIGKILL, the kernel short
   of memory, Task Manager.  It is started again as after a crash.  An end it asked for, a failed start and SIGTERM stay an end. */
bool Outside(bool crashed, int code, int sig) {
    const bool polite = sig == 15 || sig == 1 || sig == 2;   // SIGTERM, SIGHUP, SIGINT
    return !crashed && !polite && code != XSG_GPU_LOST && __atomic_load_n(&shm->ready, __ATOMIC_ACQUIRE) == 1 &&
           !__atomic_load_n(&shm->bye, __ATOMIC_ACQUIRE);
}

/* What the player is told when the renderer ends and does not come back (Stop) */
/* (English here, for the log and the report; the box says them in the language: gpu_stop.cpp) */
const char kAgain[] = N_("The game's renderer stopped, and starting it again did not help, so the game had to stop. What happened since your last save is lost.");
const char kError[] = N_("The game's renderer stopped with an error, so the game had to stop. What happened since your last save is lost.");

#ifdef _WIN32
long Futex(volatile u32* a, int op, u32 v, const timespec* ts) { return xsg_w32_futex(a, op, v, ts); }

void CheckChild() {
    DWORD code = 0;
    __atomic_fetch_add(&g_beat, 1u, __ATOMIC_RELAXED);
    if (child_h && WaitForSingleObject(child_h, 0) == WAIT_OBJECT_0) {
        GetExitCodeProcess(child_h, &code);
        // an exception (the crash report), abort(), or the watch ended it
        g_outside = Outside((code & 0xC0000000u) == 0xC0000000u || code == 3 || g_hung, int(code), 0);
        const bool crashed = (code & 0xC0000000u) == 0xC0000000u || code == 3 || g_hung || g_outside;
        if ((code == XSG_GPU_LOST || crashed) && Relaunch(crashed)) return;
        g_ending = true;
        xsg_logf("[gpu] xsg-gpu exited (status %d); the game stops too\n", int(code));
        if (code && code != XSG_GPU_RUNNING) Stop(crashed || code == XSG_GPU_LOST ? kAgain : kError, int(code));
        pm_save_finish();
        std::_Exit(0);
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

/* End xsg-gpu: SIGTERM (it saves a settings change it holds), 2 s at most, then SIGKILL. */
void StopChild() {
    if (child <= 0) return;
    kill(child, SIGTERM);
    for (int i = 0; i < 40; ++i, usleep(50 * 1000))
        if (waitpid(child, nullptr, WNOHANG) == child) { child = -1; return; }
    kill(child, SIGKILL);
    for (int i = 0; i < 20 && waitpid(child, nullptr, WNOHANG) != child; ++i) usleep(50 * 1000);
    child = -1;
}

void CheckChild() {
    int status = 0;
    __atomic_fetch_add(&g_beat, 1u, __ATOMIC_RELAXED);
    if (g_term) {
        g_ending = true;
        xsg_logf("[gpu] asked to stop: the game ends\n");
        pm_save_finish();
        StopChild();
        std::_Exit(0);
    }
    if (child > 0 && waitpid(child, &status, WNOHANG) == child) {
        const int code = WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
        const int sig = WIFSIGNALED(status) ? WTERMSIG(status) : 0;
        const bool fault = sig == SIGSEGV || sig == SIGBUS || sig == SIGILL || sig == SIGFPE || sig == SIGABRT || sig == SIGTRAP || g_hung;
        g_outside = Outside(fault, code, sig);
        const bool crashed = fault || g_outside;
        if ((code == XSG_GPU_LOST || crashed) && Relaunch(crashed)) return;
        g_ending = true;
        xsg_logf("[gpu] xsg-gpu exited (status %d); the game stops too\n", code);
        if (code && code != XSG_GPU_RUNNING) Stop(crashed || code == XSG_GPU_LOST ? kAgain : kError, code);
        pm_save_finish();
        std::_Exit(0);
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
    Publish(type != GPU_MSG_KICKS);
}

u32 life;   /* xsg-gpus started after a lost graphics card */

/* False: the request went with a renderer that lost its graphics card, and the reply area holds zeros */
bool WaitReply(u32 s) {
    const u32 was = life;
    for (;;) {
        u32 r = __atomic_load_n(&shm->reply_seq, __ATOMIC_ACQUIRE);
        if (r == s) return true;
        timespec ts = {0, 50 * 1000 * 1000};
        Futex(&shm->reply_seq, FUTEX_WAIT, r, &ts);
        CheckChild();
        if (life != was) {
            std::memset(reply, 0, XSG_GPU_REPLY);
            return false;
        }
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

HANDLE map_h;   /* kept: another xsg-gpu gets it after a lost graphics card */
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
int fd_shm = -1;   /* kept: another xsg-gpu gets it after a lost graphics card */
bool SpawnGpu(const std::string& bin, int fd, const char* stream) {
    std::string fd_arg = std::to_string(XSG_GPU_FD), stream_arg = std::string("--stream=") + (stream ? stream : "");
    std::string path = bin;
    char* argv[] = {&path[0], &fd_arg[0], stream ? &stream_arg[0] : nullptr, nullptr};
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
    if (log_fd >= 0) close(log_fd);
    if (rc != 0) {
        xsg_logf("[gpu] cannot start %s: %s ([debug] gpu_bin in settings.ini overrides the path)\n", bin.c_str(), std::strerror(rc));
        return false;
    }
    child = pid;
    return true;
}

std::string DefaultBin() {
    char buf[4096];
    ssize_t n = readlink("/proc/self/exe", buf, sizeof buf - 1);
    if (n <= 0) return "xsg-gpu";
    buf[n] = 0;
    const std::string gpu = std::string(buf, std::strrchr(buf, '/')) + "/gpu/";
    /* The Mac app's link to xsg-gpu named as the game (make_mac_app.sh): the Dock and the menu bar name a program
       without a bundle of its own by the path it was started by. */
    if (access((gpu + "Xenosaga Episode I Redux").c_str(), X_OK) == 0) return gpu + "Xenosaga Episode I Redux";
    return gpu + "xsg-gpu";
}
#endif

std::string bin_path, stream_path;
const char* stream_arg;
std::chrono::steady_clock::time_point started;   /* when the xsg-gpu now running was started */
bool start_died;                                  /* it ended (lost, crashed) while Relaunch waited for it */

/* Up to 20 s for xsg-gpu's Vulkan device: 1 up, 2 it could not make one, 0 it did not come up */
u32 WaitReady() {
    for (int i = 0; i < 400; ++i) {
        const u32 r = __atomic_load_n(&shm->ready, __ATOMIC_ACQUIRE);
        if (r == XSG_GPU_READY_TELLS) i = 0;     // a message box (once.cpp): as long as the player reads it; CheckChild ends the game after it
        else if (r) return r;
        timespec ts = {0, 50 * 1000 * 1000};
        Futex(&shm->ready, FUTEX_WAIT, r, &ts);
        CheckChild();
        if (start_died) return 0;
    }
    return __atomic_load_n(&shm->ready, __ATOMIC_ACQUIRE);
}

int ChildPid() {
#ifdef _WIN32
    return int(GetProcessId(child_h));
#else
    return int(child);
#endif
}

/* xsg-gpu could not be started: the game was installed without it, or something keeps it from running */
// TR: xsg-gpu and gpu are a program's and a folder's names: as they are
const char kMissing[] = N_("The game's renderer (the program xsg-gpu, in the folder gpu beside the game) could not be started. Unpack or "
                           "install the game again.");
/* ... started from inside its zip: Explorer (Temp1_), 7-Zip (7zO) and WinRAR (Rar$EX) copy only the file opened to a folder of theirs */
// TR: xsg.exe is a program's name: as it is; Extract All is the entry of the Windows Explorer's menu
const char kInZip[] = N_("The game was started from inside its zip file, so the rest of it is missing. Unpack the whole zip into a folder of "
                         "its own first (right-click it, Extract All), then start xsg.exe from there.");
const char* Missing(const std::string& bin) {
    for (const char* in : {"Temp1_", "\\7zO", "/7zO", "Rar$EX"})
        if (bin.find(in) != std::string::npos) return kInZip;
    return kMissing;
}

/* The watch, a thread of its own: when one of the two processes hangs, the other does not wait for it for good.  It counts
   turns of a second, so a PC that slept, or both processes stopped and continued together, is no hang.
   - The renderer reads nothing of what waits for it in the ring for kGpuHang turns: it is ended, and the game's thread starts
     a new one as after a crash (CheckChild).  Not while the player is on its setup screen, which holds the ring, or while a
     debugger holds it (Linux, Windows).
   - The game's thread goes no further for kGameHang turns after its first vblank (no vblank, no standing still on purpose, no
     look at the renderer): the report and the crash screen say so, and the game ends.  Not under the test controller
     ([debug] agent), which holds it between frames.
   - The renderer ended (its window closed), or the game was asked to end (SIGTERM), and the game's thread has not seen it
     for kGone turns: it hangs, and the game ends from here. */
constexpr int kGpuHang = 30, kGameHang = 25, kGone = 5;

bool ChildTraced() {
#ifdef _WIN32
    BOOL on = FALSE;
    return child_h && CheckRemoteDebuggerPresent(child_h, &on) && on;
#elif defined(__linux__)
    char path[64], line[256];
    std::snprintf(path, sizeof path, "/proc/%d/status", int(child));
    FILE* f = std::fopen(path, "r");
    bool on = false;
    while (f && std::fgets(line, sizeof line, f))
        if (!std::strncmp(line, "TracerPid:", 10)) { on = std::atoi(line + 10) != 0; break; }
    if (f) std::fclose(f);
    return on;
#else
    return false;
#endif
}

bool ChildEnded() {   // (without reaping it: that is CheckChild's)
#ifdef _WIN32
    return child_h && WaitForSingleObject(child_h, 0) == WAIT_OBJECT_0;
#else
    const pid_t c = child;
    siginfo_t si{};
    return c > 0 && waitid(P_PID, id_t(c), &si, WEXITED | WNOHANG | WNOWAIT) == 0 && si.si_pid == c;
#endif
}

void Watch() {
    const bool agent = xsg_cfg("debug.agent") != nullptr;
    const GpuCrash* crash = reinterpret_cast<const GpuCrash*>(reinterpret_cast<const u8*>(shm) + XSG_GPU_CRASH_OFF);
    u32 last_rpos = 0, last_alive = 0, last_game = 0;
    int gpu_still = 0, game_still = 0;
    for (;;) {
        std::this_thread::sleep_for(std::chrono::seconds(1));
        if (g_ending || crash->state != GPU_CRASH_NONE) continue;   // it ends in order, or a fault is being shown
        const u32 r = __atomic_load_n(&shm->rpos, __ATOMIC_ACQUIRE), w = __atomic_load_n(&shm->wpos, __ATOMIC_ACQUIRE);
        const u32 alive = shm->alive;   // (it reads nothing while the player holds its title bar: port/gpu/alive.h)
        if (w == r || r != last_rpos || alive != last_alive || g_user_wait || ChildEnded() || ChildTraced()) gpu_still = 0;
        else if (++gpu_still == kGpuHang) {
            xsg_logf("[gpu] xsg-gpu has read nothing for %d s: it hangs, and is ended\n", kGpuHang);
            g_hung = true;
#ifdef _WIN32
            TerminateProcess(child_h, 1);
#else
            kill(child, SIGKILL);
#endif
            gpu_still = 0;
        }
        last_rpos = r, last_alive = alive;
        const u32 game = xsg_frame + xsg_held_ticks + g_beat;
        if (game != last_game || !xsg_frame || agent || g_user_wait) game_still = 0;
#ifndef _WIN32
        else if (++game_still >= kGone && (g_term || ChildEnded())) {
            xsg_logf("[gpu] %s, and the game's thread does not see it: the game ends\n", g_term ? "asked to stop" : "xsg-gpu ended");
            StopChild();   // (asked to stop: it writes a settings change it holds)
            std::_Exit(g_term ? 0 : 1);
        }
#else
        else if (++game_still >= kGone && ChildEnded()) {
            xsg_logf("[gpu] xsg-gpu ended, and the game's thread does not see it: the game ends\n");
            std::_Exit(1);
        }
#endif
        else if (game_still == kGameHang) {
            xsg_logf("[hang] the game has not gone on for %d s (frame %u): it ends\n", kGameHang, xsg_frame);
            xsg_kernel_dump();
            xsg_crash_hang("The game stopped responding.");
            std::_Exit(1);
        }
        last_game = game;
    }
}

}  // namespace

/* The renderer cannot start or come back: the player is told (gpu_stop.cpp), a save being written is finished, the game ends.
   What xsg-gpu wrote of its own failure (GpuCrash::why: no Vulkan driver, a card that cannot do it) says it better than what
   the game saw of it, an exit with an error. */
void Stop(const char* why, int code) {
    char own[sizeof(GpuCrash::why) + 1];
    g_ending = true;
    if (shm) {
        const GpuCrash* c = reinterpret_cast<const GpuCrash*>(reinterpret_cast<const u8*>(shm) + XSG_GPU_CRASH_OFF);
        if (c->why[0]) std::snprintf(own, sizeof own, "%.*s", int(sizeof c->why), c->why), why = own;
    }
#ifndef _WIN32
    StopChild();   // not left behind while the box waits for the player (on Windows its job ends it with the game)
#endif
    pm_save_finish();   // (before the box: a player who ends the game there loses no save)
    Tell(why, bin_path.empty() ? DefaultBin() : bin_path);
    std::_Exit(code);
}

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
    bin_path = bin_cfg ? bin_cfg : DefaultBin();
    if (stream) stream_path = stream, stream_arg = stream_path.c_str();
    started = std::chrono::steady_clock::now();
#ifdef _WIN32
    if (!SpawnGpu(bin_path, map, stream_arg)) Stop(Missing(bin_path), 1);
    map_h = map;
#else
    if (!SpawnGpu(bin_path, fd, stream_arg)) Stop(Missing(bin_path), 1);
    fd_shm = fd;
    std::signal(SIGTERM, OnTerm);
    std::signal(SIGHUP, OnTerm);
#endif
    shm = s;
    ring = static_cast<u8*>(m) + XSG_GPU_HDR;
    reply = ring + XSG_GPU_RING;
    const u32 up = WaitReady();
    if (up != 1) {
        xsg_logf(up == 2 ? "[gpu] xsg-gpu failed to start its renderer\n" : "[gpu] xsg-gpu did not come up\n");
        Stop(up == 2 ? N_("The game's renderer could not start on this computer's graphics card.") :
                       N_("The game's renderer did not start within 20 seconds."), 1);
    }
    xsg_logf("[gpu] xsg-gpu pid %d up (%s), ring %u MB\n", ChildPid(), bin_path.c_str(), XSG_GPU_RING >> 20);
    std::thread(Watch).detach();
    return true;
}

/* GIF packet position per path, so a message is only cut where paraLLEl-GS
   copes with it: on a tag boundary or inside IMAGE data.  (Its PACKED fast
   path sizes a batch from the whole call, `size / nreg`, not what is left of
   it, so a call that ends inside a PACKED packet overruns.) */
struct PathState { u32 left = 0; bool image = false, cut = false; };   /* cut: the rest of a packet a lost renderer had begun */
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

/* Uploads into the GS's memory, kept to be sent again to a new renderer (Relaunch): what the game sent once (the title's picture)
   would be gone.  One for each place, the newest last; 16 MB at most.  (What the GS drew is not kept: it is drawn again.) */
struct Upload { u64 blt, pos, trx; size_t want; std::vector<u8> data; };
struct Uploads {
    std::vector<Upload> list;
    size_t bytes = 0;
    u64 blt = 0, pos = 0, trx = 0;      // the GS's transfer registers as last written
    int open = -1;                      // filling list[open]
    size_t want = 0;
    struct Tag { u64 regs = 0; u32 nreg = 1, at = 0; bool ad = false; } tag[4];
    bool due = false;                   // send them at the next vsync
    bool again = false;                 // being sent again: not kept twice
} up;

/* The whole pictures (xsg_ui_image), for a new renderer too */
struct Picture { u32 id, wh; std::vector<u8> rgba; };
std::vector<Picture> pictures;

void Write(u32 reg, u64 v) {
    if (reg == 0x50) up.blt = v;
    else if (reg == 0x51) up.pos = v;
    else if (reg == 0x52) up.trx = v;
    if (reg != 0x53 || (v & 3) != 0) return;
    up.open = -1;
    const u32 psm = u32(up.blt >> 56) & 0x3f;
    const u32 bits = psm == 0x14 || psm == 0x24 || psm == 0x2c ? 4 : psm == 0x13 || psm == 0x1b ? 8 : psm == 0x01 || psm == 0x31 ? 24
                   : psm == 0x02 || psm == 0x0a || psm == 0x32 || psm == 0x3a ? 16 : 32;
    up.want = (size_t(up.trx & 0xfff) * size_t(up.trx >> 32 & 0xfff) * bits / 8 + 15) & ~size_t(15);
    if (!up.want || up.want > 4u << 20) return;
    const u64 blt = up.blt >> 32, pos = up.pos >> 32, trx = up.trx;
    const auto same = std::find_if(up.list.begin(), up.list.end(), [&](const Upload& u) { return u.blt >> 32 == blt && u.pos >> 32 == pos && u.trx == trx; });
    Upload u;
    if (same != up.list.end()) up.bytes -= same->data.size(), u = std::move(*same), up.list.erase(same);
    while (!up.list.empty() && up.bytes + up.want > 16u << 20) up.bytes -= up.list.front().data.size(), up.list.erase(up.list.begin());
    u.blt = up.blt, u.pos = up.pos, u.trx = up.trx, u.want = up.want, u.data.clear();
    up.list.push_back(std::move(u));
    up.open = int(up.list.size()) - 1;
}

/* qwords k of a packet's body on `path`, as they go to xsg-gpu */
void Watch(const PathState& ps, int path, const u8* b, u32 k) {
    Uploads::Tag& t = up.tag[path & 3];
    if (up.again) return;
    if (t.ad)
        for (u32 i = 0; i < k; ++i, ++t.at)
            if ((t.regs >> 4 * (t.at % t.nreg) & 15) == 0xe) {
                u64 q[2];
                std::memcpy(q, b + size_t(i) * 16, 16);
                Write(u32(q[1] & 0xff), q[0]);
            }
    if (ps.image && up.open >= 0) {
        std::vector<u8>& d = up.list[size_t(up.open)].data;
        const size_t n = std::min(size_t(k) * 16, up.want - d.size());
        d.insert(d.end(), b, b + n);
        up.bytes += n;
        if (d.size() >= up.want) up.open = -1;
    }
}

void GifBlock(int path, const void* p, u32 n) {
    const u8* b = static_cast<const u8*>(p);
    PathState& ps = pstate[path & 3];
    while (n) {
        u32 room = Room(path);
        if (ps.cut) {                       // left out: the new renderer (Relaunch) begins at a tag
            const u32 k = std::min(n, ps.left);
            ps.left -= k, ps.cut = ps.left != 0;
            b += size_t(k) * 16, n -= k;
            continue;
        }
        if (ps.left == 0) {                 // a tag
            u64 lo;
            std::memcpy(&lo, b, 8);
            Append(b, 1);
            Track(ps, lo);
            Uploads::Tag& t = up.tag[path & 3];
            std::memcpy(&t.regs, b + 8, 8);
            t.nreg = u32(lo >> 60) & 15 ? u32(lo >> 60) & 15 : 16, t.at = 0, t.ad = false;
            for (u32 i = 0; i < t.nreg && (lo >> 58 & 3) == 0; ++i) t.ad |= (t.regs >> 4 * i & 15) == 0xe;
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
        Watch(ps, path, b, k);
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

/* To a new xsg-gpu (Relaunch), at a tag on path 3: the uploads kept, in their order, and the whole pictures */
void SendKept() {
    if (pstate[3].left) return;
    up.due = false, up.again = true;
    std::vector<u8> q;
    size_t sent = 0, bytes = 0;
    const auto tag = [&](u64 lo, u64 hi) { q.insert(q.end(), reinterpret_cast<u8*>(&lo), reinterpret_cast<u8*>(&lo) + 8), q.insert(q.end(), reinterpret_cast<u8*>(&hi), reinterpret_cast<u8*>(&hi) + 8); };
    for (const Upload& u : up.list) {
        if (u.data.size() != u.want) continue;
        q.clear();
        tag(4 | 1ull << 60, 0xe);       // A+D: BITBLTBUF, TRXPOS, TRXREG, TRXDIR (host to the GS)
        tag(u.blt, 0x50), tag(u.pos, 0x51), tag(u.trx, 0x52), tag(0, 0x53);
        for (size_t at = 0; at < u.want; at += 0x7fff * 16) {
            const u64 k = std::min<size_t>(0x7fff, (u.want - at) / 16);
            tag(k | 2ull << 58 | (at + k * 16 >= u.want ? 1ull << 15 : 0), 0);
            q.insert(q.end(), u.data.begin() + ptrdiff_t(at), u.data.begin() + ptrdiff_t(at + k * 16));
        }
        GifBlock(3, q.data(), u32(q.size() / 16));
        ++sent, bytes += u.want;
    }
    up.again = false;
    for (const Picture& p : pictures) Send(GPU_MSG_UI_IMAGE, p.id, p.wh, p.rgba.data(), u32(p.rgba.size()));
    xsg_logf("[gpu] %zu uploads (%zu KB) and %zu whole pictures sent again to the new xsg-gpu\n", sent, bytes >> 10, pictures.size());
}

void Vsync(u32 frame, u32 field) {
    if (up.due) SendKept();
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

void Kicks(u32 kind) { Send(GPU_MSG_KICKS, kind, 0, nullptr, 0); }
void* EngineBegin(u32 len) {
    Close();
    Reserve(16 + ((len + 15) & ~15u));
    return ring + ((wpos + 16) & kMask);
}
void EngineEnd(u32 kind, u32 id, u32 len) {
    const u32 padded = (len + 15) & ~15u;
    const GpuMsg h = {GPU_MSG_EG, padded, kind, id};
    std::memcpy(ring + (wpos & kMask), &h, sizeof h);
    wpos += 16 + padded;
    Publish();
}

/* Stage 10: a consistent copy of the live pad block (seqlock read), once a game frame: the presses counted since the
   last one are down in it even when they are up again already (xsg_taps.h). */
int PadRead(unsigned* buttons, unsigned char stick[4], unsigned char press[12]) {
    static const uint16_t kPressBit[12] = {0x2000, 0x8000, 0x1000, 0x4000, 0x0010, 0x0020, 0x0040, 0x0080, 0x0004, 0x0008, 0x0001, 0x0002};
    static XsgTaps taps;
    if (!shm) return 0;
    const GpuPad* p = reinterpret_cast<const GpuPad*>(reinterpret_cast<const u8*>(shm) + XSG_GPU_PAD_OFF);
    for (int tries = 0; tries < 1000; ++tries) {
        const u32 s0 = __atomic_load_n(&p->seq, __ATOMIC_ACQUIRE);
        if (s0 & 1) continue;
        if (!p->active) return 0;
        const u32 level = p->buttons;
        u8 st[4], pr[12], downs[16];
        for (int i = 0; i < 4; ++i) st[i] = u8(p->stick[i]);
        for (int i = 0; i < 12; ++i) pr[i] = u8(p->press[i]);
        for (int i = 0; i < 16; ++i) downs[i] = p->downs[i];
        __atomic_thread_fence(__ATOMIC_ACQUIRE);
        if (__atomic_load_n(&p->seq, __ATOMIC_RELAXED) != s0) continue;
        const u32 b = xsg_taps(&taps, level, downs, 16);
        for (int i = 0; i < 12; ++i)
            if (!(b & kPressBit[i])) pr[i] = 0;
            else if (!(level & kPressBit[i])) pr[i] = 0xff;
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
    g_ending = true;   // (for Watch: on Windows this process waits for the new one below, for as long as it runs)
#ifdef _WIN32
    if (child_h) {
        TerminateProcess(child_h, 0);
        WaitForSingleObject(child_h, 30000);   /* (a driver may hold it: it has the lock of a second start until it is gone) */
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
    StopChild();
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
    g_user_wait = true;
    for (u32 s = ++seq;; s = ++seq) {   // (asked again of a renderer started after a lost graphics card)
        Send(GPU_MSG_SETUP, s, 0, &req, sizeof req);
        if (WaitReply(s)) break;   // the window closed: xsg-gpu exits and CheckChild ends the game with it
    }
    g_user_wait = false;
    const GpuSetupReply* r = reinterpret_cast<const GpuSetupReply*>(reply);
    if (r->ok != 1) return r->ok == 2 ? -2 : 0;   // 2: no window to show it in (headless)
    std::snprintf(out, len, "%.*s", int(sizeof r->path), r->path);
    return 1;
}

/* The graphics card was lost (a driver reset, a card that went away; debug.gpu_lost pretends it): xsg-gpu ended with XSG_GPU_LOST.
   The game stands still here, as while paused (kernel.c takes up its pace again after), and goes on with a new xsg-gpu on the
   same shared memory.  What was queued for the old one is left out, and what goes only once goes again, for Life() changed: the
   models and textures (eg_game.cpp), the GS registers, the uploads into the GS's memory and the whole pictures (SendKept), the
   menu's pictures (pm_core.c).  What the GS drew into its memory itself comes back as the game draws it again.
   A crash (an exception or a fatal signal, not an end it asked for) is met the same way.  Three in a row, each within a minute of
   its start, are taken for the new engine on this card (Intel's driver 101.8991 and Granite's descriptor buffers, 2026-12-25): the
   next xsg-gpu draws with the PS2 graphics chip for this run (GpuShm::engine_off, xsg_cfg_hold; settings.ini keeps the player's
   choice).  Three more with that: the game ends, as it did at the first before. */
int lost_minute;
const char* note;   /* what the menu says of the last new xsg-gpu (pm_core.c), or null: a lost card */
bool Relaunch(bool crashed) {
    static bool busy;
    static int in_row;      /* crashes in a row, each within a minute of its start */
    static int outside;     /* how many of them were ends from outside (Outside), for what the note says */
    static std::chrono::steady_clock::time_point when[3];
    if (busy) {             // it ended again while starting: the loop below starts another
        outside += g_outside, g_outside = false;
        return start_died = true;
    }
    busy = true;
    const auto now = std::chrono::steady_clock::now();
    note = !crashed ? nullptr
           : g_hung    ? N_("The graphics renderer stopped responding. The game started it again and goes on.")
           : g_outside ? N_("The graphics renderer was ended from outside the game, by the system or another program. The game started it "
                            "again and goes on.")
                       : N_("The graphics renderer crashed. The game started it again and goes on.");
    const char* how = g_outside ? "was ended from outside" : "crashed";
    const bool out = g_outside;
    g_hung = g_outside = false;
    if (crashed) {
        in_row = now - started < std::chrono::minutes(1) ? in_row + 1 : 0;
        outside = in_row ? outside + out : 0;
        xsg_logf("[gpu] xsg-gpu %s (%d in a row at its start): the game waits for a new one\n", how, in_row);
    } else {
        when[0] = when[1], when[1] = when[2], when[2] = now;
        lost_minute = 0;
        for (const auto& t : when) lost_minute += t.time_since_epoch().count() != 0 && now - t < std::chrono::minutes(1);
        xsg_logf("[gpu] the graphics card was lost (%d in the last minute): the game waits for a new xsg-gpu\n", lost_minute);
    }
    open_msg = false;
    published = wpos;
    __atomic_store_n(&shm->wpos, wpos, __ATOMIC_SEQ_CST);
    __atomic_store_n(&shm->rpos, wpos, __ATOMIC_SEQ_CST);
    for (PathState& ps : pstate) ps.cut = ps.left != 0;
    up.open = -1, up.due = true;
    std::fill(std::begin(priv_valid), std::end(priv_valid), false);
    GpuSettings* const st = reinterpret_cast<GpuSettings*>(reinterpret_cast<u8*>(shm) + XSG_GPU_SETTINGS_OFF);
    if (st->seq & 1) __atomic_store_n(&st->seq, st->seq + 1, __ATOMIC_RELEASE);   // (it ended within a write of its own)
    bool ok = false;
    for (;;) {
        if (in_row >= 3) {
            if (shm->engine_off) break;     // the PS2 graphics chip crashed as often
            xsg_cfg_hold("renderer.engine", "ps2");
            note = !outside ? N_("The new graphics engine crashed three times as the game started, so the PS2 graphics chip draws it until "
                                 "you start the game again.")
                   : outside >= in_row ? N_("The graphics renderer was ended from outside the game three times as it started, by the system "
                                            "or another program, so the PS2 graphics chip draws it until you start the game again.")
                   : N_("The graphics renderer crashed or was ended from outside the game three times as it started, so the PS2 graphics "
                        "chip draws it until you start the game again.");
            shm->engine_off = 1, in_row = outside = 0;
            xsg_logf("[gpu] %s\n", note);
        }
        __atomic_store_n(&shm->ready, 0u, __ATOMIC_RELEASE);
        __atomic_store_n(&shm->bye, 0u, __ATOMIC_RELEASE);
        shm->life = ++life;
        start_died = false;
        started = std::chrono::steady_clock::now();
#ifdef _WIN32
        CloseHandle(child_h), child_h = nullptr;
        ok = SpawnGpu(bin_path, map_h, stream_arg) && WaitReady() == 1;
#else
        child = -1;
        ok = SpawnGpu(bin_path, fd_shm, stream_arg) && WaitReady() == 1;
#endif
        if (!start_died) break;
        ++in_row;       // (it ended before it was up: at its start, whatever ended it)
    }
    start_died = false;
    busy = false;
    if (ok) xsg_logf("[gpu] xsg-gpu pid %d up again\n", ChildPid());
#ifndef _WIN32
    else StopChild();   // the game ends: not a new one that never came up left behind (on Windows its job ends it)
#endif
    return ok;
}
u32 Life() { return life; }

}  // namespace xsggpu

/* After a lost graphics card (gpu_client.cpp Relaunch): the xsg-gpus started since, and how many were lost in the minute up to the last */
extern "C" unsigned xsg_gpu_life(void) { return xsggpu::life; }
extern "C" int xsg_gpu_lost_minute(void) { return xsggpu::lost_minute; }
/* What to say of the last new xsg-gpu when it was not a lost card (a crash), or null */
extern "C" const char* xsg_gpu_restart_note(void) { return xsggpu::note; }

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

/* From the fault handler (crash.c), the crash block filled: xsg-gpu is woken from its wait for the next message and shows
   the player that the game stopped; this returns once it has ended (the player closed it), or when it does not take it up
   within 5 s (it hangs too, or it is busy beyond that).  System calls only: the faulting thread may hold any lock. */
extern "C" void xsg_gpu_crash_wait(void) {
    using namespace xsggpu;
    if (!shm) return;
    GpuCrash* c = reinterpret_cast<GpuCrash*>(reinterpret_cast<u8*>(shm) + XSG_GPU_CRASH_OFF);
    __atomic_store_n(&c->state, u32(GPU_CRASH_STOPPED), __ATOMIC_SEQ_CST);
    Futex(&shm->wpos, FUTEX_WAKE, INT32_MAX, nullptr);
    for (int i = 0;; ++i) {
#ifdef _WIN32
        if (!child_h || WaitForSingleObject(child_h, 50) != WAIT_TIMEOUT) return;
#else
        if (child <= 0 || waitpid(child, nullptr, WNOHANG) != 0) return;
        usleep(50 * 1000);
#endif
        if (i >= 100 && __atomic_load_n(&c->state, __ATOMIC_SEQ_CST) == GPU_CRASH_STOPPED) return;
    }
}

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
/* The pad's motors: bits 0-7 the large one's speed, bit 8 the small one on. */
extern "C" void xsg_gpu_rumble(unsigned motors) {
    if (!xsggpu::shm) return;
    GpuPad* p = reinterpret_cast<GpuPad*>(reinterpret_cast<uint8_t*>(xsggpu::shm) + XSG_GPU_PAD_OFF);
    __atomic_store_n(&p->rumble, motors, __ATOMIC_RELAXED);
    __atomic_fetch_add(&p->rumble_beat, 1u, __ATOMIC_RELAXED);
}

/* Returns 0 when xsg-gpu is not running or publishes no input (headless). */

extern "C" int xsg_gpu_pad_read(unsigned* buttons, unsigned char stick[4], unsigned char press[12]) {
    return xsggpu::PadRead(buttons, stick, press);
}

/* Once per vblank (kernel.c): the menu's live settings.  Returns 1 and fills
   the out values when they changed since the last call (frame_us may be
   XSG_GPU_FRAME_US_KEEP); a restart request does not return. */
extern "C" int xsg_gpu_settings_poll(unsigned* frame_us, int* audio_on, int vol[5]) {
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
    for (int i = 0; i < 5; ++i) vol[i] = int(s.vol[i]);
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
    const uint32_t wh = uint32_t(w) | uint32_t(h) << 16;
    auto& kept = xsggpu::pictures;
    auto p = std::find_if(kept.begin(), kept.end(), [&](const xsggpu::Picture& k) { return k.id == uint32_t(id); });
    if (p == kept.end()) p = kept.insert(kept.end(), {uint32_t(id), 0, {}});
    p->wh = wh, p->rgba.assign(static_cast<const uint8_t*>(rgba), static_cast<const uint8_t*>(rgba) + size_t(w) * size_t(h) * 4);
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
