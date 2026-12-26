/* The crash report and the player's crash screen, game side.  See crash.h; port/docs/X32.md, Crash reports. */
#ifndef _WIN32
#define _GNU_SOURCE
#endif
#include "crash.h"

#include <fcntl.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#if defined(_WIN32)
#include <direct.h>
#include <io.h>
#elif !defined(X32_WORLD)
#include <link.h>
#endif

#include "crash_shared.h"
#include "map_shared.h"
#include "pcmenu/pm_log.h"
#include "pcmenu/pm_save.h"
#include "xsg_rt.h"
#include "xsg_settings.h"
#ifdef X32_WORLD
#include "../x32/host/x32abi.h"
#endif
#ifndef O_BINARY
#define O_BINARY 0
#endif

_Static_assert(XSG_GPU_MAP_OFF + sizeof(MapShared) <= XSG_GPU_CRASH_OFF, "the crash block comes after the map's");

void *xsg_gpu_shm_base(void);
void xsg_gpu_crash_wait(void);   /* gpu_client.cpp */

#define ROOMS 8
#define LOG_KEEP (16 << 10)

static char g_dir[1024], g_parent[1024], g_build[64], g_path[1100];
static char g_sep = '/';       /* '\\' when the parent is a Windows path: the player reads the path as Windows writes it */
static struct {
    unsigned vblank;
    char scene[16], map[16];
    int point;
    char goal[64];
} g_rooms[ROOMS];
static unsigned g_nrooms;
static struct {
    int kind;
    long long when;
    char name[64], place[64];
} g_save;
static char g_log[LOG_KEEP], g_flat[LOG_KEEP];
static unsigned g_log_pos;     /* bytes ever kept; the ring holds the last LOG_KEEP */
static char g_home[512];       /* written as "~": a report is posted in public, the folder names the player's account */
static int g_home_n;
static char g_account[2][64];   /* the RetroAchievements account and the name it shows (xsg_crash_account), written as "(account)" */
static int g_account_n[2];
static time_t g_started;

static void cut(char *out, size_t size, const char *s) { snprintf(out, size, "%s", s ? s : ""); }

#if !defined(X32_WORLD) && !defined(_WIN32)
struct find { char *out; size_t size; };

/* the program's own NT_GNU_BUILD_ID note: the first object dl_iterate_phdr gives */
static int note_of(struct dl_phdr_info *i, size_t n, void *arg)
{
    struct find *f = arg;
    (void)n;
    for (int k = 0; k < i->dlpi_phnum; ++k) {
        if (i->dlpi_phdr[k].p_type != PT_NOTE)
            continue;
        const unsigned char *p = (const unsigned char *)(i->dlpi_addr + i->dlpi_phdr[k].p_vaddr),
                            *end = p + i->dlpi_phdr[k].p_memsz;
        while (p + 12 <= end) {
            const ElfW(Nhdr) *h = (const ElfW(Nhdr) *)p;
            const unsigned char *desc = p + 12 + ((h->n_namesz + 3) & ~3u);
            if (h->n_type == NT_GNU_BUILD_ID && h->n_namesz == 4 && !memcmp(p + 12, "GNU", 4)) {
                size_t o = 0;
                for (unsigned b = 0; b < h->n_descsz && o + 3 <= f->size; ++b)
                    o += (size_t)snprintf(f->out + o, f->size - o, "%02x", desc[b]);
                return 1;
            }
            p = desc + ((h->n_descsz + 3) & ~3u);
        }
    }
    return 1;
}
#endif

/* The build id the report and the screen give: the one the symbols of that build answer to */
static void build_id(void)
{
#if defined(X32_WORLD)
    x32h_build_id(g_build, sizeof g_build);
#elif !defined(_WIN32)   /* (the 32-bit Windows build's xsg.dll has none) */
    struct find f = {g_build, sizeof g_build};
    dl_iterate_phdr(note_of, &f);
#endif
}

