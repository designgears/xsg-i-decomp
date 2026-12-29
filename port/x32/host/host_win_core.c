/* host_win_core.c: the start of the process on Windows, errno, strings, the environment and
 * formatting (port/docs/X32.md, host_win.h). */
#include "host_win.h"

#include <mmsystem.h>
#include <shellapi.h>
#include <shlobj.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../runtime/win32/xsg_pcores.h"

char *x32_base;
__thread uint32_t x32_sp;
uint32_t x32_lasttok;
__thread struct host_thread *host_self;

extern const uint8_t x32_image[];
extern const uint32_t x32_image_size, x32_image_end;
extern void x32_ctors(void) __asm__("F.main.x32_ctors");
extern uint32_t x32_main(uint32_t argc, uint32_t argv) __asm__("F.main.main");
extern void x32_exit(uint32_t code) __asm__("F.main.exit");

int hw_argc;
char **hw_argv;
static char exe_path[4 * MAX_PATH];

static void err_write(const char *s, size_t n)
{
    DWORD w;
    HANDLE h = GetStdHandle(STD_ERROR_HANDLE);
    if (h && h != INVALID_HANDLE_VALUE) WriteFile(h, s, (DWORD)n, &w, NULL);
}

void hw_log(const char *fmt, ...)
{
    char b[1024];
    int n = snprintf(b, sizeof b, "xsg64: ");
    va_list ap;
    va_start(ap, fmt);
    int m = vsnprintf(b + n, sizeof b - n - 1, fmt, ap);
    va_end(ap);
    n = m < 0 ? n : n + m >= (int)sizeof b - 1 ? (int)sizeof b - 2 : n + m;
    b[n++] = '\n';
    err_write(b, (size_t)n);
}

void host_fatal(const char *fmt, ...)
{
    char b[1024];
    int n = snprintf(b, sizeof b, "xsg (x32): ");
    va_list ap;
    va_start(ap, fmt);
    int m = vsnprintf(b + n, sizeof b - n - 1, fmt, ap);
    va_end(ap);
    n = m < 0 ? n : n + m >= (int)sizeof b - 1 ? (int)sizeof b - 2 : n + m;
    b[n++] = '\n';
    err_write(b, (size_t)n);
    x32h_backtrace_fd(2);
    hw_die(128 + 6);
}

void x32_bad_call(void)
{
    host_fatal("call through a bad function pointer 0x%08x", x32_lasttok);
}

/* ---- errno ------------------------------------------------------------------------------ */
int hw_errno(DWORD e)
{
    switch (e) {
    case ERROR_FILE_NOT_FOUND: case ERROR_PATH_NOT_FOUND: case ERROR_INVALID_NAME: case ERROR_BAD_NETPATH:
    case ERROR_BAD_PATHNAME: case ERROR_INVALID_DRIVE: case ERROR_MOD_NOT_FOUND: return 2;
    case ERROR_ACCESS_DENIED: case ERROR_SHARING_VIOLATION: case ERROR_LOCK_VIOLATION: case WSAEACCES: return 13;
    case ERROR_WRITE_PROTECT: return 30;
    case ERROR_FILE_EXISTS: case ERROR_ALREADY_EXISTS: return 17;
    case ERROR_DIR_NOT_EMPTY: return 39;
    case ERROR_INVALID_HANDLE: case WSAEBADF: return 9;
    case ERROR_NOT_ENOUGH_MEMORY: case ERROR_OUTOFMEMORY: case ERROR_COMMITMENT_LIMIT: return 12;
    case ERROR_INVALID_PARAMETER: case ERROR_INVALID_ADDRESS: case WSAEINVAL: return 22;
    case ERROR_DISK_FULL: case ERROR_HANDLE_DISK_FULL: return 28;
    case ERROR_BROKEN_PIPE: case ERROR_NO_DATA: return 32;
    case ERROR_TOO_MANY_OPEN_FILES: case WSAEMFILE: return 24;
    case ERROR_DIRECTORY: return 20;
    case ERROR_FILENAME_EXCED_RANGE: return 36;
    case ERROR_NOT_SAME_DEVICE: return 18;
    case ERROR_NOT_SUPPORTED: case ERROR_CALL_NOT_IMPLEMENTED: return 38;
    case ERROR_TIMEOUT: case WAIT_TIMEOUT: case WSAETIMEDOUT: return 110;
    case WSAEWOULDBLOCK: return 11;
    case WSAEINTR: return 4;
    case WSAEFAULT: return 14;
    case WSAEINPROGRESS: return 115;
    case WSAEALREADY: return 114;
    case WSAENOTSOCK: return 88;
    case WSAEOPNOTSUPP: return 95;
    case WSAEAFNOSUPPORT: return 97;
    case WSAEADDRINUSE: return 98;
    case WSAEADDRNOTAVAIL: return 99;
    case WSAENETUNREACH: return 101;
    case WSAECONNABORTED: return 103;
    case WSAECONNRESET: return 104;
    case WSAENOBUFS: return 105;
    case WSAEISCONN: return 106;
    case WSAENOTCONN: return 107;
    case WSAECONNREFUSED: return 111;
    default: return 5;   /* EIO */
    }
}

