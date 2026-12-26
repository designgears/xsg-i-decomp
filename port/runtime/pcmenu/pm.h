/*
 * The native PC menu: the contract between the game (32-bit, C) and xsg-gpu (64-bit, C++).
 *
 * The PS2 menus (src/main/menu_*.c, file.c) are not run.  While one of the game's menus would be
 * open, the game sits in PmRun() (pm_core.c): it publishes a semantic snapshot of its state here,
 * and executes the commands xsg-gpu's own UI (port/gpu/pcui/) sends.  Layout, navigation, sorting,
 * mouse and animation are all xsg-gpu's; rules and data are all the game's: every command is
 * checked and applied by the game's own rule functions, never by the UI.
 *
 *   PmState   game -> UI   the snapshot, seqlocked; republished after every command and when stale
 *   PmCmd     UI -> game   a ring of commands, run in order, once each
 *   PmReply   game -> UI   the answer to command `seq`: a PmCode, a message for the player, values
 *
 * Only int32_t / uint32_t, char arrays and nested structs of them: the same layout in an i386 and
 * an x86-64 process.  No pointers, no 64-bit members, no enums as members.
 *
 * Text: PM_TEXT fields are UTF-8, already converted by pm_text() (pm_common.c).  '\n' breaks a line.
 * A button in a text is one private-use character, PM_GLYPH_* below, drawn as the prompt for the
 * device in use.
 */
#ifndef XSG_PM_H
#define XSG_PM_H

#include <stdint.h>

#define PM_NAME 48
#define PM_DESC 256
#define PM_MSG 256

/* U+E000 + these, as UTF-8 in texts: the PS2 buttons a text names */
enum { PM_GLYPH_CIRCLE = 0xE001, PM_GLYPH_CROSS, PM_GLYPH_SQUARE, PM_GLYPH_TRIANGLE, PM_GLYPH_L1, PM_GLYPH_R1,
       PM_GLYPH_L2, PM_GLYPH_R2, PM_GLYPH_START, PM_GLYPH_SELECT, PM_GLYPH_UP, PM_GLYPH_DOWN, PM_GLYPH_LEFT,
       PM_GLYPH_RIGHT, PM_GLYPH_DPAD, PM_GLYPH_LSTICK, PM_GLYPH_RSTICK,
       /* what else the battle's texts show: the event slot's pictures, the enemies' types as words and as letters, a sign */
       PM_GLYPH_SLOT_NONE, PM_GLYPH_SLOT_CRITICAL, PM_GLYPH_SLOT_BOOST, PM_GLYPH_SLOT_POINTS, PM_GLYPH_BIO, PM_GLYPH_MECH,
       PM_GLYPH_GNOSIS, PM_GLYPH_BIO1, PM_GLYPH_MECH1, PM_GLYPH_GNOSIS1, PM_GLYPH_MALE, PM_GLYPH_LAST = PM_GLYPH_MALE };

/* What a command answered.  DENIED: a game rule refused it; msg says why, in a short sentence for the
   player.  BAD: the UI asked for something that does not exist (a bug); nothing was changed. */
enum { PM_OK = 0, PM_DENIED = 1, PM_BAD = 2 };

/* Which PS2 menu the game would have opened (PmState.screen) */
enum { PM_SCREEN_NONE = 0, PM_SCREEN_CAMP = 1, PM_SCREEN_SHOP = 2, PM_SCREEN_SAVE = 3, PM_SCREEN_LOAD = 4,
       PM_SCREEN_MAIL = 5 /* the story opens the U.M.N. mail (UmnMailMain) */,
       PM_SCREEN_SYSTEM = 6 /* none of the PS2's: settings and quitting over the game, held still (pm_system.c); PmCore.arg:
                               1 while a game runs, 2 a scene of the Theater, 0 at the title.  Only the core, the options and the cheats pages' ops work */,
       PM_SCREEN_THEATER = 7 /* none of the PS2's: the story's scenes once more, from the title (pm_theater.h) */,
       PM_SCREEN_NEWGAME = 8 /* none of the PS2's: the title's New game, its difficulty and New Game+ (pm_newgame.h) */ };

