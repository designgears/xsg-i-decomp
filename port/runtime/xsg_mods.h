/*
 * Mods (port/docs/MODS.md): folders mods/<id>/ with a mod.ini and one subfolder per kind.
 *
 * Looked for in the player's data folder (Linux ~/.local/share/xsg/mods, or $XDG_DATA_HOME/xsg/mods;
 * Windows %APPDATA%\xsg\mods), next to the program (mods/ beside xsg, or beside the AppImage) and in
 * [mods] dir.  A mod in the data folder hides one of the same id elsewhere.  [mods] order lists ids,
 * the first wins where two mods have the same file; mods it does not name come after it, by id.
 * [mods] off lists the ids switched off, [mods] enabled = 0 switches all of them off.
 *
 * Both processes compile this (port/runtime/mods.c): the game for disc files and texts, xsg-gpu for
 * textures, fonts and the Mods page.  Each looks at the folders itself: at the first call, and when
 * [mods] scan changes (the Mods page's Look for new mods).  A change of order or switches needs no new look.
 * Without a mods folder nothing is read past the folder lists, and every lookup is one compare.
 *
 * Threads: xsg_mods_refresh where the settings are read (the game: any; xsg-gpu: its UI thread);
 * everything else from any thread.
 */
#ifndef XSG_MODS_H
#define XSG_MODS_H

#include <stddef.h>
#include <stdio.h>

#ifdef __cplusplus
extern "C" {
#endif

#define XSG_MODS_MAX 64

/* The subfolders a mod may have: what each holds is in MODS.md. */
enum {
    XSG_MOD_FILES = 1,      /* files/: the disc's files, by their path on the disc */
    XSG_MOD_TEXT = 2,       /* text/: translations and new wording (xsg_text.py) */
    XSG_MOD_TABLES = 4,     /* tables/: items, enemies, shops as CSV */
    XSG_MOD_TEXTURES = 8,   /* textures/: texture packs (the new graphics engine) */
    XSG_MOD_FONTS = 16,     /* fonts/: .ttf / .otf for letters the interface's fonts lack */
    XSG_MOD_UI = 32,        /* ui/: the port's own words in a language, <code>.po (xsg_lang.h) */
    XSG_MOD_MODELS = 64,    /* models/: .glb, by the path of the disc's .lex they stand for (mods_models.c) */
    XSG_MOD_KINDS = 7
};

typedef struct XsgMod {
    char id[64];            /* the folder's name: the order and the switches go by it */
    char name[96];          /* mod.ini name, else the id */
    char author[96], version[32];
    char description[480];
    char dir[1024];         /* the folder, '/' between parts, UTF-8 */
    unsigned kinds;         /* XSG_MOD_* subfolders it has files in */
    int files[XSG_MOD_KINDS];   /* files in each kind's subfolder, in the XSG_MOD_* order */
    int hidden;             /* files of it that a mod before it has too (those are not used) */
    int on;                 /* switched on, and in use */
    char problem[1024];     /* what is wrong with it, "" when nothing; several are put one per line */
} XsgMod;

/* Reads the [mods] settings again, and looks at the folders when [mods] scan changed (or never yet).
 * 1 when the list, order, a switch or a file changed: xsg_mods_gen() has risen. */
int xsg_mods_refresh(void);
/* Rises with every change of what is in use (order, switches, files); starts at 1 once scanned. */
unsigned xsg_mods_gen(void);
/* Every mod found, in the order ([mods] order, then by id), on and off alike; 0 without mods. */
int xsg_mods_count(void);
/* A copy of mod i (0 when i is out of range). */
int xsg_mods_get(int i, XsgMod *out);
/* How many are in use. */
int xsg_mods_active(void);
/* The path of rel ("textures/ab12.png", '/' or '\\', any case) in the first mod in use that has it,
 * into out; 1 when one has, 0 (out = "") when none.  A memory lookup: no file is touched. */
int xsg_mods_find(const char *rel, char *out, size_t size);
/* The same for the n-th mod in use that has it (0 is xsg_mods_find): texts and tables are merged from all. */
int xsg_mods_find_nth(const char *rel, int n, char *out, size_t size);
/* Calls fn for each file of one kind (XSG_MOD_*) of each mod in use, the first mod first; rel is the path under
 * the kind's folder ("ab12.png"), path the whole one.  A file hidden by an earlier mod is left out. */
void xsg_mods_each(unsigned kind, void (*fn)(void *ctx, const char *rel, const char *path), void *ctx);
/* fopen for a path as these functions give it (UTF-8, also on Windows). */
FILE *xsg_mods_fopen(const char *path, const char *mode);

/* The player's data folder, the one mods/ is in (Linux $XDG_DATA_HOME/xsg or ~/.local/share/xsg, Windows
 * %APPDATA%/xsg), '/' between parts, UTF-8, into out; 0 (out = "") when the system does not say. */
int xsg_mods_data_dir(char *out, size_t size);

/* Where the game keeps what it makes of mods (models from .glb, mods_models.c), for both processes:
 * $XDG_CACHE_HOME/xsg/mods or ~/.cache/xsg/mods, Windows %LOCALAPPDATA%/xsg/mods; made when not there.
 * '/' between parts, UTF-8; 0 (out = "") when the system does not say. */
int xsg_mods_cache_dir(char *out, size_t size);
/* Rises when the game wrote new notes: what it found wrong as it used a mod's files (a .glb it could not make into
 * a model), one line each, which xsg_mods_get puts after the mod's own problems.  The game writes them to
 * notes.txt in the cache folder ("id<TAB>line"); xsg-gpu reads them from there. */
unsigned xsg_mods_notes_stamp(void);

/* The file system as xsg_mods_fopen takes paths: UTF-8, also on Windows. */
void xsg_mods_list(const char *dir, void (*fn)(void *ctx, const char *name, int dir), void *ctx);
void xsg_mods_mkdir(const char *path);
int xsg_mods_rename(const char *from, const char *to);  /* over a file that is there; 0 when done */
int xsg_mods_remove(const char *path);

/* The settings, from the process that links this: the game's xsg_cfg, xsg-gpu's xsgcfg::CStr. */
const char *xsg_mods_cfg(const char *key);

#ifdef __cplusplus
}
#endif

#endif
