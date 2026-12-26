/* host_win_proc.c: processes, signals, faults and backtraces for the x32 world on Windows
 * (port/docs/X32.md, host_win.h).
 *
 * The runtime is the Linux one, so it asks for posix_spawn with dup2 actions, waitpid, kill
 * and execv, and for SIGTERM/SIGHUP/SIGINT, SIGALRM and the fault signals.  Here:
 * - a child is CreateProcessW with exactly the handles its dup2 actions name (a handle list),
 *   in a job that ends it with this process, as the 32-bit build does with xsg-gpu.exe;
 * - a memfd dup'ed to fd n >= 3 is the renderer's ring: the child gets the section's handle
 *   value where its argv said n, and --parent=<pid> (gpu/xsg_gpu.cpp reads both);
 * - waitpid's status is Linux's: an exit code in bits 8-15, a crash (an NTSTATUS) as the signal;
 * - the console's Ctrl+C, close, logoff and shutdown are SIGINT, SIGHUP and SIGTERM;
 * - a fault is a vectored exception in this program's code: the same report line as on Linux,
 *   then the game's own fault handler, then exit with 128 + the signal. */
#include "host_win.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---- writing reports ------------------------------------------------------------------ */
static void fd_write(int fd, const char *s, size_t n)
{
    HANDLE h = hw_fd_handle(fd);
    if (!h && fd == 2) h = GetStdHandle(STD_ERROR_HANDLE);   /* before hw_fds_init */
    DWORD w;
    if (h && h != INVALID_HANDLE_VALUE) WriteFile(h, s, (DWORD)n, &w, NULL);
}

static void fd_printf(int fd, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
static void fd_printf(int fd, const char *fmt, ...)
{
    char b[512];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(b, sizeof b, fmt, ap);
    va_end(ap);
    if (n > 0) fd_write(fd, b, (size_t)n < sizeof b ? (size_t)n : sizeof b - 1);
}

/* "xsg.exe+0x1234": the module an address lies in, and its offset there */
static void where(uintptr_t a, char *out, size_t n)
{
    HMODULE m = NULL;
    wchar_t w[MAX_PATH];
    if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           (LPCWSTR)a, &m) && GetModuleFileNameW(m, w, MAX_PATH)) {
        wchar_t *b = wcsrchr(w, L'\\');
        /* UTF-8 by hand, not %ls (MinGW's printf turns that to the ANSI code page) or hw_utf8 (no malloc in a
         * fault: the heap may be what broke) */
        char u[3 * MAX_PATH];
        if (!WideCharToMultiByte(CP_UTF8, 0, b ? b + 1 : w, -1, u, sizeof u, NULL, NULL)) strcpy(u, "?");
        snprintf(out, n, "%s+0x%llx", u, (unsigned long long)(a - (uintptr_t)m));
    } else {
        snprintf(out, n, "0x%llx", (unsigned long long)a);
    }
}

/* the crash report's native part (x32h_crash_text) */
static char crash_text[12288], build_hex[48];
static int crash_len;

