/*
 * A disc image read by byte offset, always as 2048-byte sectors: a plain image (.iso / .bin / .img with
 * 2048-byte sectors), raw 2352- or 2448-byte sectors (.bin, alone or named by a .cue), a CHD (`chdman
 * createdvd`, MAME's compressed format, issue #7, or `createcd`), a CSO (v1, v2) or ZSO, or a folder of the
 * disc's files (xsg_image_dir.h).  Shared by the game (disc.c) and xsg-gpu's setup screen (xsg_iso_check.h).
 * Thread-safe.
 */
#ifndef XSG_IMAGE_H
#define XSG_IMAGE_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct XsgImage XsgImage;

/* NULL on failure, with *err an errno value (EINVAL: a CHD without a data track or 2048-byte units).
   path may also be a .cue, a folder, or the SYSTEM.CNF in a folder (then the folder is the disc). */
XsgImage* xsg_image_open(const char* path, int* err);
/* 0 when all n bytes at `off` were read. */
int xsg_image_read(XsgImage* im, long long off, void* buf, size_t n);
/* The disc's size in bytes (a CHD's uncompressed size). */
long long xsg_image_size(const XsgImage* im);
/* "" for a plain image, else what it is, for the log: "CHD", "ZSO", "folder", ... */
const char* xsg_image_kind(const XsgImage* im);
void xsg_image_close(XsgImage* im);

#ifdef __cplusplus
}
#endif

#endif
