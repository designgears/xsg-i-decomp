/*
 * The native PC menu: shops (PS2: src/main/menu_shop.c).  See pm.h; the rules, with their sources and
 * what each of the 20 shops sells, are in port/docs/spec/shop.md.
 *
 * A shop is a screen of its own (PM_SCREEN_SHOP): Buy, Sell and, where the shop stocks A.G.W.S. frames,
 * a tuning counter (new frame, new generator, FHP restoration).  Prices drop by up to 50% per kind of
 * goods with the discounts U.M.N. mails bring; the sell price is always half the undiscounted price.
 * Nothing is equipped here except frames and generators, which go straight into their unit.
 */
#ifndef XSG_PM_SHOP_H
#define XSG_PM_SHOP_H

#include "pm.h"

#define PM_SHOP_STOCK_MAX 147   /* 7 kinds x 20, 4 A.G.W.S., 3 card game items */
#define PM_SHOP_PARTS_MAX 40    /* 20 frames, 20 generators */
#define PM_SHOP_SELL_MAX 547    /* one of everything there is */
#define PM_SHOP_CREW 6          /* the most characters, and the most A.G.W.S., the party has */
#define PM_SHOP_STACK 99        /* the most of one thing the party can own */
#define PM_SHOP_MONEY_MAX 999999999     /* money from a sale beyond this is lost */
#define PM_SHOP_REPAIR_PRICE 100

/* The PS2 page's nine categories: PmShopStock.tab, PmShopSell.tab */
enum { PM_SHOP_ITEMS = 0, PM_SHOP_WEAPONS, PM_SHOP_ACCS, PM_SHOP_AMMO,          /* the characters' */
       PM_SHOP_AGWS_WEAPONS, PM_SHOP_AGWS_ACCS, PM_SHOP_AGWS_AMMO,
       PM_SHOP_AGWS_UNITS,      /* only bought */
       PM_SHOP_CARDS,           /* the card game's */
       PM_SHOP_TABS };

/* Can it be done now?  .state of everything below */
enum {
    PM_SHOP_OK = 0,
    PM_SHOP_POOR = 1,           /* too little money */
    PM_SHOP_FULL = 2,           /* buying: 99 owned; repair: the FHP are full */
    PM_SHOP_NO_SALE = 3,        /* selling: the shop never takes it */
};

/* The stats of a character (PmShopStock.effect counts from PM_SHOP_STR) and of an A.G.W.S. */
enum { PM_SHOP_HP = 0, PM_SHOP_EP, PM_SHOP_STR, PM_SHOP_VIT, PM_SHOP_EATK, PM_SHOP_EDEF, PM_SHOP_DEX, PM_SHOP_EVA,
       PM_SHOP_AGL, PM_SHOP_CHAR_STATS };
enum { PM_SHOP_A_FHP = 0, PM_SHOP_A_DPOW, PM_SHOP_A_PARM, PM_SHOP_A_EARM, PM_SHOP_A_AGL, PM_SHOP_A_WAGL,
       PM_SHOP_AGWS_STATS };
#define PM_SHOP_EFFECTS 7

/* Who can use a thing and who has it on.  Units are bits: character 1..7 = bit id, A.G.W.S. 17..32 =
   bit id - 17; a tab is for one of the two only.  All 0 for items, A.G.W.S. and cards. */
typedef struct {
    int32_t agws;               /* the masks are of A.G.W.S. (else characters) */
    int32_t can;                /* can equip it (ammo: can equip its weapon) */
    int32_t has;                /* has it equipped */
    int32_t equipped;           /* how many are equipped in all; not part of `owned` */
} PmShopUsers;

