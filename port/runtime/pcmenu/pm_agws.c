/* The native PC menu, game side: A.G.W.S. (src/main/menu_agws_para_set.c).  Rules: port/docs/spec/agws.md. */
#include "pm_agws.h"

#include "pm_common.h"

/* the game's */
typedef struct { /* dataUnitOrgGet's record (calc.h CalcCharParaData), 0x180 bytes; calcTotalParaMenu returns the same shape */
    short max_hp, max_ep;               /* +0x00 */
    unsigned short attack, armor, ether_attack, ether_armor;
    signed char dex, eva, agility;      /* +0x0C */
    unsigned char pad_0f[0x34 - 0x0f];
    short hp, ep;                       /* +0x34 */
    unsigned char pad_38[0x54 - 0x38];
    short agws;                         /* +0x54: the A.G.W.S. this character pilots */
    short engine, frame;
    signed char mount[4];               /* +0x5A */
    short weapon[3];                    /* +0x5E */
    short acc[3];                       /* +0x64 */
    short ammo[3];                      /* +0x6A */
    unsigned char pad_70[0x180 - 0x70];
} Org;
_Static_assert(sizeof(Org) == 0x180, "");
_Static_assert(__builtin_offsetof(Org, weapon) == 0x5e && __builtin_offsetof(Org, ammo) == 0x6a, "");
extern Org *dataUnitOrgGet(int id);
extern Org *calcTotalParaMenu(int id, int *attack, int *defense);
extern unsigned char *dataWpnGet(int weapon);
extern unsigned char *dataAttGet(int ammo);
extern unsigned char *dataAccGet(int acc);
extern unsigned char *dataFrmGet(int frame);
extern unsigned char *dataEngGet(int engine);
extern int unitAgwsPilotGet(int agws);
extern int PartyTakeAgwsCheck(int id);
extern int PartyAllPartyGet(int *out, int mode);
extern int PartyAttackerCheck(int id);
extern int MenuMainAgwsCheck(int id);
extern int MenuEquipStealMaskCheck(void);
extern int MenuAgwsPilotCheck(int id);
extern int MenuWeaponEquipPosCheck(int id, int weapon, int position, int slot); /* the mount code, 0: refused */
extern int MenuAccessoryEquipCheck(int id, int acc, int slot);
extern int MenuBulletCheck(int weapon, int ammo);
extern int MenuRWeaponCheck(int weapon, int mount);     /* three launchers have a second id for the right arm */
extern int MenuRWeaponCheck2(int weapon);               /* ... and back */
extern int OptMntToWpnPos(int mount);
extern int OptMntToPosEquip2(int mount);
extern int WpnPosToOptMnt(int position, int weapon);
extern void dataWpnBoxInc(int id);
extern void dataWpnBoxDec(int id);
extern int dataBltBoxChk(int id);
extern void dataBltBoxInc(int id);
extern void dataBltBoxDec(int id);
extern int dataAccBoxInc(int id);
extern void dataAccBoxDec(int id);
extern char *msg02_3_0036D9A0[6];                       /* the positions' names */

enum { WEAPON_FIRST = 70, WEAPON_LAST = 114, AMMO_FIRST = 64, AMMO_LAST = 178, ACC_FIRST = 129, ACC_LAST = 180 };

static int s16_at(const unsigned char *p, int off)
{
    int16_t v;
    memcpy(&v, p + off, sizeof v);
    return v;
}

/* dataWpnGet's record */
static int weapon_users(int w) { return s16_at(dataWpnGet(w), 0x08) & 0xffff; }
static int weapon_load(int w) { return dataWpnGet(w)[0x11]; }
static int weapon_shots(int w) { return dataWpnGet(w)[0x10]; }
static int weapon_ammo(int w) { return s16_at(dataWpnGet(w), 0x1a); }
static int weapon_armor(int w) { return s16_at(dataWpnGet(w), 0x1c); }
/* WAGL counts the plain id's (menu_agws_para_set.c:20) */
static int weapon_wagl(int w) { return s16_at(dataWpnGet(MenuRWeaponCheck2(w)), 0x12); }