static void ct(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void ct(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    const int left = (int)sizeof crash_text - crash_len, n = vsnprintf(crash_text + crash_len, (size_t)left, fmt, ap);
    va_end(ap);
    if (n > 0) crash_len += n < left ? n : left - 1;
}

static void line_to_fd(void *fd, const char *s) { fd_write(*(int *)fd, s, strlen(s)); }
static void line_to_text(void *unused, const char *s) { (void)unused, ct("%s", s); }

/* the native stack from a context, by the unwind tables every Win64 function has */
static void walk_into(CONTEXT c, void (*out)(void *, const char *), void *arg)
{
    for (int i = 0; i < 48 && c.Rip; i++) {
        char w[MAX_PATH + 32], l[MAX_PATH + 48];
        where((uintptr_t)c.Rip, w, sizeof w);
        snprintf(l, sizeof l, "  #%-2d %s\n", i, w);
        out(arg, l);
        DWORD64 base;
        PRUNTIME_FUNCTION fe = RtlLookupFunctionEntry(c.Rip, &base, NULL);
        if (fe) {
            void *hd;
            DWORD64 est;
            RtlVirtualUnwind(UNW_FLAG_NHANDLER, base, c.Rip, fe, &c, &hd, &est, NULL);
        } else {   /* a leaf: its return address is on top */
            if (!c.Rsp) break;
            c.Rip = *(DWORD64 *)c.Rsp;
            c.Rsp += 8;
        }
    }
    out(arg, "  (names: llvm-symbolizer --obj=<that module> --relative-address 0x<offset>)\n");
}

static void walk(CONTEXT c, int fd) { walk_into(c, line_to_fd, &fd); }

/* what the fault was, the registers that matter, the stack from the faulting function out */
static void crash_note(const char *line, const char *where_line, const CONTEXT *c)
{
    crash_len = 0;
    ct("[fatal] %s[fatal] %s", line, where_line);
    ct("[fatal] rsp %016llx rbp %016llx, the game's stack pointer (window) %08x\n", (unsigned long long)c->Rsp,
       (unsigned long long)c->Rbp, x32_sp);
    ct("[fatal] rax %016llx rbx %016llx rcx %016llx rdx %016llx\n", (unsigned long long)c->Rax, (unsigned long long)c->Rbx,
       (unsigned long long)c->Rcx, (unsigned long long)c->Rdx);
    ct("[fatal] rsi %016llx rdi %016llx r8  %016llx r9  %016llx\n", (unsigned long long)c->Rsi, (unsigned long long)c->Rdi,
       (unsigned long long)c->R8, (unsigned long long)c->R9);
    ct("[fatal] r12 %016llx r13 %016llx r14 %016llx r15 %016llx (window base %p)\n", (unsigned long long)c->R12,
       (unsigned long long)c->R13, (unsigned long long)c->R14, (unsigned long long)c->R15, (void *)x32_base);
    ct("[fatal] native stack, innermost first (build id %s):\n", build_hex[0] ? build_hex : "-");
    walk_into(*c, line_to_text, NULL);
}

int x32h_crash_text(x32p buf, uint32_t size)
{
    if (!size) return 0;
    const int n = crash_len < (int)size ? crash_len : (int)size - 1;
    memcpy(P(buf), crash_text, (size_t)n);
    ((char *)P(buf))[n] = 0;
    return n;
}

void x32h_build_id(x32p buf, uint32_t size)
{
    if (size) snprintf(P(buf), size, "%s", build_hex);
}

void x32h_system_name(x32p buf, uint32_t size)
{
    if (size) snprintf(P(buf), size, "Windows");
}

void x32h_backtrace_fd(int fd)
{
    CONTEXT c;
    RtlCaptureContext(&c);
    walk(c, fd);
}

__attribute__((noreturn)) void hw_die(int code)
{
    TerminateProcess(GetCurrentProcess(), (UINT)code);
    ExitProcess((UINT)code);   /* not reached: TerminateProcess on itself does not return */
}

/* ---- signals ---------------------------------------------------------------------------- */
static uint32_t sig_handler[65];

static int ignored_by_default(int s) { return s == 17 || s == 18 || s == 23 || s == 28; }   /* CHLD CONT URG WINCH */

/* the x32 handler, on this thread, below whatever the interrupted code was building */
static void call_handler(int s)
{
    /* a thread Windows starts for the console's events, one per event: its x32 state (a 1 MB shadow stack) goes
     * again when the handler returns */
    int adopted = hw_adopt_thread();
    int32_t *e = P(host_self->errno_off), saved = *e;
    uint32_t sp = x32_sp;
    x32_sp = (sp - 0x10000) & ~15u;
    ((void (*)(uint32_t, uint32_t, uint32_t))x32_fn(sig_handler[s]))((uint32_t)s, 0, 0);
    x32_sp = sp;
    *e = saved;
    if (adopted) hw_unadopt_thread();
}

/* what Linux does with a signal that comes: the handler, nothing, or the end of the process */
static int deliver(int s)
{
    if (sig_handler[s] > 1) {
        call_handler(s);
        return 1;
    }
    if (sig_handler[s] == 1 || ignored_by_default(s)) return 1;
    return 0;
}

int x32h_signal(int sig, x32p handler, int siginfo)
{
    (void)siginfo;
    if (sig < 1 || sig > 64 || sig == 9 || sig == 19) { host_set_errno(22); return -1; }
    sig_handler[sig] = handler;
    return 0;
}

void x32h_abort(void)
{
    if (sig_handler[6] > 1) call_handler(6);
    fd_printf(2, "xsg (x32): abort\n");
    x32h_backtrace_fd(2);
    hw_die(128 + 6);
}

int x32h_raise(int sig)
{
    if (sig < 1 || sig > 64) { host_set_errno(22); return -1; }
    if (sig == 6) x32h_abort();
    if (!deliver(sig)) hw_die(128 + sig);
    return 0;
}

void x32h_exit(int code) { exit(code); }
int x32h_getpid(void) { return (int)GetCurrentProcessId(); }

int x32h_message_box(x32p title, x32p text)
{
    wchar_t *t = hw_wide(S(title)), *m = hw_wide(S(text));
    const int r = t && m && MessageBoxW(NULL, m, t, MB_OK | MB_ICONERROR | MB_SETFOREGROUND) != 0;
    free(t), free(m);
    return r;
}

/* the console's events: Ctrl+C and Ctrl+Break as SIGINT, its window closing as SIGHUP, the
 * user logging off or Windows shutting down as SIGTERM.  The handler runs on a thread Windows
 * starts for it; for the last three Windows ends the process when it returns (or after 5 s), so
 * it gives the game that long to finish a save being written and stop by itself (gpu_client.cpp
 * CheckChild) */
static BOOL WINAPI on_console(DWORD ev)
{
    int s = ev == CTRL_C_EVENT || ev == CTRL_BREAK_EVENT ? 2 : ev == CTRL_CLOSE_EVENT ? 1 : 15;
    if (!sig_handler[s]) return FALSE;   /* the default: Windows ends the process */
    if (sig_handler[s] > 1) call_handler(s);
    if (ev == CTRL_CLOSE_EVENT || ev == CTRL_LOGOFF_EVENT || ev == CTRL_SHUTDOWN_EVENT) Sleep(5000);
    return TRUE;
}

void hw_term_init(void) { SetConsoleCtrlHandler(on_console, TRUE); }

/* alarm(): one timer thread, made at the first call */
static SRWLOCK alarm_mu = SRWLOCK_INIT;
static HANDLE alarm_ev;
static ULONGLONG alarm_due;   /* GetTickCount64 ms; 0 none */

static DWORD WINAPI alarm_main(void *p)
{
    (void)p;
    for (;;) {
        AcquireSRWLockShared(&alarm_mu);
        ULONGLONG due = alarm_due, now = GetTickCount64();
        ReleaseSRWLockShared(&alarm_mu);
        DWORD ms = !due ? INFINITE : due > now ? (DWORD)(due - now) : 0;
        if (WaitForSingleObject(alarm_ev, ms) == WAIT_OBJECT_0) continue;   /* changed: look again */
        AcquireSRWLockExclusive(&alarm_mu);
        int fire = alarm_due && alarm_due <= GetTickCount64();
        if (fire) alarm_due = 0;
        ReleaseSRWLockExclusive(&alarm_mu);
        if (fire && !deliver(14)) {
            fd_printf(2, "xsg (x32): alarm clock\n");
            hw_die(128 + 14);
        }
    }
}

unsigned x32h_alarm(unsigned s)
{
    AcquireSRWLockExclusive(&alarm_mu);
    if (!alarm_ev) {
        alarm_ev = CreateEventW(NULL, FALSE, FALSE, NULL);
        HANDLE t = CreateThread(NULL, 64u << 10, alarm_main, NULL, STACK_SIZE_PARAM_IS_A_RESERVATION, NULL);
        if (t) CloseHandle(t);
    }
    ULONGLONG now = GetTickCount64();
    unsigned left = alarm_due > now ? (unsigned)((alarm_due - now + 999) / 1000) : 0;
    alarm_due = s ? now + (ULONGLONG)s * 1000 : 0;
    ReleaseSRWLockExclusive(&alarm_mu);
    SetEvent(alarm_ev);
    return left;
}

/* [debug] prof: Linux's (host_core.c) */
int x32h_prof_start(x32p path, int hz, x32p frame, uint32_t from)
{
    (void)path, (void)hz, (void)frame, (void)from;
    return -1;
}
int x32h_prof_dump(void) { return -1; }

/* ---- faults ------------------------------------------------------------------------------ */
static int fault_sig(DWORD code)
{
    switch (code) {
    case EXCEPTION_ACCESS_VIOLATION: case EXCEPTION_IN_PAGE_ERROR: case EXCEPTION_STACK_OVERFLOW:
    case EXCEPTION_ARRAY_BOUNDS_EXCEEDED: case EXCEPTION_GUARD_PAGE: return 11;
    case EXCEPTION_ILLEGAL_INSTRUCTION: case EXCEPTION_PRIV_INSTRUCTION: return 4;
    case EXCEPTION_INT_DIVIDE_BY_ZERO: case EXCEPTION_INT_OVERFLOW: case EXCEPTION_FLT_DIVIDE_BY_ZERO:
    case EXCEPTION_FLT_INVALID_OPERATION: case EXCEPTION_FLT_OVERFLOW: case EXCEPTION_FLT_UNDERFLOW:
    case EXCEPTION_FLT_INEXACT_RESULT: case EXCEPTION_FLT_DENORMAL_OPERAND: case EXCEPTION_FLT_STACK_CHECK: return 8;
    case EXCEPTION_DATATYPE_MISALIGNMENT: return 7;
    default: return 0;
    }
}

static uintptr_t image_lo, image_hi;   /* this program's code and data */

static LONG fault_report(EXCEPTION_POINTERS *ep)
{
    static volatile LONG in_report;
    static __thread int in_fault;   /* a fault while reporting one: the vectored handler would come back here */
    EXCEPTION_RECORD *er = ep->ExceptionRecord;
    int sig = fault_sig(er->ExceptionCode);
    if (!sig) return EXCEPTION_CONTINUE_SEARCH;
    if (in_fault) hw_die(128 + sig);
    in_fault = 1;
    int data = er->ExceptionCode == EXCEPTION_ACCESS_VIOLATION || er->ExceptionCode == EXCEPTION_IN_PAGE_ERROR;
    uintptr_t a = data && er->NumberParameters >= 2 ? (uintptr_t)er->ExceptionInformation[1] : (uintptr_t)er->ExceptionAddress;
    uintptr_t base = (uintptr_t)x32_base;
    int in_window = base && a >= base - (2ull << 30) && a < base + (8ull << 30);
    char line[256], wl[MAX_PATH + 96];
    if (in_window)
        snprintf(line, sizeof line, "signal %d at window offset %+lld (last indirect call 0x%08x)\n", sig,
                 (long long)(a - base), x32_lasttok);
    else
        snprintf(line, sizeof line, "signal %d at native address %p (last indirect call 0x%08x)\n", sig, (void *)a,
                 x32_lasttok);
    fd_printf(2, "xsg (x32): %s", line);
    char w[MAX_PATH + 32];
    where((uintptr_t)ep->ContextRecord->Rip, w, sizeof w);
    static const char *const how[] = {"reading", "writing", "?", "?", "?", "?", "?", "?", "executing"};
    snprintf(wl, sizeof wl, "exception 0x%08lx in %s%s%s\n", er->ExceptionCode, w, data ? ", " : "",
             data && er->ExceptionInformation[0] < 9 ? how[er->ExceptionInformation[0]] : "");
    fd_printf(2, "xsg (x32): %s", wl);
    if (!in_report) crash_note(line, wl, ep->ContextRecord);
    uint32_t sp = x32_sp;
    if (sig_handler[sig] > 1 && sp && !InterlockedExchange(&in_report, 1)) {
        /* i386 siginfo_t (128 bytes, si_addr at 12, 0 outside the window), a zero ucontext_t, below the frame */
        uint32_t info = ((sp - 0x10000) & ~15u) - 1024;
        memset(P(info), 0, 1024);
        *(int32_t *)P(info) = sig;
        *(uint32_t *)P(info + 12) = in_window ? (uint32_t)(a - base) : 0;
        x32_sp = info;
        in_fault = 0;   /* the game's handler may fault and report itself; a second run of it is barred above */
        ((void (*)(uint32_t, uint32_t, uint32_t))x32_fn(sig_handler[sig]))((uint32_t)sig, info, info + 128);
        x32_sp = sp;
    } else {
        fd_write(2, crash_text, (size_t)crash_len);
    }
    hw_die(128 + sig);
}

/* first chance, but only in this program's own code: Windows' DLLs fault on purpose at times and
 * handle it themselves; a fault of theirs that nothing handles comes to the filter below */
static LONG WINAPI on_vectored(EXCEPTION_POINTERS *ep)
{
    uintptr_t pc = (uintptr_t)ep->ExceptionRecord->ExceptionAddress;
    if (pc < image_lo || pc >= image_hi) return EXCEPTION_CONTINUE_SEARCH;
    return fault_report(ep);
}

static LONG WINAPI on_unhandled(EXCEPTION_POINTERS *ep)
{
    fault_report(ep);   /* returns only when it is no fault */
    char w[MAX_PATH + 32];
    where((uintptr_t)ep->ContextRecord->Rip, w, sizeof w);
    fd_printf(2, "xsg (x32): unhandled exception 0x%08lx in %s\n", ep->ExceptionRecord->ExceptionCode, w);
    walk(*ep->ContextRecord, 2);
    hw_die(128 + 6);
}

/* strftime with a format the C runtime does not know returns 0 instead of ending the process */
static void on_bad_parameter(const wchar_t *e, const wchar_t *f, const wchar_t *file, unsigned line, uintptr_t r)
{
    (void)e; (void)f; (void)file; (void)line; (void)r;
}

void hw_faults_init(void)
{
    /* no Windows Error Reporting dialog, no "insert a disk" box: the report goes to the log */
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
    HMODULE self = GetModuleHandleW(NULL);
    IMAGE_NT_HEADERS *nt = (IMAGE_NT_HEADERS *)((char *)self + ((IMAGE_DOS_HEADER *)self)->e_lfanew);
    image_lo = (uintptr_t)self;
    image_hi = image_lo + nt->OptionalHeader.SizeOfImage;
    /* the build id: the CodeView record's GUID and age (lld --build-id), written as llvm-readobj
     * --coff-debug-directory shows them, so a report finds its build by that */
    const IMAGE_DATA_DIRECTORY dd = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_DEBUG];
    const IMAGE_DEBUG_DIRECTORY *d = (const IMAGE_DEBUG_DIRECTORY *)((char *)self + dd.VirtualAddress);
    for (DWORD i = 0; dd.VirtualAddress && i < dd.Size / sizeof *d; i++) {
        const unsigned char *cv = (const unsigned char *)self + d[i].AddressOfRawData;
        if (d[i].Type != IMAGE_DEBUG_TYPE_CODEVIEW || !d[i].AddressOfRawData || memcmp(cv, "RSDS", 4)) continue;
        GUID g;
        memcpy(&g, cv + 4, sizeof g);
        snprintf(build_hex, sizeof build_hex, "%08lX-%04X-%04X-%02X%02X-%02X%02X%02X%02X%02X%02X-%lu",
                 (unsigned long)g.Data1, g.Data2, g.Data3, g.Data4[0], g.Data4[1], g.Data4[2], g.Data4[3], g.Data4[4],
                 g.Data4[5], g.Data4[6], g.Data4[7], (unsigned long)*(const DWORD *)(cv + 20));
        break;
    }
    AddVectoredExceptionHandler(1, on_vectored);
    SetUnhandledExceptionFilter(on_unhandled);
    _set_invalid_parameter_handler(on_bad_parameter);
}

