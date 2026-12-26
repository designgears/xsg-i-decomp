/*
 * Is this file the user's Xenosaga Episode I disc image?  (port/docs/SETUP.md)
 *
 * Header-only C, shared by the game process (disc.c, 32-bit, built with
 * _FILE_OFFSET_BITS=64) and xsg-gpu's setup screen (menu/menu.cpp, 64-bit), so
 * both sides judge a file the same way:
 *
 *   - it opens, and is a file or a folder holding SYSTEM.CNF;
 *   - sector 16 holds an ISO9660 primary volume descriptor;
 *   - the root directory has SYSTEM.CNF and its BOOT2 line names SLUS_204.69;
 *   - layer 0 is all there, and so is the second layer's first file (XENOSAGA.20), on layer 1 or beside the
 *     others in a folder or an image made of both layers.
 *
 * The extension does not matter: xsg_image.h tells the kinds of image by what is in them (a .cue by its name)
 * and reads them all as 2048-byte sectors.
 */
#ifndef XSG_ISO_CHECK_H
#define XSG_ISO_CHECK_H

#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

#include "xsg_image.h"

#ifdef __cplusplus
extern "C" {
#endif

enum {
    XSG_ISO_OK = 0,
    XSG_ISO_NONE,        /* no image configured and none in <game_dir>/iso */
    XSG_ISO_GONE,        /* the path does not exist (configured before, since moved or deleted) */
    XSG_ISO_UNREADABLE,  /* exists but cannot be opened / read (err holds errno) */
    XSG_ISO_NOT_FILE,    /* a directory or a device */
    XSG_ISO_NOT_ISO,     /* no ISO9660 volume descriptor at sector 16 */
    XSG_ISO_RAW,         /* raw 2352-byte sectors that hold no data sector (an audio CD) */
    XSG_ISO_NOT_PS2,     /* ISO9660 without SYSTEM.CNF: not a PlayStation 2 disc */
    XSG_ISO_WRONG_GAME,  /* a PS2 disc of another game (boot holds its executable) */
    XSG_ISO_INCOMPLETE,  /* this game, but truncated (shorter than its volume) or without SLUS_204.69 */
    XSG_ISO_CHD_CD,      /* a CHD without a data track (audio, or units that are not sectors) */
    XSG_ISO_ONE_LAYER,   /* this game, but only its first layer (a copy of the files of layer 0 only) */
    /* found by the game, not here: its program files (SLUS_204.69, the overlays) against the US release's (datafill.c) */
    XSG_ISO_MODIFIED,    /* patched but of the same size: a fan translation or an undub; usable with [game] modified_disc */
    XSG_ISO_OTHER_BUILD, /* missing, or of another size: another build of the game */
    XSG_ISO_PACKED,      /* an archive (.zip, .7z, .rar, ...: packed holds its kind) still to be unpacked */
};

/* For the file dialogs: what xsg_image.h reads.  A folder is picked by its SYSTEM.CNF. */
#define XSG_ISO_FILTER_NAME "Disc images (*.iso, *.chd, *.cso, *.zso, *.cue, *.bin, *.img, SYSTEM.CNF)"
#define XSG_ISO_FILTER_EXT "iso;chd;cso;zso;cue;bin;img;cnf"

#define XSG_ISO_EXE "SLUS_204.69"
#define XSG_ISO_LAYER1 "XENOSAGA.20"

typedef struct {
    long long size;      /* file size in bytes (0 if unknown) */
    int err;             /* errno for XSG_ISO_UNREADABLE */
    char boot[64];       /* the BOOT2 executable SYSTEM.CNF names ("" if none) */
    long long want;      /* XSG_ISO_INCOMPLETE: the bytes the disc's volumes need (0: not known) */
    int want_all;        /* ... and want counts both layers (else the first only: the second lies beyond the file's end) */
    const char* packed;  /* XSG_ISO_PACKED: the archive's kind */
} XsgIsoInfo;

static inline unsigned xsg_iso_le32_(const unsigned char* p) {
    return p[0] | p[1] << 8 | p[2] << 16 | (unsigned)p[3] << 24;
}

static inline int xsg_iso_read_(XsgImage* im, long long off, void* buf, size_t n) {
    return xsg_image_read(im, off, buf, n);
}

/* The kind of archive a file is by its first bytes, or NULL */
static inline const char* xsg_iso_packed_(XsgImage* im) {
    static const struct { const char* magic; unsigned n; const char* kind; } k[] = {
        {"PK\x03\x04", 4, ".zip"}, {"7z\xBC\xAF\x27\x1C", 6, ".7z"}, {"Rar!\x1A\x07", 6, ".rar"}, {"\x1F\x8B", 2, ".gz"},
        {"\xFD" "7zXZ\0", 6, ".xz"}, {"\x28\xB5\x2F\xFD", 4, ".zst"}, {"BZh", 3, ".bz2"}};
    unsigned char h[8];
    if (xsg_iso_read_(im, 0, h, sizeof h)) return NULL;
    for (unsigned i = 0; i < sizeof k / sizeof k[0]; ++i)
        if (!memcmp(h, k[i].magic, k[i].n)) return k[i].kind;
    return NULL;
}

/* Checks `path`; fills *info (may be NULL).  Returns an XSG_ISO_* code. */
static inline int xsg_iso_check(const char* path, XsgIsoInfo* info) {
    XsgIsoInfo dummy;
    if (!info) info = &dummy;
    memset(info, 0, sizeof *info);
    if (!path || !*path) return XSG_ISO_NONE;
    struct stat st;
    if (stat(path, &st) != 0) {
        info->err = errno;
        return errno == ENOENT || errno == ENOTDIR ? XSG_ISO_GONE : XSG_ISO_UNREADABLE;
    }
    if (!S_ISREG(st.st_mode) && !S_ISDIR(st.st_mode)) return XSG_ISO_NOT_FILE;
    int oerr = 0;
    XsgImage* fd = xsg_image_open(path, &oerr);
    if (!fd) {
        info->err = oerr;
        if (S_ISDIR(st.st_mode) && oerr == ENOENT) return XSG_ISO_NOT_PS2;   /* a folder without SYSTEM.CNF */
        return oerr == EINVAL ? XSG_ISO_CHD_CD : XSG_ISO_UNREADABLE;
    }
    info->size = xsg_image_size(fd);
    unsigned char s[2048];
    int rc = XSG_ISO_NOT_ISO;
    unsigned char* dir = NULL;
    if (xsg_iso_read_(fd, 16LL * 2048, s, sizeof s) || s[0] != 1 || memcmp(s + 1, "CD001", 5) || s[6] != 1) {
        /* raw sectors that xsg_image.h found no data sectors in: a PVD at 16 x 2352 after no data header */
        unsigned char r[32];
        if (!xsg_iso_read_(fd, 16LL * 2352, r, sizeof r) && !memcmp(r + 1, "\xFF\xFF\xFF\xFF\xFF\xFF\xFF\xFF\xFF\xFF", 10))
            rc = XSG_ISO_RAW;
        else if ((info->packed = xsg_iso_packed_(fd)))
            rc = XSG_ISO_PACKED;
        goto out;
    }
    {
        const unsigned vol = xsg_iso_le32_(s + 80);
        const unsigned root = xsg_iso_le32_(s + 156 + 2), rsize = xsg_iso_le32_(s + 156 + 10);
        rc = XSG_ISO_NOT_PS2;
        if (!root || root >= vol || !rsize || rsize > (1u << 20)) goto out;
        dir = (unsigned char*)malloc(rsize);
        if (!dir || xsg_iso_read_(fd, (long long)root * 2048, dir, rsize)) goto out;
        unsigned cnf = 0, csize = 0, exe = 0, layer1 = 0;
        for (unsigned off = 0; off < rsize;) {
            const unsigned char* d = dir + off;
            if (d[0] == 0) { off = (off / 2048 + 1) * 2048; continue; }
            if (d[0] < 34 || off + d[0] > rsize) break;
            const int nl = d[32];
            if (nl >= 10 && 33 + nl <= d[0] && !strncasecmp((const char*)d + 33, "SYSTEM.CNF", 10) &&
                (nl == 10 || d[33 + 10] == ';')) {
                cnf = xsg_iso_le32_(d + 2);
                csize = xsg_iso_le32_(d + 10);
            }
            if (nl >= 11 && 33 + nl <= d[0] && !strncasecmp((const char*)d + 33, XSG_ISO_EXE, 11) &&
                (nl == 11 || d[33 + 11] == ';'))
                exe = xsg_iso_le32_(d + 10);
            if (nl >= 11 && 33 + nl <= d[0] && !strncasecmp((const char*)d + 33, XSG_ISO_LAYER1, 11) &&
                (nl == 11 || d[33 + 11] == ';'))
                layer1 = 1;
            off += d[0];
        }
        if (!cnf || !csize || cnf >= vol) goto out;
        char text[2049];
        if (csize > 2048) csize = 2048;
        if (xsg_iso_read_(fd, (long long)cnf * 2048, text, csize)) goto out;
        text[csize] = 0;
        /* BOOT2 = cdrom0:\SLUS_204.69;1 */
        const char* b = strstr(text, "BOOT2");
        if (!b) goto out;
        b = strchr(b, '=');
        if (!b) goto out;
        b++;
        while (*b == ' ' || *b == '\t') b++;
        if (!strncasecmp(b, "cdrom0:", 7)) b += 7;
        while (*b == '\\' || *b == '/') b++;
        size_t n = 0;
        while (b[n] && b[n] != ';' && b[n] != '\r' && b[n] != '\n' && !isspace((unsigned char)b[n]) && n < sizeof info->boot - 1) {
            info->boot[n] = b[n];
            n++;
        }
        info->boot[n] = 0;
        rc = !strcasecmp(info->boot, XSG_ISO_EXE) ? XSG_ISO_OK : XSG_ISO_WRONG_GAME;
        /* layer 0 must be all there (a dual-layer image has layer 1 after it) */
        if (rc == XSG_ISO_OK && (!exe || (long long)vol * 2048 > info->size)) {
            rc = XSG_ISO_INCOMPLETE;
            if (exe) info->want = (long long)vol * 2048;
        }
        /* the second layer: its own volume right after layer 0 (16 sectors before it hold the PVD), or its files here */
        if (rc == XSG_ISO_OK && !layer1) {
            if (xsg_iso_read_(fd, (long long)vol * 2048, s, sizeof s) || s[0] != 1 || memcmp(s + 1, "CD001", 5)) {
                rc = XSG_ISO_ONE_LAYER;
            } else {   /* and all of it: a copy or download that stopped early ends in the second layer */
                const long long want = ((long long)vol - 16 + xsg_iso_le32_(s + 80)) * 2048;
                if (want > info->size || xsg_iso_read_(fd, want - 2048, s, sizeof s)) rc = XSG_ISO_INCOMPLETE, info->want = want, info->want_all = 1;
            }
        }
    }
out:
    free(dir);
    xsg_image_close(fd);
    return rc;
}

/* "7.9 GB" */
static inline void xsg_iso_size_str(long long n, char* out, size_t len) {
    if (n >= (1LL << 30)) snprintf(out, len, "%.1f GB", (double)n / (1LL << 30));
    else if (n >= (1LL << 20)) snprintf(out, len, "%.1f MB", (double)n / (1LL << 20));
    else snprintf(out, len, "%lld KB", (n + 1023) >> 10);
}

/* One line for the user (the setup screen and the game's log).  xsg-gpu defines XSG_ISO_SAY as TF before it includes
   this, for the player's language (xsg_lang.h); the game's log keeps English. */
#ifndef XSG_ISO_SAY
#define XSG_ISO_SAY snprintf
#endif
static inline void xsg_iso_message(int code, const XsgIsoInfo* info, const char* path, char* out, size_t len) {
    const char* base = path ? strrchr(path, '/') : NULL;
    base = base ? base + 1 : path ? path : "";
    char folder[256];
    if (base != path && !strcasecmp(base, "SYSTEM.CNF")) {   /* a folder picked by its SYSTEM.CNF goes by its name */
        const char *end = base - 1, *s = end;
        while (s > path && s[-1] != '/') --s;
        snprintf(folder, sizeof folder, "%.*s", (int)(end - s), s);
        base = folder;
    }
    switch (code) {
    case XSG_ISO_OK: {
        char sz[32];
        xsg_iso_size_str(info ? info->size : 0, sz, sizeof sz);
        XSG_ISO_SAY(out, len, "Found: %s (%s)", base, sz);
        break;
    }
    case XSG_ISO_NONE: XSG_ISO_SAY(out, len, "No disc image found"); break;
    case XSG_ISO_GONE: XSG_ISO_SAY(out, len, "The disc image is no longer there: %s", path ? path : ""); break;
    case XSG_ISO_UNREADABLE:
        if (info && info->err == ENOENT && strlen(base) > 4 && !strcasecmp(base + strlen(base) - 4, ".cue"))
            XSG_ISO_SAY(out, len, "%s names a .bin file that is not there: keep the two together", base);
        else
            XSG_ISO_SAY(out, len, "Cannot read %s: %s", base, strerror(info ? info->err : EIO));
        break;
    case XSG_ISO_NOT_FILE: XSG_ISO_SAY(out, len, "%s is not a file", base); break;
    case XSG_ISO_NOT_ISO: XSG_ISO_SAY(out, len, "%s is not a disc image", base); break;
    case XSG_ISO_RAW: XSG_ISO_SAY(out, len, "%s has raw CD sectors with no data in them (an audio CD?)", base); break;
    case XSG_ISO_NOT_PS2: XSG_ISO_SAY(out, len, "%s is not a PlayStation 2 disc", base); break;
    case XSG_ISO_WRONG_GAME:
        XSG_ISO_SAY(out, len, "%s is another game, or another release of it (%s)", base, info && info->boot[0] ? info->boot : "no game code");
        break;
    case XSG_ISO_INCOMPLETE:
        XSG_ISO_SAY(out, len, "Part of %s is missing", base);
        break;
    case XSG_ISO_CHD_CD: XSG_ISO_SAY(out, len, "%s is a CHD with no data track: make it again with chdman createdvd", base); break;
    case XSG_ISO_MODIFIED: XSG_ISO_SAY(out, len, "%s is a modified copy of the game (a fan translation or an undub)", base); break;
    case XSG_ISO_OTHER_BUILD: XSG_ISO_SAY(out, len, "%s is another build of the game: its program files are not the US release's", base); break;
    case XSG_ISO_ONE_LAYER:
        XSG_ISO_SAY(out, len, "%s has only the first of the disc's two layers", base);
        break;
    case XSG_ISO_PACKED:
        XSG_ISO_SAY(out, len, "%s is a packed archive (%s), not a disc image", base, info && info->packed ? info->packed : "?");
        break;
    default: XSG_ISO_SAY(out, len, "Unknown problem with %s", base); break;
    }
}

#ifdef __cplusplus
}
#endif

#endif
