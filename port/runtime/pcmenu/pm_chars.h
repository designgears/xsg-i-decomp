/*
 * The native PC menu: Characters (PM_PAGE_CHARS), which was two entries of the PS2 menu,
 * "Characters" (MenuCharactor(0): status, equipment, T.Pts) and "Battle Formation" (MenuCharactor(1)).
 * Rules: port/docs/spec/chars.md.
 *
 * Characters are named by the game's member id (char_name_6): 1 chaos, 2 KOS-MOS, 3 Shion, 5 Ziggy,
 * 6 MOMO, 7 Jr.  8 to 12 are guests (10 Virgil, 11 Mary, 12 a soldier): only ever in a battle slot, by the story.
 */
#ifndef XSG_PM_CHARS_H
#define XSG_PM_CHARS_H

#include "pm.h"

/* A character's equipment slots */
enum { PM_CHARS_SLOT_WEAPON = 0, PM_CHARS_SLOT_AMMO, PM_CHARS_SLOT_ACC1, PM_CHARS_SLOT_ACC2, PM_CHARS_SLOT_ACC3,
       PM_CHARS_SLOTS };

/* The stats, in the game's order (para_name_4).  T.Pts buy the first PM_CHARS_BUYABLE.  AGL was shown but
   not for sale; the weight (of the body) was computed and never drawn. */
enum { PM_CHARS_HP = 0, PM_CHARS_EP, PM_CHARS_STR, PM_CHARS_VIT, PM_CHARS_EATK, PM_CHARS_EDEF, PM_CHARS_DEX,
       PM_CHARS_EVA, PM_CHARS_AGL, PM_CHARS_WEIGHT, PM_CHARS_STATS, PM_CHARS_BUYABLE = PM_CHARS_AGL };

enum {
    /* Make a character the one shown on the field.  arg0: character.
       Denied: not in the battle line, the leader already, or not allowed at this point of the story. */
    PM_CHARS_LEADER = PM_OP(PM_PAGE_CHARS, 1),

    /* Equip an owned item; what was in the slot goes back to the inventory.  A weapon comes with its standard
       ammunition loaded.  arg0: character, arg1: slot, arg2: packed id (PM_PACK).
       val: see PM_CHARS_V_*.
       Denied: the character is away or a guest, the equipment is taken away by the story, Shion's weapon,
       the slot is not there (ammo), not owned, not for this character / weapon, the same accessory twice, a
       second piece of clothing or headgear. */
    PM_CHARS_EQUIP = PM_OP(PM_PAGE_CHARS, 2),

    /* Take an accessory off.  arg0: character, arg1: slot.  val: PM_CHARS_V_*.
       Denied: the character is away or a guest, a weapon or ammo slot, the slot is empty. */
    PM_CHARS_UNEQUIP = PM_OP(PM_PAGE_CHARS, 3),

    /* What EQUIP (arg2: packed id) or UNEQUIP (arg2: 0) would do; nothing changes.  Same arguments, same
       val[], denied exactly when the real one is (val[] then holds the current stats twice). */
    PM_CHARS_PREVIEW_EQUIP = PM_OP(PM_PAGE_CHARS, 4),

    /* Raise a stat with T.Pts.  arg0: character, arg1: stat (< PM_CHARS_BUYABLE), arg2: steps (>= 1; one step
       is PmCharsStat.step points).  val: PM_CHARS_U_*.
       Denied: away or a guest, the stat is at its cap, more steps than the cap or the T.Pts allow. */
    PM_CHARS_UPGRADE = PM_OP(PM_PAGE_CHARS, 5),

    /* What UPGRADE would cost and give; nothing changes.  Same arguments, val[] and denials. */
    PM_CHARS_PREVIEW_UPGRADE = PM_OP(PM_PAGE_CHARS, 6),

    /* Move a battle member on the 2x3 grid; whoever stands there changes places with him.
       arg0: character, arg1: position 1..6 (PmCharsBattle.pos).  val[0]: who made room, or 0.
       Denied: not in the battle line, guest 11 or 12, in an A.G.W.S., there already, formation locked. */
    PM_CHARS_MOVE = PM_OP(PM_PAGE_CHARS, 7),

