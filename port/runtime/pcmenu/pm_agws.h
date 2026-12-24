/*
 * The native PC menu: the A.G.W.S. page (src/main/menu_agws_para_set.c).  See pm.h.
 *
 * An A.G.W.S. has three weapon slots and three accessory slots.  A weapon slot is not a place on the
 * machine: when a weapon is equipped the player also picks its mount position (PM_AGWS_POS_*), one that
 * no other slot uses.  Weapons have a load (1 or 2) against the machine's capacity (3; 2 for the AG-05),
 * and some block other positions.  Frame and engine are shown here but change only in the shop.
 *
 * The game has no renaming of an A.G.W.S. (nothing stores a name): PmCmd.text is not used.
 */
#ifndef XSG_PM_AGWS_H
#define XSG_PM_AGWS_H

#include "pm.h"

#define PM_AGWS_SLOTS 3
#define PM_AGWS_WEAPONS 45      /* weapon ids 70..114 */
#define PM_AGWS_AMMO 115        /* ammo ids 64..178 */
#define PM_AGWS_ACCS 52         /* accessory ids 129..180 */
#define PM_AGWS_PILOTS 7

/* Mount positions.  The PS2 page offers 1..5; no weapon mounts on the L. Alt. */
enum { PM_AGWS_POS_NONE = 0, PM_AGWS_POS_R_ARM = 1, PM_AGWS_POS_L_ARM = 2, PM_AGWS_POS_R_SHOULDER = 3,
       PM_AGWS_POS_L_SHOULDER = 4, PM_AGWS_POS_R_ALT = 5, PM_AGWS_POS_L_ALT = 6, PM_AGWS_POS_COUNT = 7 };

/* The stats.  The PS2 page shows the first six (its labels in brackets); the last four come from the pilot
   and are 0 without one. */
enum { PM_AGWS_HP = 0,          /* maximum HP, frame included [FHP] */
       PM_AGWS_POW,             /* attack: the engine + all three weapons [DPOW] */
       PM_AGWS_ARM,             /* armor [PARM] */
       PM_AGWS_EARM,            /* ether armor [EARM] */
       PM_AGWS_AGL,             /* agility [AGL]: the only one that sets how often it acts */
       PM_AGWS_WAGL,            /* the sum of the weapons' WAGL [WAGL]: shown only, no limit, battle never reads it */
       PM_AGWS_EP,              /* maximum EP */
       PM_AGWS_EATK,            /* ether attack */
       PM_AGWS_DEX,             /* dexterity */
       PM_AGWS_EVA,             /* evasion */
       PM_AGWS_STATS };

/* The PS2 page's sounds for its changes (xglSoundEffectNormalID), for PM_CORE_SFX */
enum { PM_AGWS_SFX_EQUIP = 0x10, PM_AGWS_SFX_UNEQUIP = 0x11, PM_AGWS_SFX_ASSIGN = 0x12, PM_AGWS_SFX_REMOVE = 0x13 };

typedef struct {
    int32_t weapon;             /* the weapon's id as PmAgwsWeapon has it; 0: empty */
    char name[PM_NAME];
    char desc[PM_DESC];
    int32_t position;           /* PM_AGWS_POS_* */
    int32_t positions;          /* where this slot may mount something: bit PM_AGWS_POS_* (free of the other slots) */
    int32_t attack;             /* what it adds to PM_AGWS_POW */
    int32_t armor;              /* ... to PM_AGWS_ARM */
    int32_t wagl;               /* ... to PM_AGWS_WAGL */
    int32_t load;               /* 1 or 2, of PmAgwsUnit.capacity */
    int32_t takes_ammo;         /* its ammo is shown and can be changed */
    int32_t ammo;               /* the loaded ammo's id; 0: none */
    char ammo_name[PM_NAME];
    char ammo_desc[PM_DESC];
    int32_t ammo_standard;      /* it is the weapon's own ammo: free, never used up */
} PmAgwsSlot;

typedef struct {
    int32_t id;                 /* 0: empty */
    char name[PM_NAME];
    char desc[PM_DESC];
} PmAgwsFitted;

typedef struct {
    int32_t id;                 /* 17..32 */
    int32_t owned;              /* 0: everything below is empty */
    int32_t fixed;              /* story machines (VX-9000, VX-20000): can be viewed, nothing can be changed */
    char name[PM_NAME];
    int32_t hp;                 /* now; the maximum is stat[PM_AGWS_HP] */
    int32_t ep;                 /* the pilot's */
    int32_t stat[PM_AGWS_STATS];
    int32_t pilot;              /* party id, 0: none */
    char pilot_name[PM_NAME];
    int32_t pilot_active;       /* the pilot is in the attack line ("Registered Combatant", else "Registered Reserve") */
    int32_t load;               /* the weapons' loads together */
    int32_t capacity;
    PmAgwsSlot slot[PM_AGWS_SLOTS];
    PmAgwsFitted acc[PM_AGWS_SLOTS];
    PmAgwsFitted frame;         /* shop only; its share of the stats: */
    int32_t frame_hp, frame_arm, frame_earm, frame_agl;
    PmAgwsFitted engine;        /* shop only */
    int32_t engine_pow;
} PmAgwsUnit;

