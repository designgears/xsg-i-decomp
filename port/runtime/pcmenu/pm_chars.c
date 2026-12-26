/* The native PC menu, game side: characters, equipment, T.Pts and the battle formation.  See pm_chars.h.
   The rules are MenuCharactor()'s (src/main/menu_para_pt_rate_get.c, "mpp" below). */
#include <stddef.h>
#include <string.h>

#include "pm_common.h"
#include "pm_chars.h"

/* A character's 0x180-byte record (dataUnitOrgGet), and the copy calcTotalParaMenu recalculates from it */
typedef struct {
    int16_t max_hp, max_ep;     /* +0x00 */
    int16_t str, vit, eatk, edef;
    int8_t dex, eva, agl;       /* +0x0C */
    uint8_t pad_0f[0x14 - 0x0f];
    int8_t level;               /* +0x14 */
    uint8_t pad_15[0x1e - 0x15];
    int16_t weight;             /* +0x1E */
    uint8_t pad_20[0x34 - 0x20];
    int16_t hp, ep;             /* +0x34 */
    uint8_t pad_38[0x5e - 0x38];
    int16_t weapon[3];          /* +0x5E */
    int16_t acc[3];             /* +0x64 */
    int16_t ammo[3];            /* +0x6A */
    uint8_t pad_70[0x180 - 0x70];
} CharRec;
_Static_assert(sizeof(CharRec) == 0x180, "");

/* His points (dataPlChaGet).  growth: what the levels alone gave, in ParaDataChangeTbl's order
   (calc.c calcLvUp raises it and the CharRec alike; T.Pts raise only the CharRec) */
typedef struct {
    int32_t exp, exp_next;
    int32_t pad_08;
    int32_t tp, etp, sp;        /* +0x0C */
    int16_t growth[8];          /* +0x18 */
    uint8_t pad_28[0xa8 - 0x28];
} PointRec;
_Static_assert(sizeof(PointRec) == 0xa8, "");

typedef struct {
    int16_t atk;
    uint8_t pad_02[4];
    uint16_t flags, users;      /* +0x06 */
    uint8_t pad_0a[2];
    uint16_t category;          /* +0x0C */
    uint8_t pad_0e[0x1a - 0x0e];
    int16_t ammo;               /* +0x1A: the one it is loaded with */
    int16_t pdef;               /* +0x1C */
} WeaponRec;
typedef struct {
    int16_t atk;
    uint8_t pad_02[10];
    int16_t weapon;             /* +0x0C */
} AmmoRec;
typedef struct {
    uint8_t pad_00[6];
    uint16_t users;             /* +0x06 */
    uint8_t pad_08[2];
    uint16_t kind;              /* +0x0A */
    uint8_t pdef, edef;         /* +0x0C */
    int16_t skill;              /* +0x0E */
} AccRec;
_Static_assert(offsetof(WeaponRec, pdef) == 0x1c && offsetof(AmmoRec, weapon) == 0xc
               && offsetof(AccRec, skill) == 0xe, "");

typedef struct {
    uint16_t id;
    int8_t pos;
} BattleSlot;
typedef struct {
    uint8_t pad_00[0x2c];
    uint16_t leader;            /* +0x2C: a model id (dataCidGet), or that of a costume */
    uint8_t pad_2e[2];
    BattleSlot slot[3];         /* +0x30 */
} PartyRec;
_Static_assert(offsetof(PartyRec, slot) == 0x30 && sizeof(BattleSlot) == 4, "");

extern void *dataUnitOrgGet(int id);
extern void *dataPlChaGet(int id);
extern unsigned char *dataWpnGet(int id);
extern unsigned char *dataAttGet(int id);
extern unsigned char *dataAccGet(int id);
extern unsigned char *dataExpTblGet(void);
extern short dataCidGet(unsigned int id);
extern void *calcTotalParaMenu(int id, int *attack, int *defense);
extern int calcAttWpnChk(int weapon);

extern unsigned char *PartyDataGet(void);
extern int PartyFriendCheck(int id);
extern int PartyFriendLockCheck(int id, int flag);
extern int PartyOutFriendCheck(int id);
extern int PartyLockPartyCheck(int id);
extern int PartyAttackPosCheck(int pos);
extern void PartyAttackPosSet(int id, int pos);
extern void PartyAttackPosChange(int first, int second);
extern int PartyLeaderCheck(int id);
extern int PartyLeaderSet(int id);

extern int MenuMaryIdChange(int id);
extern int MenuScenarioNo;
extern int MenuScenarioNoGet(void);
extern int MenuEquipStealMaskCheck(void);
extern int MenuBulletCheck(int weapon, int ammo);
extern int MenuBulletCheck2(int weapon, int id);
extern int MenuAccessoryEquipCheck(int id, int accessory, int slot);
extern char *MenuParaNameGet(int stat);
extern char *MenuParaNameGet2(int stat);
extern int MenuCharLeaderMask(unsigned short id);
extern unsigned short MenuParaPtNowGet(int id, int stat);
extern unsigned short MenuParaUpMaxGet(int stat);
extern int MenuParaNextPointGet(int id, int stat, int count);
extern int MenuParaUpCheck(int id, int stat);
extern void MenuParaUp(int id, int stat);