void xsg_crash_init(void)
{
    /* Beside the settings on Windows, as xsg.log and the mods; under the data folder elsewhere, as the saves were */
#if defined(_WIN32)
    cut(g_parent, sizeof g_parent, xsg_cfg_path());
    char *s = strrchr(g_parent, '/'), *b = strrchr(g_parent, '\\');
    if (b > s)
        s = b;
    if (s)
        *s = 0;
    else
        cut(g_parent, sizeof g_parent, ".");
#else
    /* XSG_WIN_DATA: the 64-bit game on Windows (%APPDATA%\xsg, from its host) */
    const char *w = getenv("XSG_WIN_DATA"), *x = getenv("XDG_DATA_HOME"), *h = getenv("HOME");
    if (w && *w)
        cut(g_parent, sizeof g_parent, w);
    else if (x && *x)
        snprintf(g_parent, sizeof g_parent, "%.1000s/xsg", x);
    else
        snprintf(g_parent, sizeof g_parent, "%.990s/.local/share/xsg", h && *h ? h : ".");
#endif
    if (strchr(g_parent, '\\'))
        g_sep = '\\';
    snprintf(g_dir, sizeof g_dir, "%.1000s%ccrashes", g_parent, g_sep);
    const char *home = getenv("USERPROFILE");   /* Windows, also for the 64-bit game through its host */
    if (!home || !*home)
        home = getenv("HOME");
    cut(g_home, sizeof g_home, home);
    g_home_n = (int)strlen(g_home);
    while (g_home_n > 0 && (g_home[g_home_n - 1] == '/' || g_home[g_home_n - 1] == '\\'))
        g_home[--g_home_n] = 0;
    if (g_home_n < 3)   /* "/" or none: nothing to hide */
        g_home_n = 0;
    build_id();
    g_started = time(NULL);
}

void xsg_crash_room(unsigned vblank, const char *scene, const char *map)
{
    __typeof__(&g_rooms[0]) r = &g_rooms[g_nrooms % ROOMS];
    r->vblank = vblank;
    cut(r->scene, sizeof r->scene, scene);
    cut(r->map, sizeof r->map, map ? map : "-");
    cut(r->goal, sizeof r->goal, pmLogGoalTitle(&r->point));
    __atomic_store_n(&g_nrooms, g_nrooms + 1, __ATOMIC_RELEASE);
}

void xsg_crash_save(int kind, long long when, const char *name, const char *place)
{
    g_save.kind = kind;
    g_save.when = when;
    cut(g_save.name, sizeof g_save.name, name);
    cut(g_save.place, sizeof g_save.place, place);
}

void xsg_crash_log(const char *s, int n)
{
    if (n <= 0)
        return;
    if (n > LOG_KEEP)
        s += n - LOG_KEEP, n = LOG_KEEP;
    /* threads log at once: each takes its place first */
    const unsigned at = __atomic_fetch_add(&g_log_pos, (unsigned)n, __ATOMIC_RELAXED) % LOG_KEEP;
    const int first = n < LOG_KEEP - (int)at ? n : LOG_KEEP - (int)at;
    memcpy(g_log + at, s, (size_t)first);
    memcpy(g_log, s + first, (size_t)(n - first));
}

void xsg_crash_planted(void)
{
    static unsigned gen = ~0u;
    static long at, hang;
    if (gen != xsg_cfg_gen)
        gen = xsg_cfg_gen, at = xsg_cfg_int("debug.game_crash", 0), hang = xsg_cfg_int("debug.game_hang", 0);
    if (at > 0 && xsg_frame >= (unsigned long)at) {
        xsg_logf("[fatal] debug.game_crash: a fault in the game's loop at vblank %u\n", xsg_frame);
        *(volatile int *)(uintptr_t)8 = 1;
    }
    if (hang > 0 && xsg_frame >= (unsigned long)hang) {
        xsg_logf("[fatal] debug.game_hang: the game's loop goes round for good at vblank %u\n", xsg_frame);
        while (xsg_frame >= (unsigned long)hang) {   /* (a volatile read: the loop stays) */
        }
    }
}

static void put_raw(const int fds[2], const char *s, int n)
{
    for (int i = 0; i < 2; ++i)
        if (fds[i] >= 0 && n > 0 && write(fds[i], s, (size_t)n) < 0)
            (void)0;
}