/* The lists hold what the party has in stock (what is equipped is not in stock). */
typedef struct {
    int32_t id;
    int32_t stock;
    char name[PM_NAME];
    char desc[PM_DESC];
    int32_t attack;             /* with its standard ammo */
    int32_t armor;
    int32_t wagl;
    int32_t load;
    int32_t ap;                 /* what an attack with it costs in battle */
    int32_t shots;              /* attacks per battle; 0: no limit */
    int32_t takes_ammo;
    int32_t positions;          /* where it can be mounted at all: bit PM_AGWS_POS_* */
    int32_t users;              /* which A.G.W.S. can use it: bit id - 17, owned or not */
    int32_t fit[PM_AGWS][PM_AGWS_SLOTS];        /* [id - 17][slot]: the positions EQUIP_WEAPON accepts now */
} PmAgwsWeapon;

typedef struct {
    int32_t id;
    int32_t stock;
    char name[PM_NAME];
    char desc[PM_DESC];
    int32_t attack;
    int32_t weapon;             /* the weapon it is for */
    int32_t fit[PM_AGWS];       /* [id - 17]: the slots LOAD_AMMO accepts, bit n = slot n */
} PmAgwsAmmo;

typedef struct {
    int32_t id;
    int32_t stock;
    char name[PM_NAME];
    char desc[PM_DESC];
    int32_t armor, ether_armor; /* what it adds */
    int32_t fit[PM_AGWS];       /* [id - 17]: the slots EQUIP_ACC accepts, bit n = slot n */
} PmAgwsAcc;

typedef struct {
    int32_t id;                 /* party id */
    char name[PM_NAME];
    int32_t can_pilot;          /* 0: KOS-MOS, Ziggy: never pilot (the PS2 list leaves them out) */
    int32_t active;             /* in the attack line ("Combatant", else "Reserve") */
    int32_t agws;               /* the one he pilots now, 0: none.  He must leave it before he can take another. */
} PmAgwsPilot;

typedef struct {
    int32_t owned;              /* how many units are owned */
    int32_t equipment_hidden;   /* story: the party's equipment is taken away: names are "None", the lists empty */
    char position_name[PM_AGWS_POS_COUNT][PM_NAME];     /* "R. Arm", ... */
    PmAgwsUnit unit[PM_AGWS];   /* [id - 17] */
    int32_t weapons, ammos, accs, pilots;               /* the lists' lengths */
    PmAgwsWeapon weapon[PM_AGWS_WEAPONS];
    PmAgwsAmmo ammo[PM_AGWS_AMMO];
    PmAgwsAcc acc[PM_AGWS_ACCS];
    PmAgwsPilot pilot[PM_AGWS_PILOTS];                  /* the party members who are with the party */
} PmAgws;

/* Every op: arg0 = the A.G.W.S.'s id (17..32).
   Every op answers (also when DENIED): val[0 .. 9] the stats before, val[10 .. 19] after (PM_AGWS_HP ..),
   val[20] the load after, val[21] the capacity.  DENIED: after = before.
   DENIED for all: not owned; `fixed`.  msg says why (what the PS2 page only told by greying the row).
   BAD: an id, slot or position that does not exist.
   PREVIEW_x takes the arguments of x and gives the same answer, but changes nothing. */
enum {
    /* arg1: slot 0..2, arg2: PM_AGWS_POS_* 1..5, arg3: weapon id.  The slot's old weapon goes back into stock,
       with its ammo unless that was the standard one; the new weapon comes with its standard ammo.
       DENIED: none in stock; not for this A.G.W.S.; does not mount there; the position is another slot's;
       too much load; blocked by (or blocking) another weapon. */
    PM_AGWS_EQUIP_WEAPON = PM_OP(PM_PAGE_AGWS, 1),
    /* arg1: slot, arg2: ammo id.  DENIED: no weapon there, or one without ammo; none in stock; for another weapon. */
    PM_AGWS_LOAD_AMMO = PM_OP(PM_PAGE_AGWS, 2),
    /* arg1: slot, arg2: accessory id.  DENIED: none in stock; the same accessory is in another slot. */
    PM_AGWS_EQUIP_ACC = PM_OP(PM_PAGE_AGWS, 3),
    /* arg1: slot.  Takes the ammo along: ammo alone cannot be removed.  DENIED: the slot is empty. */
    PM_AGWS_UNEQUIP_WEAPON = PM_OP(PM_PAGE_AGWS, 4),
    PM_AGWS_UNEQUIP_ACC = PM_OP(PM_PAGE_AGWS, 5),
    /* arg1: party id, 0: remove the pilot.  The old pilot steps down.
       DENIED: cannot pilot; not with the party; already pilots one (this or another); with 0, no pilot, or one
       who is away from the party (he can only be replaced).  When he pilots another one, val[10 ..] still are
       the stats he would give here (as on the PS2). */
    PM_AGWS_SET_PILOT = PM_OP(PM_PAGE_AGWS, 6),

    PM_AGWS_PREVIEW_EQUIP_WEAPON = PM_OP(PM_PAGE_AGWS, 11),
    PM_AGWS_PREVIEW_LOAD_AMMO = PM_OP(PM_PAGE_AGWS, 12),
    PM_AGWS_PREVIEW_EQUIP_ACC = PM_OP(PM_PAGE_AGWS, 13),
    PM_AGWS_PREVIEW_UNEQUIP_WEAPON = PM_OP(PM_PAGE_AGWS, 14),
    PM_AGWS_PREVIEW_UNEQUIP_ACC = PM_OP(PM_PAGE_AGWS, 15),
    PM_AGWS_PREVIEW_SET_PILOT = PM_OP(PM_PAGE_AGWS, 16),
};

#ifdef __cplusplus
static_assert(sizeof(PmAgws) % 4 == 0, "");
#else
_Static_assert(sizeof(PmAgws) % 4 == 0, "");
void pm_agws_publish(PmAgws *out);
int pm_agws_cmd(const PmCmd *c, PmReply *r);
#endif

#endif
