/*
 * A disc image read by byte offset: a plain image (.iso / .bin / .img with 2048-byte sectors) or a
 * CHD made with `chdman createdvd` (MAME's compressed format, issue #7).  Shared by the game
 * (disc.c, 32-bit) and xsg-gpu's setup screen (xsg_iso_check.h, 64-bit).  Thread-safe.
 */
#ifndef XSG_IMAGE_H
#define XSG_IMAGE_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct XsgImage XsgImage;

/* NULL on failure, with *err an errno value (EINVAL: a CHD that is not a DVD image). */
XsgImage* xsg_image_open(const char* path, int* err);
/* 0 when all n bytes at `off` were read. */
int xsg_image_read(XsgImage* im, long long off, void* buf, size_t n);
/* The disc's size in bytes (a CHD's uncompressed size). */
long long xsg_image_size(const XsgImage* im);
int xsg_image_is_chd(const XsgImage* im);
void xsg_image_close(XsgImage* im);

#ifdef __cplusplus
}
#endif

#endif