/* the home folder at s, either slash and (Windows) either case */
static int home_at(const char *s, int n)
{
    if (n < g_home_n)
        return 0;
    for (int i = 0; i < g_home_n; ++i) {
        const int a = (unsigned char)s[i], b = (unsigned char)g_home[i];
        const int sa = a == '/' || a == '\\', sb = b == '/' || b == '\\';
        if (sa != sb || (!sa && a != b && !(g_sep == '\\' && a < 128 && b < 128 && (a | 32) == (b | 32) && (a | 32) >= 'a' && (a | 32) <= 'z')))
            return 0;
    }
    const int next = n > g_home_n ? (unsigned char)s[g_home_n] : 0;   /* /home/bob, not /home/bobby */
    return !(next >= 128 || next == '.' || next == '-' || next == '_' || (next >= '0' && next <= '9') || ((next | 32) >= 'a' && (next | 32) <= 'z'));
}

static void account_set(int which, const char *name)
{
    const int n = name ? (int)strlen(name) : 0;
    __atomic_store_n(&g_account_n[which], 0, __ATOMIC_RELEASE);
    if (n < 2 || n >= (int)sizeof g_account[which])
        return;
    memcpy(g_account[which], name, (size_t)n + 1);
    __atomic_store_n(&g_account_n[which], n, __ATOMIC_RELEASE);
}

void xsg_crash_account(const char *name)
{
    account_set(1, NULL);
    account_set(0, name);
}

void xsg_crash_account_shown(const char *name)
{
    account_set(1, name);
}

static int word_char(int c)
{
    return c >= 128 || c == '_' || (c >= '0' && c <= '9') || ((c | 32) >= 'a' && (c | 32) <= 'z');
}

/* the account's name at s[i], as a whole word and in any case (the site keeps one name in one case) */
static int account_at(const char *s, int i, int n, int which, int len)
{
    if (!len || i + len > n || (i > 0 && word_char((unsigned char)s[i - 1])) || (i + len < n && word_char((unsigned char)s[i + len])))
        return 0;
    for (int k = 0; k < len; ++k) {
        const int a = (unsigned char)s[i + k], b = (unsigned char)g_account[which][k];
        if (a != b && !(a < 128 && b < 128 && (a | 32) == (b | 32) && (a | 32) >= 'a' && (a | 32) <= 'z'))
            return 0;
    }
    return 1;
}

/* What a player may post in public: the home folder as "~" and the account's name as "(account)", so that neither
   names who they are. */
void xsg_crash_put(const int fds[2], const char *s, int n)
{
    const int account[2] = {__atomic_load_n(&g_account_n[0], __ATOMIC_ACQUIRE), __atomic_load_n(&g_account_n[1], __ATOMIC_ACQUIRE)};
    int from = 0;
    for (int i = 0; i < n; ++i) {
        const char *as = NULL;
        int len = 0;
        if (g_home_n && home_at(s + i, n - i))
            as = "~", len = g_home_n;
        else if (account_at(s, i, n, 0, account[0]))
            as = "(account)", len = account[0];
        else if (account_at(s, i, n, 1, account[1]))
            as = "(account)", len = account[1];
        if (as) {
            put_raw(fds, s + from, i - from);
            put_raw(fds, as, (int)strlen(as));
            i += len - 1;
            from = i + 1;
        }
    }
    put_raw(fds, s + from, n - from);
}

static void putf(const int fds[2], const char *fmt, ...) __attribute__((format(printf, 2, 3)));
static void putf(const int fds[2], const char *fmt, ...)
{
    char b[512];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(b, sizeof b, fmt, ap);
    va_end(ap);
    xsg_crash_put(fds, b, n < (int)sizeof b ? n : (int)sizeof b - 1);
}

static const char *what(int sig)
{
    switch (sig) {
    case 11: return "a memory fault";
    case 7: return "a bus error";
    case 4: return "an illegal instruction";
    case 8: return "an arithmetic fault";
    case 5: return "a trap";
    case 6: return "an abort";
    default: return "a fatal signal";
    }
}