/* A weapon with shots hits with its ammo's attack (calc.c calcWpnAtkGet). */
static int weapon_attack(int w, int ammo)
{
    if (weapon_shots(w))
        return ammo > 0 ? s16_at(dataAttGet(ammo), 0) : 0;
    return s16_at(dataWpnGet(w), 0);
}

static int capacity(int id) { return id == 27 ? 2 : 3; } /* menu_1.c:1063 */

/* Whether the weapon list of a position shows the weapon (menu_1.c MenuSortSet, filter position | 0x2000):
   a rule of its own, stricter than MenuWeaponEquipPosCheck. */
static int weapon_listed(int w, int position)
{
    const unsigned char *rec = dataWpnGet(w);
    int mounts = rec[0x0e], bits = 0x88, i;

    if (!(s16_at(rec, 0x0c) & 0x2000))
        return 0;
    for (i = 0; i < 2; i++, bits >>= 1)
        if (mounts & bits) {
            mounts &= bits;
            break;
        }
    return (mounts & OptMntToPosEquip2(WpnPosToOptMnt(position, w) & 0xff)) != 0;
}

/* The positions the other slots leave (menu_agws_para_set.c:2494); a mount code counts even without a weapon. */
static int free_positions(const Org *o, int slot)
{
    int free = 0, position, i;

    for (position = PM_AGWS_POS_R_ARM; position < PM_AGWS_POS_L_ALT; position++) {
        for (i = 0; i < PM_AGWS_SLOTS; i++)
            if (i != slot && OptMntToWpnPos(o->mount[i]) == position)
                break;
        if (i == PM_AGWS_SLOTS)
            free |= 1 << position;
    }
    return free;
}

static int load_without(const Org *o, int slot)
{
    int load = 0, i;

    for (i = 0; i < PM_AGWS_SLOTS; i++)
        if (i != slot && o->weapon[i])
            load += weapon_load(o->weapon[i]);
    return load;
}

typedef struct {
    int32_t v[PM_AGWS_STATS];
    int32_t ep;                 /* the pilot's EP now */
} Stats;

/* MenuAgwsParaSet's values.  The calculation caps the current HP and EP of the machine and of its pilot at the
   maximum it finds (calc.c:342), which must not happen for a look at a snapshot or a preview. */
static void stats_get(int id, Stats *s)
{
    int attack[4] = {0}, defense[4] = {0}, i;
    const int pilot = unitAgwsPilotGet(id);
    Org *o = dataUnitOrgGet(id), *p = pilot ? dataUnitOrgGet(pilot) : 0;
    const short hp = o->hp, ep = o->ep, pilot_hp = p ? p->hp : 0, pilot_ep = p ? p->ep : 0;
    const Org *t = calcTotalParaMenu(id, attack, defense);

    s->v[PM_AGWS_HP] = t->max_hp;
    s->v[PM_AGWS_POW] = (short)(t->attack + attack[0] + attack[1] + attack[2]);
    s->v[PM_AGWS_ARM] = (short)(t->armor + defense[0]);
    s->v[PM_AGWS_EARM] = (short)(t->ether_armor + defense[1]);
    s->v[PM_AGWS_AGL] = t->agility;
    s->v[PM_AGWS_WAGL] = 0;
    for (i = 0; i < PM_AGWS_SLOTS; i++)
        if (o->weapon[i])
            s->v[PM_AGWS_WAGL] += weapon_wagl(o->weapon[i]);
    s->v[PM_AGWS_EP] = t->max_ep;
    s->v[PM_AGWS_EATK] = (short)t->ether_attack;
    s->v[PM_AGWS_DEX] = t->dex;
    s->v[PM_AGWS_EVA] = t->eva;
    s->ep = t->ep;
    o->hp = hp, o->ep = ep;
    if (p)
        p->hp = pilot_hp, p->ep = pilot_ep;
}

