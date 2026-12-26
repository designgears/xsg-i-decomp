/*
 * Mods: the folders, their mod.ini, the order and the switches, and which mod has which file.  See xsg_mods.h
 * and port/docs/MODS.md.  Compiled into both processes; it reads the settings through xsg_mods_cfg and logs
 * nothing (the callers say what they use).
 */
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

#include "xsg_mods.h"

#include <ctype.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

static const char *const kKind[XSG_MOD_KINDS] = {"files", "text", "tables", "textures", "fonts", "ui", "models"};

typedef struct {
    char *key;      /* "textures/ab12.png": lower case, '/' */
    char *rel;      /* as on disk */
} Entry;

typedef struct {
    XsgMod m;
    Entry *e;
    int n, cap;
} Mod;

static pthread_mutex_t g_lock;
static pthread_once_t g_once = PTHREAD_ONCE_INIT;
static Mod *g_mod;              /* in the order of the settings */
static int g_n;
static int g_use[XSG_MODS_MAX], g_nuse;
static unsigned g_gen, g_sig;
static int g_scanned;
static char g_scan[64];

static void init_lock(void)
{
    pthread_mutexattr_t a;
    pthread_mutexattr_init(&a);
    pthread_mutexattr_settype(&a, PTHREAD_MUTEX_RECURSIVE);   /* xsg_mods_each's fn may look up files */
    pthread_mutex_init(&g_lock, &a);
    pthread_mutexattr_destroy(&a);
}
static void lock(void) { pthread_once(&g_once, init_lock); pthread_mutex_lock(&g_lock); }
static void unlock(void) { pthread_mutex_unlock(&g_lock); }

/* ---- the file system, UTF-8 on both systems ---- */

typedef void (*ListFn)(void *ctx, const char *name, int dir);

#ifdef _WIN32
static int widen(wchar_t *w, int n, const char *s) { return MultiByteToWideChar(CP_UTF8, 0, s, -1, w, n) > 0; }

