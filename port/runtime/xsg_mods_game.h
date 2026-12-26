/*
 * Mods, game side (port/runtime/mods_game.c, mods_text.c; port/docs/MODS.md): the disc files a mod
 * replaces or rewords, served to the game's loader (src/main/xgl_cd.c xglCdGetFilePos) as host files.
 */
#ifndef XSG_MODS_GAME_H
#define XSG_MODS_GAME_H

#include <stdint.h>

#define XSG_MOD_FD0 64      /* past disc.c's own descriptors */

/* The game is about to read path ("scene\\cf0010.txt"): a descriptor for sceRead / sceLseek / sceClose
 * when a mod in use has that file or texts for it, else -1. */
int xsg_mod_open(const char *path);
/* 1 when a mod in use has its own file for path (named as for xsg_mod_open); nothing is opened or logged. */
int xsg_mod_has(const char *path);
int xsg_mod_read(int fd, void *buf, int n);
int xsg_mod_seek(int fd, int off, int whence);
int xsg_mod_close(int fd);

/* Sectors of the disc image (disc.c); 0 on success. */
int xsg_disc_read(uint32_t lsn, uint32_t sectors, void *buf);

/* mods_text.c: a file of the disc's archives ("scene\\cf0010.txt"), malloc'd, unpacked; NULL when it has none. */
unsigned char *xsg_disc_file(const char *path, uint32_t *size);
/* mods_text.c: every file of the disc's archives, by its path as xsg_disc_file takes it ("char\\pc\\shion4.lex"). */
void xsg_disc_list(void (*fn)(void *ctx, const char *path), void *ctx);
/* mods_tables.c: path with a mod's tables/ rows put in, malloc'd (1), or 0 when no mod has a table of it. */
int xsg_tables_file(const char *path, unsigned char **data, uint32_t *size);
/* mods_text.c: path with a mod's texts put in, malloc'd, unpacked (1), or 0 when no mod rewords it. */
int xsg_text_file(const char *path, unsigned char **data, uint32_t *size);
/* A name from the program (an item's, a menu's word; kind "item", "menu", ... as xsg_text.py names.po has them,
 * or NULL for any) as a mod's text/ has it, in the game's bytes, into out: 1, or 0 when no mod renames it. */
int xsg_text_name(const char *game, const char *kind, char *out, int size);
/* mods_game.c: the settings changed since last asked: the mods are looked over again. */
void xsg_mod_refresh(void);
/* The mods in use changed: texts are read again when next asked for. */
void xsg_text_reset(void);
/* A letter a translation brought that neither the game's font page nor JIS has (lead 0xD8..0xFE),
 * as Unicode; '?' when it is none. */
unsigned xsg_text_glyph(int hi, int lo);

#endif