/* the calendar from a time_t, by hand: localtime and gmtime may hold a lock the faulting thread had */
static void utc(time_t t, int v[6])
{
    long long s = (long long)t, d = s / 86400, z = d + 719468, era = (z >= 0 ? z : z - 146096) / 146097;
    unsigned doe = (unsigned)(z - era * 146097), yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100), mp = (5 * doy + 2) / 153;
    v[2] = (int)(doy - (153 * mp + 2) / 5 + 1);
    v[1] = (int)(mp < 10 ? mp + 3 : mp - 9);
    v[0] = (int)(yoe + era * 400 + (v[1] <= 2));
    v[3] = (int)(s % 86400 / 3600), v[4] = (int)(s % 3600 / 60), v[5] = (int)(s % 60);
}

static const char *kind_name(int kind)
{
    return kind == PM_SAVE_QUICKSAVE ? "the quicksave" : kind == PM_SAVE_AUTO ? "an autosave" : kind ? "a save" : "none";
}

/* The report's head, to the log and the report file: a fault (sig) or a stop the game chose (why) */
static int report_head(int sig, unsigned long addr, const char *why, int fds[2])
{
    static volatile int once;
    const time_t now = time(NULL);
    int t[6];
    utc(now, t);
    fflush(NULL);
    fds[0] = xsg_log_fp ? fileno(xsg_log_fp) : 2;
    fds[1] = -1;
    if (__atomic_exchange_n(&once, 1, __ATOMIC_ACQ_REL))
        return 1;   /* a second fault, in another thread or in this report: the log only */
    g_path[0] = 0;
    if (g_dir[0]) {
#ifdef _WIN32
        _mkdir(g_parent), _mkdir(g_dir);
#else
        /* each folder on the way: a data folder that was never made (saves kept elsewhere) has no parent either */
        char d[sizeof g_dir];
        cut(d, sizeof d, g_dir);
        for (char *c = d + 1; *c; ++c)
            if (*c == '/' || *c == g_sep) {
                const char sep = *c;
                *c = 0, mkdir(d, 0755), *c = sep;
            }
        mkdir(d, 0755);
#endif
        snprintf(g_path, sizeof g_path, "%s%ccrash-%04d%02d%02d-%02d%02d%02d.txt", g_dir, g_sep, t[0], t[1], t[2], t[3], t[4], t[5]);
        fds[1] = open(g_path, O_WRONLY | O_CREAT | O_TRUNC | O_BINARY, 0644);
        if (fds[1] < 0)
            g_path[0] = 0;
    }
    const int rep[2] = {fds[1], -1}, both[2] = {fds[0], fds[1]};
    putf(rep, "Xenosaga Episode I, PC port: crash report\n\n");
    /* the first line as it always was (tools look for it), then in words */
    if (why)
        putf(both, "[fatal] the game stopped (frame %u, overlay %d): %s\n", xsg_frame, xsg_active_overlay, why);
    else
        putf(both, "[fatal] signal %d at address 0x%08lx (frame %u, overlay %d): %s\n", sig, addr, xsg_frame,
             xsg_active_overlay, what(sig));
    putf(both, "[fatal] at %04d-%02d-%02d %02d:%02d:%02d UTC, %lld s after the start\n", t[0], t[1], t[2], t[3], t[4], t[5],
         (long long)(now - g_started));
#if defined(X32_WORLD)
    char sys[24] = "64-bit, ";   /* one game for three systems: the host says which */
    x32h_system_name(sys + 8, sizeof sys - 8);
#endif
    putf(both, "[fatal] build %s, %s\n", g_build[0] ? g_build : "(no id)",
#if defined(X32_WORLD)
         sys
#elif defined(_WIN32)
         "32-bit, Windows"
#else
         "32-bit, Linux"
#endif
    );
    const unsigned n = __atomic_load_n(&g_nrooms, __ATOMIC_ACQUIRE);
    if (n) {
        const __typeof__(&g_rooms[0]) r = &g_rooms[(n - 1) % ROOMS];
        putf(both, "[fatal] in scene %s, map %s; the story's point %d%s%s%s\n", r->scene, r->map, r->point,
             r->goal[0] ? " (goal \"" : "", r->goal, r->goal[0] ? "\")" : "");
        putf(both, "[fatal] scenes and maps of late, the last one the newest:\n");
        for (unsigned i = n > ROOMS ? n - ROOMS : 0; i < n; ++i) {
            const __typeof__(&g_rooms[0]) q = &g_rooms[i % ROOMS];
            putf(both, "  vblank %-7u scene %-10s map %-8s point %d\n", q->vblank, q->scene, q->map, q->point);
        }
    } else {
        putf(both, "[fatal] before the first scene\n");
    }
    if (g_save.kind)
        putf(both, "[fatal] the newest save: %s%s%s%s, %lld s before, %s\n", kind_name(g_save.kind), g_save.name[0] ? " \"" : "",
             g_save.name, g_save.name[0] ? "\"" : "", (long long)(now - g_save.when), g_save.place[0] ? g_save.place : "-");
    else
        putf(both, "[fatal] no save yet\n");
    if (g_path[0])
        putf(both, "[fatal] report: %s\n", g_path);
    else
        putf(both, "[fatal] no report file (%s could not be written)\n", g_dir[0] ? g_dir : "no folder");
    return fds[1] >= 0 ? 2 : 1;
}