/* The calculation prints two log lines for a machine with a pilot: only when something it reads has changed. */
static const Stats *stats_cached(int id)
{
    static struct {
        Org unit, pilot;
        int pilot_id, valid;
        Stats s;
    } cache[PM_AGWS], *c;
    const int pilot = unitAgwsPilotGet(id);
    const Org *o = dataUnitOrgGet(id), *p = pilot ? dataUnitOrgGet(pilot) : 0;

    c = &cache[id - 17];
    if (!c->valid || c->pilot_id != pilot || memcmp(&c->unit, o, sizeof *o) || (p && memcmp(&c->pilot, p, sizeof *p))) {
        stats_get(id, &c->s);
        c->unit = *o;
        if (p)
            c->pilot = *p;
        c->pilot_id = pilot;
        c->valid = 1;
    }
    return &c->s;
}

static void fitted(PmAgwsFitted *f, int cat, int id)
{
    f->id = id;
    pm_name(f->name, sizeof f->name, PM_PACK(cat, id));
    pm_desc(f->desc, sizeof f->desc, PM_PACK(cat, id));
}

static void publish_unit(PmAgwsUnit *u, int id)
{
    const Org *o = dataUnitOrgGet(id);
    const Stats *s = stats_cached(id);
    int i;

    u->owned = 1;
    u->fixed = !MenuMainAgwsCheck(id);
    pm_name(u->name, sizeof u->name, PM_PACK(PM_CAT_AGWS, id));
    memcpy(u->stat, s->v, sizeof u->stat);
    u->hp = o->hp < u->stat[PM_AGWS_HP] ? o->hp : u->stat[PM_AGWS_HP];
    u->pilot = MenuAgwsPilotCheck(id);
    if (u->pilot) {
        u->ep = s->ep;
        pm_name(u->pilot_name, sizeof u->pilot_name, PM_PACK(PM_CAT_CHAR, u->pilot));
        u->pilot_active = PartyAttackerCheck(u->pilot) != 0;
    }
    u->load = load_without(o, -1);
    u->capacity = capacity(id);
    for (i = 0; i < PM_AGWS_SLOTS; i++) {
        PmAgwsSlot *d = &u->slot[i];
        const int w = o->weapon[i];

        d->positions = free_positions(o, i);
        if (o->acc[i])
            fitted(&u->acc[i], PM_CAT_ACC, o->acc[i]);
        if (!w)
            continue;
        d->weapon = MenuRWeaponCheck2(w);
        pm_name(d->name, sizeof d->name, PM_PACK(PM_CAT_WEAPON, d->weapon));
        pm_desc(d->desc, sizeof d->desc, PM_PACK(PM_CAT_WEAPON, d->weapon));
        d->position = OptMntToWpnPos(o->mount[i]);
        d->attack = weapon_attack(w, o->ammo[i]);
        d->armor = weapon_armor(w);
        d->wagl = weapon_wagl(w);
        d->load = weapon_load(w);
        d->takes_ammo = MenuBulletCheck(w, -1) != 0;
        if (d->takes_ammo && o->ammo[i]) {
            d->ammo = o->ammo[i];
            pm_name(d->ammo_name, sizeof d->ammo_name, PM_PACK(PM_CAT_AMMO, d->ammo));
            pm_desc(d->ammo_desc, sizeof d->ammo_desc, PM_PACK(PM_CAT_AMMO, d->ammo));
            d->ammo_standard = d->ammo == weapon_ammo(w);
        }
    }
    if (o->frame) {
        const unsigned char *f = dataFrmGet(o->frame);

        fitted(&u->frame, PM_CAT_FRAME, o->frame);
        u->frame_hp = s16_at(f, 0x08);
        u->frame_arm = s16_at(f, 0x0a);
        u->frame_earm = s16_at(f, 0x0c);
        u->frame_agl = f[0x0e];
    }
    if (o->engine) {
        fitted(&u->engine, PM_CAT_ENGINE, o->engine);
        u->engine_pow = s16_at(dataEngGet(o->engine), 0x08);
    }
}

