/*
 * RetroAchievements (port/docs/ACHIEVEMENTS.md): what the game's client (runtime/achievements.c) and xsg-gpu
 * (gpu/pcui/ach_*.cpp) share, at XSG_GPU_ACH_OFF of the shared memory.
 *
 * The client runs in the game process, which reads the memory where it is; xsg-gpu does the network and the
 * pictures, so the game process never opens a connection.  Only 32-bit fields: the layout is the same in the
 * 32-bit game and the 64-bit renderer.
 *
 *   state    written by the game, seqlock (seq odd while it writes): what the pages and notices show
 *   cmd      written by xsg-gpu: log in, log out.  The game answers with state.cmd_done = cmd.seq and wipes the password
 *   notice   a ring written by the game: unlocks and messages, notice_w counts them
 *   slot     the HTTP requests: the game fills a FREE one and makes it ASKED, xsg-gpu takes it (BUSY), answers (DONE),
 *            the game reads the answer, wipes what was posted and frees it
 */
#ifndef XSG_ACH_SHARED_H
#define XSG_ACH_SHARED_H

#include <stdint.h>

#include "gpu_ipc.h"

#define ACH_ROWS 256
#define ACH_NOTICES 8
#define ACH_SLOTS 4
#define ACH_URL 1024
#define ACH_POST 6144
#define ACH_BODY (320u << 10)
#define ACH_PIC 256

enum {
    ACH_ST_OFF = 0,        /* achievements.enabled is off */
    ACH_ST_LOGIN,          /* on, nobody logged in */
    ACH_ST_LOGGING_IN,
    ACH_ST_READY,          /* logged in, no game loaded yet */
    ACH_ST_LOADING,        /* the disc's set is being fetched */
    ACH_ST_NO_SET,         /* the server knows no achievements for this disc */
    ACH_ST_ACTIVE,         /* the set is loaded */
    ACH_ST_OFFLINE,        /* the server could not be reached; message says what failed */
};
enum { ACH_IDLE_RUNS = 0, ACH_IDLE_TITLE, ACH_IDLE_THEATER, ACH_IDLE_TEST,
       ACH_IDLE_CHEATS, ACH_IDLE_RANDOM, ACH_IDLE_NGPLUS, ACH_IDLE_EASY };   /* from CHEATS on: a game the set's unlocks are not for */
enum { ACH_ROW_LOCKED = 0, ACH_ROW_UNLOCKED, ACH_ROW_UNSUPPORTED };
enum { ACH_CMD_LOGIN = 1, ACH_CMD_LOGOUT };
enum { ACH_NOTE_UNLOCK = 1, ACH_NOTE_MASTERY, ACH_NOTE_INFO, ACH_NOTE_ERROR };
enum { ACH_SLOT_FREE = 0, ACH_SLOT_ASKED, ACH_SLOT_BUSY, ACH_SLOT_DONE };

typedef struct {
    uint32_t id, points, state, type;   /* state: ACH_ROW_*; type: rc_client's (0 standard, 1 missable, 2 progression, 3 win) */
    uint32_t unlocked_at;               /* seconds since 1970, 0: not unlocked */
    int32_t permille;                   /* how far a measured one has come, -1: not measured */
    char title[128];
    char text[256];
    char progress[24];
    char badge[ACH_PIC];                /* the picture's URL, unlocked and locked */
    char badge_locked[ACH_PIC];
} AchRow;

typedef struct {
    volatile uint32_t seq;
    uint32_t status, idle;              /* ACH_ST_*, ACH_IDLE_* */
    uint32_t cmd_done;
    uint32_t total, unlocked, unsupported, points, points_unlocked;
    uint32_t score;                     /* the user's casual points */
    uint32_t pending;                   /* unlocks not yet sent */
    uint32_t pad[5];
    char user[64];
    char game[128];
    char hash[36];
    char message[256];                  /* the last error, or what is happening */
    char presence[256];
    uint32_t rows;
    AchRow row[ACH_ROWS];
} AchState;

typedef struct {
    volatile uint32_t seq;              /* bumped after the rest is written */
    uint32_t op;                        /* ACH_CMD_* */
    char user[64];
    char pass[256];
} AchCmd;

typedef struct {
    uint32_t kind, points;              /* ACH_NOTE_* */
    char title[128];
    char text[256];
    char badge[ACH_PIC];
} AchNotice;

typedef struct {
    volatile uint32_t state;            /* ACH_SLOT_* */
    uint32_t serial;
    int32_t status;                     /* the HTTP status; 0: no answer (no connection, refused, timed out) */
    uint32_t len;                       /* the body's bytes; > ACH_BODY: too large, dropped */
    uint32_t post_len;
    uint32_t pad[3];
    char url[ACH_URL];
    char type[64];                      /* the post's Content-Type, "" for a GET */
    char post[ACH_POST];
    char body[ACH_BODY];
} AchSlot;

typedef struct {
    char clause[64];                    /* rcheevos' part of the User-Agent; xsg-gpu puts the port's name before it (ach_net.cpp) */
    char host[256];                     /* the server, "" the real one (achievements.host) */
    AchState state;
    AchCmd cmd;
    volatile uint32_t notice_w;
    AchNotice notice[ACH_NOTICES];
    AchSlot slot[ACH_SLOTS];
} AchShared;

#ifdef __cplusplus
static_assert(sizeof(AchShared) <= XSG_GPU_ACH, "AchShared outgrew its block");
#endif

#endif
