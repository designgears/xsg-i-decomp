/* What the game's memory held at an unlock, and whether that earns the achievement (port/docs/ACHIEVEMENTS.md) */
#ifndef XSG_ACH_PROOF_H
#define XSG_ACH_PROOF_H

#include "rc_client.h"

/* At the unlock event, for its achievement: a text without spaces, malloc'd.  NULL: it could not be written down. */
char *xsg_ach_proof_make(const rc_client_achievement_t *a);
/* Whether it earns the achievement as the server has it now.  One changed on the server since counts as not earned:
   nothing here could tell it from another achievement's state. */
int xsg_ach_proof_check(const char *proof, const char *definition);

#endif