/* A command's op: PM_OP(page, n).  Each page owns its range and declares its ops in its own header. */
#define PM_OP(page, n) ((page) * 100 + (n))
enum { PM_PAGE_CORE = 0, PM_PAGE_ITEMS, PM_PAGE_ETHER, PM_PAGE_TECH, PM_PAGE_SKILLS, PM_PAGE_CHARS, PM_PAGE_AGWS,
       PM_PAGE_OPTIONS, PM_PAGE_SHOP, PM_PAGE_SAVE, PM_PAGE_UMN, PM_PAGE_THEATER, PM_PAGE_PROGRESS, PM_PAGE_LOG, PM_PAGE_CHEATS, PM_PAGE_NEWGAME, PM_PAGE_BOOK, PM_PAGE_MIX, PM_PAGE_MUSIC, PM_PAGE_HELP, PM_PAGE_COUNT };
enum {
    PM_CORE_CLOSE = PM_OP(PM_PAGE_CORE, 1),     /* leave the menu, back to the game */
    PM_CORE_SFX = PM_OP(PM_PAGE_CORE, 2),       /* arg0: a sound (PM_SFX_*); no snapshot is republished */
    PM_CORE_REFRESH = PM_OP(PM_PAGE_CORE, 3),   /* republish the snapshot */
    PM_CORE_TITLE = PM_OP(PM_PAGE_CORE, 4),     /* back to the title, without saving: the game's soft reset, once the
                                                   menu has closed.  DENIED at the title */
};
/* PM_CORE_SFX: the game's own menu sounds (xglSoundEffectNormalID) */
enum { PM_SFX_OK = 1, PM_SFX_BACK = 2, PM_SFX_MOVE = 3, PM_SFX_DENY = 5 };

#define PM_ARGS 8
#define PM_VALS 24
typedef struct {
    uint32_t seq;               /* 1, 2, 3, ... */
    int32_t op;
    int32_t arg[PM_ARGS];
    char text[PM_NAME];         /* a name typed by the player (A.G.W.S. names, save names), UTF-8 */
} PmCmd;
typedef struct {
    uint32_t seq;               /* the command it answers */
    int32_t code;               /* PM_OK / PM_DENIED / PM_BAD */
    int32_t val[PM_VALS];       /* the op's own results (e.g. a stat preview) */
    char msg[PM_MSG];
} PmReply;

/* An inventory category, as the game's packed ids have it (category << 16 | id; menu_1.c MenuTextGet) */
enum { PM_CAT_ITEM = 1, PM_CAT_KEY = 2, PM_CAT_WEAPON = 3, PM_CAT_AMMO = 4, PM_CAT_ACC = 5, PM_CAT_CHAR = 6,
       PM_CAT_AGWS = 7, PM_CAT_SKILL = 8, PM_CAT_ETHER = 9, PM_CAT_TECH = 10, PM_CAT_FRAME = 11, PM_CAT_ENGINE = 12 };
/* What a thing is at a glance, for its icon (pm_look()); 0: its category says it all */
enum { PM_LOOK_NONE = 0, PM_LOOK_HEAL, PM_LOOK_EP, PM_LOOK_HEAL_EP, PM_LOOK_POINTS, PM_LOOK_REPAIR, PM_LOOK_BATTLE, PM_LOOK_THING,
       PM_LOOK_BODY, PM_LOOK_HEAD, PM_LOOK_TRINKET, PM_LOOK_PART };
#define PM_PACK(cat, id) ((int32_t)(cat) << 16 | (int32_t)(id))
#define PM_CAT_OF(packed) ((packed) >> 16)
#define PM_ID_OF(packed) ((packed) & 0xffff)

/* Party ids (the game's): 1 chaos, 2 KOS-MOS, 3 Shion, 4 (unused), 5 Ziggy, 6 MOMO, 7 Jr.; 17..32 A.G.W.S. */
#define PM_CHARS 8              /* chars[1..7] */
#define PM_AGWS 16              /* agws[0..15]: ids 17..32 */

#endif