extern int dataWpnBoxChk(int id);
extern void dataWpnBoxInc(int id);
extern void dataWpnBoxDec(int id);
extern int dataBltBoxChk(int id);
extern void dataBltBoxInc(int id);
extern void dataBltBoxDec(int id);
extern int dataAccBoxChk(int id);
extern int dataAccBoxInc(int id);
extern void dataAccBoxDec(int id);

extern int xglCdReadFile(const char *name, void *buffer, int mode, int flags);
extern const char D_004C67D0[];             /* the T.Pts cost table's path (data\endou\para\paraup.bin) */
extern unsigned short *ParaDataBuf;         /* where the MenuPara* functions read it */
extern unsigned char ParaDataChangeTbl[8];  /* stat -> its place in that table and in PointRec.growth */
extern signed char ParaPointTbl[8];         /* what a step adds */
extern unsigned char setSlotTbl[8];         /* [id - 1]: which of the three weapon slots is the menu's */
extern unsigned char D_004C5438[];          /* [id - 1][2]: his weapons, first and last id (MenuSortSet) */

enum { CHAOS = 1, KOSMOS = 2, SHION = 3, ZIGGY = 5, MOMO = 6, JR = 7, VIRGIL = 10, MARY = 11, SOLDIER = 12 };
enum { TECH_SHOCK_BLADE = 62 };

/* ---- who is where ------------------------------------------------------------- */

static int is_member(int id) { return id >= CHAOS && id <= JR && id != 4; }

static CharRec *rec(int id) { return dataUnitOrgGet(id); }
static PointRec *points(int id) { return dataPlChaGet(id); }
static PartyRec *party(void) { return (PartyRec *)PartyDataGet(); }

/* 0..2, or -1.  A slot can hold an A.G.W.S. instead of its pilot (the guests always do) */
static int battle_slot(int id)
{
    for (int i = 0; i < 3; i++) {
        const int raw = party()->slot[i].id;
        if (raw && MenuMaryIdChange(raw) == id)
            return i;
    }
    return -1;
}

/* Someone the story put in a battle slot who is no party member */
static int is_guest(int id) { return id > JR && id < PM_CHARS_MEMBERS && battle_slot(id) >= 0; }

static int is_reserve(int id) { return is_member(id) && PartyFriendLockCheck(id, 1) && battle_slot(id) < 0; }

/* The characters the PS2 page listed (mpp:4692), less the guests, whose Equip and T.Pts it refused (mpp:4777, 4844) */
static int can_edit(int id) { return is_member(id) && (battle_slot(id) >= 0 || PartyFriendLockCheck(id, 1)); }

static int scenario(void) { return MenuScenarioNo = MenuScenarioNoGet(); } /* as MainMenu did; MenuCharLeaderMask reads it */

/* TopMenu's MenuTopCommandLock (menu_top_command_check.c:311): 0x332 has "Battle Formation", command 5 */
static int formation_locked(void) { return (unsigned)(MenuScenarioNoGet() - 0x90) < 9u; }

static const char *char_name(int id)
{
    static char name[PM_NAME];
    pm_name(name, sizeof name, PM_PACK(PM_CAT_CHAR, id));
    return name;
}

static int deny_edit(PmReply *r, int id)
{
    if (is_guest(id))
        return pm_deny(r, "%s is a guest and can't be changed.", char_name(id));
    if (is_member(id) && PartyFriendCheck(id))
        return pm_deny(r, "%s is away.", char_name(id));
    return pm_bad(r, "no such character");
}

/* ---- stats -------------------------------------------------------------------- */

static void own_stats(const CharRec *c, int32_t *v)
{
    v[PM_CHARS_HP] = c->max_hp;
    v[PM_CHARS_EP] = c->max_ep;
    v[PM_CHARS_STR] = c->str;
    v[PM_CHARS_VIT] = c->vit;
    v[PM_CHARS_EATK] = c->eatk;
    v[PM_CHARS_EDEF] = c->edef;
    v[PM_CHARS_DEX] = c->dex;
    v[PM_CHARS_EVA] = c->eva;
    v[PM_CHARS_AGL] = c->agl;
    v[PM_CHARS_WEIGHT] = c->weight;
}

/* The guests' ids are past setSlotTbl: the PS2 read on into ParaPointTbl, which gave 11 and 12 slot 1 and
   Virgil an empty one; his weapon is in slot 0 */
static int weapon_slot(int id) { return id <= JR ? setSlotTbl[id - 1] : id != VIRGIL; }

/* MenuCharParaSet's sums (mpp:4433), without its paraUnit[].  Like every caller of calcTotalParaMenu this
   cuts HP and EP down to the new maximum, which the PS2 menu did every frame (mpp:1051). */
static void total_stats(int id, int32_t *v)
{
    int attack[3], defense[2];

    own_stats(calcTotalParaMenu(id, attack, defense), v);
    v[PM_CHARS_STR] += attack[weapon_slot(id)];
    v[PM_CHARS_VIT] += defense[0];
    v[PM_CHARS_EDEF] += defense[1];
}

/* ---- T.Pts -------------------------------------------------------------------- */

static int costs_loaded;

