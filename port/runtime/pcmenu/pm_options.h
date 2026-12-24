/*
 * The native PC menu: the Game Options page (src/main/menu_system.c) and the top menu's own data
 * (src/main/menu_top_command_check.c).  See pm.h.
 *
 * The options here are the game's: they live in SaveData, so each save has its own.  The port's own
 * settings (xsg_settings_table.h, settings.ini) are not part of this.
 */
#ifndef XSG_PM_OPTIONS_H
#define XSG_PM_OPTIONS_H

#include "pm.h"

/* The options, in the PS2 page's order.  Its seventh row, "Default", is PM_OPTIONS_DEFAULTS. */
enum { PM_OPT_SOUND = 0,        /* Stereo / Mono.  SaveData + 0x28: 1 stereo, 0 mono */
       PM_OPT_CURSOR = 1,       /* On / Off.  + 0x44: 0 on, 1 off */
       PM_OPT_VIBRATION = 2,    /* On / Off.  + 0x3C: 0 on, 1 off */
       PM_OPT_RADAR = 3,        /* On / Off.  + 0x100A6 (party data + 0x2E): 1 on, 0 off */
       PM_OPT_SCREEN = 4,       /* the picture's position on the TV, x and y.  + 0x30, + 0x32: shorts */
       PM_OPT_HDD = 5,          /* On / Off.  + 0x40: 0 on, 1 off.  The US game never shows this row */
       PM_OPT_COUNT = 6 };

/* PmOption.pc: does it still mean something in the port? */
enum { PM_OPT_PC_WORKS = 0,     /* works as on the PS2, and the port has no setting of its own for it */
       PM_OPT_PC_UI = 1,        /* only the PS2 menus read it: it means what the new UI makes of it */
       PM_OPT_PC_NOTHING = 2 }; /* stored in the save, without any effect here: hide it */

typedef struct {
    int32_t id;                 /* PM_OPT_* */
    char name[PM_NAME];
    char help[PM_DESC];
    int32_t choices;            /* 2; 0 for PM_OPT_SCREEN */
    char choice[2][PM_NAME];
    int32_t value;              /* the choice's index (not the byte in SaveData) */
    int32_t standard;           /* the choice PM_OPTIONS_DEFAULTS sets */
    int32_t offset;             /* where it is in SaveData */
    int32_t available;          /* 0: cannot be changed (no hard disk drive) */
    int32_t pc;                 /* PM_OPT_PC_* */
} PmOption;

#define PM_SCREEN_MAX 20        /* the picture's position: -20 .. 20; a step is 5 dots in x, one line in y */

/* The top menu's rows, in its order */
enum { PM_TOP_ITEMS = 0, PM_TOP_ETHER, PM_TOP_TECH, PM_TOP_SKILLS, PM_TOP_CHARS, PM_TOP_AGWS, PM_TOP_FORMATION,
       PM_TOP_UMN, PM_TOP_OPTIONS, PM_TOP_COUNT };

typedef struct {
    int32_t page;               /* PM_PAGE_*; the formation is PM_PAGE_CHARS, as on the PS2 */
    char name[PM_NAME];
    char help[PM_DESC];
    int32_t locked;             /* it cannot be opened now */
    char why[PM_MSG];           /* a sentence for the player; "" when open */
} PmTopRow;

typedef struct {
    PmOption option[PM_OPT_COUNT];      /* [PM_OPT_*] */
    char defaults_name[PM_NAME];        /* the row "Default" */
    char defaults_help[PM_DESC];
    int32_t screen_x, screen_y;

    PmTopRow top[PM_TOP_COUNT];         /* [PM_TOP_*] */
    int32_t scenario;           /* the story's progress (MenuScenarioNoGet) */
    int32_t map;                /* the map the party is on */
    char place[PM_NAME];        /* its name, only for the maps with a save point (the game names no others): */
    char area[PM_NAME];         /* "Woglinde" / "ComCtr"; "" elsewhere */
    int32_t play_seconds;       /* the play time, at most 99:59:59 */
    int32_t money;
} PmOptions;

enum {
    /* arg0: PM_OPT_*, arg1: the choice's index 0 / 1.  Applies at once; val[0]: the choice now.  Turning the
       vibration on gives a short buzz, as on the PS2.
       DENIED: PM_OPT_HDD (there is no hard disk drive).  BAD: PM_OPT_SCREEN (the next op), another id or choice. */
    PM_OPTIONS_SET = PM_OP(PM_PAGE_OPTIONS, 1),
    /* arg0: x, arg1: y; each is limited to +-PM_SCREEN_MAX, as on the PS2.  val[0], val[1]: x and y now.  Never denied. */
    PM_OPTIONS_SCREEN = PM_OP(PM_PAGE_OPTIONS, 2),
    /* All options back to the standard ones.  The PS2 page asked " Proceed?" first: the UI's.  Never denied. */
    PM_OPTIONS_DEFAULTS = PM_OP(PM_PAGE_OPTIONS, 3),
};

#ifdef __cplusplus
static_assert(sizeof(PmOptions) % 4 == 0, "");
#else
_Static_assert(sizeof(PmOptions) % 4 == 0, "");
void pm_options_open(void);     /* loads the place names, once per run: call before the first publish */
void pm_options_publish(PmOptions *out);
int pm_options_cmd(const PmCmd *c, PmReply *r);
/* For the other pages: why the top menu's row (PM_TOP_*) is locked, 0 when it is open. */
const char *pm_top_locked(int row);
#endif

#endif
