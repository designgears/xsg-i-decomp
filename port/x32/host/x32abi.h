/* x32abi.h: what the x32 world (game, runtime, port/x32/libc) asks of the
 * native host layer (port/x32/host).  See port/docs/X32.md.
 *
 * Included on both sides.  In the x32 world (X32_WORLD) a pointer is a C
 * pointer; natively it is the 32-bit offset into the window (x32p).  x32
 * lower passes these calls through unchanged: integers stay integers, so a
 * pointer arrives as its offset.
 *
 * Numbers are Linux's (errno, O_*, MAP_*, PROT_*, socket and fcntl
 * constants, signal numbers): the x32 world is compiled against the i386
 * glibc headers on every host, and the host translates where its OS
 * differs.  Structs here have the same layout on both sides: their 64-bit
 * fields come first, so i386's 4-byte alignment of them changes nothing.
 */
#ifndef X32ABI_H
#define X32ABI_H

#include <stdint.h>

#ifdef X32_WORLD
typedef void *x32p;
#else
typedef uint32_t x32p;
#endif

struct x32h_stat {
    uint64_t dev, ino, rdev, size, blocks;
    int64_t atime, mtime, ctime;
    uint32_t atime_ns, mtime_ns, ctime_ns, mode, nlink, uid, gid, blksize;
};

struct x32h_tm {  /* struct tm's fields, and its zone name */
    int64_t gmtoff;
    int32_t sec, min, hour, mday, mon, year, wday, yday, isdst, pad;
    char zone[16];
};

struct x32h_dirent {
    uint64_t ino;
    uint32_t type, namelen;
    char name[256];
};