/* ---- children ----------------------------------------------------------------------------- */
struct child {
    int pid;
    HANDLE h;
    int sig;   /* the signal kill() ended it with, 0 none */
};
static struct child kids[64];
static SRWLOCK kids_mu = SRWLOCK_INIT;
static HANDLE job;

static struct child *kid(int pid)
{
    for (int i = 0; i < 64; i++)
        if (kids[i].h && kids[i].pid == pid) return &kids[i];
    return NULL;
}

int x32h_kill(int pid, int sig)
{
    if (sig < 0 || sig > 64) { host_set_errno(22); return -1; }
    if (pid == 0 || pid == (int)GetCurrentProcessId()) return sig ? x32h_raise(sig) : 0;
    AcquireSRWLockExclusive(&kids_mu);
    struct child *c = kid(pid);
    HANDLE h = c ? c->h : OpenProcess(PROCESS_TERMINATE | SYNCHRONIZE, FALSE, (DWORD)pid);
    int r = 0;
    if (!h || WaitForSingleObject(h, 0) == WAIT_OBJECT_0) {
        host_set_errno(3);
        r = -1;
    } else if (sig && !ignored_by_default(sig)) {
        /* Windows has no signals between processes: any that ends a process ends it now */
        if (TerminateProcess(h, 128u + (unsigned)sig)) {
            if (c) c->sig = sig;
        } else {
            r = hw_fail();
        }
    }
    if (h && !c) CloseHandle(h);
    ReleaseSRWLockExclusive(&kids_mu);
    return r;
}

