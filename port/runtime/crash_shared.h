/*
 * The game stopped (port/runtime/crash.c): what xsg-gpu tells the player then (port/gpu/pcui/page_crash.cpp).
 *
 * The game's fault handler fills it, sets `state` to 1 and waits for xsg-gpu to end; xsg-gpu sees it while it waits for the
 * game's next message, shows its crash screen in place of the game's picture until the player closes it, and ends.  At the
 * end of the header page, after everything else in it.  Only 32-bit fields, as the rest of the block.
 * `why` goes the other way: an xsg-gpu that cannot start (ready = 2) says there why, and the game tells the player
 * (gpu_client.cpp Stop).
 */
#ifndef XSG_CRASH_SHARED_H
#define XSG_CRASH_SHARED_H

#include <stdint.h>

#include "gpu_ipc.h"

enum { GPU_CRASH_NONE = 0,
       GPU_CRASH_STOPPED = 1,   /* the game stopped: the fields hold */
       GPU_CRASH_SHOWN = 2 };   /* xsg-gpu has the screen up: the game waits for it to end */
typedef struct {
    volatile uint32_t state;
    int32_t sig;                /* Linux's number (11 a memory fault) */
    uint32_t vblank;
    int32_t save_kind;          /* the newest save: PM_SAVE_MANUAL.. (pm_save.h), 0 none */
    uint32_t save_age;          /* seconds from it to the stop */
    uint32_t pad[11];
    char save_name[64];         /* the player's name for a manual save, "" */
    char save_place[64];        /* where it was made, "" */
    char where[128];            /* the room and scene, for the small print: "cf0210, scene ev1010" */
    char build[64];             /* the build id the report gives */
    char report[1024];          /* the report's path, "" when it could not be written */
    char why[512];              /* xsg-gpu could not start: why, in the player's words (no Vulkan driver, ...), "" */
} GpuCrash;

#define XSG_GPU_CRASH_OFF (XSG_GPU_HDR - 2048u)

#ifdef __cplusplus
static_assert(sizeof(GpuCrash) <= 2048, "crash block");
#else
_Static_assert(sizeof(GpuCrash) <= 2048, "crash block");
#endif

#endif