/* The units whose equipment can be changed: owned and not the two story machines. */
static int changeable(int id)
{
    return PartyTakeAgwsCheck(id) && MenuMainAgwsCheck(id);
}

static void publish_weapon(PmAgwsWeapon *d, int w)
{
    const int users = weapon_users(w);
    int n, slot, position;

    d->id = w;
    d->stock = pm_owned(PM_PACK(PM_CAT_WEAPON, w));
    pm_name(d->name, sizeof d->name, PM_PACK(PM_CAT_WEAPON, w));
    pm_desc(d->desc, sizeof d->desc, PM_PACK(PM_CAT_WEAPON, w));
    d->attack = weapon_attack(w, weapon_ammo(w));
    d->armor = weapon_armor(w);
    d->wagl = weapon_wagl(w);
    d->load = weapon_load(w);
    d->ap = dataWpnGet(w)[0x0f];
    d->shots = weapon_shots(w);
    d->takes_ammo = MenuBulletCheck(w, -1) != 0;
    for (position = PM_AGWS_POS_R_ARM; position < PM_AGWS_POS_L_ALT; position++)
        if (weapon_listed(w, position))
            d->positions |= 1 << position;
    for (n = 0; n < PM_AGWS; n++) {
        if (!(users & 0x8000 >> n))
            continue;
        d->users |= 1 << n;
        if (!changeable(17 + n))
            continue;
        for (slot = 0; slot < PM_AGWS_SLOTS; slot++) {
            const int can = d->positions & free_positions(dataUnitOrgGet(17 + n), slot);

            for (position = PM_AGWS_POS_R_ARM; position < PM_AGWS_POS_L_ALT; position++)
                if ((can & 1 << position) && MenuWeaponEquipPosCheck(17 + n, w, position, slot))
                    d->fit[n][slot] |= 1 << position;
        }
    }
}

static void publish_ammo(PmAgwsAmmo *d, int a)
{
    int n, slot;

    d->id = a;
    d->stock = pm_owned(PM_PACK(PM_CAT_AMMO, a));
    pm_name(d->name, sizeof d->name, PM_PACK(PM_CAT_AMMO, a));
    pm_desc(d->desc, sizeof d->desc, PM_PACK(PM_CAT_AMMO, a));
    d->attack = s16_at(dataAttGet(a), 0x00);
    d->weapon = s16_at(dataAttGet(a), 0x0c);
    for (n = 0; n < PM_AGWS; n++)
        if (changeable(17 + n))
            for (slot = 0; slot < PM_AGWS_SLOTS; slot++)
                if (MenuBulletCheck(dataUnitOrgGet(17 + n)->weapon[slot], a))
                    d->fit[n] |= 1 << slot;
}

static void publish_acc(PmAgwsAcc *d, int a)
{
    int n, slot;

    d->id = a;
    d->stock = pm_owned(PM_PACK(PM_CAT_ACC, a));
    pm_name(d->name, sizeof d->name, PM_PACK(PM_CAT_ACC, a));
    pm_desc(d->desc, sizeof d->desc, PM_PACK(PM_CAT_ACC, a));
    d->armor = dataAccGet(a)[0x0c];
    d->ether_armor = dataAccGet(a)[0x0d];
    for (n = 0; n < PM_AGWS; n++)
        if (changeable(17 + n))
            for (slot = 0; slot < PM_AGWS_SLOTS; slot++)
                if (MenuAccessoryEquipCheck(17 + n, a, slot))
                    d->fit[n] |= 1 << slot;
}

static int never_pilots(int chr) { return chr == 2 || chr == 5; } /* KOS-MOS, Ziggy: menu_1.c:1746 */