static int status_of(DWORD code, int killed)
{
    if (killed) return killed;   /* WIFSIGNALED */
    if (code >= 0xC0000000u) {   /* an NTSTATUS: it crashed */
        int s = fault_sig(code);
        return s ? s : 6;
    }
    return (int)(code & 0xff) << 8;
}

int x32h_waitpid(int pid, x32p status, int options)
{
    for (;;) {
        /* copies of the handles: another thread may reap a child and close its handle while this one
         * waits, and Windows may give that handle's value to something else */
        HANDLE hs[64];
        int idx[64], pids[64], n = 0;
        AcquireSRWLockShared(&kids_mu);
        for (int i = 0; i < 64; i++)
            if (kids[i].h && (pid == -1 || kids[i].pid == pid) &&
                DuplicateHandle(GetCurrentProcess(), kids[i].h, GetCurrentProcess(), &hs[n], SYNCHRONIZE, FALSE, 0)) {
                pids[n] = kids[i].pid;
                idx[n++] = i;
            }
        ReleaseSRWLockShared(&kids_mu);
        if (!n) { host_set_errno(10); return -1; }   /* ECHILD */
        DWORD r = WaitForMultipleObjects((DWORD)n, hs, FALSE, options & 1 ? 0 : INFINITE);
        DWORD e = GetLastError();
        for (int i = 0; i < n; i++) CloseHandle(hs[i]);
        if (r == WAIT_TIMEOUT) return 0;
        if (r >= WAIT_OBJECT_0 + (DWORD)n) { SetLastError(e); return hw_fail(); }
        AcquireSRWLockExclusive(&kids_mu);
        struct child *c = &kids[idx[r - WAIT_OBJECT_0]];
        if (!c->h || c->pid != pids[r - WAIT_OBJECT_0]) {   /* another thread reaped it first */
            ReleaseSRWLockExclusive(&kids_mu);
            continue;
        }
        DWORD code = 0;
        GetExitCodeProcess(c->h, &code);
        int st = status_of(code, c->sig), got = c->pid;
        CloseHandle(c->h);
        memset(c, 0, sizeof *c);
        ReleaseSRWLockExclusive(&kids_mu);
        if (status) *(int32_t *)P(status) = st;
        return got;
    }
}