    /* Replace a battle member with a reserve, who takes over the position, and the lead if he had it.
       arg0: who leaves, arg1: who comes in.
       Denied: the first is not in the battle line, a guest or locked by the story; the second is not in
       reserve; formation locked. */
    PM_CHARS_SWAP = PM_OP(PM_PAGE_CHARS, 8),
};

/* val[] of EQUIP, UNEQUIP and PREVIEW_EQUIP */
enum {
    PM_CHARS_V_BEFORE = 0,                  /* [PM_CHARS_STATS] the totals before */
    PM_CHARS_V_AFTER = PM_CHARS_STATS,      /* [PM_CHARS_STATS] and after */
    PM_CHARS_V_OFF = 2 * PM_CHARS_STATS,    /* packed id of what came off, or 0 */
    PM_CHARS_V_AMMO,                        /* packed id of the ammo loaded afterwards, or 0 */
    PM_CHARS_V_AMMO_OFF,                    /* packed id of the ammo that was unloaded, or 0 */
};

/* val[] of UPGRADE and PREVIEW_UPGRADE.  When it is denied for the number of steps, everything but
   the "after" values is filled for the current state */
enum {
    PM_CHARS_U_STEPS = 0,
    PM_CHARS_U_COST,                        /* T.Pts for all the steps */
    PM_CHARS_U_TP_BEFORE, PM_CHARS_U_TP_AFTER,
    PM_CHARS_U_OWN_BEFORE, PM_CHARS_U_OWN_AFTER,        /* the character's own value, without equipment */
    PM_CHARS_U_TOTAL_BEFORE, PM_CHARS_U_TOTAL_AFTER,
    PM_CHARS_U_CAP, PM_CHARS_U_CAP_SHOWN,   /* PmCharsStat.cap, .cap_shown */
    PM_CHARS_U_MAX_STEPS,                   /* before the purchase */
    PM_CHARS_U_NEXT_COST,                   /* one more step after these, or -1 at the cap */
};

typedef struct {
    int32_t total;              /* what the game shows and fights with */
    int32_t base;               /* from the character's level */
    int32_t bought;             /* from T.Pts; base + bought is the character's own value */
    int32_t gear;               /* from weapon, ammo, accessories and set skills (can be negative) */
    /* the first PM_CHARS_BUYABLE only: */
    int32_t cap;                /* the highest own value: the best own value of anyone who has joined */
    int32_t cap_shown;          /* cap + gear, as the PS2 page told it */
    int32_t step;               /* what one step adds (the last one stops at the cap): 10 HP, 2 EP, else 1 */
    int32_t cost;               /* T.Pts for the next step, -1 at the cap */
    int32_t cost2;              /* and for the one after it, -1 when the cap comes first */
    int32_t max_steps;          /* how many steps the cap and the T.Pts allow now */
    int32_t max_cost;           /* and what they cost together */
} PmCharsStat;

typedef struct {
    int32_t id;                 /* packed, 0: empty (or, for ammo, there is none) */
    int32_t shown;              /* 0: the character does not have this slot (ammo) */
    int32_t open;               /* can be changed on this page */
    char name[PM_NAME];
    char desc[PM_DESC];
    char note[96];              /* why it is not open */
} PmCharsEquip;

