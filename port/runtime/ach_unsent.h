/* The achievements unlocked but not yet taken by the server, kept on disk until they are (port/docs/ACHIEVEMENTS.md) */
#ifndef XSG_ACH_UNSENT_H
#define XSG_ACH_UNSENT_H

#include <stdint.h>

typedef struct {
    uint32_t id;
    int64_t when;               /* the clock (time()) at the unlock */
    char hash[33];              /* the disc's, as the server knows it */
    char *proof;                /* the game's state then (ach_proof.h) */
} AchUnsent;

/* What `user` still has to send to `host`, from the file at `path`, signed with `token`.  Again with another token (the
   old one was refused, the player logged in anew): what is here already stays, signed with the new one.
   0: the file was changed by someone else than the game, and is gone. */
int xsg_ach_unsent_open(const char *path, const char *host, const char *user, const char *token);
void xsg_ach_unsent_close(void);                /* forgets; the file stays */
int xsg_ach_unsent_n(void);
const AchUnsent *xsg_ach_unsent(int i);
/* Now; the file is written at once.  `proof` (malloc'd) is this one's from here on. */
void xsg_ach_unsent_add(uint32_t id, const char *hash, char *proof);
int xsg_ach_unsent_drop(uint32_t id);           /* answered by the server, or not earned; 0: it was not here */

#endif
