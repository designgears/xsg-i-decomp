/* The achievements' progress kept beside a save (SAVE.rach) or before a fight, put back into the client. */
#ifndef XSG_ACH_PROGRESS_H
#define XSG_ACH_PROGRESS_H
#include <stddef.h>
#include <stdint.h>
#include "rc_client.h"

/* Puts back n bytes that rc_client_serialize_progress_sized wrote, or that a save file claims it wrote; anything that
   is not laid out as rcheevos writes it starts the progress over, as no progress (b NULL) does.  RC_OK when put back,
   or when b is NULL. */
int xsg_ach_progress_put(rc_client_t *c, const uint8_t *b, size_t n);

#endif