void host_set_errno(int linux_errno)
{
    if (host_self)
        *(int32_t *)P(host_self->errno_off) = linux_errno;
}

int hw_fail_e(DWORD e)
{
    host_set_errno(hw_errno(e));
    return -1;
}

int hw_fail(void) { return hw_fail_e(GetLastError()); }

x32p x32h_errno_location(void) { return host_self->errno_off; }

/* glibc's messages, by Linux's number: the x32 world prints them in logs */
static const char *const linux_msg[] = {
    [1] = "Operation not permitted", [2] = "No such file or directory", [3] = "No such process",
    [4] = "Interrupted system call", [5] = "Input/output error", [6] = "No such device or address",
    [7] = "Argument list too long", [8] = "Exec format error", [9] = "Bad file descriptor",
    [10] = "No child processes", [11] = "Resource temporarily unavailable", [12] = "Cannot allocate memory",
    [13] = "Permission denied", [14] = "Bad address", [16] = "Device or resource busy", [17] = "File exists",
    [18] = "Invalid cross-device link", [19] = "No such device", [20] = "Not a directory", [21] = "Is a directory",
    [22] = "Invalid argument", [23] = "Too many open files in system", [24] = "Too many open files",
    [25] = "Inappropriate ioctl for device", [27] = "File too large", [28] = "No space left on device",
    [29] = "Illegal seek", [30] = "Read-only file system", [31] = "Too many links", [32] = "Broken pipe",
    [33] = "Numerical argument out of domain", [34] = "Numerical result out of range",
    [35] = "Resource deadlock avoided", [36] = "File name too long", [38] = "Function not implemented",
    [39] = "Directory not empty", [40] = "Too many levels of symbolic links", [75] = "Value too large for defined data type",
    [88] = "Socket operation on non-socket", [95] = "Operation not supported",
    [97] = "Address family not supported by protocol", [98] = "Address already in use",
    [99] = "Cannot assign requested address", [101] = "Network is unreachable",
    [103] = "Software caused connection abort", [104] = "Connection reset by peer",
    [105] = "No buffer space available", [106] = "Transport endpoint is already connected",
    [107] = "Transport endpoint is not connected", [110] = "Connection timed out", [111] = "Connection refused",
    [114] = "Operation already in progress", [115] = "Operation now in progress",
};

x32p x32h_strerror(int e)
{
    static uint32_t cache[256];
    static SRWLOCK mu = SRWLOCK_INIT;
    if (e < 0 || e > 255) e = 0;
    AcquireSRWLockExclusive(&mu);
    if (!cache[e]) {
        char b[48];
        const char *s = e < (int)(sizeof linux_msg / sizeof *linux_msg) && linux_msg[e] ? linux_msg[e] : NULL;
        if (!s) {
            snprintf(b, sizeof b, e ? "Unknown error %d" : "Success", e);
            s = b;
        }
        uint32_t n = (uint32_t)strlen(s) + 1;
        cache[e] = x32h_malloc(n);
        memcpy(P(cache[e]), s, n);
    }
    ReleaseSRWLockExclusive(&mu);
    return cache[e];
}

/* ---- strings and paths -------------------------------------------------------------------- */
wchar_t *hw_wide(const char *s)
{
    int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s, -1, NULL, 0);
    if (n <= 0) return NULL;
    wchar_t *w = malloc(sizeof *w * (size_t)n);
    if (w) MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s, -1, w, n);
    return w;
}

char *hw_utf8(const wchar_t *w)
{
    int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, NULL, 0, NULL, NULL);
    if (n <= 0) return NULL;
    char *s = malloc((size_t)n);
    if (s) WideCharToMultiByte(CP_UTF8, 0, w, -1, s, n, NULL, NULL);
    return s;
}