/* The PS2 page read the table on entry (mpp:4630).  It never changes: once is enough. */
static int load_costs(void)
{
    static unsigned char table[2048] __attribute__((aligned(2048))); /* 256 bytes, read as a whole sector */

    if (!costs_loaded)
        costs_loaded = xglCdReadFile(D_004C67D0, table, 0, 1) > 0; /* < 0: the drive is busy or no such file */
    if (costs_loaded)
        ParaDataBuf = (unsigned short *)table;
    return costs_loaded;
}

/* How many steps in a row the page would have let the player choose, their cost, and in *why what stops the
   next one: -2 the cap, -1 the T.Pts (states 0x81, 0x82 and 0x83's PAD_UP, mpp:5207, 5234, 5259) */
static int max_steps(int id, int stat, int *cost, int *why)
{
    const int step = ParaPointTbl[stat], now = MenuParaPtNowGet(id, stat), cap = MenuParaUpMaxGet(stat);
    int n = 1;

    *cost = 0;
    *why = MenuParaUpCheck(id, stat);
    if (*why)
        return 0;
    *cost = MenuParaNextPointGet(id, stat, 0);
    for (;; n++) {
        const int up = step * n < cap - now ? step * n : cap - now;
        const int more = *cost + MenuParaNextPointGet(id, stat, n);

        if ((up + step + now) / step * step > cap || n == 127) { /* paraUpCount was a signed char */
            *why = -2;
            return n;
        }
        if (points(id)->tp < more) {
            *why = -1;
            return n;
        }
        *cost = more;
    }
}

/* The next step's cost, `ahead` steps from now; -1 when the cap is reached by then */
static int step_cost(int id, int stat, int ahead)
{
    if (MenuParaPtNowGet(id, stat) + ParaPointTbl[stat] * ahead >= MenuParaUpMaxGet(stat))
        return -1;
    return MenuParaNextPointGet(id, stat, ahead);
}

static int upgrade(const PmCmd *c, PmReply *r)
{
    const int id = c->arg[0], stat = c->arg[1], steps = c->arg[2];
    const int preview = c->op == PM_CHARS_PREVIEW_UPGRADE;
    int32_t own[PM_CHARS_STATS], total[PM_CHARS_STATS];
    char name[PM_NAME];
    CharRec saved;
    PointRec saved_points;
    int most, cost, why;

    if (stat < 0 || stat >= PM_CHARS_BUYABLE || steps < 1)
        return pm_bad(r, "no such upgrade");
    if (!can_edit(id))
        return deny_edit(r, id);
    if (!load_costs())
        return pm_deny(r, "The upgrade costs could not be read. Try again.");

    pm_text(name, sizeof name, MenuParaNameGet(stat));
    most = max_steps(id, stat, &cost, &why);
    total_stats(id, total);
    own_stats(rec(id), own);
    r->val[PM_CHARS_U_STEPS] = steps;
    r->val[PM_CHARS_U_TP_BEFORE] = r->val[PM_CHARS_U_TP_AFTER] = points(id)->tp;
    r->val[PM_CHARS_U_OWN_BEFORE] = r->val[PM_CHARS_U_OWN_AFTER] = own[stat];
    r->val[PM_CHARS_U_TOTAL_BEFORE] = r->val[PM_CHARS_U_TOTAL_AFTER] = total[stat];
    r->val[PM_CHARS_U_CAP] = MenuParaUpMaxGet(stat);
    r->val[PM_CHARS_U_CAP_SHOWN] = MenuParaUpMaxGet(stat) + total[stat] - own[stat];
    r->val[PM_CHARS_U_MAX_STEPS] = most;
    r->val[PM_CHARS_U_NEXT_COST] = step_cost(id, stat, 0);
    if (steps > most) {
        if (why == -2 && !most)
            return pm_deny(r, "This is the maximum for %s: nobody in the party has more.", name);
        if (why == -2)
            return pm_deny(r, "That is more than the maximum for %s.", name);
        return pm_deny(r, "Not enough T.Pts.");
    }

    saved = *rec(id);
    saved_points = *points(id);
    for (int i = 0; i < steps; i++) /* state 0x85, mpp:5308 */
        MenuParaUp(id, stat);
    r->val[PM_CHARS_U_COST] = saved_points.tp - points(id)->tp;
    r->val[PM_CHARS_U_TP_AFTER] = points(id)->tp;
    r->val[PM_CHARS_U_NEXT_COST] = step_cost(id, stat, 0);
    total_stats(id, total);
    own_stats(rec(id), own);
    r->val[PM_CHARS_U_OWN_AFTER] = own[stat];
    r->val[PM_CHARS_U_TOTAL_AFTER] = total[stat];
    if (preview) {
        *rec(id) = saved;
        *points(id) = saved_points;
    }
    return r->code;
}

/* ---- equipment ---------------------------------------------------------------- */

/* Why something cannot be equipped */
enum { EQ_OK = 0, EQ_STOLEN, EQ_FIXED, EQ_NO_AMMO, EQ_USER, EQ_NOT_OWNED, EQ_AMMO, EQ_TWICE, EQ_KIND, EQ_EMPTY,
       EQ_STAYS };

/* The weapon list of a character (MenuSortSet(0, 4, id), menu_1.c:1615) */
static int weapon_listed(int id, int weapon)
{
    const unsigned char *range = &D_004C5438[(id - 1) * 2];
    return weapon >= range[0] && weapon <= range[1] && (((const WeaponRec *)dataWpnGet(weapon))->category & 0x4000);
}

