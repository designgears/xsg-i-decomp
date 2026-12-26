/*
 * The native PC menu: the Items page (src/main/menu_item.c), and the inventory every other page reads.
 * pm.h is the contract; the rules, with their sources, are in port/docs/spec/items.md.
 */
#ifndef XSG_PM_ITEMS_H
#define XSG_PM_ITEMS_H

#include "pm.h"

/* How many of each the game's tables have; the inventory lists what is owned (count > 0) */
enum { PM_ITEMS_ITEM = 72, PM_ITEMS_KEY = 254, PM_ITEMS_WEAPON = 114, PM_ITEMS_AMMO = 178, PM_ITEMS_ACC = 180,
       PM_ITEMS_MAX = PM_ITEMS_ITEM + PM_ITEMS_KEY + PM_ITEMS_WEAPON + PM_ITEMS_AMMO + PM_ITEMS_ACC };
#define PM_ITEMS_PARTY 6        /* attackers + reserves; also the most A.G.W.S. the page lists */
#define PM_ITEMS_SEGMENTS 18

/* The PS2 page's tabs, in its order (PmItem.tab; also the index of sort[], tab_name[]) */
enum { PM_TAB_ITEMS = 0, PM_TAB_KEY, PM_TAB_WEAPONS, PM_TAB_ACCS, PM_TAB_AMMO, PM_TAB_AGWS_WEAPONS, PM_TAB_AGWS_ACCS,
       PM_TAB_AGWS_AMMO, PM_TABS };
/* The orders the PS2 page offered for a tab (PmItems.sort, PM_ITEMS_SET_SORT) */
enum { PM_SORT_CATEGORY = 0, PM_SORT_COUNT, PM_SORT_NAME, PM_SORTS };

/* PmItem.flags */
enum {
    PM_ITEM_MENU = 1,           /* the menu can use it, now or elsewhere (`use` says on whom, or a key item that opens something) */
    PM_ITEM_NOW = 2,            /* ... and here and now; clear with PM_ITEM_MENU set: `why` says what is missing */
    PM_ITEM_BATTLE = 4,         /* usable in battle */
    PM_ITEM_BATTLE_ONLY = 8,    /* usable in battle, never in the menu */
    PM_ITEM_CHARS = 16,         /* for characters: a consumable they take, or something at least one can equip */
    PM_ITEM_AGWS = 32,          /* the same for A.G.W.S. */
    PM_ITEM_SEGMENT = 64,       /* the Segment File: PM_ITEMS_USE_KEY shows PmItems.segment */
    PM_ITEM_MINIGAME = 128,     /* a passport: PM_ITEMS_USE_KEY leaves the menu for a mini-game */
    PM_ITEM_NEEDS_AMMO = 256,   /* a weapon that is loaded with ammo the player chooses */
};
/* PmItem.use: who a consumable is used on in the menu */
enum { PM_USE_NONE = 0, PM_USE_ONE = 1, PM_USE_ALL = 2, PM_USE_AGWS = 3 };
/* PmItem.why: an index into PmItems.why_text */
enum { PM_WHY_NONE = 0, PM_WHY_NOT_HERE, PM_WHY_SAVE_POINT, PM_WHY_EVS_POINT, PM_WHY_NO_AGWS, PM_WHYS };
/* PmItem.kind of an accessory: the slot group its "one of a kind" rule goes by (MenuAccessoryEquipCheck) */
enum { PM_ACC_BODY = 0, PM_ACC_HEAD = 1, PM_ACC_OTHER = 2 };

