/*
 * Host entry: map the PS2 address space, set up the runtime, then run the
 * game's own main() (src/main/control_entry.c, renamed xsg_game_main at link
 * time) as EE thread 1, the way crt0 would.
 */
#define _GNU_SOURCE
#include <elf.h>
#include "xsg_settings.h"
#include <errno.h>
#include <execinfo.h>
#include <fcntl.h>
#include <pthread.h>
#include <time.h>
#include <signal.h>
#ifndef _WIN32
#include <ucontext.h>
#endif
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifndef _WIN32
#include <sys/mman.h>
#endif
#include <unistd.h>

#include "crash.h"
#include "xsg_rt.h"
#include "xsg_datafill.h"
#ifdef X32_WORLD
#include "../x32/host/x32abi.h"
#endif

#ifndef MAP_FIXED_NOREPLACE
#define MAP_FIXED_NOREPLACE 0x100000
#endif

int xsg_log_level = 1;
FILE *xsg_log_fp;
uint32_t xsg_ram_low;

void xsg_vlogf(const char *fmt, va_list ap);
void xsg_logf(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    xsg_vlogf(fmt, ap);
    va_end(ap);
}

/* A crash report ends with the log's last lines (crash.c): the log itself may be a console that closed, or nowhere. */
void xsg_vlogf(const char *fmt, va_list ap)
{
    char b[1024];
    va_list again;
    va_copy(again, ap);
    const int n = vsnprintf(b, sizeof b, fmt, ap);
    if (n >= 0 && n < (int)sizeof b)
        fwrite(b, 1, (size_t)n, xsg_log_fp);
    else
        vfprintf(xsg_log_fp, fmt, again);
    va_end(again);
    xsg_crash_log(b, n < 0 ? 0 : n < (int)sizeof b ? n : (int)sizeof b - 1);
    fflush(xsg_log_fp);
}

#ifdef _WIN32
/* Windows: the stub xsg.exe reserved the range; see win32/platform_win32.c. */
void xsg_w32_map_ps2_memory(void);
void xsg_map_ps2_memory(void) { xsg_w32_map_ps2_memory(); }
#else
static void *map_fixed(uint32_t addr, uint32_t size, const char *what)
{
    void *p = mmap((void *)(uintptr_t)addr, size, PROT_READ | PROT_WRITE,
                   MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0);
    if (p == MAP_FAILED || p != (void *)(uintptr_t)addr) {
        fprintf(stderr, "xsg: cannot map %s at 0x%08x (+0x%x): %s\n", what, addr,
                size, p == MAP_FAILED ? strerror(errno) : "kernel picked another address");
        exit(1);
    }
    return p;
}