int x32h_waitid(int pid, x32p out, int options)
{
    int32_t *o = P(out);
    o[0] = o[1] = 0;
    if (!(options & 2)) {   /* it is reaped: waitpid's work */
        int r = x32h_waitpid(pid, out + 4, options & 1);
        if (r > 0) o[0] = r;
        return r < 0 ? -1 : 0;
    }
    HANDLE h = NULL;
    int sig = 0;
    AcquireSRWLockShared(&kids_mu);
    struct child *c = kid(pid);
    if (c && DuplicateHandle(GetCurrentProcess(), c->h, GetCurrentProcess(), &h, SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION,
                             FALSE, 0))
        sig = c->sig;
    ReleaseSRWLockShared(&kids_mu);
    if (!h) { host_set_errno(10); return -1; }   /* ECHILD */
    if (WaitForSingleObject(h, options & 1 ? 0 : INFINITE) == WAIT_OBJECT_0) {
        DWORD code = 0;
        GetExitCodeProcess(h, &code);
        o[0] = pid;
        o[1] = status_of(code, sig);
    }
    CloseHandle(h);
    return 0;
}

/* one argument as the MSVCRT (and CommandLineToArgvW) read it back */
static void quote(char **b, size_t *n, size_t *cap, const char *a)
{
#define PUT(ch) do { if (*n + 2 > *cap) *b = realloc(*b, *cap *= 2); (*b)[(*n)++] = (ch); } while (0)
    if (*n) PUT(' ');
    if (*a && !strpbrk(a, " \t\n\v\"")) {
        while (*a) PUT(*a++);
    } else {
        PUT('"');
        for (;; a++) {
            size_t bs = 0;
            while (*a == '\\') { a++; bs++; }
            if (!*a) { for (size_t i = 0; i < 2 * bs; i++) PUT('\\'); break; }
            if (*a == '"') { for (size_t i = 0; i < 2 * bs + 1; i++) PUT('\\'); }
            else { for (size_t i = 0; i < bs; i++) PUT('\\'); }
            PUT(*a);
        }
        PUT('"');
    }
    (*b)[*n] = 0;
#undef PUT
}