/* and his ammo list (MenuSortSet(0, 8, id), menu_1.c:1662) */
static int ammo_listed(int id, int ammo)
{
    switch (id) {
    case SHION: return ammo >= 1 && ammo <= 15;
    case KOSMOS: return ammo >= 16 && ammo <= 30;
    case ZIGGY: return ammo >= 31 && ammo <= 45;
    case JR: return ammo >= 46 && ammo <= 63;
    }
    return 0;
}

/* The ammo a character has loaded, packed: 0 when the weapon takes none (the record then holds a dummy) */
static int ammo_shown(int id, const CharRec *c)
{
    const int s = weapon_slot(id);
    return c->ammo[s] && MenuBulletCheck2(c->weapon[s], id) ? PM_PACK(PM_CAT_AMMO, c->ammo[s]) : 0;
}

/* states 0x41, 0x53, 0x55; can_edit(id) is the caller's */
static int equip_check(int id, int slot, int item)
{
    const CharRec *c = rec(id);
    const int weapon = c->weapon[weapon_slot(id)];

    if (MenuEquipStealMaskCheck()) /* the PS2 lists were empty */
        return EQ_STOLEN;
    switch (slot) {
    case PM_CHARS_SLOT_WEAPON:
        if (id == SHION) /* mpp:4948 */
            return EQ_FIXED;
        if (!weapon_listed(id, item))
            return EQ_USER;
        return dataWpnBoxChk(item) > 0 ? EQ_OK : EQ_NOT_OWNED;
    case PM_CHARS_SLOT_AMMO:
        if (!weapon || !MenuBulletCheck2(weapon, id)) /* the row was not there, mpp:4907 */
            return EQ_NO_AMMO;
        if (!ammo_listed(id, item) || ((const AmmoRec *)dataAttGet(item))->weapon != weapon) /* mpp:5141 */
            return EQ_AMMO;
        return dataBltBoxChk(item) > 0 ? EQ_OK : EQ_NOT_OWNED;
    default: {
        const AccRec *a = (const AccRec *)dataAccGet(item);
        if (dataAccBoxChk(item) <= 0)
            return EQ_NOT_OWNED;
        if (MenuAccessoryEquipCheck(id, item, slot - PM_CHARS_SLOT_ACC1)) /* mpp:5017 */
            return EQ_OK;
        return !(a->users & 0x8000 >> (id - 1)) ? EQ_USER : a->kind == 2 ? EQ_TWICE : EQ_KIND;
    }
    }
}

static int unequip_check(int id, int slot)
{
    if (slot < PM_CHARS_SLOT_ACC1) /* mpp:4933 */
        return EQ_STAYS;
    /* The PS2 "took off" an empty slot too, and counted up the halfword before accBox */
    return rec(id)->acc[slot - PM_CHARS_SLOT_ACC1] ? EQ_OK : EQ_EMPTY;
}

static int slot_cat(int slot)
{
    return slot == PM_CHARS_SLOT_WEAPON ? PM_CAT_WEAPON : slot == PM_CHARS_SLOT_AMMO ? PM_CAT_AMMO : PM_CAT_ACC;
}

static int equip_deny(PmReply *r, int why, int id, int slot, int item)
{
    char what[PM_NAME], with[PM_NAME];

    pm_name(what, sizeof what, PM_PACK(slot_cat(slot), item));
    pm_name(with, sizeof with, PM_PACK(PM_CAT_WEAPON, rec(id)->weapon[weapon_slot(id)]));
    switch (why) {
    case EQ_STOLEN: return pm_deny(r, "Your equipment has been taken away.");
    case EQ_FIXED: return pm_deny(r, "%s's weapon can't be changed.", char_name(id));
    case EQ_NO_AMMO:
        if (id != SHION)
            return pm_deny(r, "%s takes no ammunition.", with);
        pm_name(what, sizeof what, PM_PACK(PM_CAT_TECH, TECH_SHOCK_BLADE));
        return pm_deny(r, "%s has to learn %s first.", char_name(id), what);
    case EQ_USER: return pm_deny(r, "%s can't use %s.", char_name(id), what);
    case EQ_NOT_OWNED: return pm_deny(r, "You don't have %s.", what);
    case EQ_AMMO: return pm_deny(r, "%s does not fit %s.", what, with);
    case EQ_TWICE: return pm_deny(r, "%s already has %s equipped.", char_name(id), what);
    case EQ_KIND:
        return pm_deny(r, "Only one piece of %s can be worn.",
                       ((const AccRec *)dataAccGet(item))->kind ? _("headgear") : _("clothing"));
    case EQ_STAYS: return pm_deny(r, "Only accessories can be taken off.");
    default: return pm_deny(r, "There is nothing to take off.");
    }
}