typedef struct {
    int32_t id;                 /* packed (PM_PACK) */
    int32_t tab;
    int32_t look;               /* PM_LOOK_*, for its icon */
    int32_t state;              /* PM_SHOP_OK / POOR / FULL: for one more */
    int32_t price;              /* now */
    int32_t base_price;         /* without the discount */
    int32_t discount;           /* percent, 0..50 */
    int32_t owned;              /* in the bag; always 0 for A.G.W.S. */
    int32_t max_buy;            /* how many can be bought at once now (an A.G.W.S.: 1) */
    int32_t sell_price;         /* what this shop pays for one */
    int32_t no_sale;            /* it cannot be sold again */
    int32_t ammo;               /* weapons that fire ammo: the packed id of the kind they come with, else 0 */
    int32_t weapon;             /* ammo: the packed id of its weapon, else 0 */
    int32_t better;             /* who would gain by it, bits as in `users`: in the slot PM_SHOP_PREVIEW picks, some
                                   stat rises, none falls and no skill is lost */
    int32_t effect[PM_SHOP_EFFECTS];    /* what it adds, whoever wears it: STR VIT EATK EDEF DEX EVA AGL of a
                                   character, FHP DPOW PARM EARM AGL WAGL of an A.G.W.S. (WAGL: its weight);
                                   an A.G.W.S. itself: its stats.  Only in tabs WEAPONS .. AGWS_UNITS */
    PmShopUsers users;
    char name[PM_NAME];
    char desc[PM_DESC];
    char ammo_name[PM_NAME];
    char weapon_name[PM_NAME];
    char skill[PM_NAME];        /* accessories: the skill it carries, unless that only adds to the stats; "" */
} PmShopStock;

typedef struct {
    int32_t id;
    int32_t tab;
    int32_t look;               /* PM_LOOK_* */
    int32_t state;              /* PM_SHOP_OK / NO_SALE */
    int32_t price;              /* for one */
    int32_t owned;              /* the most that can be sold; equipped ones are not in it */
    PmShopUsers users;
    char name[PM_NAME];
    char desc[PM_DESC];
} PmShopSell;

/* A frame or generator.  It fits one unit, replaces the part in it (which is lost) and is never owned loose. */
typedef struct {
    int32_t id;                 /* packed, PM_CAT_FRAME / PM_CAT_ENGINE */
    int32_t state;              /* PM_SHOP_OK / POOR */
    int32_t price;              /* never discounted */
    int32_t unit;               /* the A.G.W.S. it goes into, 17..32 */
    int32_t unit_owned;         /* 0: the party does not have that unit (the game sells the part all the same) */
    int32_t installed;          /* it is the unit's part now (also sold all the same) */
    int32_t effect[PM_SHOP_AGWS_STATS]; /* what the part adds to the bare unit */
    char name[PM_NAME];
    char unit_name[PM_NAME];
} PmShopPart;

typedef struct {
    int32_t id;                 /* 17..32 */
    int32_t fhp, fhp_max;
    int32_t repair;             /* PM_SHOP_OK / POOR / FULL (only where there is a tuning counter) */
    int32_t frame, engine;      /* packed, 0: none */
    char name[PM_NAME];
    char frame_name[PM_NAME];
    char engine_name[PM_NAME];
} PmShopUnit;

typedef struct {
    int32_t id;                 /* 1..7 */
    char name[PM_NAME];
} PmShopChar;

typedef struct {
    int32_t open;               /* 0: no shop is open, all the rest is 0 */
    int32_t shop;               /* 1..20 */
    int32_t money;
    int32_t can_buy, can_sell;  /* "Buy" / "Sell" is open; 0: nothing to buy / to sell, why_not_buy says why */
    int32_t can_tune;           /* it has a tuning counter (decided when the shop opens, as on the PS2) */
    int32_t discount[5];        /* percent: items; A.G.W.S. units; A.G.W.S. weapons and ammo; A.G.W.S.
                                   accessories; the characters' weapons, ammo and accessories */
    char name[PM_NAME];         /* the PS2 has one name for all of them: "Shop" */
    char why_not_buy[PM_MSG];
    char tab_name[PM_SHOP_TABS][PM_NAME];
    char char_stat[PM_SHOP_EFFECTS][PM_NAME];   /* the labels of effect[] / a preview, as the game has them */
    char agws_stat[PM_SHOP_AGWS_STATS][PM_NAME];

    int32_t chars;              /* who the PS2 page shows (everybody who is with the party) */
    PmShopChar chr[PM_SHOP_CREW];
    int32_t units;
    PmShopUnit unit[PM_SHOP_CREW];

    int32_t stocks;             /* by tab, in the shop's own order */
    PmShopStock stock[PM_SHOP_STOCK_MAX];
    int32_t parts;              /* frames, then generators; 0 without a tuning counter */
    PmShopPart part[PM_SHOP_PARTS_MAX];
    int32_t sells;              /* by tab, by id */
    PmShopSell sell[PM_SHOP_SELL_MAX];
} PmShop;