static void slashes(char *s)
{
    for (; *s; s++)
        if (*s == '\\') *s = '/';
}

wchar_t *hw_path(const char *p)
{
    if (!strcmp(p, "/dev/null")) return hw_wide("NUL");
    return hw_wide(p);
}

const char *hw_exe_path(void) { return exe_path; }

/* ---- the environment ------------------------------------------------------------------------- */
/* the folders the runtime (the Linux one) finds through HOME and the XDG names, where the 32-bit
 * Windows build keeps them: settings in %APPDATA%\xsg, the memory card and caches in
 * %LOCALAPPDATA%\xsg.  With '/', as the runtime builds its paths; a variable the user set stays. */
static void set_value(const wchar_t *name, wchar_t *v)
{
    wchar_t had[8];
    if (GetEnvironmentVariableW(name, had, 8)) return;
    for (wchar_t *c = v; *c; c++)
        if (*c == L'\\') *c = L'/';
    SetEnvironmentVariableW(name, v);
}

static void set_from(const wchar_t *name, const wchar_t *from, const wchar_t *tail)
{
    wchar_t v[4 * MAX_PATH];
    DWORD n = GetEnvironmentVariableW(from, v, 4 * MAX_PATH);
    if (!n || n + wcslen(tail) >= 4 * MAX_PATH) return;
    wcscat(v, tail);
    set_value(name, v);
}

/* The saves and the mods are the two the XDG names cannot place: xsg.exe keeps the saves in the
 * Saved Games folder (wherever the user moved it) and its mods in %APPDATA%\xsg, beside the
 * settings, while the memory card under the same data folder is in %LOCALAPPDATA%.  The runtime's
 * Linux code takes these two first (pm_save.c, mods.c), so that both programs share one set. */
static void saves_env(void)
{
    static const GUID saved_games = {0x4C5C32FF, 0xBB9D, 0x43B0, {0xB5, 0xB4, 0x2D, 0x72, 0xE5, 0x4E, 0xAA, 0xA4}};
    wchar_t *w = NULL, v[4 * MAX_PATH];
    if (GetEnvironmentVariableW(L"XSG_WIN_SAVES", v, 8)) return;   /* set by the user (or a test): not even asked */
    if (SHGetKnownFolderPath(&saved_games, 0x8000 /* KF_FLAG_CREATE */, NULL, &w) == S_OK && w &&
        wcslen(w) + 32 < 4 * MAX_PATH) {
        wcscpy(v, w);
        wcscat(v, L"/Xenosaga Episode I Redux");
        set_value(L"XSG_WIN_SAVES", v);
    } else
        set_from(L"XSG_WIN_SAVES", L"USERPROFILE", L"/Saved Games/Xenosaga Episode I Redux");   /* as pm_save.c */
    CoTaskMemFree(w);
}

static void os_env(void)
{
    set_from(L"HOME", L"USERPROFILE", L"");
    set_from(L"XDG_CONFIG_HOME", L"APPDATA", L"");
    set_from(L"XDG_DATA_HOME", L"LOCALAPPDATA", L"");
    set_from(L"XDG_CACHE_HOME", L"LOCALAPPDATA", L"");
    set_from(L"XSG_WIN_DATA", L"APPDATA", L"/xsg");
    saves_env();
}

static uint32_t env_off;
x32p x32h_environ(void) { return env_off; }

static uint32_t copy_str(const char *s)
{
    uint32_t n = (uint32_t)strlen(s) + 1, r = x32h_malloc(n);
    memcpy(P(r), s, n);
    return r;
}

static void env_copy(void)
{
    wchar_t *block = GetEnvironmentStringsW();
    int ne = 0;
    for (wchar_t *e = block; *e; e += wcslen(e) + 1)
        if (*e != L'=') ne++;   /* "=C:=C:\..." are cmd.exe's drive folders, not variables */
    env_off = x32h_malloc(4 * (ne + 1));
    int i = 0;
    for (wchar_t *e = block; *e && i < ne; e += wcslen(e) + 1) {
        if (*e == L'=') continue;
        char *s = hw_utf8(e);
        ((uint32_t *)P(env_off))[i++] = copy_str(s ? s : "");
        free(s);
    }
    ((uint32_t *)P(env_off))[i] = 0;
    FreeEnvironmentStringsW(block);
}