static void equip_weapon(int id, int weapon, int preview)
{
    CharRec *c = rec(id);
    const int s = weapon_slot(id), old = c->weapon[s], old_ammo = c->ammo[s];

    /* mpp:4985.  The standard ammo is free: it comes with the weapon and is only counted when the
       inventory has none */
    c->weapon[s] = (int16_t)weapon;
    c->ammo[s] = ((const WeaponRec *)dataWpnGet(weapon))->ammo;
    if (!preview) {
        dataWpnBoxDec(weapon);
        if (old) {
            dataWpnBoxInc(old);
            if (old_ammo && MenuBulletCheck(old, -1)) {
                if (((const WeaponRec *)dataWpnGet(old))->ammo != old_ammo || !dataBltBoxChk(old_ammo))
                    dataBltBoxInc(old_ammo);
            }
        }
    }
    if (id == JR) /* his other gun; its ammo stays what it was, as on the PS2 */
        c->weapon[1] = (int16_t)weapon;
}

static void equip_ammo(int id, int ammo, int preview)
{
    CharRec *c = rec(id);
    const int s = weapon_slot(id), old = c->ammo[s];
    const int standard = ((const WeaponRec *)dataWpnGet(c->weapon[s]))->ammo;

    c->ammo[s] = (int16_t)ammo; /* mpp:5157 */
    if (!preview) {
        if (ammo != standard)
            dataBltBoxDec(ammo);
        if (old && (old != standard || !dataBltBoxChk(old)))
            dataBltBoxInc(old);
    }
    if (id == JR)
        c->ammo[1] = (int16_t)ammo;
}

static void equip_acc(int id, int slot, int acc, int preview)
{
    CharRec *c = rec(id);
    const int old = c->acc[slot];

    c->acc[slot] = (int16_t)acc; /* mpp:5018; acc 0: mpp:4934 */
    if (!preview) {
        if (acc)
            dataAccBoxDec(acc);
        if (old)
            dataAccBoxInc(old);
    }
}

/* EQUIP, UNEQUIP and the preview of both.  The PS2's preview did the same: change, sum up, change back. */
static int equip(const PmCmd *c, PmReply *r)
{
    const int id = c->arg[0], slot = c->arg[1], preview = c->op == PM_CHARS_PREVIEW_EQUIP;
    const int packed = c->op == PM_CHARS_UNEQUIP ? 0 : c->arg[2], item = PM_ID_OF(packed);
    const int most = slot == PM_CHARS_SLOT_WEAPON ? 114 : slot == PM_CHARS_SLOT_AMMO ? 178 : 128;
    int32_t *before = &r->val[PM_CHARS_V_BEFORE], *after = &r->val[PM_CHARS_V_AFTER];
    CharRec saved;
    int why, s, off;

    if (slot < 0 || slot >= PM_CHARS_SLOTS)
        return pm_bad(r, "no such slot");
    if (packed ? PM_CAT_OF(packed) != slot_cat(slot) || item < 1 || item > most : c->op == PM_CHARS_EQUIP)
        return pm_bad(r, "not an item for this slot");
    if (!can_edit(id))
        return deny_edit(r, id);

    s = weapon_slot(id);
    total_stats(id, before);
    memcpy(after, before, PM_CHARS_STATS * sizeof *after);
    saved = *rec(id);
    r->val[PM_CHARS_V_AMMO] = ammo_shown(id, &saved);
    why = item ? equip_check(id, slot, item) : unequip_check(id, slot);
    if (why)
        return equip_deny(r, why, id, slot, item);

    if (slot == PM_CHARS_SLOT_WEAPON) {
        off = saved.weapon[s];
        equip_weapon(id, item, preview);
    } else if (slot == PM_CHARS_SLOT_AMMO) {
        off = saved.ammo[s];
        equip_ammo(id, item, preview);
    } else {
        off = saved.acc[slot - PM_CHARS_SLOT_ACC1];
        equip_acc(id, slot - PM_CHARS_SLOT_ACC1, item, preview);
    }
    r->val[PM_CHARS_V_OFF] = off ? PM_PACK(slot_cat(slot), off) : 0;
    r->val[PM_CHARS_V_AMMO] = ammo_shown(id, rec(id));
    if (saved.ammo[s] != rec(id)->ammo[s])
        r->val[PM_CHARS_V_AMMO_OFF] = ammo_shown(id, &saved);
    total_stats(id, after);
    if (preview)
        *rec(id) = saved; /* HP and EP too: total_stats may have cut them */
    return r->code;
}

/* ---- leader and formation ------------------------------------------------------ */

/* 0, or a sentence.  state 0x11's square button, mpp:4767 */
static int lead_check(int id, PmReply *r)
{
    scenario();
    switch (MenuCharLeaderMask((unsigned short)id)) {
    case 0: return PM_OK;
    case 2: return pm_deny(r, "Only someone not in reserve can be the leader.");
    case 3: return pm_deny(r, "%s is the leader already.", char_name(id));
    default: return pm_deny(r, "%s can't be the leader now.", char_name(id));
    }
}

static int lead(const PmCmd *c, PmReply *r)
{
    const int id = c->arg[0];

    if (!is_member(id) && !is_guest(id))
        return pm_bad(r, "no such character");
    if (is_member(id) && !can_edit(id))
        return deny_edit(r, id);
    if (lead_check(id, r))
        return r->code;
    PartyLeaderSet(id);
    return r->code;
}