typedef struct {
    int32_t id;                 /* member id; 0: this entry is unused (not joined yet) */
    int32_t listed;             /* the PS2 page listed him: in the battle line, or joined and not away */
    int32_t guest;              /* can only be looked at (stats; no equipment is known) */
    int32_t away;               /* joined, but elsewhere in the story: nothing can be done with him */
    int32_t locked;             /* cannot leave the battle line */
    int32_t battle;             /* 1..3: PmChars.battle[battle - 1]; 0: not in the battle line */
    int32_t leader;             /* the one seen on the field (PmChars.leader) */
    int32_t can_edit;           /* equipment and T.Pts */
    int32_t can_lead;           /* PM_CHARS_LEADER would do it */
    char lead_note[96];         /* why not */

    int32_t level;
    int32_t exp;
    int32_t exp_next;           /* still missing for the next level, -1 at level 99 */
    int32_t exp_level;          /* what this level takes altogether, 0 at level 99 */
    int32_t hp, hp_max, ep, ep_max;
    int32_t tp, etp, sp;        /* T.Pts, E.Pts, S.Pts */
    PmCharsStat stat[PM_CHARS_STATS];
    PmCharsEquip slot[PM_CHARS_SLOTS];
    char name[PM_NAME];
} PmCharsMember;

/* One of the three battle slots */
typedef struct {
    int32_t id;                 /* member id, 0: nobody */
    int32_t agws;               /* the A.G.W.S. id the slot holds instead of the member's, or 0 */
    int32_t pos;                /* 1..6 on the grid, 0: none */
    int32_t row;                /* 0 front, 1 back: (pos - 1) / 3 */
    int32_t lane;               /* 0..2: (pos - 1) % 3; the PS2 page drew 2 at the top */
    int32_t can_move, can_swap; /* PM_CHARS_MOVE, PM_CHARS_SWAP */
    char note[96];              /* why he cannot be replaced */
} PmCharsBattle;

/* An owned weapon, ammunition or accessory of the characters (A.G.W.S. parts are the A.G.W.S. page's) */
typedef struct {
    int32_t id;                 /* packed: PM_CAT_WEAPON, PM_CAT_AMMO, PM_CAT_ACC */
    int32_t owned;              /* in the inventory, not counting what is worn */
    int32_t kind;               /* accessories: 0 clothing (one), 1 headgear (one), 2 anything else */
    int32_t atk, pdef, edef;    /* STR, VIT, EDEF it adds by itself; a weapon that is loaded: with its standard ammo */
    int32_t weapon;             /* ammo: the weapon it is for, packed */
    int32_t ammo;               /* weapon: its standard ammo, packed, or 0 */
    int32_t users;              /* 1 << member id: who can use it at all */
    int32_t can[PM_CHARS];      /* [member id]: 1 << slot where PM_CHARS_EQUIP would do it now */
    char skill[PM_NAME];        /* accessories: the skill it carries, or "" */
    char name[PM_NAME];
    char desc[PM_DESC];
} PmCharsItem;

#define PM_CHARS_MEMBERS 13     /* member[member id] */
#define PM_CHARS_ITEMS 248      /* every character weapon, ammo and accessory there is */

typedef struct {
    int32_t scenario;           /* MenuScenarioNoGet() */
    int32_t stolen;             /* the story took the equipment away: nothing can be equipped, no names */
    int32_t formation_locked;   /* the top menu greyed "Battle Formation" out */
    int32_t costs_ok;           /* 0: the cost table could not be read, no stat can be bought */

    PmCharsMember member[PM_CHARS_MEMBERS];
    PmCharsBattle battle[3];
    int32_t n_order;            /* the PS2 page's order: the battle line, then the reserves */
    int32_t order[PM_CHARS_MEMBERS];
    int32_t n_reserve;          /* who can come in with PM_CHARS_SWAP */
    int32_t reserve[PM_CHARS];
    int32_t leader;             /* member id, 0: nobody of the party */
    int32_t leader_costume;     /* 1, 2: in a costume the story chose; choosing a leader ends it */

    char stat_name[PM_CHARS_STATS][PM_NAME];
    char stat_short[PM_CHARS_STATS][16];

    int32_t n_item;
    PmCharsItem item[PM_CHARS_ITEMS];
} PmChars;

#ifdef __cplusplus
static_assert(sizeof(PmChars) % 4 == 0, "");
#else
_Static_assert(sizeof(PmChars) % 4 == 0, "");
void pm_chars_open(void);       /* at every opening of the menu, before the first publish */
void pm_chars_publish(PmChars *out);
int pm_chars_cmd(const PmCmd *c, PmReply *r);
#endif

#endif