static void back_slashes(wchar_t *w)
{
    for (; *w; w++)
        if (*w == L'/') *w = L'\\';
}

/* the program to start: '/' as '\', ".exe" added when the name has none (the runtime names
 * <dir>/gpu/xsg-gpu, as on Linux) */
static wchar_t *program(const char *path)
{
    if (!strcmp(path, "/proc/self/exe")) path = hw_exe_path();
    size_t l = strlen(path);
    char *p = malloc(l + 5);
    memcpy(p, path, l + 1);
    const char *slash = strrchr(p, '/'), *dot = strrchr(p, '.');
    if (!dot || (slash && dot < slash)) {
        wchar_t *w = hw_wide(p);
        DWORD at = w ? GetFileAttributesW(w) : INVALID_FILE_ATTRIBUTES;
        free(w);
        if (at == INVALID_FILE_ATTRIBUTES || (at & FILE_ATTRIBUTE_DIRECTORY)) strcpy(p + l, ".exe");
    }
    wchar_t *w = hw_wide(p);
    free(p);
    if (w) back_slashes(w);
    return w;
}

static wchar_t *env_block(uint32_t envp)
{
    if (!envp) return NULL;
    uint32_t *e = P(envp);
    size_t total = 1;
    for (int i = 0; e[i]; i++) total += strlen(S(e[i])) + 1;
    wchar_t *b = malloc(total * sizeof *b * 2), *o = b;   /* a UTF-8 byte is at most one UTF-16 unit */
    for (int i = 0; e[i]; i++) {
        int n = MultiByteToWideChar(CP_UTF8, 0, S(e[i]), -1, o, (int)(b + total * 2 - o));
        if (n > 1) o += n;
    }
    *o = 0;
    return b;
}