/* What both formation commands ask of the member already in battle (state 0xA1, mpp:5351) */
static int formation_check(int id, PmReply *r)
{
    if (formation_locked())
        return pm_deny(r, "The battle formation can't be changed now.");
    if (battle_slot(id) < 0)
        return is_member(id) && PartyFriendCheck(id) ? pm_deny(r, "%s is not in the battle line.", char_name(id))
                                                     : pm_bad(r, "no such character");
    if (id == MARY || id == SOLDIER)
        return pm_deny(r, "%s is a guest and can't be moved.", char_name(id));
    return PM_OK;
}

/* PartyAttackPosSet looks for the member's own id: with his A.G.W.S. in the slot it would find nothing, and
   PartyAttackPosChange would leave the other one without a position.  The PS2 page did not look. */
static int move_check(int id, PmReply *r)
{
    if (formation_check(id, r))
        return r->code;
    if (party()->slot[battle_slot(id)].id != id)
        return pm_deny(r, "%s is in an A.G.W.S. and can't be moved.", char_name(id));
    return PM_OK;
}

/* state 0xA3, mpp:5392 */
static int swap_check(int id, PmReply *r)
{
    int reserves = 0;

    if (formation_check(id, r))
        return r->code;
    if (!PartyFriendLockCheck(id, 2))
        return pm_deny(r, "%s has to stay in the battle line now.", char_name(id));
    for (int i = CHAOS; i <= JR; i++)
        reserves += is_reserve(i);
    return reserves ? PM_OK : pm_deny(r, "There is nobody in reserve.");
}

static int move(const PmCmd *c, PmReply *r)
{
    const int id = c->arg[0], pos = c->arg[1];
    int there;

    if (pos < 1 || pos > 6)
        return pm_bad(r, "no such position");
    if (move_check(id, r))
        return r->code;
    there = PartyAttackPosCheck(pos); /* states 0xB3 to 0xB6, mpp:5437 */
    if (there == id)
        return pm_deny(r, "%s stands there already.", char_name(id));
    if (there)
        PartyAttackPosChange(id, there);
    else
        PartyAttackPosSet(id, pos);
    r->val[0] = there ? MenuMaryIdChange(there) : 0;
    return r->code;
}

static int swap(const PmCmd *c, PmReply *r)
{
    const int out = c->arg[0], in = c->arg[1];
    BattleSlot *slot;
    int was;

    if (!is_member(in))
        return pm_bad(r, "no such character");
    if (swap_check(out, r))
        return r->code;
    if (!is_reserve(in)) {
        if (battle_slot(in) >= 0)
            return pm_deny(r, "%s is in the battle line already.", char_name(in));
        if (PartyFriendCheck(in))
            return pm_deny(r, "%s is away.", char_name(in));
        return pm_bad(r, "not joined");
    }
    slot = &party()->slot[battle_slot(out)]; /* state 0xC3, mpp:5539; the position stays */
    was = slot->id;
    slot->id = (uint16_t)in;
    if (PartyLeaderCheck(was)) /* not for a leader in costume: the id does not match, and stays */
        PartyLeaderSet(in);
    return r->code;
}

/* ---- the page ------------------------------------------------------------------ */

int pm_chars_cmd(const PmCmd *c, PmReply *r)
{
    switch (c->op) {
    case PM_CHARS_LEADER: return lead(c, r);
    case PM_CHARS_EQUIP:
    case PM_CHARS_UNEQUIP:
    case PM_CHARS_PREVIEW_EQUIP: return equip(c, r);
    case PM_CHARS_UPGRADE:
    case PM_CHARS_PREVIEW_UPGRADE: return upgrade(c, r);
    case PM_CHARS_MOVE: return move(c, r);
    case PM_CHARS_SWAP: return swap(c, r);
    }
    return pm_bad(r, "no such command");
}

void pm_chars_open(void)
{
    scenario();
    load_costs();
}

static void publish_slot(PmCharsEquip *e, int id, int slot, int item)
{
    PmReply why;

    e->id = slot == PM_CHARS_SLOT_AMMO ? ammo_shown(id, rec(id)) : item ? PM_PACK(slot_cat(slot), item) : 0;
    pm_name(e->name, sizeof e->name, e->id);
    pm_desc(e->desc, sizeof e->desc, e->id);
    e->shown = e->open = 1;
    memset(&why, 0, sizeof why);
    if (slot == PM_CHARS_SLOT_AMMO && !MenuBulletCheck2(rec(id)->weapon[weapon_slot(id)], id)) {
        e->shown = 0;
        equip_deny(&why, EQ_NO_AMMO, id, slot, 0);
    } else if (!can_edit(id)) { /* away */
        deny_edit(&why, id);
    } else if (slot == PM_CHARS_SLOT_WEAPON && id == SHION) {
        equip_deny(&why, EQ_FIXED, id, slot, 0);
    } else if (MenuEquipStealMaskCheck() && !(slot >= PM_CHARS_SLOT_ACC1 && item)) { /* taking off still worked */
        equip_deny(&why, EQ_STOLEN, id, slot, 0);
    }
    if (why.code) {
        e->open = 0;
        snprintf(e->note, sizeof e->note, "%.*s", (int)sizeof e->note - 1, why.msg);
    }
}

