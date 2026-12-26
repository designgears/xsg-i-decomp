/*
 * A folder holding the disc's files (copied off the disc, or both layers of an image unpacked), read as if it
 * were the disc: xsg_image_dir.c lays out an ISO9660 volume over the files, so everything that reads sectors
 * (the game, the checks, the mods) needs nothing of its own.  Used only by xsg_image.c.
 */
#ifndef XSG_IMAGE_DIR_H
#define XSG_IMAGE_DIR_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct XsgDir XsgDir;

/* NULL on failure, with *err an errno value (ENOENT: no SYSTEM.CNF in it). */
XsgDir* xsg_dir_open(const char* path, int* err);
long long xsg_dir_size(const XsgDir* d);
/* 0 when all n bytes at `off` were read; called under the image's lock. */
int xsg_dir_read(XsgDir* d, long long off, void* buf, size_t n);
void xsg_dir_close(XsgDir* d);

/* xsg_image.c: a whole read at an offset of an open file, and a file's size */
int xsg_image_file_read(int fd, long long off, void* buf, size_t n);
long long xsg_image_file_size(int fd);

#ifdef __cplusplus
}
#endif

#endif
