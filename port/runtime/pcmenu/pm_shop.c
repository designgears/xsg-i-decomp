/* The native PC menu, game side: shops (src/main/menu_shop.c).  Rules: port/docs/spec/shop.md. */
#include "pm_shop.h"

#include "pm_common.h"
#include "../xsg_mix.h"
#include "../xsg_rt.h"

/* the game's */
typedef struct { /* dataUnitOrgGet's record (menu_para_pt_rate_get.c CharParaData, menu_shop.c MenuShopUnitData) */
    short max_hp, max_ep;
    unsigned short atk, phy_def, eatk, mag_def;
    signed char dex, eva, agl;
    unsigned char pad_0f[0x34 - 0x0f];
    unsigned short hp;
    short ep;
    unsigned char pad_38[0x56 - 0x38];
    short engine, frame;
    signed char mount[3]; /* where an A.G.W.S. has each weapon */
    unsigned char pad_5d;
    short weapon[3], acc[3], ammo[3];
    unsigned char pad_70[0x180 - 0x70];
} Unit;
_Static_assert(sizeof(Unit) == 0x180 && __builtin_offsetof(Unit, engine) == 0x56 &&
               __builtin_offsetof(Unit, weapon) == 0x5e && __builtin_offsetof(Unit, ammo) == 0x6a, "");

extern unsigned short ShopData[0x170 / 2]; /* 9 kinds x 20 ids, 4 A.G.W.S. */
extern int MenuScenarioNo;
extern unsigned char SaveData[];
extern const unsigned char setSlotTbl[8]; /* the weapon slot of character id - 1 */
extern struct { short value[7]; } MenuAgwsPara2;
extern const char D_004C7AA8[]; /* data\endou\shop\shopdata.bin */
extern const char *const msg00_0_0036DAF0[16]; /* "Shop", "Buy", "Sell", the nine tabs, ... */
extern const char *const msg00_9[7];           /* STR .. AGL */
extern const char *const msg01_10[6];          /* FHP .. WAGL */
extern const char *const D_004DB138[2];        /* the makers of the AG and the VX series */

extern int xglCdSync(void);
extern int xglCdReadFile(const char *name, void *buffer, int mode, int flags);
extern int MenuScenarioNoGet(void);
extern int MenuEquipStealMaskCheck(void);
extern void MenuShopAgwsListChange(void);
extern void MenuShopSortSet(int list, int type, int order, int option);
extern int MenuShopNoSaleCheck(int packed);
extern void MenuSortSet(int list, int type, int filter);
extern int MenuSortCheck(int list);
extern int MenuSortGet(int list, int index);
extern int MenuBoxMoneyGet(int packed, int sell);
extern int MenuBoxInc(int packed);
extern int MenuBoxDec(int packed);
extern int dataMoneyBoxChk(void);
extern int dataMoneyBoxInc(int amount);
extern int dataMoneyBoxDec(int amount);
extern int PartyAllPartyGet(int *out, int mode);
extern int PartyAgwsGet(int *out);
extern int PartyTakeAgwsCheck(int id);
extern int MenuCharHpCheck(int id);
extern int MenuWeaponEquipCheck(int unit, int weapon);
extern int MenuWeaponEquipPosCheck(int unit, int weapon, int position, int hand);
extern int MenuAccessoryEquipCheck(int unit, int acc, int slot);
extern int MenuBulletCheck(int weapon, int ammo);
extern int MenuBulletCheck2(int weapon, int character);
extern int MenuFrameEquipCheck(int unit, int frame);
extern int MenuEngineEquipCheck(int unit, int engine);
extern int MenuRWeaponCheck(int weapon, int mount);
extern int MenuRWeaponCheck2(int weapon);
extern int OptMntToWpnPos(int mount);
extern void MenuAgwsParaSet(int unit, int state);
extern Unit *dataUnitOrgGet(int id);
extern Unit *calcTotalParaMenu(int id, int *attack, int *defense);
extern int unitAgwsPilotGet(int unit);
extern unsigned char *dataWpnGet(int id);
extern unsigned char *dataAttGet(int id);
extern unsigned char *dataAccGet(int id);
extern unsigned char *dataSklGet(int id);
extern unsigned char *dataFrmGet(int id);
extern unsigned char *dataEngGet(int id);

#define SHOPS 20
#define DISCOUNTS (SaveData + 0x102dc) /* five levels, 10% each: U.M.N. mails add to them when first read */

static unsigned char shop_file[8192] __attribute__((aligned(64))); /* a read fills whole sectors */
static int shop;   /* the open one, 1..20 */
static int no_buy; /* its "Buy" is locked */
static int tuning;
static int stocks, parts, units;
/* What does not change while the shop is open is made once; pm_shop_publish adds the rest. */
static PmShopStock stock[PM_SHOP_STOCK_MAX];
static PmShopPart part[PM_SHOP_PARTS_MAX];
static PmShopUnit unit[PM_SHOP_CREW];
static short worn[33][13]; /* everybody's equipment (Unit.engine .. ammo) when `better` was worked out */
static int worn_known;

static int half(const unsigned char *rec, int at)
{
    short v;
    memcpy(&v, rec + at, sizeof v);
    return v;
}

/* the ammo a weapon comes with; 0: it fires none */
static int own_ammo(int weapon)
{
    const unsigned char *w = dataWpnGet(weapon);
    return half(w, 6) & 0x100 ? half(w, 0x1a) : 0;
}

/* The skill an accessory carries; 0: none, or one that only adds to the stats (type 0x8000, calcSkillInitSub) */
static int own_skill(int acc)
{
    const int skill = acc ? half(dataAccGet(acc), 0xe) : 0;
    return skill > 0 && !(half(dataSklGet(skill), 0) & 0x8000) ? skill : 0;
}