static HANDLE inheritable(HANDLE h)
{
    HANDLE d = NULL;
    if (h && h != INVALID_HANDLE_VALUE &&
        DuplicateHandle(GetCurrentProcess(), h, GetCurrentProcess(), &d, 0, TRUE, DUPLICATE_SAME_ACCESS))
        return d;
    return NULL;
}

/* CreateProcessW with these std handles and inheritable handles; in_job: into the job that ends
 * it with this process */
static int start(const wchar_t *app, char *cmdline, wchar_t *env, HANDLE std[3], HANDLE *extra, int nextra,
                 int in_job, PROCESS_INFORMATION *pi)
{
    HANDLE list[8];
    int nl = 0;
    for (int i = 0; i < 3; i++) {
        int dup = 0;
        for (int j = 0; j < nl; j++) dup |= list[j] == std[i];
        if (std[i] && !dup) list[nl++] = std[i];
    }
    for (int i = 0; i < nextra && nl < 8; i++) list[nl++] = extra[i];
    SIZE_T asz = 0;
    InitializeProcThreadAttributeList(NULL, 1, 0, &asz);
    LPPROC_THREAD_ATTRIBUTE_LIST al = malloc(asz);
    STARTUPINFOEXW si;
    memset(&si, 0, sizeof si);
    si.StartupInfo.cb = sizeof si;
    si.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
    si.StartupInfo.hStdInput = std[0];
    si.StartupInfo.hStdOutput = std[1];
    si.StartupInfo.hStdError = std[2];
    int ok = al && InitializeProcThreadAttributeList(al, 1, 0, &asz);
    if (ok && nl) ok = UpdateProcThreadAttribute(al, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, list, nl * sizeof *list, NULL, NULL);
    si.lpAttributeList = ok ? al : NULL;
    wchar_t *wcmd = hw_wide(cmdline);
    BOOL r = ok && wcmd &&
             CreateProcessW(app, wcmd, NULL, NULL, nl > 0, CREATE_SUSPENDED | CREATE_UNICODE_ENVIRONMENT |
                                                               EXTENDED_STARTUPINFO_PRESENT,
                            env, NULL, &si.StartupInfo, pi);
    DWORD e = GetLastError();
    free(wcmd);
    if (ok) DeleteProcThreadAttributeList(al);
    free(al);
    if (!r) {
        char *u = hw_utf8(app);   /* not %ls: MinGW's printf turns that to the ANSI code page */
        hw_log("cannot start %s (error %lu)", u ? u : "?", e);
        free(u);
        SetLastError(e);
        return -1;
    }
    if (in_job && !job) {
        job = CreateJobObjectW(NULL, NULL);
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION li;
        memset(&li, 0, sizeof li);
        li.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        if (job) SetInformationJobObject(job, JobObjectExtendedLimitInformation, &li, sizeof li);
    }
    if (in_job && job && !AssignProcessToJobObject(job, pi->hProcess))
        hw_log("could not put pid %lu in a job (error %lu): it may outlive a crashed game", pi->dwProcessId,
               GetLastError());
    ResumeThread(pi->hThread);
    CloseHandle(pi->hThread);
    return 0;
}