void xsg_map_ps2_memory(void)
{
    /* Page 0 is normally refused (vm.mmap_min_addr, 64 KiB on most distros):
     * map RAM from the lowest address the kernel allows. */
    unsigned long min_addr = 0x10000;
    FILE *f = fopen("/proc/sys/vm/mmap_min_addr", "r");
    if (f) {
        if (fscanf(f, "%lu", &min_addr) != 1)
            min_addr = 0x10000;
        fclose(f);
    }
    min_addr = (min_addr + 0xfff) & ~0xfffUL;
    xsg_ram_low = (uint32_t)min_addr;
    /* Main RAM is a memfd so that the uncached (0x20000000) and uncached-
     * accelerated (0x30000000) views can alias it, as game data holds such
     * pointers (e.g. sef's atanTbl_0 = 0x2040FAC0). */
    int ram_fd = memfd_create("xsg-ee-ram", 0);
    if (ram_fd < 0 || ftruncate(ram_fd, PS2_RAM_SIZE) != 0) {
        fprintf(stderr, "xsg: memfd for EE RAM: %s\n", strerror(errno));
        exit(1);
    }
    for (int view = 0; view < 3; view++) {
        static const uint32_t bases[3] = {0, 0x20000000u, 0x30000000u};
        void *p = mmap((void *)(uintptr_t)(bases[view] + xsg_ram_low), PS2_RAM_SIZE - xsg_ram_low,
                       PROT_READ | PROT_WRITE, MAP_SHARED | MAP_FIXED_NOREPLACE, ram_fd, xsg_ram_low);
        if (p != (void *)(uintptr_t)(bases[view] + xsg_ram_low)) {
            if (view == 0) {
                fprintf(stderr, "xsg: cannot map EE main RAM at 0x%08x\n", xsg_ram_low);
                exit(1);
            }
            xsg_logf("[mem] RAM view at 0x%08x not mapped\n", bases[view]);
        }
    }
    map_fixed(PS2_EEHW_BASE, PS2_EEHW_SIZE, "EE hardware registers");
    map_fixed(PS2_VU_BASE, PS2_VU_SIZE, "VU0/VU1 micro and data memory");
    map_fixed(PS2_GSPRIV_BASE, PS2_GSPRIV_SIZE, "GS privileged registers");
    map_fixed(PS2_SPR_BASE, PS2_SPR_SIZE, "scratchpad");
    xsg_logf("[mem] RAM 0x%08x-0x%08x, EE HW 0x%08x, VU mem 0x%08x, GS priv 0x%08x, SPR 0x%08x\n",
             xsg_ram_low, PS2_RAM_SIZE, PS2_EEHW_BASE, PS2_VU_BASE, PS2_GSPRIV_BASE, PS2_SPR_BASE);
}

int xsg_map_at(uint32_t addr, uint32_t size)
{
    void *p = mmap((void *)(uintptr_t)addr, size, PROT_READ | PROT_WRITE,
                   MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0);
    if (p == MAP_FAILED)
        return 0;
    if (p != (void *)(uintptr_t)addr) {     /* (a kernel without MAP_FIXED_NOREPLACE took it as a hint) */
        munmap(p, size);
        return 0;
    }
    return 1;
}
#endif /* !_WIN32 */

/* Copy the original SLUS ELF's loadable segments to their PS2 addresses, so
 * that game code which reads main-image data through hard-coded PS2
 * addresses (e.g. ov01 data_unit_org_get reads 0x426F48) sees the original
 * bytes.  The host's own copy of that data is what C symbols refer to.
 * [game] elf, else <game_dir>/extracted-iso/SLUS_204.69, else the copy on the
 * disc image (so the ISO is all a player needs; xsg_disc_init runs first). */
void xsg_load_main_image(void)
{
    const char *path = xsg_cfg("game.elf");
    char buf[1024];
    if (!path) {
        const char *root = xsg_cfg("game.game_dir");
        snprintf(buf, sizeof buf, "%s/extracted-iso/SLUS_204.69", root ? root : XSG_DEFAULT_GAME_DIR);
        path = buf;
    }
    unsigned char *img = NULL;
    uint32_t len = 0;
    FILE *f = fopen(path, "rb");
    if (f) {
        fseek(f, 0, SEEK_END);
        long n = ftell(f);
        fseek(f, 0, SEEK_SET);
        if (n > 0 && (img = malloc((size_t)n)) && fread(img, 1, (size_t)n, f) == (size_t)n)
            len = (uint32_t)n;
        fclose(f);
    } else if (!xsg_cfg("game.elf") && !xsg_disc_read_file("\\SLUS_204.69;1", (void **)&img, &len)) {
        path = "disc:SLUS_204.69";
    }
    if (!len) {
        xsg_logf("[mem] %s not found (nor on the disc image): PS2 RAM image left zeroed\n", path);
        free(img);
        return;
    }
    const Elf32_Ehdr *eh = (const Elf32_Ehdr *)img;
    if (len < sizeof *eh || memcmp(eh->e_ident, ELFMAG, SELFMAG)) {
        xsg_logf("[mem] %s is not an ELF\n", path);
        free(img);
        return;
    }
    for (int i = 0; i < eh->e_phnum; i++) {
        uint32_t at = eh->e_phoff + (uint32_t)i * eh->e_phentsize;
        if (at + sizeof(Elf32_Phdr) > len)
            break;
        const Elf32_Phdr *ph = (const Elf32_Phdr *)(img + at);
        if (ph->p_type != PT_LOAD)
            continue;
        if (ph->p_vaddr < xsg_ram_low || ph->p_vaddr + ph->p_memsz > PS2_RAM_SIZE)
            continue;
        uint32_t n = ph->p_filesz;
        if (ph->p_offset > len || n > len - ph->p_offset) {
            xsg_logf("[mem] short segment %d\n", i);
            n = ph->p_offset < len ? len - ph->p_offset : 0;
        }
        memcpy((void *)(uintptr_t)ph->p_vaddr, img + ph->p_offset, n);
        xsg_logf("[mem] %s segment %d -> 0x%08x (+0x%x)\n", path, i, ph->p_vaddr, ph->p_memsz);
    }
    free(img);
}