typedef struct {
    int32_t packed;             /* PM_PACK(PM_CAT_ITEM / KEY / WEAPON / AMMO / ACC, id) */
    int32_t count;              /* 1..99; what is equipped is not in here (equipping takes it out) */
    int32_t tab;                /* PM_TAB_* */
    uint32_t flags;             /* PM_ITEM_* */
    int32_t use;                /* PM_USE_* */
    int32_t why;                /* PM_WHY_*: why it is not PM_ITEM_NOW */
    uint32_t targets;           /* bit i: party[i] (PM_USE_AGWS: agws[i]) can take it now; PM_USE_ALL: all bits or none */
    int32_t buy, sell;          /* the shop's prices (discounts in buy); 0: never in a shop */
    uint32_t chars;             /* who can equip it (ammo: who can equip its weapon): bit n: party id n (1..7) */
    uint32_t agws;              /* bit n: A.G.W.S. id 17 + n */
    char name[PM_NAME];
    char desc[PM_DESC];

    /* a consumable's effect, on one target (before Recovery-x2 skills; PM_ITEMS_PREVIEW has the real numbers) */
    struct {
        int32_t hp, hp_pct;     /* HP restored; or percent of the maximum (Frame Repair, Revive) */
        int32_t ep;
        int32_t tpts, epts, spts, skill_level;
    } gives;

    /* equipment */
    int32_t attack;             /* weapon: its own, or its standard ammo's when the ammo is what hits; ammo: its attack */
    int32_t defense;            /* physical: accessory, or a weapon that shields */
    int32_t ether_defense;      /* accessory */
    int32_t weight;             /* weapon: how much of an A.G.W.S.'s 3 (id 27: 2) weapon capacity it takes */
    int32_t wagl;               /* weapon: its WAGL; an A.G.W.S.'s is the sum over its weapons */
    uint32_t mount;             /* A.G.W.S. weapon: where it fits (menu_1.c opt_mnt_tbl): 1, 2 R. Arm, 4 R. Shoulder,
                                   8 R. Alt, 16, 32 L. Arm, 64 L. Shoulder, 128 L. Alt */
    int32_t weapon;             /* ammo: the weapon it is for, packed (0: none) */
    int32_t ammo;               /* PM_ITEM_NEEDS_AMMO: its standard ammo, packed */
    int32_t kind;               /* accessory: PM_ACC_* */
    int32_t skill;              /* accessory: the skill it carries, an id of PM_CAT_SKILL's data (0: none) */
    struct {
        int32_t str, vit, eatk, edef, dex, eva, agl;
        int32_t hp_pct, ep_pct; /* of the maximum */
    } adds;                     /* what that skill adds to the stats; other skills are in desc only */
} PmItem;

typedef struct {
    int32_t id;                 /* party id (1..12: guests too), 0: no one */
    int32_t in_battle;          /* 1: attack party, 0: reserve (the PS2 page's tag) */
    int32_t leader;             /* walks the field */
    int32_t level;
    int32_t hp, hp_max, ep, ep_max;
    int32_t exp, exp_next;      /* exp_next -1 at level 99 */
    int32_t tpts, epts, spts;   /* tech, ether, skill points; the cap is 9999 */
    int32_t skill_level;        /* 1..5 (guests: 0) */
    uint32_t status;            /* status effects: physical in bits 0..15, psychic in 16..31; always 0 outside battle */
    char name[PM_NAME];
} PmItemMember;

typedef struct {
    int32_t id;                 /* 17..32, 0: none */
    int32_t hp, hp_max;
    int32_t pilot;              /* the party id that has it (0: no one) */
    char name[PM_NAME];
} PmItemAgws;

typedef struct {
    int32_t address;            /* the segment has been found: location is known */
    int32_t decoder;            /* its decoder has been found */
    int32_t opened;             /* its rare item has been taken: item, item_desc.  All three: complete */
    int32_t robot;              /* opened, and a piece of the robot: its bits of segment_robot */
    char location[PM_NAME * 2]; /* two lines; "" until the address is known */
    char item[PM_NAME];         /* "" until opened */
    char item_desc[96];
} PmSegment;

typedef struct {
    int32_t money;
    int32_t hours, minutes, seconds;    /* play time */
    int32_t at_save_point, at_evs_point;
    int32_t equipment_stolen;   /* the story took it: the six equipment tabs are empty and the M.W.S. is hidden */

    int32_t party_count;
    PmItemMember party[PM_ITEMS_PARTY]; /* in the PS2 page's order: attack party, then reserves */
    int32_t agws_count;
    PmItemAgws agws[PM_ITEMS_PARTY];

    int32_t sort[PM_TABS];      /* PM_SORT_*, kept in the save */
    char tab_name[PM_TABS][PM_NAME];
    char why_text[PM_WHYS][96];

    int32_t has_segment_file;   /* the Segment File is owned: segment[] is filled */
    int32_t segment_robot;      /* the robot pieces owned: 1 head, 2 body, 4 left arm, 8 right arm, 16 left leg,
                                   32 right leg; finished: 64 head, 128 body, 256 arms, 512 legs */
    PmSegment segment[PM_ITEMS_SEGMENTS];

    int32_t count;              /* items in use of item[] */
    int32_t tab_first[PM_TABS], tab_count[PM_TABS];     /* item[] is in tab order, and by id within a tab */
    PmItem item[PM_ITEMS_MAX];
} PmItems;