int x32h_spawn(x32p pid, x32p path, x32p actions, int nactions, x32p argv, x32p envp)
{
    HANDLE std[3] = {inheritable(GetStdHandle(STD_INPUT_HANDLE)), inheritable(GetStdHandle(STD_OUTPUT_HANDLE)),
                     inheritable(GetStdHandle(STD_ERROR_HANDLE))};
    HANDLE extra[4];
    int nextra = 0, ring_fd = -1;
    char ring_val[24] = "";
    for (int i = 0; i < nactions; i++) {
        int32_t *p = P(actions + 8 * i);
        int fd = p[0], to = p[1];
        HANDLE h, sec;
        uint64_t size;
        if (to >= 0 && to < 3 && (h = hw_fd_handle(fd))) {
            if (std[to]) CloseHandle(std[to]);
            std[to] = inheritable(h);
        } else if (to >= 3 && !hw_fd_section(fd, &sec, &size) && nextra < 4 && (h = inheritable(sec))) {
            extra[nextra++] = h;
            ring_fd = to;
            snprintf(ring_val, sizeof ring_val, "%llu", (unsigned long long)(uintptr_t)h);
            uint32_t off, len;
            if (!hw_section_view(sec, &off, &len)) hw_ipc_init(off, len);
        } else {
            hw_log("spawn: dup2(%d, %d) has no Windows counterpart, left out", fd, to);
        }
    }
    uint32_t *av = P(argv);
    wchar_t *app = program(S(path));
    size_t n = 0, cap = 256;
    char *cmd = malloc(cap), fdname[16];
    cmd[0] = 0;
    snprintf(fdname, sizeof fdname, "%d", ring_fd);
    for (int i = 0; av[i]; i++) {
        const char *a = S(av[i]);
        if (i == 0) {   /* argv[0] as the program's own path, which is what Windows programs expect */
            char *u = app ? hw_utf8(app) : NULL;
            quote(&cmd, &n, &cap, u ? u : a);
            free(u);
        } else {
            quote(&cmd, &n, &cap, ring_fd >= 0 && !strcmp(a, fdname) ? ring_val : a);
        }
    }
    if (ring_fd >= 0) {
        char parent[40];
        snprintf(parent, sizeof parent, "--parent=%lu", GetCurrentProcessId());
        quote(&cmd, &n, &cap, parent);
    }
    wchar_t *env = env_block(envp);
    PROCESS_INFORMATION pi;
    int r = app ? start(app, cmd, env, std, extra, nextra, 1, &pi) : (SetLastError(ERROR_INVALID_NAME), -1);
    DWORD e = GetLastError();
    for (int i = 0; i < 3; i++) if (std[i]) CloseHandle(std[i]);
    for (int i = 0; i < nextra; i++) CloseHandle(extra[i]);
    free(env);
    free(cmd);
    free(app);
    if (r) return hw_fail_e(e);
    AcquireSRWLockExclusive(&kids_mu);
    struct child *slot = NULL;
    for (int i = 0; i < 64 && !slot; i++)
        if (!kids[i].h) slot = &kids[i];
    if (slot) *slot = (struct child){(int)pi.dwProcessId, pi.hProcess, 0};
    ReleaseSRWLockExclusive(&kids_mu);
    if (!slot) CloseHandle(pi.hProcess);   /* more than 64 children: it runs, but cannot be waited for */
    hw_log("started pid %lu", pi.dwProcessId);
    if (pid) *(int32_t *)P(pid) = (int32_t)pi.dwProcessId;
    return 0;
}

/* "Restart now" (gpu_client.cpp): Windows has no exec, so the new run is a child this process
 * waits for, with the same console, and whose exit code it passes on, as the 32-bit build does.
 * What exec would end ends: descriptors marked FD_CLOEXEC close before the new run starts (the
 * agent's port, files it opens again), and the game's other threads stop once it has (no sound,
 * timers or writes beside it).  The caller gives up when this fails, so the descriptors stay closed. */
int x32h_execv(x32p path, x32p argv)
{
    wchar_t *app = program(S(path));
    uint32_t *av = P(argv);
    size_t n = 0, cap = 256;
    char *cmd = malloc(cap);
    cmd[0] = 0;
    for (int i = 0; av[i]; i++) quote(&cmd, &n, &cap, S(av[i]));
    HANDLE std[3] = {inheritable(GetStdHandle(STD_INPUT_HANDLE)), inheritable(GetStdHandle(STD_OUTPUT_HANDLE)),
                     inheritable(GetStdHandle(STD_ERROR_HANDLE))};
    hw_close_on_exec();
    PROCESS_INFORMATION pi;
    int r = app ? start(app, cmd, NULL, std, NULL, 0, 0, &pi) : -1;
    DWORD e = GetLastError();
    for (int i = 0; i < 3; i++) if (std[i]) CloseHandle(std[i]);
    free(cmd);
    free(app);
    if (r) return hw_fail_e(e);
    /* only now: a thread stopped inside malloc would hold the heap that start() and free use; from
     * here on nothing allocates */
    hw_threads_pause(1);
    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD code = 1;
    GetExitCodeProcess(pi.hProcess, &code);
    hw_die((int)code);
}