/* ---- stats ------------------------------------------------------------------------ */

/* calcTotalParaMenu lowers the hp / ep of the record (and of an A.G.W.S.'s pilot) to the maxima it finds, so
   whoever only wants to look puts the records back. */
typedef struct {
    int id, pilot;
    Unit u, p;
} Kept;

static Unit *keep(Kept *k, int id)
{
    Unit *u = dataUnitOrgGet(id);
    k->id = id;
    k->pilot = id > 16 ? unitAgwsPilotGet(id) : 0;
    k->u = *u;
    if (k->pilot)
        k->p = *dataUnitOrgGet(k->pilot);
    return u;
}

static void put_back(const Kept *k)
{
    *dataUnitOrgGet(k->id) = k->u;
    if (k->pilot)
        *dataUnitOrgGet(k->pilot) = k->p;
}

/* The values the menus show: MenuCharParaSet (menu_para_pt_rate_get.c:4433), MenuAgwsParaSet */
static void stats_of(int id, int32_t *s)
{
    if (id > 16) {
        MenuAgwsParaSet(id, 1);
        for (int i = 0; i < PM_SHOP_AGWS_STATS; ++i)
            s[i] = MenuAgwsPara2.value[i];
    } else {
        int attack[4] = {0}, defense[4] = {0};
        const Unit *t = calcTotalParaMenu(id, attack, defense);
        s[PM_SHOP_HP] = t->max_hp;
        s[PM_SHOP_EP] = t->max_ep;
        s[PM_SHOP_STR] = (unsigned short)(t->atk + attack[setSlotTbl[id - 1]]);
        s[PM_SHOP_VIT] = (unsigned short)(t->phy_def + defense[0]);
        s[PM_SHOP_EATK] = t->eatk;
        s[PM_SHOP_EDEF] = (unsigned short)(t->mag_def + defense[1]);
        s[PM_SHOP_DEX] = t->dex;
        s[PM_SHOP_EVA] = t->eva;
        s[PM_SHOP_AGL] = t->agl;
    }
}

/* What a character's weapon or accessory adds: Shion without any equipment, with and without it
   (MenuShopParaSet2, menu_shop.c:3008).  The PS2 puts weapons in the accessory slot too, and so shows the
   figures of the accessory that has the weapon's number; here they go in the weapon slot. */
static void char_effect(int cat, int id, int32_t *effect)
{
    int32_t bare[PM_SHOP_CHAR_STATS], with[PM_SHOP_CHAR_STATS];
    Kept k;
    Unit *u = keep(&k, 3);

    for (int i = 0; i < 3; ++i)
        u->weapon[i] = u->acc[i] = u->ammo[i] = 0;
    stats_of(3, bare);
    if (cat == PM_CAT_WEAPON) {
        u->weapon[0] = (short)id;
        u->ammo[0] = (short)own_ammo(id);
    } else {
        u->acc[0] = (short)id;
    }
    stats_of(3, with);
    put_back(&k);
    for (int i = 0; i < PM_SHOP_EFFECTS; ++i)
        effect[i] = with[PM_SHOP_STR + i] - bare[PM_SHOP_STR + i];
}

/* MenuShopParaSet 0, 1, 10..16 (menu_shop.c:3116) */
static void effect_of(int packed, int tab, int32_t *e)
{
    const int cat = PM_CAT_OF(packed), id = PM_ID_OF(packed);
    const unsigned char *rec;
    int ammo;
    Kept k;

    switch (cat) {
    case PM_CAT_WEAPON:
        if (tab == PM_SHOP_WEAPONS) {
            char_effect(cat, id, e);
            break;
        }
        rec = dataWpnGet(id);
        ammo = own_ammo(id); /* the PS2 shows 0 DPOW for these: their ammo has the power */
        e[PM_SHOP_A_DPOW] = half(ammo ? dataAttGet(ammo) : rec, 0);
        e[PM_SHOP_A_PARM] = half(rec, 0x1c);
        e[PM_SHOP_A_WAGL] = half(rec, 0x12);
        break;
    case PM_CAT_ACC:
        if (tab == PM_SHOP_ACCS) {
            char_effect(cat, id, e);
            break;
        }
        rec = dataAccGet(id);
        e[PM_SHOP_A_PARM] = rec[0xc];
        e[PM_SHOP_A_EARM] = rec[0xd];
        break;
    case PM_CAT_AMMO:
        e[tab == PM_SHOP_AMMO ? 0 : PM_SHOP_A_DPOW] = half(dataAttGet(id), 0);
        break;
    case PM_CAT_AGWS:
        keep(&k, id);
        stats_of(id, e);
        put_back(&k);
        break;
    case PM_CAT_FRAME: /* as calcCopyParaMake adds them (calc.c:145) */
        rec = dataFrmGet(id);
        e[PM_SHOP_A_FHP] = half(rec, 8);
        e[PM_SHOP_A_PARM] = half(rec, 0xa);
        e[PM_SHOP_A_EARM] = half(rec, 0xc);
        e[PM_SHOP_A_AGL] = rec[0xe];
        break;
    case PM_CAT_ENGINE:
        e[PM_SHOP_A_DPOW] = half(dataEngGet(id), 8);
        break;
    }
}

/* ---- who, how much ---------------------------------------------------------------- */

/* The lit portraits and the "Equip" count (MenuShopEx, menu_shop.c:2050; subMenuShopEquipCheck, :1201, which
   reads MenuShopWork).  A character has only one weapon and ammo slot. */