int x32h_hardware_concurrency(void)
{
    DWORD n = GetActiveProcessorCount(ALL_PROCESSOR_GROUPS);
    return n ? (int)n : 1;
}

void x32h_write_stderr(x32p s, uint32_t n) { err_write(P(s), n); }

/* ---- formatting ------------------------------------------------------------------------------ */
/* MinGW's own printf and strtod (libmingwex), C99's as glibc's are, whichever C runtime the
 * program links */
int x32h_fmt_double(x32p buf, uint32_t n, x32p spec, double v)
{
    char f[64];
    const char *s = S(spec);
    size_t j = 0;
    for (size_t i = 0; s[i] && j < sizeof f - 1; i++)
        if (s[i] != 'l' && s[i] != 'L' && s[i] != 'q')
            f[j++] = s[i];
    f[j] = 0;
    return __mingw_snprintf(buf ? (char *)P(buf) : NULL, n, f, v);
}

double x32h_strtod(x32p s, x32p end)
{
    char *e;
    double d = __mingw_strtod(S(s), &e);
    if (end) *(uint32_t *)P(end) = OFF(e);
    return d;
}

/* ---- start ------------------------------------------------------------------------------------ */
static void pcores_log(const char *msg) { hw_log("%s", msg); }

static void os_version(void)
{
    typedef LONG(WINAPI * GetVer)(OSVERSIONINFOW *);
    GetVer rv = (GetVer)(void (*)(void))GetProcAddress(GetModuleHandleA("ntdll.dll"), "RtlGetVersion");
    OSVERSIONINFOW v = {sizeof v};
    if (rv && rv(&v) == 0)
        hw_log("Windows %lu.%lu build %lu, %d processors", v.dwMajorVersion, v.dwMinorVersion, v.dwBuildNumber,
               x32h_hardware_concurrency());
}

int main(void)
{
    /* the command line as UTF-8, whatever the code page */
    wchar_t **wa = CommandLineToArgvW(GetCommandLineW(), &hw_argc);
    hw_argv = calloc((size_t)hw_argc + 1, sizeof *hw_argv);
    for (int i = 0; i < hw_argc; i++) hw_argv[i] = hw_utf8(wa[i]);
    LocalFree(wa);
    wchar_t we[4 * MAX_PATH];
    DWORD n = GetModuleFileNameW(NULL, we, 4 * MAX_PATH);
    if (n && n < 4 * MAX_PATH) {
        char *s = hw_utf8(we);
        if (s) snprintf(exe_path, sizeof exe_path, "%s", s);
        free(s);
        slashes(exe_path);
    }
    hw_faults_init();
    timeBeginPeriod(1);   /* waits with a timeout (futexes, events) to the millisecond, as the 32-bit build */
    if (hw_argc > 1 && !strncmp(hw_argv[1], "--selftest", 10))
        return hw_selftest(hw_argc, hw_argv);

    os_version();
    if (hw_window_reserve())
        host_fatal("cannot reserve the 4 GB window (VirtualAlloc2 placeholders need Windows 10 1803 or later)");
    hw_log("window at %p", (void *)x32_base);
    if (host_commit(W_IMAGE, x32_image_end - W_IMAGE))
        host_fatal("cannot map the data image (error %lu)", GetLastError());
    memcpy(P(W_IMAGE), x32_image, x32_image_size);
    hw_log("data image: %u bytes, to 0x%08x", x32_image_size, x32_image_end);
    host_heap_init();
    hw_fds_init();
    host_threads_init();
    hw_term_init();
    xsg_w32_prefer_pcores(pcores_log);

    uint32_t av = x32h_malloc(4 * (hw_argc + 1));
    for (int i = 0; i < hw_argc; i++) ((uint32_t *)P(av))[i] = copy_str(hw_argv[i]);
    ((uint32_t *)P(av))[hw_argc] = 0;
    os_env();
    env_copy();
    char d[4 * MAX_PATH];
    hw_log("folders: settings %s/xsg, data %s/xsg",
           GetEnvironmentVariableA("XDG_CONFIG_HOME", d, sizeof d) ? d : "?",
           GetEnvironmentVariableA("XDG_DATA_HOME", d + MAX_PATH, sizeof d - MAX_PATH) ? d + MAX_PATH : "?");

    hw_log("constructors");
    x32_ctors();
    hw_log("entering the game");
    x32_exit(x32_main((uint32_t)hw_argc, av));
    return 0;
}
