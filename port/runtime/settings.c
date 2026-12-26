/*
 * settings.ini reader for the game process (xsg_settings.h,
 * port/docs/MENU.md).  A small ini parser over the shared schema
 * (xsg_settings_table.h); xsg-gpu writes the same file from its menu.
 */
#include "xsg_settings.h"
#include "xsg_settings_check.h"
#include "xsg_rt.h"

#include <ctype.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <strings.h>
#ifdef _WIN32
#include <windows.h>
#endif

extern char **environ;

typedef struct {
    const char *key, *env, *def, *values;
} Entry;

static const Entry kTable[] = {
#define XSG_SETTING(key, env, def, values, live, desc) {key, env, def, values},
#include "xsg_settings_table.h"
#undef XSG_SETTING
};
#define N_ENTRIES ((int)(sizeof kTable / sizeof kTable[0]))

static char *g_val[N_ENTRIES];   /* from the file, NULL: not in it */
static const char *g_hold[N_ENTRIES];   /* xsg_cfg_hold: over the file for this run, never written to it */
static char g_path[1024];
static int g_read = -1;          /* entries read, -1: no file */
static pthread_once_t g_once = PTHREAD_ONCE_INIT;
static char g_odd[2048];         /* the values read_file did not take as they are, for the log */

static void say_odd(void)
{
    if (g_odd[0])
        xsg_logf("%s", g_odd);
    g_odd[0] = 0;
}

static char *trim(char *s)
{
    while (*s && isspace((unsigned char)*s))
        s++;
    char *e = s + strlen(s);
    while (e > s && isspace((unsigned char)e[-1]))
        *--e = 0;
    return s;
}

static int find(const char *key)
{
    for (int i = 0; i < N_ENTRIES; i++)
        if (!strcasecmp(kTable[i].key, key))
            return i;
    return -1;
}

static void read_file(void);
static void load(void)
{
    const char *p = getenv("XSG_CONFIG");
    const char *x = getenv("XDG_CONFIG_HOME"), *h = getenv("HOME");
    if (p && *p)
        snprintf(g_path, sizeof g_path, "%s", p);
#ifdef _WIN32
    else {   /* %APPDATA%\xsg\settings.ini, as xsg-gpu's menu/cfg.cpp */
        char d[1024];
        (void)x, (void)h;
        snprintf(g_path, sizeof g_path, "%s/xsg/settings.ini", *xsg_w32_dir("APPDATA", d, sizeof d) ? d : ".");
    }
#else
    else if (x && *x)
        snprintf(g_path, sizeof g_path, "%s/xsg/settings.ini", x);
    else
        snprintf(g_path, sizeof g_path, "%s/.config/xsg/settings.ini", h && *h ? h : ".");
#endif
    read_file();
}

/* Change counter for live settings: bumped by every reload. */
volatile unsigned xsg_cfg_gen;
static struct timespec g_mtime;
static int file_time(struct timespec *t)
{
#ifdef _WIN32
    /* MinGW's struct stat has whole seconds only: a switch put back within the second (as many bytes) was missed. */
    WIN32_FILE_ATTRIBUTE_DATA a;
    if (!GetFileAttributesExA(g_path, GetFileExInfoStandard, &a))
        return 0;
    t->tv_sec = a.ftLastWriteTime.dwHighDateTime;
    t->tv_nsec = (long)a.ftLastWriteTime.dwLowDateTime;
#else
    struct stat st;
    if (stat(g_path, &st) != 0)
        return 0;
    *t = st.st_mtim;
#endif
    return 1;
}

static void read_file(void)
{
    file_time(&g_mtime);
    FILE *f = fopen(g_path, "r");
    if (!f)
        return;
    g_read = 0;
    /* A reload: entries no longer in the file go back to their defaults.  Read into `val` and then copied over, so other threads
       never see a key at its default while the file is parsed.  The old strings are not freed (another thread may still hold one);
       a few bytes per save. */
    char *val[N_ENTRIES] = {0};
    g_odd[0] = 0;
    char line[2048], sec[64] = "";
    int native = 1;   /* [renderer] native of older files */
    while (fgets(line, sizeof line, f)) {
        if (!strchr(line, '\n') && !feof(f)) {   /* longer than any setting: skipped whole, its tail is no line of its own */
            int c;
            while ((c = fgetc(f)) != EOF && c != '\n')
                ;
            continue;
        }
        char *l = trim(line);
        if (!*l || *l == '#' || *l == ';')
            continue;
        if (*l == '[') {
            char *e = strchr(l, ']');
            if (e)
                *e = 0;
            snprintf(sec, sizeof sec, "%s", trim(l + 1));
            continue;
        }
        char *eq = strchr(l, '=');
        if (!eq)
            continue;
        *eq = 0;
        char *k = trim(l), *v = trim(eq + 1);
        char full[192];
        snprintf(full, sizeof full, "%s.%s", sec, k);
        int i = find(full);
        char *c = i >= 0 && !kTable[i].values ? 0 : strstr(v, " #");   /* trailing comment; free text (a path) may hold " #" */
        if (c) {
            *c = 0;
            v = trim(v);
        }
        if (!strcmp(full, "renderer.native"))
            native = strcmp(v, "0") != 0;
        if (i < 0)
            continue;   /* bindings ([keyboard], [gamepad]) and unknown keys: xsg-gpu's */
        char fixed[32];
        int odd = 0;   /* (the engine of older files is read below) */
        const char *use = !strcmp(full, "renderer.engine") ? v : xsg_cfg_check(kTable[i].key, kTable[i].values, kTable[i].def, v, fixed, sizeof fixed, &odd);
        if (odd) {   /* said by xsg_cfg_report or _poll: the log itself is set up from these settings */
            const size_t n = strlen(g_odd);
            snprintf(g_odd + n, sizeof g_odd - n, "[settings] [%s] %s = %s is not one of %s: using %s\n", sec, k, v,
                     kTable[i].values, use);
        }
        free(val[i]);   /* a key written twice: the last one counts */
        val[i] = strdup(use);
        g_read++;
    }
    fclose(f);
    /* Older files chose with engine = classic and native = 0|1, and the classic renderer is gone: any engine but new and ps2 is
       new, the GS alone (native = 0) ps2 (as menu/cfg.cpp writes them back). */
    const int e = find("renderer.engine");
    if (!val[e] || (strcmp(val[e], "new") && strcmp(val[e], "ps2"))) {
        char *was = val[e];   /* (this read's own: no other thread has it yet) */
        val[e] = !native ? strdup("ps2") : was ? strdup("new") : NULL;
        free(was);
    }
    for (int i = 0; i < N_ENTRIES; i++)
        g_val[i] = val[i];
}