static void users_of(PmShopUsers *w, int packed, int tab)
{
    const int cat = PM_CAT_OF(packed), id = PM_ID_OF(packed);
    const int agws = tab >= PM_SHOP_AGWS_WEAPONS;
    int ids[16], n;

    if (cat != PM_CAT_WEAPON && cat != PM_CAT_ACC && cat != PM_CAT_AMMO)
        return;
    w->agws = agws;
    n = agws ? PartyAgwsGet(ids) : PartyAllPartyGet(ids, 1);
    for (int i = 0; i < n; ++i) {
        const Unit *u = dataUnitOrgGet(ids[i]);
        const int bit = 1 << (agws ? ids[i] - 17 : ids[i]);
        int can, has = 0;

        if (cat == PM_CAT_ACC)
            can = MenuAccessoryEquipCheck(ids[i], id, -1);
        else
            can = MenuWeaponEquipCheck(ids[i], cat == PM_CAT_WEAPON ? id : half(dataAttGet(id), 0xc));
        for (int s = 0; s < 3; ++s) {
            if (cat != PM_CAT_ACC && !agws && s != setSlotTbl[ids[i] - 1])
                continue;
            if (cat == PM_CAT_WEAPON) /* some have a second id when they are on a right mount */
                has += u->weapon[s] && MenuRWeaponCheck2(u->weapon[s]) == id;
            else
                has += (cat == PM_CAT_ACC ? u->acc[s] : u->ammo[s]) == id;
        }
        if (can)
            w->can |= bit;
        if (has)
            w->has |= bit;
        w->equipped += has;
    }
}

static int percent(int rate)
{
    const int p = DISCOUNTS[rate] * 10;
    return p > 50 ? 50 : p;
}

/* The discount MenuBoxMoneyGet (menu_1.c:680) applies: an index of the levels, -1: none */
static int rate_of(int packed)
{
    const int id = PM_ID_OF(packed);
    int weapon = id;

    switch (PM_CAT_OF(packed)) {
    case PM_CAT_ITEM:
        return 0;
    case PM_CAT_AGWS:
        return 1;
    case PM_CAT_AMMO:
        weapon = half(dataAttGet(id), 0xc);
        if (!weapon)
            return -1;
        /* fall through */
    case PM_CAT_WEAPON:
        return half(dataWpnGet(weapon), 0xc) & 0x4000 ? 4 : 2;
    case PM_CAT_ACC:
        return id < 129 ? 4 : 3;
    default:
        return -1;
    }
}

/* The price at discount level 0, by the game's own function: the A.G.W.S. prices are inside it. */
static int base_price(int packed)
{
    unsigned char level[5];
    int price;
    memcpy(level, DISCOUNTS, sizeof level);
    memset(DISCOUNTS, 0, sizeof level);
    price = MenuBoxMoneyGet(packed, 0);
    memcpy(DISCOUNTS, level, sizeof level);
    return price;
}

/* The unit a frame or generator is for (menu_shop.c:4126: the first that takes the FRAME of that number,
   for generators as well; the two are numbered alike). */
static int part_unit(int id)
{
    for (int u = 17; u < 33; ++u)
        if (MenuFrameEquipCheck(u, id))
            return u;
    return 17;
}

/* ---- trying things on -------------------------------------------------------------- */

/* Where an A.G.W.S. can hold a weapon in this hand: a mount, 0: nowhere.  The camp menu offers the positions no
   other hand has (menu_agws_para_set.c:2494); the one the hand has now comes first. */
static int mount_for(int id, int weapon, int hand)
{
    const Unit *u = dataUnitOrgGet(id);
    int order[6] = {OptMntToWpnPos(u->mount[hand]), 1, 2, 3, 4, 5};

    for (int i = 0; i < 6; ++i) {
        int taken = order[i] < 1 || order[i] > 5, mount;
        for (int h = 0; h < 3; ++h)
            taken |= h != hand && OptMntToWpnPos(u->mount[h]) == order[i];
        if (!taken && (mount = MenuWeaponEquipPosCheck(id, weapon, order[i], hand)) != 0)
            return mount;
    }
    return 0;
}

/* can the thing go in this slot?  (menu_agws_para_set.c:2534, :2611, :2660; menu_para_pt_rate_get.c:5010) */
static int fits(int id, int cat, int thing, int slot)
{
    const Unit *u = dataUnitOrgGet(id);

    if (cat == PM_CAT_ACC)
        return MenuAccessoryEquipCheck(id, thing, slot) != 0;
    if (cat == PM_CAT_WEAPON)
        return id < 17 || mount_for(id, thing, slot);
    if (id < 17) /* Shion's only once she knows how to use it */
        return MenuBulletCheck2(u->weapon[slot], id) && half(dataAttGet(thing), 0xc) == u->weapon[slot];
    return MenuBulletCheck(u->weapon[slot], thing) != 0;
}

/* what is in a slot, 0: nothing */
static int in_slot(const Unit *u, int cat, int slot)
{
    switch (cat) {
    case PM_CAT_WEAPON: return u->weapon[slot] ? MenuRWeaponCheck2(u->weapon[slot]) : 0;
    case PM_CAT_AMMO: return u->ammo[slot];
    case PM_CAT_ACC: return u->acc[slot];
    case PM_CAT_FRAME: return u->frame;
    case PM_CAT_ENGINE: return u->engine;
    default: return 0;
    }
}

/* Puts a thing that fits into the record, as the camp menus do, but without the inventory */
static void put_in(Unit *u, int id, int cat, int thing, int slot)
{
    switch (cat) {
    case PM_CAT_WEAPON:
        if (id > 16) {
            const int mount = mount_for(id, thing, slot);
            u->mount[slot] = (signed char)mount;
            u->weapon[slot] = (short)MenuRWeaponCheck(thing, mount);
        } else {
            u->weapon[slot] = (short)thing;
        }
        u->ammo[slot] = (short)half(dataWpnGet(thing), 0x1a);
        break;
    case PM_CAT_AMMO: u->ammo[slot] = (short)thing; break;
    case PM_CAT_ACC: u->acc[slot] = (short)thing; break;
    case PM_CAT_FRAME: u->frame = (short)thing; break;
    case PM_CAT_ENGINE: u->engine = (short)thing; break;
    }
}

