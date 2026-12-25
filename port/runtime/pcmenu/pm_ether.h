/*
 * The native PC menu: Ether (PS2: src/main/menu_ether.c, ether_tree.c).  The rules, with their
 * sources, are in port/docs/spec/ether.md.
 *
 * An Ether is learned for good once.  Only a "set" (equipped) one can be cast, on this page as in
 * battle: a character sets up to 12 of them, of at most 12 Wt together.  E.Pts buy new ones: a character
 * evolves an Ether of their own tree into one of its up to three children (the parent is kept, and the
 * price is the PARENT's), or teaches one of their own to somebody else for half its price (and keeps it).
 */
#ifndef XSG_PM_ETHER_H
#define XSG_PM_ETHER_H

#include "pm.h"

#define PM_ETHERS 80            /* ether[1..79], and every per-character list of them, by Ether id */
#define PM_ETHER_SLOTS 12
#define PM_ETHER_PARTY 9        /* 3 in the front line + 6 friends */
#define PM_ETHER_CHILDREN 3

/* PmEtherDef.kind: the tree's three node pictures */
enum { PM_ETHER_KIND_ATTACK = 0, PM_ETHER_KIND_HEAL = 1, PM_ETHER_KIND_SUPPORT = 2 };

/* PmEtherDef.field_use: who it is cast on from the menu */
enum {
    PM_ETHER_FIELD_NONE = 0,    /* only during battle */
    PM_ETHER_FIELD_ONE = 1,     /* one of party[] */
    PM_ETHER_FIELD_ALL = 2,     /* the front line and the reserve, at once */
    PM_ETHER_FIELD_SELF = 3,    /* the caster */
};

/* Why something cannot be done (PmEtherEntry.why_*).  The op's denial says it in words. */
enum {
    PM_ETHER_WHY_OK = 0,        /* it can */
    PM_ETHER_WHY_UNKNOWN,       /* not learned */
    PM_ETHER_WHY_NOT_SET,       /* cast: not set */
    PM_ETHER_WHY_BATTLE,        /* cast: only during battle */
    PM_ETHER_WHY_EP,            /* cast: not enough EP */
    PM_ETHER_WHY_HP_FULL,       /* cast: nobody it could be cast on is hurt */
    PM_ETHER_WHY_WT,            /* set: over the maximum Wt */
    PM_ETHER_WHY_SLOTS,         /* set: all 12 slots are taken */
    PM_ETHER_WHY_TRANSFERRED,   /* evolve, transfer: learned from somebody else (def.owner) */
    PM_ETHER_WHY_TOP,           /* evolve: nothing comes after it */
    PM_ETHER_WHY_ALL_KNOWN,     /* evolve: every child is learned; transfer: everybody else knows it */
    PM_ETHER_WHY_PTS,           /* evolve, transfer: not enough E.Pts */
    PM_ETHER_WHY_FIXED,         /* transfer: this Ether cannot be transferred at all */
    PM_ETHER_WHY_ALONE,         /* transfer: there is nobody else */
    PM_ETHER_WHY_NO_TREE,       /* evolve: the tree could not be read from the disc (tree_ready 0) */
};

/* An Ether.  While `revealed` is 0 only id, owner, kind and the links are filled: the PS2 tree draws the
   node, dimmed, and tells nothing about it. */
typedef struct {
    int32_t id;                 /* 0: there is no such Ether */
    int32_t owner;              /* the party id whose own it is: only they evolve or transfer it */
    int32_t kind;               /* PM_ETHER_KIND_* */
    int32_t parent;             /* the tree: 0 at a root, and for Shion's 13..16 (not in the tree) */
    int32_t child[PM_ETHER_CHILDREN];   /* top to bottom; 0: none.  Packed: child[0] is the first */
    int32_t revealed;           /* somebody in party[] knows it, or its owner is there and knows its parent */
    int32_t field_use;          /* PM_ETHER_FIELD_* */
    int32_t wt;                 /* what setting it takes of wt_max */
    int32_t ep;                 /* EP cost as listed; what a character really pays is PmEtherEntry.ep */
    int32_t evolve_pts;         /* E.Pts for evolving it into any one of its children; 0: it has none */
    int32_t transfer_pts;       /* E.Pts for teaching it to somebody; 0: it cannot be transferred */
    char name[PM_NAME];
    char desc[PM_DESC];
} PmEtherDef;