/* Stand-in for the DMA controller: the EE register range is plain memory, so
 * a channel's CHCR.STR (bit 8) would stay set forever after the game starts a
 * transfer and polls for completion.  Every DMA "completes" immediately: a
 * host thread keeps clearing STR.  Not VIF1 (ch1) and GIF (ch2): they run on
 * the game's thread (xsg_dma_kick from xglDmaDirect*, gs_bridge.cpp). */
static void *dmac_thread(void *arg)
{
    static const uint32_t chcr[] = {0x10008000, 0x10009000, 0x1000A000, 0x1000B000, 0x1000B400,
                                    0x1000C000, 0x1000C400, 0x1000C800, 0x1000D000, 0x1000D400};
    /* every channel the game starts is served where it starts it: this is for one we do not know of */
    extern volatile unsigned xsg_held_ticks; /* pcmenu/pm_system.c */
    struct timespec ts = {0, 10000000};
    unsigned held = xsg_held_ticks;
    (void)arg;
    for (;;) {
        for (unsigned i = 0; i < sizeof chcr / sizeof chcr[0]; i++) {
            volatile uint32_t *r = (volatile uint32_t *)(uintptr_t)chcr[i];
            if (i == 1 || i == 2 || i == 3 || i == 4)   /* VIF1, GIF; fromIPU/toIPU: the IPU model (ipu.cpp) owns them */
                continue;
            if (*r & 0x100)
                __atomic_fetch_and(r, ~0x100u, __ATOMIC_SEQ_CST);
        }
        /* the game held (the system screen, the background) starts nothing: fewer wakeups meanwhile */
        ts.tv_nsec = xsg_held_ticks != held ? 100000000 : 10000000;
        held = xsg_held_ticks;
        nanosleep(&ts, NULL);
    }
    return NULL;
}

extern int xsg_game_main(int argc, int argv);
extern void xsg_kernel_dump(void);
extern void xsg_prof_init(void);
extern void xsg_prof_dump(void);

/* XSG_TIMEOUT=<s>: after that many seconds, log where the game is and exit
 * (headless runs have no other way to tell a busy-wait from progress). */
static void on_alarm(int sig)
{
    void *bt[32];
    int n = backtrace(bt, 32);
    xsg_logf("[timeout] frame %u, overlay %d; backtrace of the running EE thread:\n", xsg_frame,
             xsg_active_overlay);
    backtrace_symbols_fd(bt, n, fileno(xsg_log_fp));
    xsg_kernel_dump();
    xsg_prof_dump();
    _exit(124);
    (void)sig;
}

#ifdef _WIN32
/* Windows: the [debug] timeout runs on a watchdog thread, crashes go to a vectored
   exception handler (win32/platform_win32.c). */