/* The stats now and with a thing that fits in a slot; the records are left as they were. */
static void try_on(int id, int cat, int thing, int slot, int32_t *now, int32_t *with)
{
    Kept k;
    Unit *u = keep(&k, id);

    stats_of(id, now);
    put_back(&k); /* the look at "now" must not lower the hp for the one at "with" */
    put_in(u, id, cat, thing, slot);
    stats_of(id, with);
    put_back(&k);
}

/* What a change is worth: all the stats together, only for a choice between slots.  WAGL does not count. */
static int gain(int id, const int32_t *now, const int32_t *with, int *lost)
{
    const int n = id > 16 ? PM_SHOP_A_WAGL : PM_SHOP_CHAR_STATS;
    int sum = 0;

    *lost = 0;
    for (int i = 0; i < n; ++i) {
        sum += with[i] - now[i];
        *lost |= with[i] < now[i];
    }
    return sum;
}

/* The skill that is lost when the thing takes a slot, 0: none */
static int lost_skill(int id, int cat, int thing, int slot)
{
    const int skill = cat == PM_CAT_ACC ? own_skill(dataUnitOrgGet(id)->acc[slot]) : 0;
    return skill != own_skill(thing) ? skill : 0;
}

/* An empty slot, else the one where no skill is lost and the thing gains most; -1: it fits nowhere */
static int best_slot(int id, int cat, int thing)
{
    const Unit *u = dataUnitOrgGet(id);
    const short *in = cat == PM_CAT_ACC ? u->acc : u->weapon;
    int best = -1, most = 0;

    if (id < 17 && cat != PM_CAT_ACC) /* a character's one weapon */
        return fits(id, cat, thing, setSlotTbl[id - 1]) ? setSlotTbl[id - 1] : -1;
    for (int s = 0; s < 3; ++s) {
        int32_t now[PM_SHOP_CHAR_STATS], with[PM_SHOP_CHAR_STATS];
        int sum, lost;
        if (!fits(id, cat, thing, s))
            continue;
        if (cat != PM_CAT_AMMO && !in[s])
            return s;
        try_on(id, cat, thing, s, now, with);
        sum = gain(id, now, with, &lost) - (lost_skill(id, cat, thing, s) ? 1000000 : 0);
        if (best < 0 || sum > most) {
            best = s;
            most = sum;
        }
    }
    return best;
}

/* PmShopStock.better, again whenever somebody's equipment has changed */
static void find_better(void)
{
    int changed = !worn_known;

    for (int id = 1; id < 33; ++id) {
        const Unit *u = dataUnitOrgGet(id);
        if (memcmp(worn[id], &u->engine, sizeof worn[id])) {
            memcpy(worn[id], &u->engine, sizeof worn[id]);
            changed = 1;
        }
    }
    if (!changed)
        return;
    worn_known = 1;
    for (int i = 0; i < stocks; ++i) {
        PmShopStock *s = &stock[i];
        const int cat = PM_CAT_OF(s->id), thing = PM_ID_OF(s->id);
        PmShopUsers who = {0};

        s->better = 0;
        users_of(&who, s->id, s->tab);
        for (int id = 1; id < 33; ++id) {
            const int bit = who.agws ? id > 16 ? 1 << (id - 17) : 0 : id < 8 ? 1 << id : 0;
            int32_t now[PM_SHOP_CHAR_STATS], with[PM_SHOP_CHAR_STATS];
            int slot, lost;
            if (!(who.can & ~who.has & bit) || (slot = best_slot(id, cat, thing)) < 0)
                continue;
            try_on(id, cat, thing, slot, now, with);
            if (gain(id, now, with, &lost) > 0 && !lost && !lost_skill(id, cat, thing, slot))
                s->better |= bit;
        }
    }
}

/* ---- the shop --------------------------------------------------------------------- */

static void build_stock(void)
{
    memset(stock, 0, sizeof stock);
    stocks = 0;
    worn_known = 0;
    for (int tab = 0; tab < PM_SHOP_TABS && !no_buy; ++tab) {
        int n;
        MenuShopSortSet(0, tab, 0, 0); /* the cards depend on the story: menu_shop.c:1149 */
        n = MenuSortCheck(0);
        for (int i = 0; i < n && stocks < PM_SHOP_STOCK_MAX; ++i) {
            PmShopStock *s = &stock[stocks++];
            const int packed = MenuSortGet(0, i), cat = PM_CAT_OF(packed), id = PM_ID_OF(packed);
            const int rate = rate_of(packed);

            s->id = packed;
            s->tab = tab;
            s->look = pm_look(s->id);
            s->price = MenuBoxMoneyGet(packed, 0);
            s->base_price = base_price(packed);
            s->discount = rate < 0 ? 0 : percent(rate);
            s->sell_price = MenuBoxMoneyGet(packed, 1);
            s->no_sale = cat == PM_CAT_AGWS || MenuShopNoSaleCheck(packed);
            if (cat == PM_CAT_WEAPON && own_ammo(id)) {
                s->ammo = PM_PACK(PM_CAT_AMMO, own_ammo(id));
                pm_name(s->ammo_name, sizeof s->ammo_name, s->ammo);
            }
            if (cat == PM_CAT_AMMO && half(dataAttGet(id), 0xc)) {
                s->weapon = PM_PACK(PM_CAT_WEAPON, half(dataAttGet(id), 0xc));
                pm_name(s->weapon_name, sizeof s->weapon_name, s->weapon);
            }
            if (cat == PM_CAT_ACC && own_skill(id))
                pm_name(s->skill, sizeof s->skill, PM_PACK(PM_CAT_SKILL, own_skill(id)));
            effect_of(packed, tab, s->effect);
            pm_name(s->name, sizeof s->name, packed);
            if (cat == PM_CAT_AGWS) /* menu_shop.c:782 */
                pm_text(s->desc, sizeof s->desc, D_004DB138[id >= 23 ? 0 : 1]);
            else
                pm_desc(s->desc, sizeof s->desc, packed);
            if (cat == PM_CAT_KEY) {
                pm_key_text(s->name);
                pm_key_text(s->desc);
            }
        }
    }
}