static void publish_member(PmCharsMember *m, int id, int leader)
{
    const int s = weapon_slot(id), slot = battle_slot(id);
    const CharRec *c = rec(id);
    const PointRec *p = points(id);
    int32_t total[PM_CHARS_STATS], own[PM_CHARS_STATS];
    PmReply why;

    if (!is_guest(id) && !(is_member(id) && (slot >= 0 || PartyFriendCheck(id))))
        return;
    m->id = id;
    pm_name(m->name, sizeof m->name, PM_PACK(PM_CAT_CHAR, id));
    m->guest = is_guest(id);
    m->battle = slot + 1;
    m->listed = slot >= 0 || is_reserve(id);
    m->away = slot < 0 && PartyOutFriendCheck(id);
    m->locked = !m->guest && PartyLockPartyCheck(id);
    m->leader = id == leader;
    m->can_edit = can_edit(id);
    memset(&why, 0, sizeof why);
    if (m->away)
        deny_edit(&why, id);
    else
        lead_check(id, &why);
    m->can_lead = !why.code;
    snprintf(m->lead_note, sizeof m->lead_note, "%.*s", (int)sizeof m->lead_note - 1, why.msg);

    total_stats(id, total); /* first: it cuts HP and EP to the maximum */
    own_stats(c, own);
    m->level = c->level;
    m->exp = p->exp;
    m->exp_next = c->level >= 99 ? -1 : p->exp_next;
    if (c->level < 99)
        memcpy(&m->exp_level, dataExpTblGet() + c->level * 4, 4); /* calc.c calcLvUp */
    m->hp = c->hp;
    m->hp_max = total[PM_CHARS_HP];
    m->ep = c->ep;
    m->ep_max = total[PM_CHARS_EP];
    m->tp = p->tp;
    m->etp = p->etp;
    m->sp = p->sp;

    for (int i = 0; i < PM_CHARS_STATS; i++) {
        PmCharsStat *t = &m->stat[i];
        int why_not;

        t->total = total[i];
        t->base = own[i];
        t->gear = total[i] - own[i];
        if (i >= PM_CHARS_BUYABLE || m->guest)
            continue;
        t->bought = own[i] - p->growth[ParaDataChangeTbl[i]];
        if (t->bought < 0)
            t->bought = 0;
        t->base = own[i] - t->bought;
        t->cap = MenuParaUpMaxGet(i);
        t->cap_shown = t->cap + t->gear;
        t->step = ParaPointTbl[i];
        t->cost = t->cost2 = -1;
        if (costs_loaded) {
            t->cost = step_cost(id, i, 0);
            t->cost2 = step_cost(id, i, 1);
            if (m->can_edit) {
                int cost;
                t->max_steps = max_steps(id, i, &cost, &why_not);
                t->max_cost = cost;
            }
        }
    }

    if (m->guest)
        return; /* never shown on the PS2 (mpp:3052), and Virgil's weapon has no name */
    publish_slot(&m->slot[PM_CHARS_SLOT_WEAPON], id, PM_CHARS_SLOT_WEAPON, c->weapon[s]);
    publish_slot(&m->slot[PM_CHARS_SLOT_AMMO], id, PM_CHARS_SLOT_AMMO, c->ammo[s]);
    for (int i = 0; i < 3; i++)
        publish_slot(&m->slot[PM_CHARS_SLOT_ACC1 + i], id, PM_CHARS_SLOT_ACC1 + i, c->acc[i]);
}

/* 0x8000 >> (id - 1) -> 1 << id */
static int users_of(unsigned mask)
{
    int users = 0;
    for (int id = CHAOS; id <= JR; id++)
        if (is_member(id) && (mask & 0x8000u >> (id - 1)))
            users |= 1 << id;
    return users;
}

static PmCharsItem *publish_item(PmChars *out, int packed, int owned)
{
    PmCharsItem *it = &out->item[out->n_item++];

    it->id = packed;
    it->owned = owned;
    pm_name(it->name, sizeof it->name, packed);
    pm_desc(it->desc, sizeof it->desc, packed);
    for (int id = CHAOS; id <= JR; id++) {
        const int cat = PM_CAT_OF(packed);
        const int first = cat == PM_CAT_WEAPON ? PM_CHARS_SLOT_WEAPON : cat == PM_CAT_AMMO ? PM_CHARS_SLOT_AMMO : PM_CHARS_SLOT_ACC1;
        const int last = cat == PM_CAT_ACC ? PM_CHARS_SLOT_ACC3 : first;

        if (!out->member[id].can_edit)
            continue;
        for (int slot = first; slot <= last; slot++)
            if (equip_check(id, slot, PM_ID_OF(packed)) == EQ_OK)
                it->can[id] |= 1 << slot;
    }
    return it;
}