void pm_agws_publish(PmAgws *out)
{
    int party[8], n, i;

    out->equipment_hidden = MenuEquipStealMaskCheck();
    for (i = 0; i < 6; i++)
        pm_text(out->position_name[1 + i], sizeof out->position_name[1 + i], msg02_3_0036D9A0[i]);
    for (n = 0; n < PM_AGWS; n++) {
        out->unit[n].id = 17 + n;
        if (PartyTakeAgwsCheck(17 + n)) {
            publish_unit(&out->unit[n], 17 + n);
            out->owned++;
        }
    }
    if (!out->equipment_hidden) { /* menu_1.c MenuSortSet: nothing is listed while the equipment is taken away */
        for (i = WEAPON_FIRST; i <= WEAPON_LAST; i++)
            if (pm_owned(PM_PACK(PM_CAT_WEAPON, i)) > 0)
                publish_weapon(&out->weapon[out->weapons++], i);
        for (i = AMMO_FIRST; i <= AMMO_LAST; i++)
            if (pm_owned(PM_PACK(PM_CAT_AMMO, i)) > 0)
                publish_ammo(&out->ammo[out->ammos++], i);
        for (i = ACC_FIRST; i <= ACC_LAST; i++)
            if (pm_owned(PM_PACK(PM_CAT_ACC, i)) > 0)
                publish_acc(&out->acc[out->accs++], i);
    }
    n = PartyAllPartyGet(party, 1);
    for (i = 0; i < n && i < PM_AGWS_PILOTS; i++) {
        PmAgwsPilot *d = &out->pilot[out->pilots++];

        d->id = party[i];
        pm_name(d->name, sizeof d->name, PM_PACK(PM_CAT_CHAR, party[i]));
        d->can_pilot = !never_pilots(party[i]);
        d->active = PartyAttackerCheck(party[i]) != 0;
        d->agws = dataUnitOrgGet(party[i])->agws;
    }
}

/* ---- the commands ------------------------------------------------------------------------------- */

static const char *name_of(int cat, int id)
{
    static char buf[4][PM_NAME];
    static int next;
    char *d = buf[next++ & 3];

    pm_name(d, PM_NAME, PM_PACK(cat, id));
    return d;
}
#define UNIT(id) name_of(PM_CAT_AGWS, id)
#define WEAPON(id) name_of(PM_CAT_WEAPON, MenuRWeaponCheck2(id))
#define AMMO(id) name_of(PM_CAT_AMMO, id)
#define ACC(id) name_of(PM_CAT_ACC, id)
#define CHAR(id) name_of(PM_CAT_CHAR, id)

static const char *position_name(int position)
{
    static char buf[PM_NAME];

    pm_text(buf, sizeof buf, msg02_3_0036D9A0[position - 1]);
    return buf;
}

/* In stock and shown in the list, else the denial */
static int in_stock(PmReply *r, int cat, int id)
{
    if (MenuEquipStealMaskCheck()) {
        pm_deny(r, "The party's equipment has been taken away.");
        return 0;
    }
    if (pm_owned(PM_PACK(cat, id)) <= 0) {
        pm_deny(r, "There is no %s in stock.", name_of(cat, id));
        return 0;
    }
    return 1;
}

static int two_handed(int w) { return w == 0x4f || w == 0x54; } /* HMR-AG5, LG100VX: menu_1.c:1123, 1163 */