static void build_parts(void)
{
    memset(part, 0, sizeof part);
    parts = 0;
    for (int type = 18; type < 20 && tuning; ++type) { /* frames, engines */
        int n;
        MenuShopSortSet(0, type, 0, 0);
        n = MenuSortCheck(0);
        for (int i = 0; i < n && parts < PM_SHOP_PARTS_MAX; ++i) {
            PmShopPart *p = &part[parts++];
            p->id = MenuSortGet(0, i);
            p->price = MenuBoxMoneyGet(p->id, 0);
            p->unit = part_unit(PM_ID_OF(p->id));
            effect_of(p->id, -1, p->effect);
            pm_name(p->name, sizeof p->name, p->id);
            pm_name(p->unit_name, sizeof p->unit_name, PM_PACK(PM_CAT_AGWS, p->unit));
        }
    }
}

/* after everything that changes an A.G.W.S. */
static void build_units(void)
{
    int ids[16];

    units = PartyAgwsGet(ids);
    memset(unit, 0, sizeof unit);
    for (int i = 0; i < units; ++i) {
        PmShopUnit *p = &unit[i];
        int32_t s[PM_SHOP_AGWS_STATS];
        Kept k;
        const Unit *u = keep(&k, ids[i]);

        stats_of(ids[i], s);
        put_back(&k);
        p->id = ids[i];
        p->fhp_max = s[PM_SHOP_A_FHP];
        pm_name(p->name, sizeof p->name, PM_PACK(PM_CAT_AGWS, p->id));
        if (u->frame) {
            p->frame = PM_PACK(PM_CAT_FRAME, u->frame);
            pm_name(p->frame_name, sizeof p->frame_name, p->frame);
        }
        if (u->engine) {
            p->engine = PM_PACK(PM_CAT_ENGINE, u->engine);
            pm_name(p->engine_name, sizeof p->engine_name, p->engine);
        }
    }
}

/* What MenuShopMain (menu_shop.c:4395) does before its loop, without its windows and models */
int pm_shop_open(int shop_type)
{
    int ids[16];

    shop = 0;
    if (shop_type < 1 || shop_type > SHOPS) {
        xsg_logf("[pm] shop %d does not exist\n", shop_type);
        return 0;
    }
    if (xglCdSync() || xglCdReadFile(D_004C7AA8, shop_file, 0, 1) <= 0) {
        xsg_logf("[pm] shop %d: cannot read %s\n", shop_type, D_004C7AA8);
        return 0;
    }
    memcpy(ShopData, shop_file + (shop_type - 1) * sizeof ShopData, sizeof ShopData);
    xsg_mix_shop_open(ShopData, shop_type, shop_file);  /* a randomized game's stock (xsg_mix.h) */
    no_buy = shop_type == 20 || (shop_type == 6 && MenuEquipStealMaskCheck() == 1);
    MenuShopAgwsListChange();
    MenuScenarioNo = MenuScenarioNoGet();
    tuning = PartyAgwsGet(ids) != 0 && ShopData[7 * 20] != 0;
    shop = shop_type;
    build_stock();
    build_parts();
    build_units();
    return 1;
}

/* The stock as build_stock lists it, from the record lent to ShopData and sort list 0 (both idle while no shop is open).  Kept
   for each shop until the point, the party's A.G.W.S. or the lock on "Buy" change (the cards come with the story, an A.G.W.S.
   bought leaves the stock): the Map asks twice a second. */
enum { STOCK_NAMES = 24 };
struct stock_kept { int point, agws, ok, things; char name[STOCK_NAMES][PM_NAME]; };

int pm_shop_stock_names(int shop_type, char (*name)[PM_NAME], int max, int *things)
{
    static struct stock_kept kept[SHOPS];
    static int file_read;
    static unsigned short lent[sizeof ShopData / 2];
    int ids[16];

    *things = 0;
    if (shop || shop_type < 1 || shop_type > SHOPS)
        return -1;
    const int point = MenuScenarioNoGet(), agws = PartyAgwsGet(ids);
    const int ok = !(shop_type == 20 || (shop_type == 6 && MenuEquipStealMaskCheck() == 1));
    struct stock_kept *k = &kept[shop_type - 1];
    if (!k->point || k->point != point || k->agws != agws || k->ok != ok) {
        if (!file_read && (xglCdSync() || xglCdReadFile(D_004C7AA8, shop_file, 0, 1) <= 0))
            return -1;
        file_read = 1;
        k->point = point, k->agws = agws, k->ok = ok, k->things = 0;
        memcpy(lent, ShopData, sizeof lent);
        memcpy(ShopData, shop_file + (shop_type - 1) * sizeof ShopData, sizeof ShopData);
        xsg_mix_shop_open(ShopData, shop_type, shop_file);
        MenuShopAgwsListChange();
        MenuScenarioNo = point;
        for (int tab = 0; tab < PM_SHOP_TABS && k->ok; ++tab) {
            MenuShopSortSet(0, tab, 0, 0);
            for (int i = 0, n = MenuSortCheck(0); i < n; ++i, ++k->things)
                if (k->things < STOCK_NAMES) {
                    const int packed = MenuSortGet(0, i);
                    pm_name(k->name[k->things], PM_NAME, packed);
                    if (PM_CAT_OF(packed) == PM_CAT_KEY)
                        pm_key_text(k->name[k->things]);
                }
        }
        memcpy(ShopData, lent, sizeof lent);
    }
    *things = k->things;
    for (int i = 0; i < k->things && i < max && i < STOCK_NAMES; ++i)
        memcpy(name[i], k->name[i], PM_NAME);
    return k->ok;
}

