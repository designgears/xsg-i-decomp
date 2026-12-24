/*
 * The native PC menu: the Tech Attacks page (src/main/menu_tec.c).  See pm.h.
 *
 * A character has up to 8 Tech Attacks and 6 slots, each a button combination.  Slots 0 and 1 are
 * the HI list, 2..5 the LW list; a slot also takes only Near or only Far techs.  T.Pts raise a
 * tech's level (power), SPEED (LW -> HI, once: it may then go in a HI slot) and WAIT (A9 .. A0,
 * lower recovers faster).
 */
#ifndef XSG_PM_TECH_H
#define XSG_PM_TECH_H

#include "pm.h"

#define PM_TECH_MAX 8           /* techs of a character */
#define PM_TECH_SLOTS 6
#define PM_TECH_ROSTER 10

enum { PM_TECH_NEAR = 0, PM_TECH_LINE = 1, PM_TECH_AIR = 2 };   /* PmTechRow.range */
/* PmTechRow.attr: bits */
enum { PM_TECH_BEAM = 0x01, PM_TECH_SPIRIT = 0x02, PM_TECH_LIGHTNING = 0x04, PM_TECH_FIRE = 0x08, PM_TECH_ICE = 0x10,
       PM_TECH_PIERCE = 0x20, PM_TECH_SLASH = 0x40, PM_TECH_HIT = 0x80 };
enum { PM_TECH_LEVEL = 0, PM_TECH_SPEED = 1, PM_TECH_WAIT = 2 };        /* the three upgrades: PmTechRow.up[] */
/* PmTechUp.state */
enum { PM_TECH_UP_OK = 0, PM_TECH_UP_MAX = 1, PM_TECH_UP_POINTS = 2 };  /* can be bought / complete / too few T.Pts */

typedef struct {
    int32_t now;                /* level 1..50 / speed 0 LW, 1 HI / wait 0..9 (shown as "A2") */
    int32_t next;               /* after one step; == now when complete */
    int32_t cost;               /* T.Pts of that step; 0 when complete */
    int32_t state;              /* PM_TECH_UP_* */
} PmTechUp;

typedef struct {
    int32_t id;                 /* 45..98 */
    char name[PM_NAME];
    char desc[PM_DESC];         /* first line: target / range / type in words */
    int32_t all;                /* hits all enemies (else one) */
    int32_t range;              /* PM_TECH_NEAR / LINE / AIR; LINE and AIR are "Far" */
    int32_t attr;               /* the damage's type, bits; 0: none */
    int32_t power;              /* now; 0: it does no damage (a status effect) */
    int32_t power_next;         /* after one more level; == power when complete */
    int32_t level_max;
    PmTechUp up[3];             /* PM_TECH_LEVEL / SPEED / WAIT */
    int32_t set;                /* the slots it is in: bit n = slot n (one tech may be in several) */
    int32_t fit;                /* the slots it may be put in: bit n = slot n */
    int32_t used;               /* "Times Used" */
    int32_t defeated;           /* "Number Defeated"; "Spirits Absorbed" when `spirits` */
    int32_t spirits;
} PmTechRow;

typedef struct {
    int32_t tech;               /* the tech in it; 0: empty */
    int32_t hi;                 /* takes only techs with SPEED HI (else LW and HI) */
    int32_t far;                /* takes only LINE / AIR techs (else only NEAR ones) */
    int32_t button[2];          /* PM_GLYPH_*, the buttons the list shows; [1] is 0 in a HI slot */
} PmTechSlot;

typedef struct {
    int32_t points;             /* T.Pts */
    int32_t count;              /* rows in tech[] */
    PmTechRow tech[PM_TECH_MAX];        /* the ones the character knows; the others are not shown (as on the PS2) */
    PmTechSlot slot[PM_TECH_SLOTS];
} PmTechChar;

typedef struct {
    int32_t id;
    int32_t ok;                 /* 0: a guest who is listed but "cannot be chosen" (no chars[] entry) */
    int32_t active;             /* in the attack line */
    char name[PM_NAME];
} PmTechMember;

typedef struct {
    int32_t ready;              /* 0: the cost table is not loaded: every cost is 0 and upgrades are denied */
    int32_t members;
    PmTechMember member[PM_TECH_ROSTER];        /* the PS2 page's order: the attack line, then the reserve */
    PmTechChar chars[PM_CHARS];                 /* by party id; filled for the members with ok */
} PmTech;

/* Every op: arg0 = party id.  DENIED when that character is not in the party now; BAD for ids that do not exist. */
enum {
    /* Put a tech in a slot.  arg1: slot 0..5, arg2: tech id.  Replaces the slot's tech; the same one again is OK.
       val[0]: the tech that was there.
       DENIED: not known; the slot is Near and the tech Far, or the reverse; the slot is HI and the tech LW.
       There is no "remove": the PS2 menu cannot empty a slot either. */
    PM_TECH_SET = PM_OP(PM_PAGE_TECH, 1),
    /* Buy one step.  arg1: tech id, arg2: PM_TECH_LEVEL / SPEED / WAIT.
       val[0]: the new value (as PmTechUp.now), val[1]: T.Pts left, val[2]: T.Pts spent.
       DENIED: not known; complete; too few T.Pts. */
    PM_TECH_UPGRADE = PM_OP(PM_PAGE_TECH, 2),
};

#ifdef __cplusplus
static_assert(sizeof(PmTech) % 4 == 0, "");
#else
_Static_assert(sizeof(PmTech) % 4 == 0, "");
void pm_tech_open(void);        /* loads the cost table, once per run: call before the first publish */
void pm_tech_publish(PmTech *out);
int pm_tech_cmd(const PmCmd *c, PmReply *r);
#endif

#endif