int xsg_crash_begin(int sig, unsigned long addr, int fds[2]) { return report_head(sig, addr, NULL, fds); }

/* The report's end: the log's last lines, and the file closed */
static void report_tail(int fds[2])
{
    if (fds[1] >= 0) {
        const int rep[2] = {fds[1], -1};
        const unsigned pos = __atomic_load_n(&g_log_pos, __ATOMIC_ACQUIRE);
        putf(rep, "\nThe log's last lines:\n");
        if (pos <= LOG_KEEP) {
            xsg_crash_put(rep, g_log, (int)pos);
        } else {   /* from the first whole line, in one piece so that no folder's name is cut in two */
            const unsigned at = pos % LOG_KEEP;
            const char *nl = memchr(g_log + at, '\n', LOG_KEEP - at);
            int n = 0;
            if (nl) {
                n = (int)(g_log + LOG_KEEP - nl - 1);
                memcpy(g_flat, nl + 1, (size_t)n);
            }
            memcpy(g_flat + n, g_log, at);
            xsg_crash_put(rep, g_flat, n + (int)at);
        }
        close(fds[1]);
        fds[1] = -1;
    }
}

const char *xsg_crash_stop(const char *why)
{
    int fds[2];
    if (report_head(0, 0, why, fds) < 2)
        return NULL;
    report_tail(fds);
    return g_path;
}

void xsg_crash_hang(const char *why)
{
    int fds[2];
    report_head(0, 0, why, fds);
    xsg_crash_end(0, fds);
}

void xsg_crash_end(int sig, int fds[2])
{
    report_tail(fds);
    char *base = xsg_gpu_shm_base();
    if (!base)
        return;
    GpuCrash *c = (GpuCrash *)(base + XSG_GPU_CRASH_OFF);
    if (c->state != GPU_CRASH_NONE)
        return;
    c->sig = sig;
    c->vblank = xsg_frame;
    c->save_kind = g_save.kind;
    c->save_age = g_save.kind ? (uint32_t)(time(NULL) - g_save.when) : 0;
    cut(c->save_name, sizeof c->save_name, g_save.name);
    cut(c->save_place, sizeof c->save_place, g_save.place);
    const unsigned n = __atomic_load_n(&g_nrooms, __ATOMIC_ACQUIRE);
    if (n) {
        const __typeof__(&g_rooms[0]) r = &g_rooms[(n - 1) % ROOMS];
        snprintf(c->where, sizeof c->where, "%s, scene %s", r->map, r->scene);
    }
    cut(c->build, sizeof c->build, g_build);
    cut(c->report, sizeof c->report, g_path);
    xsg_gpu_crash_wait();
}