int pm_shop_held(int packed)
{
    const int cat = PM_CAT_OF(packed), id = PM_ID_OF(packed);

    if (pm_owned(packed))
        return 1;
    for (int unit = 1; unit < 33 && (cat == PM_CAT_WEAPON || cat == PM_CAT_ACC); ++unit) {
        const Unit *u = dataUnitOrgGet(unit);
        for (int s = 0; s < 3; ++s)   /* (a weapon on an A.G.W.S.'s right mount has a second id, as in users_of) */
            if (cat == PM_CAT_ACC ? u->acc[s] == id : u->weapon[s] && MenuRWeaponCheck2(u->weapon[s]) == id)
                return 1;
    }
    return 0;
}

/* All MenuShopMain does after its loop is to reload what its models and textures overwrote. */
void pm_shop_close(void)
{
    shop = 0;
}

static int room_for(int packed)
{
    const int n = PM_SHOP_STACK - pm_owned(packed);
    return n > 0 ? n : 0;
}

/* The lists of the "Sell" tabs (menu_shop.c:1389) */
static int sell_list(int tab)
{
    static const struct { int type, filter; } sets[PM_SHOP_TABS] = {
        {1, 0}, {4, -1}, {16, -1}, {8, -1}, {4, -2}, {16, -2}, {8, -2}, {0, 0}, {2, -1},
    };
    MenuSortSet(0, sets[tab].type, sets[tab].filter);
    return MenuSortCheck(0);
}

static int can_be_sold(int packed)
{
    for (int tab = 0; tab < PM_SHOP_TABS; ++tab) {
        const int n = sell_list(tab);
        for (int i = 0; i < n; ++i)
            if (MenuSortGet(0, i) == packed)
                return 1;
    }
    return 0;
}

static void why_not_buy(char *dst, int size)
{
    const char *why = "";
    if (no_buy && shop == 6)
        why = _("This shop sells nothing while your equipment is missing.");
    else if (!stocks)
        why = _("This shop has nothing for sale.");
    snprintf(dst, (size_t)size, "%s", why);
}

void pm_shop_publish(PmShop *out)
{
    const int money = dataMoneyBoxChk();
    int ids[16];

    if (!shop)
        return;
    out->open = 1;
    out->shop = shop;
    out->money = money;
    out->can_buy = stocks != 0;
    out->can_tune = tuning;
    for (int i = 0; i < 5; ++i)
        out->discount[i] = percent(i);
    why_not_buy(out->why_not_buy, sizeof out->why_not_buy);
    pm_text(out->name, sizeof out->name, msg00_0_0036DAF0[0]);
    for (int i = 0; i < PM_SHOP_TABS; ++i)
        pm_text(out->tab_name[i], sizeof out->tab_name[i], msg00_0_0036DAF0[3 + i]);
    for (int i = 0; i < PM_SHOP_EFFECTS; ++i)
        pm_text(out->char_stat[i], sizeof out->char_stat[i], msg00_9[i]);
    for (int i = 0; i < PM_SHOP_AGWS_STATS; ++i)
        pm_text(out->agws_stat[i], sizeof out->agws_stat[i], msg01_10[i]);

    out->chars = PartyAllPartyGet(ids, 1);
    for (int i = 0; i < out->chars; ++i) {
        out->chr[i].id = ids[i];
        pm_name(out->chr[i].name, sizeof out->chr[i].name, PM_PACK(PM_CAT_CHAR, ids[i]));
    }
    out->units = units;
    memcpy(out->unit, unit, (size_t)units * sizeof unit[0]);
    for (int i = 0; i < units; ++i) {
        PmShopUnit *u = &out->unit[i];
        u->fhp = dataUnitOrgGet(u->id)->hp;
        u->repair = u->fhp == u->fhp_max ? PM_SHOP_FULL : money < PM_SHOP_REPAIR_PRICE ? PM_SHOP_POOR : PM_SHOP_OK;
    }

    find_better();
    out->stocks = stocks;
    memcpy(out->stock, stock, (size_t)stocks * sizeof stock[0]);
    for (int i = 0; i < stocks; ++i) {
        PmShopStock *s = &out->stock[i];
        const int room = s->tab == PM_SHOP_AGWS_UNITS ? 1 : room_for(s->id);
        s->owned = pm_owned(s->id);
        s->max_buy = s->price > 0 && money / s->price < room ? money / s->price : room;
        s->state = !room ? PM_SHOP_FULL : !s->max_buy ? PM_SHOP_POOR : PM_SHOP_OK;
        users_of(&s->users, s->id, s->tab);
    }
    out->parts = parts;
    memcpy(out->part, part, (size_t)parts * sizeof part[0]);
    for (int i = 0; i < parts; ++i) {
        PmShopPart *p = &out->part[i];
        const Unit *u = dataUnitOrgGet(p->unit);
        p->state = p->price > money ? PM_SHOP_POOR : PM_SHOP_OK;
        p->unit_owned = PartyTakeAgwsCheck(p->unit) != 0;
        p->installed = (PM_CAT_OF(p->id) == PM_CAT_FRAME ? u->frame : u->engine) == PM_ID_OF(p->id);
    }

    for (int tab = 0; tab < PM_SHOP_TABS; ++tab) {
        const int n = sell_list(tab);
        for (int i = 0; i < n && out->sells < PM_SHOP_SELL_MAX; ++i) {
            PmShopSell *s = &out->sell[out->sells++];
            s->id = MenuSortGet(0, i);
            s->tab = tab;
            s->look = pm_look(s->id);
            s->state = MenuShopNoSaleCheck(s->id) ? PM_SHOP_NO_SALE : PM_SHOP_OK;
            s->price = MenuBoxMoneyGet(s->id, 1);
            s->owned = pm_owned(s->id);
            users_of(&s->users, s->id, tab);
            pm_name(s->name, sizeof s->name, s->id);
            pm_desc(s->desc, sizeof s->desc, s->id);
            if (tab == PM_SHOP_CARDS) {
                pm_key_text(s->name);
                pm_key_text(s->desc);
            }
        }
    }
    out->can_sell = out->sells != 0;
}

