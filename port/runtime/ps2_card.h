/* PS2 memory card images (.ps2: 8 MB, each 512-byte page followed by 16 bytes of ECC, as PCSX2 keeps them),
   and the Action Replay Max save file (.max).  Used by the Saves page (pcmenu/pm_save.c: export and import)
   and by memcard.c (a card image mounted read-only for the classic interface). */
#ifndef PS2_CARD_H
#define PS2_CARD_H

#include <stddef.h>

#define PS2_CARD_PAGES 16384
#define PS2_CARD_BYTES (PS2_CARD_PAGES * 528)
#define PS2_CARD_CLUSTER 1024
#define PS2_CARD_ENTRY 512

typedef struct {
    const char *name;
    const void *data;
    unsigned size;
} Ps2CardFile;

typedef struct {
    char name[32];
    unsigned char clock[8];     /* created and modified: unused, second, minute, hour, day, month, year (16 bits) */
    const Ps2CardFile *files;
    int nfiles;
} Ps2CardDir;

/* A freshly formatted card holding dirs[0..n) in the root, in that order, into out (PS2_CARD_BYTES).
   root_clock: the root's time.  Returns how many of the folders fit; the rest are left out whole. */
int ps2_card_build(unsigned char *out, const Ps2CardDir *dirs, int n, const unsigned char *root_clock);

/* Reading one: the image's bytes, with or without ECC (removed in place). */
typedef struct {
    unsigned char *d;
    size_t clusters;            /* whole ones in the image */
    unsigned alloc;             /* the first cluster of file data */
    unsigned root;
} Ps2Card;

typedef struct {
    unsigned short mode;        /* 0x8000 in use, 0x20 folder, 0x10 file */
    unsigned size;              /* a folder's: its entries, "." and ".." included */
    unsigned cluster;
    unsigned char created[8], modified[8];
    char name[33];
} Ps2CardEntry;

int ps2_card_open(Ps2Card *c, unsigned char *d, size_t n);                    /* 0, or -1: not a card */
int ps2_card_find(const Ps2Card *c, const char *path, Ps2CardEntry *e);       /* "/DIR/FILE"; 0 found */
/* The entries of a folder ("/" or "/DIR"), "." and ".." included; returns how many there are (may be more
   than max), -1 if there is no such folder. */
int ps2_card_list(const Ps2Card *c, const char *path, Ps2CardEntry *out, int max);
/* n bytes of a file from off; returns how many there were */
size_t ps2_card_read(const Ps2Card *c, const Ps2CardEntry *e, size_t off, void *buf, size_t n);
unsigned ps2_card_free(const Ps2Card *c);                                    /* free clusters */

/* .max: the folder's name and its files, unpacked (LZARI) into one malloc'd block that *files points into.
   Returns the number of files, -1 if it is not one. */
typedef struct {
    char name[33];
    const unsigned char *data;
    unsigned size;
} Ps2MaxFile;
int ps2_max_open(const unsigned char *d, size_t n, char dir[33], Ps2MaxFile *files, int max, unsigned char **block);

#endif