/* The mount code, or 0 with the reason.  MenuWeaponEquipPosCheck decides; the tests before it only find the words. */
static int weapon_mount(PmReply *r, int id, int slot, int position, int w)
{
    const Org *o = dataUnitOrgGet(id);
    const int cap = capacity(id), used = load_without(o, slot);
    int mount, i;

    if (!in_stock(r, PM_CAT_WEAPON, w))
        return 0;
    if (!(weapon_users(w) & 0x8000 >> (id - 17))) {
        pm_deny(r, "The %s cannot use the %s.", UNIT(id), WEAPON(w));
        return 0;
    }
    if (!weapon_listed(w, position)) {
        pm_deny(r, "The %s does not mount on the %s.", WEAPON(w), position_name(position));
        return 0;
    }
    if (!(free_positions(o, slot) & 1 << position)) {
        pm_deny(r, "Another weapon is mounted on the %s.", position_name(position));
        return 0;
    }
    if (used + weapon_load(w) > cap) {
        pm_deny(r, "The %s is too heavy: its load is %d and the %s has %d of %d left.", WEAPON(w), weapon_load(w), UNIT(id),
                used < cap ? cap - used : 0, cap);
        return 0;
    }
    mount = MenuWeaponEquipPosCheck(id, w, position, slot);
    if (mount)
        return mount;
    for (i = 0; i < PM_AGWS_SLOTS; i++)
        if (i != slot && two_handed(o->weapon[i]) && position == PM_AGWS_POS_L_ARM) {
            pm_deny(r, "The %s needs both arms.", WEAPON(o->weapon[i]));
            return 0;
        }
    if (two_handed(w) && !(free_positions(o, slot) & 1 << PM_AGWS_POS_L_ARM))
        pm_deny(r, "The %s needs both arms.", WEAPON(w));
    else
        pm_deny(r, "The %s cannot be mounted together with the other weapons.", WEAPON(w));
    return 0;
}

/* 1 if the ammo can be loaded, else 0 with the reason */
static int ammo_fits(PmReply *r, int id, int slot, int ammo)
{
    const int w = dataUnitOrgGet(id)->weapon[slot];

    if (!w)
        pm_deny(r, "There is no weapon in this slot.");
    else if (!MenuBulletCheck(w, -1))
        pm_deny(r, "The ammo of the %s cannot be changed.", WEAPON(w));
    else if (in_stock(r, PM_CAT_AMMO, ammo)) {
        if (MenuBulletCheck(w, ammo))
            return 1;
        if (MenuBulletCheck(MenuRWeaponCheck2(w), ammo)) /* its right arm id has no ammo of its own */
            pm_deny(r, "The %s keeps its standard ammo on the right arm.", WEAPON(w));
        else
            pm_deny(r, "The %s does not fit the %s.", AMMO(ammo), WEAPON(w));
    }
    return 0;
}

static int acc_fits(PmReply *r, int id, int slot, int acc)
{
    if (!in_stock(r, PM_CAT_ACC, acc))
        return 0;
    if (MenuAccessoryEquipCheck(id, acc, slot))
        return 1;
    if (!(s16_at(dataAccGet(acc), 0x06) & 0x8000 >> (id - 17)))
        pm_deny(r, "The %s cannot use the %s.", UNIT(id), ACC(acc));
    else
        pm_deny(r, "The %s is already in another slot.", ACC(acc));
    return 0;
}

static int with_party(int chr)
{
    int party[8], n = PartyAllPartyGet(party, 1), i;

    for (i = 0; i < n; i++)
        if (party[i] == chr)
            return 1;
    return 0;
}

/* menu_agws_para_set.c:2747; the PS2 page took "the same pilot again" for removing him. */
static int pilot_can(PmReply *r, int id, int chr)
{
    const int now = MenuAgwsPilotCheck(id);
    const int other = chr ? dataUnitOrgGet(chr)->agws : 0;

    if (!chr) {
        if (!now)
            pm_deny(r, "The %s has no pilot.", UNIT(id));
        else if (!with_party(now) || never_pilots(now)) /* he is not in the list to be chosen */
            pm_deny(r, "%s is not with the party. Assign another pilot instead.", CHAR(now));
        else
            return 1;
    } else if (never_pilots(chr)) {
        pm_deny(r, "%s does not pilot an A.G.W.S.", CHAR(chr));
    } else if (!with_party(chr)) {
        pm_deny(r, "This character is not with the party.");
    } else if (other) {
        pm_deny(r, "%s already pilots the %s.", CHAR(chr), UNIT(other));
    } else {
        return 1;
    }
    return 0;
}

