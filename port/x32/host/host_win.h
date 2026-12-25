/* host_win.h: the Windows host layer's own declarations (host_win_*.c, port/docs/X32.md).
 *
 * The x32 world is the Linux build of the game and runtime on every host, so on Windows the
 * host turns Linux's calls into Win32 ones: file descriptors are this layer's own table of
 * handles, the window is a placeholder reservation (Windows 10 1803 and later), a memfd is a
 * pagefile-backed section, the renderer's shared words wake through named events. */
#ifndef X32_HOST_WIN_H
#define X32_HOST_WIN_H

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <windows.h>

#include "host.h"

/* ---- start-up log and Win32 errors (host_win_core.c) ---------------------------------- */
void hw_log(const char *fmt, ...) __attribute__((format(printf, 1, 2)));  /* "xsg64: ..." to stderr */
int hw_errno(DWORD e);           /* a Win32 or Winsock error -> Linux's errno */
int hw_fail(void);               /* the x32 errno from GetLastError(); -1 */
int hw_fail_e(DWORD e);
/* UTF-8 <-> UTF-16; the returned string is malloc'd (NULL on a bad string) */
wchar_t *hw_wide(const char *s);
char *hw_utf8(const wchar_t *w);
/* an x32 path as a Win32 one: '/' kept (Win32 takes it), /dev/null -> NUL; malloc'd */
wchar_t *hw_path(const char *p);
const char *hw_exe_path(void);   /* this program, UTF-8 with '/' */
extern int hw_argc;              /* the command line, UTF-8 (/proc/self/cmdline) */
extern char **hw_argv;

/* ---- the window (host_win_mem.c) -------------------------------------------------------- */
int hw_window_reserve(void);     /* 0, or -1 when this Windows has no placeholders */
/* the views of a section fd, for the named events of words in it (host_win_thread.c) */
int hw_section_view(HANDLE section, uint32_t *off, uint32_t *len);

/* ---- descriptors (host_win_sys.c) ------------------------------------------------------- */
enum { HW_FREE, HW_FILE, HW_SECTION, HW_SOCKET, HW_BUF };
HANDLE hw_fd_handle(int fd);     /* a file's or section's handle, or NULL */
int hw_fd_kind(int fd);
int hw_fd_section(int fd, HANDLE *h, uint64_t *size);  /* 0 when fd is a sized memfd */
void hw_fds_init(void);

/* ---- threads (host_win_thread.c) -------------------------------------------------------- */
/* gives a thread Windows started (a console control handler, a timer) an x32 errno and shadow
 * stack, so it may call into the x32 world; 0 when it has them already */
int hw_adopt_thread(void);       /* 1 when this Windows thread got its x32 state now */
void hw_unadopt_thread(void);    /* and gives it back (its shadow stack, errno) */
/* the renderer's shared mapping, [off, off+len) of the window: its words wake by named event */
void hw_ipc_init(uint32_t off, uint32_t len);
void hw_thread_guarantee(void);  /* stack the fault handler keeps for itself on this thread */
void hw_threads_pause(int pause); /* every other x32 thread suspended (1) or resumed (0): execv */
void hw_close_on_exec(void);     /* the descriptors with FD_CLOEXEC closed: execv */
void x32h_jmpbuf_set(x32p env, void *native);   /* x32 lower calls it before its _setjmp */

/* ---- processes and faults (host_win_proc.c) --------------------------------------------- */
void hw_faults_init(void);
void hw_term_init(void);
__attribute__((noreturn)) void hw_die(int code);   /* ends the process now */

/* ---- --selftest (host_win_selftest.c) ---------------------------------------------------- */
int hw_selftest(int argc, char **argv);   /* the exit code; argv[1] is --selftest or a child's mode */

#endif