static void publish_items(PmChars *out)
{
    int n;

    for (int id = CHAOS; id <= JR; id++) {
        const unsigned char *range = &D_004C5438[(id - 1) * 2];
        for (int i = range[0]; i && i <= range[1]; i++) {
            const WeaponRec *w = (const WeaponRec *)dataWpnGet(i);
            PmCharsItem *it;
            if (!(w->category & 0x4000) || (n = dataWpnBoxChk(i)) <= 0)
                continue;
            it = publish_item(out, PM_PACK(PM_CAT_WEAPON, i), n);
            it->atk = w->atk;
            if (calcAttWpnChk(i)) /* calc.c calcWpnAtkGet: the ammo hits, not the gun */
                it->atk = w->ammo ? ((const AmmoRec *)dataAttGet(w->ammo))->atk : 0;
            it->pdef = w->pdef;
            it->ammo = w->ammo && MenuBulletCheck(i, -1) ? PM_PACK(PM_CAT_AMMO, w->ammo) : 0;
            it->users = users_of(w->users);
        }
    }
    for (int i = 1; i <= 63; i++) {
        const AmmoRec *a = (const AmmoRec *)dataAttGet(i);
        PmCharsItem *it;
        if ((n = dataBltBoxChk(i)) <= 0)
            continue;
        it = publish_item(out, PM_PACK(PM_CAT_AMMO, i), n);
        it->atk = a->atk;
        if (a->weapon > 0) {
            it->weapon = PM_PACK(PM_CAT_WEAPON, a->weapon);
            it->users = users_of(((const WeaponRec *)dataWpnGet(a->weapon))->users);
        }
    }
    for (int i = 1; i <= 128; i++) {
        const AccRec *a = (const AccRec *)dataAccGet(i);
        PmCharsItem *it;
        if ((n = dataAccBoxChk(i)) <= 0)
            continue;
        it = publish_item(out, PM_PACK(PM_CAT_ACC, i), n);
        it->kind = a->kind;
        it->pdef = a->pdef;
        it->edef = a->edef;
        it->users = users_of(a->users);
        if (a->skill > 0)
            pm_name(it->skill, sizeof it->skill, PM_PACK(PM_CAT_SKILL, a->skill));
    }
}

static void publish_leader(PmChars *out)
{
    /* PartyLeaderSet's CostumData (party.c:340): [model id - 1][costume - 1] */
    static const uint16_t costume[8][2] = {{11, 9}, {0, 0}, {18, 0}, {22, 23}, {25, 24}, {0, 0}, {0, 0}, {0, 0}};
    const int leader = party()->leader;

    for (int id = CHAOS; id <= JR && leader; id++) {
        const int model = is_member(id) ? dataCidGet((unsigned)id) : 0;
        if (model == leader)
            out->leader = id;
        for (int k = 0; k < 2 && model >= 1 && model <= 8; k++) {
            if (costume[model - 1][k] == leader) {
                out->leader = id;
                out->leader_costume = k + 1;
            }
        }
    }
}

void pm_chars_publish(PmChars *out)
{
    out->scenario = scenario();
    out->stolen = MenuEquipStealMaskCheck() != 0;
    out->formation_locked = formation_locked();
    out->costs_ok = costs_loaded;
    for (int i = 0; i < PM_CHARS_BUYABLE; i++) {
        pm_text(out->stat_name[i], sizeof out->stat_name[i], MenuParaNameGet(i));
        pm_text(out->stat_short[i], sizeof out->stat_short[i], MenuParaNameGet2(i));
    }
    /* the PS2 had these two only as tags (msg_5, "Agl" and "Weight").  They follow the disc's names beside them:
       English while those are ("Strength"), translated once a mod translated them (one list, one language) */
    const int disc_en = !out->stat_name[PM_CHARS_STR][0] || !strcmp(out->stat_name[PM_CHARS_STR], "Strength");
#define STAT_WORD(s) (disc_en ? (s) : _(s))
    snprintf(out->stat_name[PM_CHARS_AGL], sizeof out->stat_name[PM_CHARS_AGL], "%s", STAT_WORD(N_("Agility")));
    /* TR: AGL: the short name of Agility, as the stats list has it */
    snprintf(out->stat_short[PM_CHARS_AGL], sizeof out->stat_short[PM_CHARS_AGL], "%s", STAT_WORD(N_("AGL")));
    snprintf(out->stat_name[PM_CHARS_WEIGHT], sizeof out->stat_name[PM_CHARS_WEIGHT], "%s", STAT_WORD(N_("Weight")));
    snprintf(out->stat_short[PM_CHARS_WEIGHT], sizeof out->stat_short[PM_CHARS_WEIGHT], "%s", STAT_WORD(N_("Weight")));
#undef STAT_WORD

    publish_leader(out);
    for (int id = CHAOS; id < PM_CHARS_MEMBERS; id++)
        publish_member(&out->member[id], id, out->leader);

    for (int i = 0; i < 3; i++) {
        const BattleSlot *slot = &party()->slot[i];
        PmCharsBattle *b = &out->battle[i];
        PmReply why;

        if (!slot->id)
            continue;
        b->id = MenuMaryIdChange(slot->id);
        b->agws = slot->id > 16 ? slot->id : 0;
        b->pos = slot->pos;
        if (b->pos >= 1 && b->pos <= 6) {
            b->row = (b->pos - 1) / 3;
            b->lane = (b->pos - 1) % 3;
        }
        memset(&why, 0, sizeof why);
        b->can_move = !move_check(b->id, &why);
        memset(&why, 0, sizeof why);
        b->can_swap = !swap_check(b->id, &why);
        snprintf(b->note, sizeof b->note, "%.*s", (int)sizeof b->note - 1, why.msg);
        out->order[out->n_order++] = b->id;
    }
    for (int id = CHAOS; id <= JR; id++) {
        if (is_reserve(id)) {
            out->order[out->n_order++] = id;
            out->reserve[out->n_reserve++] = id;
        }
    }
    publish_items(out);
}