/* The menu (xsg-gpu) saved settings.ini: read it again.  Called once per vblank. */
int xsg_cfg_poll(void)
{
    pthread_once(&g_once, load);
    struct timespec now;
    if (!file_time(&now) || (now.tv_sec == g_mtime.tv_sec && now.tv_nsec == g_mtime.tv_nsec))
        return 0;
    read_file();
    __atomic_add_fetch(&xsg_cfg_gen, 1, __ATOMIC_RELEASE);
    xsg_logf("[settings] %s changed: reloaded (%d settings)\n", g_path, g_read);
    say_odd();
    return 1;
}

const char *xsg_cfg(const char *key)
{
    pthread_once(&g_once, load);
    int i = find(key);
    if (i < 0) {
        xsg_logf("[settings] unknown key %s (not in xsg_settings_table.h)\n", key);
        return NULL;
    }
    const char *v = g_hold[i] ? g_hold[i] : g_val[i] ? g_val[i] : kTable[i].def;
    return v && *v ? v : NULL;
}

void xsg_cfg_hold(const char *key, const char *value)
{
    pthread_once(&g_once, load);
    const int i = find(key);
    if (i < 0)
        return;
    g_hold[i] = value;
    __atomic_add_fetch(&xsg_cfg_gen, 1, __ATOMIC_RELEASE);
}

long xsg_cfg_int(const char *key, long def)
{
    const char *v = xsg_cfg(key);
    if (!v)
        return def;
    char *e;
    long r = strtol(v, &e, 0);
    return e == v ? def : r;
}

int xsg_cfg_on(const char *key)
{
    const char *v = xsg_cfg(key);
    return v && strcmp(v, "0") && strcasecmp(v, "off") && strcasecmp(v, "false") && strcasecmp(v, "no");
}

/* The factor xglCameraViewTravel widens the screen-edge culling planes by: how much wider than the
   PS2's 512 pixels the picture is.  xsg-gpu says so (it follows the window's shape); 1 without it. */
float xsg_widescreen_cull(void)
{
    extern unsigned xsg_gpu_wide_w(void); /* gpu_client.cpp */
    extern unsigned xsg_scene_shape(void); /* scene_shape.c: a cutscene drawn narrower */
    const unsigned w = xsg_scene_shape() ? xsg_scene_shape() : xsg_gpu_wide_w();
    return w > 512 ? (float)w / 512.0f : 1.0f;
}

const char *xsg_cfg_path(void)
{
    pthread_once(&g_once, load);
    return g_path;
}

void xsg_cfg_report(void)
{
    pthread_once(&g_once, load);
    if (g_read < 0)
        xsg_logf("[settings] %s: not found, using defaults\n", g_path);
    else
        xsg_logf("[settings] %s: %d settings\n", g_path, g_read);
    say_odd();
    /* The environment no longer sets anything (except XSG_CONFIG). */
    for (char **e = environ; *e; e++) {
        if (strncmp(*e, "XSG_", 4) || !strncmp(*e, "XSG_CONFIG=", 11))
            continue;
        const char *eq = strchr(*e, '=');
        size_t n = eq ? (size_t)(eq - *e) : strlen(*e);
        int hit = -1;
        for (int i = 0; i < N_ENTRIES && hit < 0; i++)
            if (kTable[i].env && strlen(kTable[i].env) == n && !strncmp(kTable[i].env, *e, n))
                hit = i;
        if (hit >= 0) {
            const char *dot = strchr(kTable[hit].key, '.');
            const char *val = eq ? eq + 1 : "";
            if (!strcmp(kTable[hit].env, "XSG_FAST"))
                val = strcmp(val, "0") ? "uncapped" : "60";
            xsg_logf("[settings] DEPRECATED: %.*s is ignored; set [%.*s] %s = %s in %s\n", (int)n, *e,
                     (int)(dot - kTable[hit].key), kTable[hit].key, dot + 1, val, g_path);
        } else {
            xsg_logf("[settings] %.*s is ignored (settings come from %s only)\n", (int)n, *e, g_path);
        }
    }
}