/*
 * PM_ITEMS_USE: use one of a consumable.
 *   arg0: the packed item; arg1: the target's id: a party member's (PM_USE_ONE) or an A.G.W.S.'s (PM_USE_AGWS);
 *   ignored for PM_USE_ALL.
 *   val[0]: how many targets were changed or looked at (n)
 *   val[1]: how many of the item are left
 *   val[2]: 1 when anything changed; 0: it had no effect (a Skill Upgrade at skill level 5: the PS2 game takes
 *           the item all the same.  Ask first: PM_ITEMS_PREVIEW)
 *   val[3 + 3 * i], i < n: a target's id, its HP after, its EP after
 *   val[21], val[22]: the points or skill level the item raises, before and after (0, 0: it raises none)
 *   Denied: none left; not usable in the menu; Bio Sphere away from a save or E.V.S. point; no A.G.W.S.;
 *   HP (or EP) full already, for PM_USE_ALL everyone's; points at 9999.  Bad: not an item, or not in the list.
 * PM_ITEMS_PREVIEW: the same arguments, values and denials; nothing is changed (val[1]: what would be left).
 */
/*
 * PM_ITEMS_USE_KEY: what the PS2 page did for a key item on the confirm button.  arg0: the packed key item.
 *   The Segment File: val[0] = PM_KEY_SEGMENT, nothing changes: show segment[].
 *   A passport: val[0] = PM_KEY_MINIGAME, val[1] = the mini-game (12 battle, 13 card, 14 casino, 15 drill), and the
 *   game's mini_game_no is set: the core loop must leave the menu now (port/docs/spec/items.md, "Leaving the menu").
 *   Denied: not owned; a passport away from an E.V.S. point; every other key item.
 * PM_ITEMS_SET_SORT: keep a tab's order in the save.  arg0: PM_TAB_*, arg1: PM_SORT_*.
 * PM_ITEMS_HEAL: the party's HP back up with the healing Ethers set and the HP items there are; not in the PS2 game, but
 *   nothing a player could not do one at a time.  arg0: 1 only plans it, arg1: 1 leaves the
 *   Ethers out.  Whoever has 90 % or more is left alone.
 *   First the Ethers while there is EP (pm_ether_heal: the most HP for the EP, on the most hurt), then for each still
 *   under 90 % the weakest item that is enough, else the strongest there is and again.
 *   val[0]: casts and items used, val[1]: members healed by items, val[2]: 1 when somebody is left under 90 % (no items
 *   any more).  msg: what is used, "2 x Medica, 3 x Med Kit, 1 x Med Kit S".  Denied: nobody needs it; no HP items.
 */
enum {
    PM_ITEMS_USE = PM_OP(PM_PAGE_ITEMS, 1),
    PM_ITEMS_PREVIEW = PM_OP(PM_PAGE_ITEMS, 2),
    PM_ITEMS_USE_KEY = PM_OP(PM_PAGE_ITEMS, 3),
    PM_ITEMS_SET_SORT = PM_OP(PM_PAGE_ITEMS, 4),
    PM_ITEMS_HEAL = PM_OP(PM_PAGE_ITEMS, 5),
};
enum { PM_KEY_SEGMENT = 1, PM_KEY_MINIGAME = 2 };

/* Game side */
#ifndef __cplusplus
void pm_items_open(void);       /* at every opening of the menu, before the first publish: the Segment File's texts */
void pm_items_publish(PmItems *out);
int pm_items_cmd(const PmCmd *c, PmReply *r);
#endif

#ifdef __cplusplus
static_assert(sizeof(PmItem) % 4 == 0, "");
static_assert(sizeof(PmItems) % 4 == 0 && sizeof(PmItems) < 400 * 1024, "");
#else
_Static_assert(sizeof(PmItem) % 4 == 0, "");
_Static_assert(sizeof(PmItems) % 4 == 0 && sizeof(PmItems) < 400 * 1024, "");
#endif

#endif