/* The ammo of a weapon that is taken off or reloaded goes back into stock.  Standard ammo is free: it is not
   returned, except that one always stays in stock to choose from (menu_agws_para_set.c:2467, 2583, 2648). */
static void ammo_return(int weapon, int ammo)
{
    if (weapon_ammo(weapon) != ammo || dataBltBoxChk(ammo) == 0)
        dataBltBoxInc(ammo);
}

/* The equipment records; the stock is stock_move()'s, so that a preview can use this. */
static void apply(int op, Org *o, int id, int a, int b, int mount, int weapon)
{
    int now;

    switch (op) {
    case PM_AGWS_EQUIP_WEAPON:
        o->weapon[a] = (short)MenuRWeaponCheck(weapon, mount);
        o->mount[a] = (signed char)mount;
        o->ammo[a] = (short)weapon_ammo(weapon);
        break;
    case PM_AGWS_LOAD_AMMO:
        o->ammo[a] = (short)b;
        break;
    case PM_AGWS_EQUIP_ACC:
        o->acc[a] = (short)b;
        break;
    case PM_AGWS_UNEQUIP_WEAPON:
        o->weapon[a] = 0;
        o->mount[a] = 0;
        o->ammo[a] = 0;
        break;
    case PM_AGWS_UNEQUIP_ACC:
        o->acc[a] = 0;
        break;
    case PM_AGWS_SET_PILOT:
        now = MenuAgwsPilotCheck(id);
        if (now)
            dataUnitOrgGet(now)->agws = 0;
        if (a)
            dataUnitOrgGet(a)->agws = (short)id;
        break;
    }
}

/* was: the slot before apply() */
static void stock_move(int op, const Org *was, int a, int b, int weapon)
{
    const int old = was->weapon[op == PM_AGWS_SET_PILOT ? 0 : a], old_ammo = was->ammo[op == PM_AGWS_SET_PILOT ? 0 : a];

    switch (op) {
    case PM_AGWS_EQUIP_WEAPON:
    case PM_AGWS_UNEQUIP_WEAPON:
        if (old) {
            dataWpnBoxInc(MenuRWeaponCheck2(old));
            if (old_ammo && MenuBulletCheck(MenuRWeaponCheck2(old), -1))
                ammo_return(MenuRWeaponCheck2(old), old_ammo);
        }
        if (op == PM_AGWS_EQUIP_WEAPON)
            dataWpnBoxDec(weapon);
        break;
    case PM_AGWS_LOAD_AMMO:
        if (old_ammo)
            ammo_return(old, old_ammo);
        if (weapon_ammo(old) != b)
            dataBltBoxDec(b);
        break;
    case PM_AGWS_EQUIP_ACC:
    case PM_AGWS_UNEQUIP_ACC:
        if (was->acc[a])
            dataAccBoxInc(was->acc[a]);
        if (op == PM_AGWS_EQUIP_ACC)
            dataAccBoxDec(b);
        break;
    }
}

static void answer(PmReply *r, int id, int at)
{
    Stats s;

    stats_get(id, &s);
    memcpy(&r->val[at], s.v, sizeof s.v);
    r->val[20] = load_without(dataUnitOrgGet(id), -1);
    r->val[21] = capacity(id);
}