/* PM_SHOP_PREVIEW: where its values are */
enum { PM_SHOP_PV_CAN = 0, PM_SHOP_PV_FITS, PM_SHOP_PV_SLOT, PM_SHOP_PV_OLD, PM_SHOP_PV_COUNT, PM_SHOP_PV_NOW = 5,
       PM_SHOP_PV_WITH = 14 };

enum {
    /* Buy.  arg0: a stock[].id, arg1: how many (A.G.W.S.: 1).
       val[0]: money left, val[1]: money spent, val[2]: how many are owned now.
       An A.G.W.S. joins the party at once and leaves the stock.
       DENIED: too little money for all of them; more than 99 would be owned. */
    PM_SHOP_BUY = PM_OP(PM_PAGE_SHOP, 1),
    /* Sell.  arg0: a sell[].id, arg1: how many.  val[0]: money now, val[1]: money got, val[2]: how many are left.
       DENIED: not owned (any more), fewer owned, or the shop never takes it. */
    PM_SHOP_SELL = PM_OP(PM_PAGE_SHOP, 2),
    /* Buy a frame or generator and put it in.  arg0: a part[].id.
       val[0]: money left, val[1]: money spent, val[2]: packed id of the part it replaced (0: none), val[3]: the unit.
       DENIED: too little money; no tuning counter here. */
    PM_SHOP_TUNE = PM_OP(PM_PAGE_SHOP, 3),
    /* Restore all FHP of an A.G.W.S. for 100 G.  arg0: 17..32.  val[0]: money left, val[1]: the FHP now.
       DENIED: FHP full; too little money; no tuning counter here; the party does not have it. */
    PM_SHOP_REPAIR = PM_OP(PM_PAGE_SHOP, 4),
    /* The stats of a unit now and with a thing equipped.  Changes nothing.  Not only for what is in stock.
       arg0: packed id of a weapon, accessory, ammo, frame, generator (or an A.G.W.S.: just its stats).
       arg1: 1..7 or 17..32; frames, generators and A.G.W.S.: 0 (they have only one unit).
       arg2: slot 0..2 of an A.G.W.S. weapon or ammo, or of an accessory; -1: the best one (an empty one, else
             where no skill is lost and the stats gain most).  A character's weapon and ammo have one slot: ignored.
       val[PM_SHOP_PV_CAN]    the unit can use this kind of thing (the PS2 page's lit portraits)
       val[PM_SHOP_PV_FITS]   and it can go in that slot now (mounts, weight, same accessory twice, the ammo's weapon)
       val[PM_SHOP_PV_SLOT]   the slot looked at
       val[PM_SHOP_PV_OLD]    packed id of what is in it now, 0: empty
       val[PM_SHOP_PV_COUNT]  how many stats: PM_SHOP_CHAR_STATS or PM_SHOP_AGWS_STATS
       val[PM_SHOP_PV_NOW + n], val[PM_SHOP_PV_WITH + n]   equal when it does not fit
       msg: of an accessory that fits, two lines: the skill it would bring, and the skill that would go with the one in
       the slot.  Either can be empty (one that only adds to the stats does not count: they show it).
       A weapon is tried with the ammo it comes with, as the camp menu equips it.  Never DENIED. */
    PM_SHOP_PREVIEW = PM_OP(PM_PAGE_SHOP, 5),
};

#ifdef __cplusplus
static_assert(sizeof(PmShop) % 4 == 0, "");
#else
_Static_assert(sizeof(PmShop) % 4 == 0, "");
/* 1: the shop is open; 0: no such shop, or its stock could not be read (the disc must be idle: xglCdSync() == 0) */
int pm_shop_open(int shop_type);
void pm_shop_close(void);
void pm_shop_publish(PmShop *out);
int pm_shop_cmd(const PmCmd *c, PmReply *r);
/* For the Map's room card (areamap.c): what shop shop_type sells now, as its "Buy" tabs list it, without opening it.  The names of
   the first max things go to name[], their number to *things.  1; 0: its "Buy" is locked now; -1: not to be told now (a shop is
   open, or the disc is busy and the shops' file not read yet). */
int pm_shop_stock_names(int shop_type, char (*name)[PM_NAME], int max, int *things);
/* For the Log (pm_log.c): 1 if the party has a weapon or accessory (packed), in the bag or worn by anybody, A.G.W.S. included */
int pm_shop_held(int packed);
#endif

#endif