void xsg_w32_install_crash_handler(void);
void xsg_w32_start_timeout(unsigned seconds, void (*fn)(void));
void xsg_w32_start_sampler(void);
void xsg_w32_pcores(void);
static void on_timeout(void) { on_alarm(0); }
#else
/* Async-signal-safe hex line: "<label>0x%08x\n" via write(2), to the log and the report. */
static void fault_hex(const int fds[2], const char *label, unsigned long v)
{
    char b[96];
    int n = 0;
    while (*label && n < 64)
        b[n++] = *label++;
    b[n++] = '0';
    b[n++] = 'x';
    for (int s = (int)sizeof(v) * 8 - 4; s >= 0; s -= 4)
        b[n++] = "0123456789abcdef"[(v >> s) & 15];
    b[n++] = '\n';
    xsg_crash_put(fds, b, n);
}

/* The report (crash.c): what the game was doing, then this machine's part, then the player's crash screen. */
static void on_fault(int sig, siginfo_t *si, void *uc)
{
    static volatile sig_atomic_t in_fault;
    int fds[2] = {fileno(xsg_log_fp), -1};
    if (in_fault)   /* in the report itself (xsg_crash_begin writes this line the first time) */
        xsg_logf("[fatal] signal %d at address %p (frame %u, overlay %d)\n", sig, si->si_addr,
                 xsg_frame, xsg_active_overlay);
    if (!in_fault) {
        /* Backtrace for the log (STAGE12_BATTLE.md): raw addresses work with
           `addr2line -f -e port/build/xsg ADDR`.  write(2) and the backtrace()
           primed in main() only; the game is dead anyway. */
        in_fault = 1;
        xsg_crash_begin(sig, (unsigned long)(uintptr_t)si->si_addr, fds);
#if defined(X32_WORLD)
        /* the 64-bit game: its ucontext is the host's, which gives the native registers and stack with their names */
        static char native[12288];
        xsg_crash_put(fds, native, x32h_crash_text(native, sizeof native));
#elif defined(__i386__)
        const ucontext_t *u = (const ucontext_t *)uc;
        unsigned long ip = u->uc_mcontext.gregs[REG_EIP], sp = u->uc_mcontext.gregs[REG_ESP];
        fault_hex(fds, "[fatal] eip ", ip);
        fault_hex(fds, "[fatal] esp ", sp);
        /* a call through a bad pointer leaves the caller's return address
           at [esp]; backtrace() cannot unwind from a garbage eip */
        if (sp)
            fault_hex(fds, "[fatal] [esp] (return address if eip is a bad call target) ",
                      *(const unsigned long *)sp);
        /* Stack scan: words on the stack that point into .text, i.e. likely
           return addresses.  Printed before backtrace(), which can itself
           fault on the game's makecontext stacks. */
        extern char __executable_start[], etext[];
        static const char sh[] = "[fatal] stack scan, .text words (addr2line -f -e <xsg> ADDR):\n";
        xsg_crash_put(fds, sh, sizeof sh - 1);
        const unsigned long *w = (const unsigned long *)sp;
        /* 2 KB: the EE thread stacks are far larger than that, so the scan
           stays inside the mapping of a faulting thread's stack */
        for (int i = 0, k = 0; sp && i < 512 && k < 40; i++) {
            unsigned long v = w[i];
            if (v >= (unsigned long)__executable_start && v < (unsigned long)etext) {
                fault_hex(fds, "  ", v);
                k++;
            }
        }
#endif
#ifndef X32_WORLD
        void *bt[48];
        int n = backtrace(bt, 48);
        static const char hdr[] = "[fatal] backtrace (addr2line -f -e <xsg> ADDR):\n";
        xsg_crash_put(fds, hdr, sizeof hdr - 1);
        for (int i = 0; i < 2; i++)
            if (fds[i] >= 0)
                backtrace_symbols_fd(bt, n, fds[i]);
#endif
        xsg_crash_end(sig, fds);
    }
    (void)uc;
    signal(sig, SIG_DFL);
    raise(sig);
}
#endif /* !_WIN32 */