/* An Ether, for one character */
typedef struct {
    int32_t known;
    int32_t slot;               /* 1..12: set, in this slot; 0: not */
    int32_t next;               /* not known, but its parent is: PM_ETHER_EVOLVE can buy it */
    int32_t ep;                 /* known: what casting it costs them now (skills, accessories) */
    int32_t drawn;              /* a node on this character's tree screen: 1 in the tree, 2 below it (learned
                                   from somebody else: no links) */
    int32_t x, y;               /* drawn: the node's centre in the PS2's pixels (a node is 38 x 48, a column
                                   57 wide, a row 72 high); y goes down, and is negative above the root */
    int32_t why_cast, why_set, why_evolve, why_transfer; /* PM_ETHER_WHY_*.  why_set is 0 once it is set */
} PmEtherEntry;

typedef struct {
    int32_t id;                 /* party id; 11 / 12: a guest */
    int32_t front;              /* in the front line, else in reserve */
    int32_t usable;             /* 0: a guest.  Only a target to cast on; "cannot be chosen" */
    int32_t hp, hp_max, ep, ep_max;
    int32_t pts;                /* E.Pts */
    int32_t wt;                 /* used by what is set, of wt_max */
    int32_t slot_count;
    int32_t slot[PM_ETHER_SLOTS];       /* Ether ids in the order battle lists them; the used ones come first */
    char name[PM_NAME];
    PmEtherEntry e[PM_ETHERS];  /* by Ether id */
} PmEtherChar;

typedef struct {
    int32_t tree_ready;         /* 0: the tree could not be read; no links, nothing drawn, no evolving */
    int32_t wt_max;             /* 12, for everybody */
    int32_t party_count;
    PmEtherChar party[PM_ETHER_PARTY];  /* the PS2's order: the front line, then the reserve */
    PmEtherDef ether[PM_ETHERS];
} PmEther;

/*
 * The ops.  arg0: the character (party id), arg1: the Ether.  Every one of them can be tried first: with
 * arg7 = 1 it answers the same code, message and val[], and changes nothing.  On a denial val[] is 0.
 * PM_BAD: no such op, Ether, child, or nobody of that id in party[].  A guest is denied everything.
 */
#define PM_ETHER_ARG_TRY 7
enum {
    /* Cast on arg2 (PM_ETHER_FIELD_ONE: anybody in party[]; _SELF: arg0; _ALL: ignored).
       val: [0] EP cost, [1] [2] the caster's EP before, after, [3] how many targets (up to 6), then for each
       of them three: party id, HP before, HP after.
       Denied: not set, only during battle, not enough EP, HP already full (_ALL: everybody's). */
    PM_ETHER_CAST = PM_OP(PM_PAGE_ETHER, 1),
    /* Set it, in the first free slot.  val: [0] [1] Wt before, after, [2] its slot, 1..12.
       Denied: not learned, set already, over the maximum Wt, no free slot. */
    PM_ETHER_SET = PM_OP(PM_PAGE_ETHER, 2),
    /* Remove it; the later ones move up.  val: [0] [1] Wt before, after.  Denied: not set. */
    PM_ETHER_UNSET = PM_OP(PM_PAGE_ETHER, 3),
    /* Evolve arg1 into its child arg2, which arg0 learns.  val: [0] price, [1] [2] E.Pts before, after.
       Denied: not learned, learned from somebody else, nothing after it, child known, not enough E.Pts. */
    PM_ETHER_EVOLVE = PM_OP(PM_PAGE_ETHER, 4),
    /* arg0 teaches arg1 to arg2.  val: as PM_ETHER_EVOLVE.
       Denied: not learned, learned from somebody else, not transferable, not enough E.Pts, arg2 is arg0 or a
       guest, arg2 knows it. */
    PM_ETHER_TRANSFER = PM_OP(PM_PAGE_ETHER, 5),
};

#ifdef __cplusplus
static_assert(sizeof(PmEtherDef) % 4 == 0 && sizeof(PmEtherChar) % 4 == 0 && sizeof(PmEther) % 4 == 0, "");
#else
_Static_assert(sizeof(PmEtherDef) % 4 == 0 && sizeof(PmEtherChar) % 4 == 0 && sizeof(PmEther) % 4 == 0, "");
void pm_ether_open(void);       /* at every opening of the menu, before the first publish */
void pm_ether_publish(PmEther *out);
int pm_ether_cmd(const PmCmd *c, PmReply *r);
int pm_ether_heal(int target);   /* the best healing Ether for its EP on the target, cast: its id, 0 none */
#endif

#endif