static void list_dir(const char *dir, ListFn fn, void *ctx)
{
    wchar_t w[1100];
    char pat[1100], name[600];
    snprintf(pat, sizeof pat, "%s/*", dir);
    if (!widen(w, 1100, pat))
        return;
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW(w, &fd);
    if (h == INVALID_HANDLE_VALUE)
        return;
    do {
        if (!WideCharToMultiByte(CP_UTF8, 0, fd.cFileName, -1, name, sizeof name, NULL, NULL) || name[0] == '.')
            continue;
        fn(ctx, name, (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0);
    } while (FindNextFileW(h, &fd));
    FindClose(h);
}

FILE *xsg_mods_fopen(const char *path, const char *mode)
{
    wchar_t w[1100], m[8];
    return widen(w, 1100, path) && widen(m, 8, mode) ? _wfopen(w, m) : NULL;
}

static int is_dir(const char *path)
{
    wchar_t w[1100];
    DWORD a = widen(w, 1100, path) ? GetFileAttributesW(w) : INVALID_FILE_ATTRIBUTES;
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
}

void xsg_mods_mkdir(const char *path)
{
    wchar_t w[1100];
    if (widen(w, 1100, path))
        CreateDirectoryW(w, NULL);
}

int xsg_mods_rename(const char *from, const char *to)
{
    wchar_t a[1100], b[1100];
    return widen(a, 1100, from) && widen(b, 1100, to) && MoveFileExW(a, b, MOVEFILE_REPLACE_EXISTING) ? 0 : -1;
}

int xsg_mods_remove(const char *path)
{
    wchar_t w[1100];
    return widen(w, 1100, path) && DeleteFileW(w) ? 0 : -1;
}

static unsigned long long stamp_of(const char *path)
{
    wchar_t w[1100];
    WIN32_FILE_ATTRIBUTE_DATA a;
    if (!widen(w, 1100, path) || !GetFileAttributesExW(w, GetFileExInfoStandard, &a))
        return 0;
    return ((unsigned long long)a.ftLastWriteTime.dwHighDateTime << 32 | a.ftLastWriteTime.dwLowDateTime) * 1000003u ^
           ((unsigned long long)a.nFileSizeHigh << 32 | a.nFileSizeLow) << 1 | 1;
}

static void exe_dir(char *out, size_t size)
{
    wchar_t w[1024];
    DWORD n = GetModuleFileNameW(NULL, w, 1024);
    out[0] = 0;
    if (n == 0 || n >= 1024 || !WideCharToMultiByte(CP_UTF8, 0, w, -1, out, (int)size, NULL, NULL))
        out[0] = 0;
}
#else
static void list_dir(const char *dir, ListFn fn, void *ctx)
{
    DIR *d = opendir(dir);
    struct dirent *e;
    char path[1400];
    while (d && (e = readdir(d))) {
        if (e->d_name[0] == '.')
            continue;
        int dir_ = e->d_type == DT_DIR;
        if (e->d_type == DT_UNKNOWN || e->d_type == DT_LNK) {
            struct stat st;
            snprintf(path, sizeof path, "%s/%s", dir, e->d_name);
            dir_ = stat(path, &st) == 0 && S_ISDIR(st.st_mode);
        }
        fn(ctx, e->d_name, dir_);
    }
    if (d)
        closedir(d);
}

FILE *xsg_mods_fopen(const char *path, const char *mode) { return fopen(path, mode); }

static int is_dir(const char *path)
{
    struct stat st;
    return stat(path, &st) == 0 && S_ISDIR(st.st_mode);
}

void xsg_mods_mkdir(const char *path) { mkdir(path, 0755); }
int xsg_mods_rename(const char *from, const char *to) { return rename(from, to); }
int xsg_mods_remove(const char *path) { return remove(path); }

static unsigned long long stamp_of(const char *path)
{
    struct stat st;
    if (stat(path, &st))
        return 0;
    return ((unsigned long long)st.st_mtime * 1000003u ^ (unsigned long long)st.st_size << 1) | 1;
}

static void exe_dir(char *out, size_t size)
{
    ssize_t n = readlink("/proc/self/exe", out, size - 1);
    out[n > 0 ? n : 0] = 0;
}
#endif

void xsg_mods_list(const char *dir, void (*fn)(void *ctx, const char *name, int dir), void *ctx) { list_dir(dir, fn, ctx); }

static void slashes(char *s)
{
    for (; *s; s++)
        if (*s == '\\')
            *s = '/';
}

/* the folder of a file path (cut at the last slash) */
static void up(char *s)
{
    char *slash = strrchr(s, '/');
    if (slash)
        *slash = 0;
    else
        s[0] = 0;
}

static char *dup_str(const char *s)
{
    size_t n = strlen(s) + 1;
    char *d = malloc(n);
    if (d)
        memcpy(d, s, n);
    return d;
}

/* ---- one mod ---- */

static void add_problem(XsgMod *m, const char *fmt, const char *arg)
{
    size_t n = strlen(m->problem);
    if (n + 2 >= sizeof m->problem)
        return;
    if (n)
        m->problem[n++] = '\n';
    snprintf(m->problem + n, sizeof m->problem - n, fmt, arg);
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

/* mod.ini: [mod] name, author, version, description (a section is optional; "\n" in a description breaks the line) */
static void read_ini(XsgMod *m)
{
    char path[1100], line[600];
    snprintf(path, sizeof path, "%s/mod.ini", m->dir);
    FILE *f = xsg_mods_fopen(path, "rb");
    snprintf(m->name, sizeof m->name, "%s", m->id);
    if (!f) {
        add_problem(m, "%s", "It has no mod.ini: it goes by its folder's name.");
        return;
    }
    int first = 1;
    while (fgets(line, sizeof line, f)) {
        char *l = line;
        if (first && (unsigned char)l[0] == 0xef && (unsigned char)l[1] == 0xbb && (unsigned char)l[2] == 0xbf)
            l += 3;   /* a byte order mark */
        first = 0;
        l = trim(l);
        char *eq = strchr(l, '=');
        if (!*l || *l == ';' || *l == '#' || *l == '[' || !eq)
            continue;
        *eq = 0;
        char *k = trim(l), *v = trim(eq + 1);
        if (!strcasecmp(k, "name") && *v)
            snprintf(m->name, sizeof m->name, "%s", v);
        else if (!strcasecmp(k, "author"))
            snprintf(m->author, sizeof m->author, "%s", v);
        else if (!strcasecmp(k, "version"))
            snprintf(m->version, sizeof m->version, "%s", v);
        else if (!strcasecmp(k, "description")) {
            char *o = m->description;
            for (const char *p = v; *p && o < m->description + sizeof m->description - 1; p++) {
                if (p[0] == '\\' && p[1] == 'n')
                    *o++ = '\n', p++;
                else
                    *o++ = *p;
            }
            *o = 0;
        }
    }
    fclose(f);
}

typedef struct {
    Mod *mod;
    char rel[700];      /* the folder being walked, under the mod's folder */
    int depth;
} Walk;

static void add_file(Mod *d, const char *rel)
{
    if (d->n == d->cap) {
        int cap = d->cap ? d->cap * 2 : 64;
        Entry *e = realloc(d->e, (size_t)cap * sizeof *e);
        if (!e)
            return;
        d->e = e;
        d->cap = cap;
    }
    char *r = dup_str(rel), *k = dup_str(rel);
    if (!r || !k) {
        free(r);
        free(k);
        return;
    }
    for (char *p = k; *p; p++)
        *p = (char)tolower((unsigned char)*p);
    d->e[d->n].key = k;
    d->e[d->n].rel = r;
    d->n++;
}

static void walk_one(void *ctx, const char *name, int dir)
{
    Walk *w = ctx;
    char rel[700];
    if (snprintf(rel, sizeof rel, "%s/%s", w->rel, name) >= (int)sizeof rel)
        return;
    if (!dir) {
        add_file(w->mod, rel);
        return;
    }
    if (w->depth >= 16)
        return;
    Walk sub = *w;
    snprintf(sub.rel, sizeof sub.rel, "%s", rel);
    sub.depth++;
    char path[1800];
    snprintf(path, sizeof path, "%s/%s", w->mod->m.dir, rel);
    list_dir(path, walk_one, &sub);
}

typedef struct {
    Mod *mod;
    char unused[200];
} Top;

static int doc_name(const char *name)
{
    const char *dot = strrchr(name, '.');
    return !strncasecmp(name, "readme", 6) || !strncasecmp(name, "license", 7) || !strncasecmp(name, "licence", 7) ||
           (dot && (!strcasecmp(dot, ".txt") || !strcasecmp(dot, ".md") || !strcasecmp(dot, ".png") || !strcasecmp(dot, ".jpg")));
}

static void top_one(void *ctx, const char *name, int dir)
{
    Top *t = ctx;
    for (int k = 0; k < XSG_MOD_KINDS; k++)
        if (dir && !strcasecmp(name, kKind[k])) {
            Walk w = {t->mod, "", 0};
            snprintf(w.rel, sizeof w.rel, "%s", name);   /* as spelt on disk: the key is lower case anyway */
            char path[1200];
            snprintf(path, sizeof path, "%s/%s", t->mod->m.dir, name);
            const int before = t->mod->n;
            list_dir(path, walk_one, &w);
            t->mod->m.files[k] += t->mod->n - before;
            if (t->mod->n > before)
                t->mod->m.kinds |= 1u << k;
            return;
        }
    if (!dir && (!strcasecmp(name, "mod.ini") || doc_name(name)))
        return;
    size_t n = strlen(t->unused);
    snprintf(t->unused + n, sizeof t->unused - n, "%s%s%s", n ? ", " : "", name, dir ? "/" : "");
}

static int cmp_entry(const void *a, const void *b) { return strcmp(((const Entry *)a)->key, ((const Entry *)b)->key); }

static void free_mod(Mod *d)
{
    for (int i = 0; i < d->n; i++) {
        free(d->e[i].key);
        free(d->e[i].rel);
    }
    free(d->e);
}

/* ---- the folders ---- */

typedef struct {
    Mod *mod;
    int n, cap;
    const char *root;
} Scan;

static void scan_one(void *ctx, const char *name, int dir)
{
    Scan *s = ctx;
    if (!dir)
        return;
    for (int i = 0; i < s->n; i++)
        if (!strcasecmp(s->mod[i].m.id, name)) {
            add_problem(&s->mod[i].m, "Another copy in %.180s is not used.", s->root);
            return;
        }
    if (s->n >= XSG_MODS_MAX)
        return;
    if (s->n == s->cap) {
        int cap = s->cap ? s->cap * 2 : 8;
        Mod *m = realloc(s->mod, (size_t)cap * sizeof *m);
        if (!m)
            return;
        s->mod = m;
        s->cap = cap;
    }
    Mod *d = &s->mod[s->n++];
    memset(d, 0, sizeof *d);
    snprintf(d->m.id, sizeof d->m.id, "%s", name);
    snprintf(d->m.dir, sizeof d->m.dir, "%s/%s", s->root, name);
    read_ini(&d->m);
    Top t = {d, ""};
    list_dir(d->m.dir, top_one, &t);
    qsort(d->e, (size_t)d->n, sizeof *d->e, cmp_entry);
    if (t.unused[0])
        add_problem(&d->m, "Not used (not a folder the game reads): %s", t.unused);
    char odd[200] = "";   /* the tables mods_tables.c knows */
    static const char *const kTable[] = {"tables/items.csv", "tables/weapons.csv", "tables/ammo.csv",
        "tables/accessories.csv", "tables/enemies.csv", "tables/shops.csv"};
    for (int i = 0; i < d->n; i++) {
        int known = strncmp(d->e[i].key, "tables/", 7) != 0;
        for (size_t k = 0; !known && k < sizeof kTable / sizeof kTable[0]; k++)
            known = !strcmp(d->e[i].key, kTable[k]);
        const size_t n = strlen(odd);
        if (!known)
            snprintf(odd + n, sizeof odd - n, "%s%s", n ? ", " : "", d->e[i].rel + 7);
    }
    if (odd[0])
        add_problem(&d->m, "Not a table the game reads (items, weapons, ammo, accessories, enemies or shops .csv): %s", odd);
    if (!d->n)
        add_problem(&d->m, "%s", "It holds nothing the game uses: no files/, models/, text/, tables/, textures/ or fonts/ with files in them.");
}

int xsg_mods_data_dir(char *out, size_t size)
{
    out[0] = 0;
#ifdef _WIN32
    const char *a = getenv("APPDATA");
    if (a && *a)
        snprintf(out, size, "%s/xsg", a);
#else
    /* XSG_WIN_DATA: the 64-bit game on Windows, whose runtime is this Linux code, gets xsg.exe's
       folder from its host (port/x32/host/host_win_core.c) */
    const char *w = getenv("XSG_WIN_DATA"), *x = getenv("XDG_DATA_HOME"), *h = getenv("HOME");
    if (w && *w)
        snprintf(out, size, "%s", w);
    else if (x && *x)
        snprintf(out, size, "%s/xsg", x);
    else if (h && *h)
        snprintf(out, size, "%s/.local/share/xsg", h);
#endif
    slashes(out);
    return out[0] != 0;
}

int xsg_mods_cache_dir(char *out, size_t size)
{
    char d[1000] = "";
#ifdef _WIN32
    const char *a = getenv("LOCALAPPDATA");     /* (as xsg-gpu's own caches: %LOCALAPPDATA%\\xsg\\cache) */
    if (a && *a)
        snprintf(d, sizeof d, "%s/xsg", a);
#else
    /* the 64-bit game on Windows gets XDG_CACHE_HOME = %LOCALAPPDATA% from its host, so both processes meet */
    const char *x = getenv("XDG_CACHE_HOME"), *h = getenv("HOME");
    if (x && *x)
        snprintf(d, sizeof d, "%s/xsg", x);
    else if (h && *h) {
        snprintf(d, sizeof d, "%s/.cache", h);
        xsg_mods_mkdir(d);
        snprintf(d, sizeof d, "%s/.cache/xsg", h);
    }
#endif
    slashes(d);
    out[0] = 0;
    if (!d[0])
        return 0;
    xsg_mods_mkdir(d);
    snprintf(out, size, "%s/mods", d);
    xsg_mods_mkdir(out);
    return 1;
}

/* ---- notes: what the game found wrong as it used a mod's files ---- */

static unsigned long long g_notes_stamp;
static char *g_notes;           /* notes.txt as it was at g_notes_stamp */

unsigned xsg_mods_notes_stamp(void)
{
    char path[1100];
    if (!xsg_mods_cache_dir(path, sizeof path - 16))
        return 0;
    strcat(path, "/notes.txt");
    const unsigned long long st = stamp_of(path);
    return (unsigned)(st ^ st >> 32);
}

/* the notes of mod m put after its problems (under the lock) */
static void add_notes(XsgMod *m)
{
    char path[1100];
    if (!xsg_mods_cache_dir(path, sizeof path - 16))
        return;
    strcat(path, "/notes.txt");
    const unsigned long long st = stamp_of(path);
    if (st != g_notes_stamp) {
        g_notes_stamp = st;
        free(g_notes);
        g_notes = NULL;
        FILE *f = st ? xsg_mods_fopen(path, "rb") : NULL;
        if (f) {
            char *b = malloc(65536);
            const size_t n = b ? fread(b, 1, 65535, f) : 0;
            if (b)
                b[n] = 0, g_notes = b;
            fclose(f);
        }
    }
    const size_t idn = strlen(m->id);
    for (const char *p = g_notes; p && *p;) {
        const char *e = strchr(p, '\n');
        const size_t len = e ? (size_t)(e - p) : strlen(p);
        if (len > idn && !strncmp(p, m->id, idn) && p[idn] == '\t') {
            char line[400];
            snprintf(line, sizeof line, "%.*s", (int)(len - idn - 1), p + idn + 1);
            add_problem(m, "%.399s", line);
        }
        p += len + (e != NULL);
    }
}

/* the folders mods are looked for in, the first wins */
static int roots(char out[4][1024])
{
    int n = 0;
    char ed[1000];
    if (xsg_mods_data_dir(ed, sizeof ed))
        snprintf(out[n++], 1024, "%s/mods", ed);
    exe_dir(ed, sizeof ed);
    slashes(ed);
    up(ed);
    if (ed[0])
        snprintf(out[n++], 1024, "%s/mods", ed);
#ifndef _WIN32
    const char *image = getenv("APPIMAGE");   /* the program is inside the mounted image: the mods are beside its file */
    if (image && *image) {
        snprintf(ed, sizeof ed, "%s", image);
        up(ed);
        if (ed[0])
            snprintf(out[n++], 1024, "%s/mods", ed);
    }
#endif
    const char *extra = xsg_mods_cfg("mods.dir");
    if (extra && *extra)
        snprintf(out[n++], 1024, "%s", extra);
    int kept = 0;
    for (int i = 0; i < n; i++) {
        slashes(out[i]);
        int seen = 0;
        for (int j = 0; j < kept && !seen; j++)
            seen = !strcmp(out[j], out[i]);
        if (!seen && kept != i)
            memcpy(out[kept], out[i], 1024);
        kept += !seen;
    }
    return kept;
}

static void scan(void)
{
    char dirs[4][1024];
    Scan s = {0};
    const int nd = roots(dirs);
    for (int i = 0; i < nd; i++)
        if (is_dir(dirs[i])) {
            s.root = dirs[i];
            list_dir(dirs[i], scan_one, &s);
        }
    for (int i = 0; i < g_n; i++)
        free_mod(&g_mod[i]);
    free(g_mod);
    g_mod = s.mod;
    g_n = s.n;
}

/* ---- order and switches ---- */

/* id is one of the comma-separated names in list */
static int listed(const char *list, const char *id, int *at)
{
    int i = 0;
    const size_t n = strlen(id);
    for (const char *p = list ? list : ""; *p; i++) {
        while (*p == ' ' || *p == ',')
            p++;
        const char *e = p;
        while (*e && *e != ',')
            e++;
        const char *t = e;
        while (t > p && t[-1] == ' ')
            t--;
        if ((size_t)(t - p) == n && n && !strncasecmp(p, id, n)) {
            if (at)
                *at = i;
            return 1;
        }
        p = e;
    }
    return 0;
}

static const char *g_order_list;
static int cmp_order(const void *a, const void *b)
{
    const XsgMod *x = &((const Mod *)a)->m, *y = &((const Mod *)b)->m;
    int ix = 1 << 20, iy = 1 << 20;
    listed(g_order_list, x->id, &ix);
    listed(g_order_list, y->id, &iy);
    return ix != iy ? (ix < iy ? -1 : 1) : strcasecmp(x->id, y->id);
}

static int has(const Mod *d, const char *key)
{
    Entry probe = {(char *)key, 0};
    return bsearch(&probe, d->e, (size_t)d->n, sizeof *d->e, cmp_entry) != NULL;
}

static unsigned mix(unsigned h, const char *s)
{
    while (*s)
        h = (h ^ (unsigned char)*s++) * 16777619u;
    return (h ^ 0xff) * 16777619u;
}

static void apply(void)
{
    const char *en = xsg_mods_cfg("mods.enabled");
    const int all = !en || strcmp(en, "0");
    const char *off = xsg_mods_cfg("mods.off");
    g_order_list = xsg_mods_cfg("mods.order");
    if (g_n)   /* (no mods: g_mod is NULL, which qsort may not be given) */
        qsort(g_mod, (size_t)g_n, sizeof *g_mod, cmp_order);
    g_nuse = 0;
    unsigned sig = 2166136261u ^ (unsigned)g_scanned;
    for (int i = 0; i < g_n; i++) {
        Mod *d = &g_mod[i];
        d->m.on = all && !listed(off, d->m.id, NULL) && d->n > 0;
        d->m.hidden = 0;
        if (d->m.on) {
            for (int k = 0; k < d->n; k++)
                for (int j = 0; j < g_nuse; j++)
                    if (has(&g_mod[g_use[j]], d->e[k].key)) {
                        d->m.hidden++;
                        break;
                    }
            g_use[g_nuse++] = i;
        }
        sig = mix(sig, d->m.id);
        sig = mix(sig, d->m.on ? "1" : "0");
    }
    if (sig != g_sig || !g_gen) {
        g_sig = sig;
        g_gen++;
    }
}

int xsg_mods_refresh(void)
{
    lock();
    const unsigned before = g_gen;
    const char *s = xsg_mods_cfg("mods.scan");
    if (!g_gen || strcmp(s ? s : "", g_scan)) {
        snprintf(g_scan, sizeof g_scan, "%s", s ? s : "");
        scan();
        g_scanned++;
    }
    apply();
    const int changed = g_gen != before;
    unlock();
    return changed;
}

unsigned xsg_mods_gen(void)
{
    lock();
    unsigned g = g_gen;
    unlock();
    return g;
}

int xsg_mods_count(void)
{
    lock();
    int n = g_n;
    unlock();
    return n;
}

int xsg_mods_active(void)
{
    lock();
    int n = g_nuse;
    unlock();
    return n;
}

int xsg_mods_get(int i, XsgMod *out)
{
    lock();
    const int ok = i >= 0 && i < g_n;
    if (ok) {
        *out = g_mod[i].m;
        add_notes(out);
    }
    unlock();
    return ok;
}

static void key_of(char *key, size_t size, const char *rel)
{
    size_t n = 0;
    while (*rel == '/' || *rel == '\\')
        rel++;
    for (; *rel && n + 1 < size; rel++)
        key[n++] = *rel == '\\' ? '/' : (char)tolower((unsigned char)*rel);
    key[n] = 0;
}

int xsg_mods_find_nth(const char *rel, int nth, char *out, size_t size)
{
    if (size)
        out[0] = 0;
    if (!g_nuse)   /* without mods: no lock, no work (read without the lock: the worst is one missed lookup) */
        return 0;
    char key[700];
    key_of(key, sizeof key, rel);
    lock();
    int found = 0;
    for (int j = 0; j < g_nuse && !found; j++) {
        const Mod *d = &g_mod[g_use[j]];
        Entry probe = {key, 0};
        const Entry *e = bsearch(&probe, d->e, (size_t)d->n, sizeof *d->e, cmp_entry);
        if (e && nth-- == 0) {
            snprintf(out, size, "%s/%s", d->m.dir, e->rel);
            found = 1;
        }
    }
    unlock();
    return found;
}

int xsg_mods_find(const char *rel, char *out, size_t size) { return xsg_mods_find_nth(rel, 0, out, size); }

void xsg_mods_each(unsigned kind, void (*fn)(void *ctx, const char *rel, const char *path), void *ctx)
{
    int k = 0;
    while (k < XSG_MOD_KINDS && kind != 1u << k)
        k++;
    if (k == XSG_MOD_KINDS || !g_nuse)
        return;
    char prefix[16], path[1800];
    const size_t np = (size_t)snprintf(prefix, sizeof prefix, "%s/", kKind[k]);
    lock();
    for (int j = 0; j < g_nuse; j++) {
        const Mod *d = &g_mod[g_use[j]];
        for (int i = 0; i < d->n; i++) {
            if (strncmp(d->e[i].key, prefix, np))
                continue;
            int hidden = 0;
            for (int b = 0; b < j && !hidden; b++)
                hidden = has(&g_mod[g_use[b]], d->e[i].key);
            if (hidden)
                continue;
            snprintf(path, sizeof path, "%s/%s", d->m.dir, d->e[i].rel);
            fn(ctx, d->e[i].rel + np, path);
        }
    }
    unlock();
}