#ifdef _WIN32
#define main xsg_host_main   /* called by xsg_win32_start (win32/platform_win32.c) */
#endif
int main(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    const char *lv = xsg_cfg("debug.log");
    xsg_log_fp = stderr;
    if (lv)
        xsg_log_level = atoi(lv);
    if (xsg_cfg("debug.log_file")) {
        xsg_log_fp = fopen(xsg_cfg("debug.log_file"), "w");
        if (!xsg_log_fp)
            xsg_log_fp = stderr;
    }
#ifdef _WIN32
    else {
        /* Windows: the console closes with the game, taking a crash report with it, so the
           log goes to xsg.log next to settings.ini (%APPDATA%\xsg) unless [debug] log_file
           says otherwise.  xsg-gpu writes into it too (gpu_client.cpp). */
        static char path[1024];
        snprintf(path, sizeof path, "%s", xsg_cfg_path());
        char *slash = strrchr(path, '/');
        if (!slash)
            slash = strrchr(path, '\\');
        if (slash) {
            *slash = 0;
            mkdir(path, 0755);
            strcat(path, "/xsg.log");
            FILE *f = fopen(path, "w");
            if (f) {
                fprintf(stderr, "xsg: log file %s\n", path);
                xsg_log_fp = f;
            }
        }
    }
#endif
    xsg_cfg_report();
    xsg_crash_init();
#ifdef _WIN32
    xsg_w32_install_crash_handler();
    xsg_w32_pcores();
    if (xsg_cfg("debug.timeout"))
        xsg_w32_start_timeout((unsigned)atoi(xsg_cfg("debug.timeout")), on_timeout);
    if (xsg_cfg("debug.sample") && atoi(xsg_cfg("debug.sample")))
        xsg_w32_start_sampler();
#else
    struct sigaction sa;
    memset(&sa, 0, sizeof sa);
    sa.sa_sigaction = on_fault;
    sa.sa_flags = SA_SIGINFO | SA_ONSTACK;
    static char altstack[65536];
    stack_t ss = {.ss_sp = altstack, .ss_size = sizeof altstack};
    sigaltstack(&ss, NULL);
    {
        void *prime[2]; /* load libgcc's unwinder now, not inside the handler */
        backtrace(prime, 2);
    }
    sigaction(SIGSEGV, &sa, NULL);
    sigaction(SIGBUS, &sa, NULL);
    sigaction(SIGILL, &sa, NULL);
    sigaction(SIGFPE, &sa, NULL);
    sigaction(SIGTRAP, &sa, NULL);

    if (xsg_cfg("debug.timeout")) {
        signal(SIGALRM, on_alarm);
        alarm(atoi(xsg_cfg("debug.timeout")));
    }
#endif
    xsg_map_ps2_memory();
    /* The disc image first: the setup screen when there is none (it waits for the user),
       then the main image, which may come from the disc. */
    xsg_disc_setup();
#ifdef _WIN32
    {
        void xsg_w32_start_hang_watchdog(void);
        xsg_w32_start_hang_watchdog();   /* after the setup screen, which waits for the user */
    }
#endif
    xsg_disc_init();
    xsg_load_main_image();
    if (xsg_data_fill()) {
        xsg_logf("[boot] the game's data could not be read from the disc image; "
                 "this build needs Xenosaga Episode I (USA, SLUS-20469)\n");
        return 1;
    }
    xsg_ps2addr_fix();
    pthread_t dmac;
    pthread_create(&dmac, NULL, dmac_thread, NULL);
    xsg_overlay_init();
    xsg_kernel_init();
    xsg_prof_init();
    xsg_ps2_guard_init();
    xsg_logf("[boot] entering game main()\n");
    int r = xsg_game_main(0, 0);
    xsg_logf("[boot] game main() returned %d\n", r);
    return r;
}
