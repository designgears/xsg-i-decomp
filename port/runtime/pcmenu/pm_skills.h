/*
 * The native PC menu: the Skills page (src/main/menu_skill.c).  See pm.h.
 *
 * A character extracts the skill of an accessory in the inventory with S.Pts (the accessory is kept),
 * and sets up to three extracted skills.  S.Pts spent this way also raise the skill level (1..5),
 * which limits what can be extracted.
 */
#ifndef XSG_PM_SKILLS_H
#define XSG_PM_SKILLS_H

#include "pm.h"

#define PM_SKILLS_MAX 67        /* skill ids 1..67 */
#define PM_SKILLS_SOURCES 128   /* accessory ids 1..128: the characters' (129..180 are A.G.W.S. parts) */
#define PM_SKILLS_SLOTS 3
#define PM_SKILLS_ROSTER 10

/* PmSkillsSource.state[]: why a character cannot extract it */
enum { PM_SKILLS_OK = 0, PM_SKILLS_KNOWN = 1 /* already extracted */, PM_SKILLS_LEVEL = 2 /* skill level too low */,
       PM_SKILLS_POINTS = 3 /* too few S.Pts */ };
/* PmSkillsSource.kind: the PS2 list's three tabs */
enum { PM_SKILLS_BODY = 0, PM_SKILLS_HEAD = 1, PM_SKILLS_OTHER = 2 };

typedef struct {
    char name[PM_NAME];         /* "" for a skill that nobody has and no owned accessory holds */
    char desc[PM_DESC];
} PmSkillsText;

/* An accessory in the inventory that holds a skill.  Several can hold the same one, at different prices. */
typedef struct {
    int32_t acc;                /* accessory id */
    int32_t count;              /* in the inventory (equipped ones do not count, and cannot be used) */
    int32_t kind;               /* PM_SKILLS_BODY / HEAD / OTHER */
    int32_t skill;
    int32_t level;              /* the skill level it needs */
    int32_t cost;               /* S.Pts */
    int32_t state[PM_CHARS];    /* by party id: PM_SKILLS_OK / KNOWN / LEVEL / POINTS */
    char name[PM_NAME];         /* the accessory's */
} PmSkillsSource;

typedef struct {
    int32_t level;              /* S.Lv 1..5 */
    int32_t next;               /* S.Pts still to spend for the next level; 0 at level 5 */
    int32_t next_total;         /* what that level takes in all (progress = next_total - next); 0 at level 5 */
    int32_t points;             /* S.Pts */
    int32_t set[PM_SKILLS_SLOTS];               /* skill ids; 0: an empty slot (there can be holes) */
    int32_t known[PM_SKILLS_MAX + 1];           /* by skill id: extracted */
} PmSkillsChar;

typedef struct {
    int32_t id;
    int32_t ok;                 /* 0: a guest who is listed but "cannot be selected" (no chars[] entry) */
    int32_t active;             /* in the attack line */
    char name[PM_NAME];
} PmSkillsMember;

typedef struct {
    int32_t ready;              /* 0: the cost table is not loaded: levels and costs are 0, extracting is denied */
    int32_t stolen;             /* the party's equipment is taken (a story flag): no accessory is listed */
    int32_t members;
    PmSkillsMember member[PM_SKILLS_ROSTER];    /* the PS2 page's order: the attack line, then the reserve */
    PmSkillsChar chars[PM_CHARS];               /* by party id; filled for the members with ok */
    int32_t sources;
    PmSkillsSource source[PM_SKILLS_SOURCES];
    PmSkillsText skill[PM_SKILLS_MAX + 1];      /* by skill id */
} PmSkills;

/* Every op: arg0 = party id.  DENIED when that character is not in the party now; BAD for ids that do not exist. */
enum {
    /* Extract the skill of an accessory.  arg1: accessory id.  The accessory stays in the inventory.
       val[0]: S.Pts left, val[1]: the skill level now, val[2]: 1 when it went up, val[3]: the skill.
       DENIED: none in the inventory (or the equipment is stolen); it holds no skill; already extracted; skill level
       too low; too few S.Pts. */
    PM_SKILLS_EXTRACT = PM_OP(PM_PAGE_SKILLS, 1),
    /* Set a skill.  arg1: skill id, arg2: slot 0..2, or -1 for the first empty one (what the PS2 page did).
       A named slot's old skill comes out; if the skill was in another slot, the two change places.
       val[0]: the slot, val[1..4]: HP, max HP, EP, max EP now.
       DENIED: not extracted; with -1: already set, or no empty slot. */
    PM_SKILLS_SET = PM_OP(PM_PAGE_SKILLS, 2),
    /* Empty a slot.  arg1: slot 0..2.  val: as PM_SKILLS_SET (HP and EP above a lowered maximum are lost).
       DENIED: already empty. */
    PM_SKILLS_REMOVE = PM_OP(PM_PAGE_SKILLS, 3),
};

#ifdef __cplusplus
static_assert(sizeof(PmSkills) % 4 == 0, "");
#else
_Static_assert(sizeof(PmSkills) % 4 == 0, "");
void pm_skills_open(void);      /* loads the cost table, once per run: call before the first publish */
void pm_skills_publish(PmSkills *out);
int pm_skills_cmd(const PmCmd *c, PmReply *r);
#endif

#endif