/* ---- commands --------------------------------------------------------------------- */

/* States 0x30, 0xA0, 0xA2 and 0xA4 with mode 0 (menu_shop.c:3763, :3807, :3919, :3955) */
static int buy(PmReply *r, int packed, int count)
{
    const PmShopStock *s = 0;
    int cost, owned;

    for (int i = 0; i < stocks; ++i)
        if (stock[i].id == packed)
            s = &stock[i];
    if (!s)
        return pm_bad(r, "shop: not in stock");
    if (count < 1 || count > PM_SHOP_STACK || (s->tab == PM_SHOP_AGWS_UNITS && count != 1))
        return pm_bad(r, "shop: no such quantity");
    owned = pm_owned(packed);
    if (s->tab != PM_SHOP_AGWS_UNITS && owned + count > PM_SHOP_STACK) {
        if (owned >= PM_SHOP_STACK)
            return pm_deny(r, "You cannot carry any more of this.");
        return pm_deny(r, "You can carry only %d more of this.", PM_SHOP_STACK - owned);
    }
    cost = s->price * count;
    if (cost > dataMoneyBoxChk())
        return pm_deny(r, "This costs %d G. You have %d G.", cost, dataMoneyBoxChk());
    for (int i = 0; i < count; ++i)
        MenuBoxInc(packed); /* an A.G.W.S.: PartyTakeAgwsOn */
    dataMoneyBoxDec(cost);
    r->val[0] = dataMoneyBoxChk();
    r->val[1] = cost;
    r->val[2] = s->tab == PM_SHOP_AGWS_UNITS ? 1 : pm_owned(packed);
    if (s->tab == PM_SHOP_AGWS_UNITS) {
        MenuShopAgwsListChange();
        build_stock(); /* s is gone */
        build_units();
    }
    return r->code = PM_OK;
}

/* The same states with mode 1 (menu_shop.c:3773, :3863, :3925) */
static int sell(PmReply *r, int packed, int count)
{
    const int had = dataMoneyBoxChk();
    int owned;

    if (count < 1 || count > PM_SHOP_STACK)
        return pm_bad(r, "shop: no such quantity");
    if (!can_be_sold(packed))
        return pm_deny(r, "You have none of this to sell.");
    if (MenuShopNoSaleCheck(packed))
        return pm_deny(r, "The shop does not take this.");
    owned = pm_owned(packed);
    if (count > owned)
        return pm_deny(r, "You have only %d of this.", owned);
    for (int i = 0; i < count; ++i)
        MenuBoxDec(packed);
    dataMoneyBoxInc(MenuBoxMoneyGet(packed, 1) * count);
    r->val[0] = dataMoneyBoxChk();
    r->val[1] = r->val[0] - had;
    r->val[2] = pm_owned(packed);
    return r->code = PM_OK;
}

/* State 0xD6 (menu_shop.c:4245), after 0xD0's check of the money */
static int tune(PmReply *r, int packed)
{
    const PmShopPart *p = 0;
    const int cat = PM_CAT_OF(packed);
    Unit *u;
    short *place;

    if (!tuning)
        return pm_deny(r, "There is no A.G.W.S. tuning here.");
    for (int i = 0; i < parts; ++i)
        if (part[i].id == packed)
            p = &part[i];
    if (!p)
        return pm_bad(r, "shop: not a part it sells");
    if (p->price > dataMoneyBoxChk())
        return pm_deny(r, "This costs %d G. You have %d G.", (int)p->price, dataMoneyBoxChk());
    u = dataUnitOrgGet(p->unit);
    place = cat == PM_CAT_FRAME ? &u->frame : &u->engine;
    r->val[2] = *place ? PM_PACK(cat, *place) : 0;
    *place = (short)PM_ID_OF(packed);
    MenuAgwsParaSet(p->unit, 0); /* lowers the FHP to a smaller maximum, never raises them */
    dataMoneyBoxDec(p->price);
    r->val[0] = dataMoneyBoxChk();
    r->val[1] = p->price;
    r->val[3] = p->unit;
    build_units();
    return r->code = PM_OK;
}