int pm_agws_cmd(const PmCmd *c, PmReply *r)
{
    const int id = c->arg[0], a = c->arg[1], b = c->arg[2];
    const int preview = c->op >= PM_AGWS_PREVIEW_EQUIP_WEAPON && c->op <= PM_AGWS_PREVIEW_SET_PILOT;
    const int op = preview ? c->op - (PM_AGWS_PREVIEW_EQUIP_WEAPON - PM_AGWS_EQUIP_WEAPON) : c->op;
    int attack[4], defense[4], agws[8], weapon = 0, mount = 0, i, ok;
    Org *o, was;

    if (op < PM_AGWS_EQUIP_WEAPON || op > PM_AGWS_SET_PILOT)
        return pm_bad(r, "agws: no such op");
    if (id < 17 || id > 32)
        return pm_bad(r, "agws: no such A.G.W.S.");
    if (op == PM_AGWS_SET_PILOT ? a < 0 || a > 7 || a == 4 : a < 0 || a >= PM_AGWS_SLOTS)
        return pm_bad(r, op == PM_AGWS_SET_PILOT ? "agws: no such character" : "agws: no such slot");
    if (op == PM_AGWS_EQUIP_WEAPON) {
        weapon = c->arg[3];
        if (b < PM_AGWS_POS_R_ARM || b > PM_AGWS_POS_R_ALT || weapon < WEAPON_FIRST || weapon > WEAPON_LAST)
            return pm_bad(r, "agws: no such position or weapon");
    }
    if (op == PM_AGWS_LOAD_AMMO && (b < AMMO_FIRST || b > AMMO_LAST))
        return pm_bad(r, "agws: no such ammo");
    if (op == PM_AGWS_EQUIP_ACC && (b < ACC_FIRST || b > ACC_LAST))
        return pm_bad(r, "agws: no such accessory");
    if (!PartyTakeAgwsCheck(id))
        return pm_deny(r, "The party does not own this A.G.W.S.");

    o = dataUnitOrgGet(id);
    answer(r, id, 0);
    memcpy(&r->val[PM_AGWS_STATS], &r->val[0], PM_AGWS_STATS * sizeof r->val[0]);
    if (!MenuMainAgwsCheck(id)) /* menu_agws_para_set.c:2312 */
        return pm_deny(r, "The %s cannot be changed.", UNIT(id));
    switch (op) {
    case PM_AGWS_EQUIP_WEAPON:
        mount = weapon_mount(r, id, a, b, weapon);
        ok = mount != 0;
        break;
    case PM_AGWS_LOAD_AMMO:
        ok = ammo_fits(r, id, a, b);
        break;
    case PM_AGWS_EQUIP_ACC:
        ok = acc_fits(r, id, a, b);
        break;
    case PM_AGWS_UNEQUIP_WEAPON:
        ok = o->weapon[a] != 0;
        if (!ok)
            pm_deny(r, "There is no weapon in this slot.");
        break;
    case PM_AGWS_UNEQUIP_ACC:
        ok = o->acc[a] != 0;
        if (!ok)
            pm_deny(r, "There is no accessory in this slot.");
        break;
    default:
        ok = pilot_can(r, id, a);
        break;
    }

    if (ok && !preview) {
        was = *o;
        apply(op, o, id, a, b, mount, weapon);
        stock_move(op, &was, a, b, weapon);
        calcTotalParaMenu(id, attack, defense); /* as MenuAgwsParaSet(id, 0): HP and EP above the new maximum are lost */
        answer(r, id, PM_AGWS_STATS);
        return r->code = PM_OK;
    }
    /* A pilot's stats are shown even when he pilots another machine (menu_agws_para_set.c:2736). */
    if (ok || (op == PM_AGWS_SET_PILOT && a && !never_pilots(a) && with_party(a))) {
        was = *o;
        for (i = 1; i < 8; i++)
            agws[i] = dataUnitOrgGet(i)->agws;
        i = MenuAgwsPilotCheck(id); /* 1..12: a guest can be the pilot too */
        apply(op, o, id, a, b, mount, weapon);
        answer(r, id, PM_AGWS_STATS);
        *o = was;
        if (op == PM_AGWS_SET_PILOT) {
            if (i)
                dataUnitOrgGet(i)->agws = (short)id;
            for (i = 1; i < 8; i++)
                dataUnitOrgGet(i)->agws = (short)agws[i];
        }
    }
    return r->code;
}
