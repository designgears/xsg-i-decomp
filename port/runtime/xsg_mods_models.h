/*
 * Mods' models from glTF, game side (port/runtime/mods_models.c, port/docs/MODS.md "Models"): a mod's
 * models/<path>.glb (or files/<path>.glb) stands for the disc's <path>.lex; the game makes it into its own files
 * as it first loads the model and keeps them in the cache folder.
 *
 * Threads: the game's (the loader's, where xsg_mod_open is asked); a worker of its own does the conversions.
 */
#ifndef XSG_MODS_MODELS_H
#define XSG_MODS_MODELS_H

#include <stddef.h>

/* After a change of the mods (xsg_mod_refresh): which .glb stand for which of the disc's models, read with the
 * disc's files they are made from; what the cache does not have yet starts being made at once. */
void xsg_mods_models_scan(void);

/* name as under files/ ("char\\pc\\shion4.lex"): 1 when a mod's .glb makes it (its .lex, its .xtx, a fight's pack
 * holding them), with the file to hand the game in file and what it is made of in from (for the log); it waits for
 * the conversion, with a word on screen after a second.  0 otherwise, also when the conversion failed (the disc's
 * is used; the log and the Mods page say why).  Without such a mod one compare. */
int xsg_mods_models_file(const char *name, char *file, size_t size, char *from, size_t from_size);

/* The k-th of the made files that go with name, its own among them: a body's and its faces' .lex and .xtx, and those of the
 * other bodies the faces are shown on.  1 with the file, "" where the disc's is used; 0 past the last. */
int xsg_mods_models_with(const char *name, int k, char *file, size_t size);

#endif