#ifdef __cplusplus
extern "C" {
#endif

/* ---- process ---------------------------------------------------------------- */
x32p x32h_errno_location(void);           /* this thread's errno (an int in the window) */
void x32h_exit(int code) __attribute__((noreturn));
void x32h_abort(void) __attribute__((noreturn));
int x32h_getpid(void);
int x32h_kill(int pid, int sig);
int x32h_waitpid(int pid, x32p status, int options);
/* options: 1 WNOHANG, 2 WNOWAIT (it stays to be reaped); out: int32 pid (0: none ended yet), waitpid's status */
int x32h_waitid(int pid, x32p out, int options);
/* argv, envp: arrays of x32 strings, 0-terminated; actions: n pairs (fd, newfd) to dup2 */
int x32h_spawn(x32p pid, x32p path, x32p actions, int nactions, x32p argv, x32p envp);
int x32h_execv(x32p path, x32p argv);
x32p x32h_environ(void);                 /* the environment, copied into the window at start */
int x32h_hardware_concurrency(void);
void x32h_write_stderr(x32p s, uint32_t n);  /* for messages before stdio works */
/* signals (Linux numbers): handler 0 default, 1 ignore, else a function
 * called as handler(sig, 0, 0).  A fault's handler is called after the host's
 * own report line, as handler(sig, siginfo, ucontext): si_addr the window
 * offset, the ucontext zero. */
int x32h_signal(int sig, x32p handler, int siginfo);
void x32h_backtrace_fd(int fd);          /* the native stack, with names, to fd */
/* For the crash report (port/runtime/crash.c), from the game's fault handler: the fault as the host saw it, the
 * native registers and stack, with names where the program has them, as text into buf (NUL-terminated); its
 * length, 0 when there was no fault.  build_id: the program's (ELF build id, the PE's CodeView GUID and age, the
 * Mach-O LC_UUID), "".  system_name: the host's system, "Linux", "Windows" or "macOS" (one game for all three). */
int x32h_crash_text(x32p buf, uint32_t size);
void x32h_build_id(x32p buf, uint32_t size);
void x32h_system_name(x32p buf, uint32_t size);
/* The system's own message box (UTF-8), until the player closes it: the game's last words when the renderer, which
 * shows them otherwise, is what is missing (port/runtime/gpu_stop.cpp).  1 shown, 0 not; -1: this host has none (the
 * runtime looks for one of the desktop's own programs). */
int x32h_message_box(x32p title, x32p text);
int x32h_raise(int sig);
unsigned x32h_alarm(unsigned seconds);
/* [debug] prof (port/runtime/prof.c): the calling thread's native pc and stack, hz times a second, from
 * when the uint32 at frame reaches from; dump writes them to path (hex, innermost first) and says how
 * many.  -1: not on this host. */
int x32h_prof_start(x32p path, int hz, x32p frame, uint32_t from);
int x32h_prof_dump(void);
/* [debug] ps2_guard (port/runtime/ps2_image.c): protect the PS2 pages [lo, hi), read-only (prot 1) or not at all
 * (0); an access the protection stops writes a line and is let through (host_guard.c).  -1: not on this host. */
int x32h_ps2_guard(x32p lo, x32p hi, int prot);

/* ---- memory ----------------------------------------------------------------- */
x32p x32h_mmap(x32p addr, uint32_t len, int prot, int flags, int fd, int64_t off);
int x32h_munmap(x32p addr, uint32_t len);
int x32h_mprotect(x32p addr, uint32_t len, int prot);
int x32h_memfd_create(x32p name, unsigned flags);
x32p x32h_malloc(uint32_t n);
x32p x32h_calloc(uint32_t n, uint32_t size);
x32p x32h_realloc(x32p p, uint32_t n);
x32p x32h_memalign(uint32_t align, uint32_t n);
void x32h_free(x32p p);
/* the agent's checked access to its own memory (process_vm_readv/writev on
 * itself): 0 when [addr, addr+n) cannot be read / written */
int x32h_mem_read(x32p dst, x32p src, uint32_t n);
int x32h_mem_write(x32p dst, x32p src, uint32_t n);

/* ---- files -------------------------------------------------------------------- */
int x32h_open(x32p path, int flags, int mode);
int x32h_close(int fd);
int32_t x32h_read(int fd, x32p buf, uint32_t n);
int32_t x32h_write(int fd, x32p buf, uint32_t n);
int32_t x32h_pread(int fd, x32p buf, uint32_t n, int64_t off);
int64_t x32h_lseek(int fd, int64_t off, int whence);
int x32h_fstat(int fd, x32p st);          /* struct x32h_stat */
int x32h_stat(x32p path, x32p st);
int x32h_fsync(int fd);
int x32h_fchmod(int fd, unsigned mode);
int x32h_ftruncate(int fd, int64_t len);
int x32h_fcntl(int fd, int cmd, int arg);
int x32h_mkdir(x32p path, int mode);
int x32h_rmdir(x32p path);
int x32h_unlink(x32p path);
int x32h_rename(x32p from, x32p to);
int32_t x32h_readlink(x32p path, x32p buf, uint32_t n);
int x32h_opendir(x32p path);              /* a handle > 0 */
int x32h_readdir(int dir, x32p ent);      /* struct x32h_dirent; 1 read, 0 end */
int x32h_closedir(int dir);

/* ---- time ------------------------------------------------------------------------ */
int x32h_clock_gettime(int clock, x32p sec, x32p nsec);   /* int64_t *, int32_t * */
int x32h_nanosleep(int clock, int abs, int64_t sec, int32_t nsec);  /* clock_nanosleep */
int x32h_gmtime(int64_t t, x32p tm);      /* struct x32h_tm */
int x32h_localtime(int64_t t, x32p tm);
int64_t x32h_mktime(x32p tm);
uint32_t x32h_strftime(x32p buf, uint32_t n, x32p fmt, x32p tm);

/* ---- threads ---------------------------------------------------------------------- */
/* start(arg) runs on a new thread with a shadow stack of stack bytes (0: the
 * default); *tid gets its id.  0, or a Linux errno number, as pthread_create */
int x32h_thread_create(x32p tid, x32p start, x32p arg, uint32_t stack, int detached);
int x32h_thread_join(uint32_t tid, x32p ret);
int x32h_thread_detach(uint32_t tid);
uint32_t x32h_thread_self(void);
/* futexes, on which port/x32/libc builds mutexes and condition variables:
 * wait sleeps while the word at addr holds val, for timeout_ns at most
 * (relative; < 0: no timeout); shared: the word may lie in memory another
 * process maps too.  0, or a Linux errno number (EAGAIN, ETIMEDOUT, EINTR) */
int x32h_futex_wait(x32p addr, uint32_t val, int64_t timeout_ns, int shared);
int x32h_futex_wake(x32p addr, int n, int shared);
/* coroutines (ucontext): ucp is the x32 ucontext_t, whose uc_mcontext keeps
 * the host's handle; fn(args[0..argc)) runs on stack, then link resumes */
int x32h_ctx_make(x32p ucp, x32p fn, int argc, x32p args, x32p stack, uint32_t size, x32p link);
int x32h_ctx_swap(x32p from, x32p to);
/* setjmp: x32 lower gives each function that calls setjmp a native jmp_buf
 * in its native frame and calls x32h_jmpbuf_set(env, native) before it,
 * which notes that buffer and the shadow stack pointer in the x32 jmp_buf
 * env (12 bytes); x32h_longjmp returns there */
void x32h_longjmp(x32p env, int v) __attribute__((noreturn));

/* ---- sockets ------------------------------------------------------------------------ */
int x32h_socket(int domain, int type, int proto);
int x32h_bind(int fd, x32p addr, uint32_t len);   /* Linux sockaddr layout */
int x32h_listen(int fd, int backlog);
int x32h_accept4(int fd, x32p addr, x32p len, int flags);
int32_t x32h_recv(int fd, x32p buf, uint32_t n, int flags);
int32_t x32h_send(int fd, x32p buf, uint32_t n, int flags);

/* ---- formatting --------------------------------------------------------------------- */
/* one floating-point conversion of printf: spec is the whole %... */
int x32h_fmt_double(x32p buf, uint32_t n, x32p spec, double v);
double x32h_strtod(x32p s, x32p end);     /* end: x32p * */
x32p x32h_strerror(int e);

/* ---- sound (ALSA's calls, as audio.c makes them) ------------------------------------ */
int x32h_audio_open(unsigned rate, unsigned channels, unsigned latency_us);  /* a handle > 0, or < 0 */
int32_t x32h_audio_write(int h, x32p frames, uint32_t n);  /* interleaved s16 */
int32_t x32h_audio_avail(int h);
int x32h_audio_recover(int h, int err);
int x32h_audio_drop(int h);
int x32h_audio_close(int h);

#ifdef __cplusplus
}
#endif
#endif