/* States 0xC0, 0xC2 and 0xC6 (menu_shop.c:4010, :4043, :4090) */
static int repair(PmReply *r, int id)
{
    int attack[4], defense[4];
    char name[PM_NAME];
    int full;
    Unit *u;
    Kept k;

    if (id < 17 || id > 32)
        return pm_bad(r, "shop: no such A.G.W.S.");
    if (!tuning)
        return pm_deny(r, "There is no A.G.W.S. tuning here.");
    pm_name(name, sizeof name, PM_PACK(PM_CAT_AGWS, id));
    if (!PartyTakeAgwsCheck(id))
        return pm_deny(r, "You do not have the %s.", name);
    u = keep(&k, id);
    full = MenuCharHpCheck(id);
    put_back(&k);
    if (full)
        return pm_deny(r, "The FHP of the %s are already full.", name);
    if (dataMoneyBoxChk() < PM_SHOP_REPAIR_PRICE)
        return pm_deny(r, "This costs %d G. You have %d G.", PM_SHOP_REPAIR_PRICE, dataMoneyBoxChk());
    u->hp = (unsigned short)calcTotalParaMenu(id, attack, defense)->max_hp;
    dataMoneyBoxDec(PM_SHOP_REPAIR_PRICE);
    r->val[0] = dataMoneyBoxChk();
    r->val[1] = u->hp;
    build_units();
    return r->code = PM_OK;
}

/* The PS2 page compares only frames and generators (MenuShopParaSet 3 and 4, menu_shop.c:3143); weapons,
   accessories and ammo are tried on as the camp menus do it. */
static int preview(PmReply *r, int packed, int id, int slot)
{
    static const int last[] = {[PM_CAT_WEAPON] = 114, [PM_CAT_AMMO] = 178, [PM_CAT_ACC] = 180, [PM_CAT_AGWS] = 32,
                               [PM_CAT_FRAME] = 40, [PM_CAT_ENGINE] = 40};
    const int cat = PM_CAT_OF(packed), thing = PM_ID_OF(packed);
    int32_t *v = r->val;
    int can, fit, old, agws;

    if (cat < 0 || cat >= (int)(sizeof last / sizeof last[0]) || !last[cat] || thing < 1 || thing > last[cat] ||
        (cat == PM_CAT_AGWS && thing < 17))
        return pm_bad(r, "shop: nothing to preview");
    if (cat == PM_CAT_AGWS)
        id = thing;
    else if (cat >= PM_CAT_FRAME && !id)
        id = part_unit(thing);
    agws = id > 16;
    if (id < 1 || id > 32 || (!agws && (id > 7 || id == 4)))
        return pm_bad(r, "shop: no such unit");
    if (slot < -1 || slot > 2)
        return pm_bad(r, "shop: no such slot");

    if (cat == PM_CAT_WEAPON || cat == PM_CAT_AMMO) {
        const int weapon = cat == PM_CAT_WEAPON ? thing : half(dataAttGet(thing), 0xc);
        can = weapon && MenuWeaponEquipCheck(id, weapon);
        if (!agws)
            slot = setSlotTbl[id - 1];
    } else if (cat == PM_CAT_ACC) { /* its mask means characters or A.G.W.S. by the number alone */
        can = agws == (thing >= 129) && MenuAccessoryEquipCheck(id, thing, -1);
    } else if (cat == PM_CAT_AGWS) {
        can = 1;
    } else {
        can = agws && (cat == PM_CAT_FRAME ? MenuFrameEquipCheck(id, thing) : MenuEngineEquipCheck(id, thing));
    }
    if (cat >= PM_CAT_AGWS)
        slot = 0;
    else if (slot < 0 && (!can || (slot = best_slot(id, cat, thing)) < 0))
        slot = 0;
    fit = can && (cat >= PM_CAT_AGWS || fits(id, cat, thing, slot));
    old = in_slot(dataUnitOrgGet(id), cat, slot);
    if (fit && cat != PM_CAT_AGWS) {
        try_on(id, cat, thing, slot, v + PM_SHOP_PV_NOW, v + PM_SHOP_PV_WITH);
        if (cat == PM_CAT_ACC) {
            const int brings = own_skill(thing), goes = lost_skill(id, cat, thing, slot);
            char name[2][PM_NAME] = {"", ""};
            if (brings && brings != own_skill(old))
                pm_name(name[0], PM_NAME, PM_PACK(PM_CAT_SKILL, brings));
            if (goes)
                pm_name(name[1], PM_NAME, PM_PACK(PM_CAT_SKILL, goes));
            snprintf(r->msg, sizeof r->msg, "%s\n%s", name[0], name[1]);
        }
    } else {
        Kept k;
        keep(&k, id);
        stats_of(id, v + PM_SHOP_PV_NOW);
        put_back(&k);
        memcpy(v + PM_SHOP_PV_WITH, v + PM_SHOP_PV_NOW, PM_SHOP_CHAR_STATS * sizeof v[0]);
    }

    v[PM_SHOP_PV_CAN] = can != 0;
    v[PM_SHOP_PV_FITS] = fit != 0;
    v[PM_SHOP_PV_SLOT] = slot;
    v[PM_SHOP_PV_OLD] = old ? PM_PACK(cat, old) : 0;
    v[PM_SHOP_PV_COUNT] = agws ? PM_SHOP_AGWS_STATS : PM_SHOP_CHAR_STATS;
    return r->code = PM_OK;
}

int pm_shop_cmd(const PmCmd *c, PmReply *r)
{
    if (!shop)
        return pm_bad(r, "shop: none is open");
    switch (c->op) {
    case PM_SHOP_BUY:
        return buy(r, c->arg[0], c->arg[1]);
    case PM_SHOP_SELL:
        return sell(r, c->arg[0], c->arg[1]);
    case PM_SHOP_TUNE:
        return tune(r, c->arg[0]);
    case PM_SHOP_REPAIR:
        return repair(r, c->arg[0]);
    case PM_SHOP_PREVIEW:
        return preview(r, c->arg[0], c->arg[1], c->arg[2]);
    default:
        return pm_bad(r, "shop: no such op");
    }
}
