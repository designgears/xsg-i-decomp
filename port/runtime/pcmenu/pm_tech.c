/* The native PC menu, game side: Tech Attacks (src/main/menu_tec.c).  Rules: port/docs/spec/tech.md. */
#include "pm_tech.h"

#include "pm_common.h"
#include "../xsg_rt.h"

/* the game's */
typedef struct { /* menu_tec.c MenuTecSaveRecord: PartyDataGet() + 0x3C + 0x20 * (id - 1) */
    unsigned char level[8];
    unsigned char speed[8]; /* 1: HI, 2: LW */
    unsigned char wait[8];
    unsigned char level_max[8];
} TecSave;
extern unsigned char *PartyDataGet(void);
extern int PartyAttackerCheck(int id);
extern int PartyFriendLockCheck(int id, int flag);
extern int MenuMaryIdChange(int id);
extern int MenuMainCharCheck(int id);
extern int xglCdReadFile(const char *name, void *buffer, int mode, int flags);
extern void *dataUnitOrgGet(int id);
extern void *dataPlChaGet(int id);
extern unsigned char *dataTecGet(int tech);
extern short dataSpecLearnGet(int id, int tech);
extern void *dataSpecDataGet(int id, int tech);
extern int calcSpecEquipOrg(int id, int slot, int tech);
extern TecSave *MenuTecSaveDataGet(int id);
extern int BitToTecNo(int tech); /* its index 0..7 in the character's arrays */
extern int MenuTecTLevLimitCheck(int id, int index); /* the *LimitCheck: 1 = it can still be improved */
extern int MenuTecSpeedLimitCheck(int id, int index);
extern int MenuTecWaitLimitCheck(int id, int index);
extern int MenuTecNextTLevPointGet(int id, int index);
extern int MenuTecNextSpeedPointGet(int id, int index);
extern int MenuTecNextWaitPointGet(int id, int index);
extern void MenuTecTLevUp(int id, int index);
extern void MenuTecSpeedUp(int id, int index);
extern void MenuTecWaitUp(int id, int index);
extern int MenuTecTrgCheck(int tech);          /* 1: Far (line / air) */
extern int MenuTecTypeCheck(int id, int tech); /* 1: SPEED is HI */
extern void *MenuTecDataBuf;                   /* the cost table, 8 records of 0x40 bytes */
extern const unsigned char D_004C92E8[28];     /* per character: first and last tech id, shorts */
extern const unsigned char MenuTecTrgTbl00[], MenuTecTrgTbl01[]; /* per slot, 1: Far; 01 is Jr.'s */

/* The PS2 page read the file into the menu's work memory each time it opened (menu_tec.c:2371). */
static unsigned char cost_table[2048] __attribute__((aligned(64))); /* a read fills whole sectors */
static int ready;

void pm_tech_open(void)
{
    if (!ready)
        ready = xglCdReadFile("data\\endou\\tec\\tecdata.bin", cost_table, 0, 1) > 0;
    if (ready)
        MenuTecDataBuf = cost_table;
    else
        xsg_logf("[pm] tecdata.bin: cannot read\n");
}

/* The characters the page lists (menu_tec.c:2415): the attack line, then every friend who is with the
   party.  Mary and the soldier stand in for a member as ids 11 and 12. */
static int roster(int *ids)
{
    int n = 0;
    for (int i = 0; i < 3; ++i) {
        unsigned short id;
        memcpy(&id, PartyDataGet() + 0x30 + i * 4, sizeof id);
        if (id)
            ids[n++] = MenuMaryIdChange(id);
    }
    for (int id = 1; id < 8; ++id)
        if (PartyFriendLockCheck(id, 1) && !PartyAttackerCheck(id))
            ids[n++] = MenuMaryIdChange(id);
    return n;
}

static int points_of(int id)
{
    int v;
    memcpy(&v, (char *)dataPlChaGet(id) + 0x0c, sizeof v);
    return v;
}

static int slot_tech(int id, int slot)
{
    short v;
    memcpy(&v, (char *)dataUnitOrgGet(id) + 0x82 + slot * 2, sizeof v);
    return v;
}

static int slot_far(int id, int slot)
{
    return (id == 7 ? MenuTecTrgTbl01 : MenuTecTrgTbl00)[slot];
}

static void range_of(int id, int *first, int *last)
{
    short r[2];
    memcpy(r, D_004C92E8 + (id - 1) * 4, sizeof r);
    *first = r[0];
    *last = r[1];
}

/* MenuTecCharTLevUpCheck / SpeedUpCheck / WaitUpCheck (menu_tec.c:579), which read MenuWork */
static void upgrade_of(PmTechUp *u, int id, int k, int what)
{
    const TecSave *s = MenuTecSaveDataGet(id);
    int more, cost = 0;

    if (what == PM_TECH_LEVEL) {
        more = MenuTecTLevLimitCheck(id, k);
        u->now = s->level[k];
        u->next = u->now + (more != 0);
        if (more && ready)
            cost = MenuTecNextTLevPointGet(id, k);
    } else if (what == PM_TECH_SPEED) {
        more = MenuTecSpeedLimitCheck(id, k);
        u->now = !more;
        u->next = 1;
        if (more && ready)
            cost = MenuTecNextSpeedPointGet(id, k);
    } else {
        more = MenuTecWaitLimitCheck(id, k);
        u->now = s->wait[k];
        u->next = u->now - (more != 0);
        if (more && ready)
            cost = MenuTecNextWaitPointGet(id, k);
    }
    u->cost = cost;
    if (!more)
        u->state = PM_TECH_UP_MAX;
    else
        u->state = ready && points_of(id) >= cost ? PM_TECH_UP_OK : PM_TECH_UP_POINTS;
}

static void publish_row(PmTechRow *t, int id, int tech)
{
    const unsigned char *rec = dataTecGet(tech);
    const char *spec = dataSpecDataGet(id, tech);
    const int k = BitToTecNo(tech);
    unsigned short attr;
    short v[4] = {0}; /* the character's record of the tech, +4: power bonus, wait, times used, defeated */

    memcpy(&attr, rec + 0x12, sizeof attr);
    if (spec)
        memcpy(v, spec + 4, sizeof v);
    t->id = tech;
    pm_name(t->name, sizeof t->name, PM_PACK(PM_CAT_TECH, tech));
    pm_desc(t->desc, sizeof t->desc, PM_PACK(PM_CAT_TECH, tech));
    t->all = (rec[0] & 0x10) != 0;
    t->range = rec[0] & 3;
    t->attr = attr & 0xff;
    t->level_max = MenuTecSaveDataGet(id)->level_max[k];
    for (int i = 0; i < 3; ++i)
        upgrade_of(&t->up[i], id, k, i);
    if (rec[4] != 3) { /* kind 3 (calcHit, calc.c:1525) only sets a status */
        t->power = rec[6] + v[0]; /* calcPowLevGet (calc.c:1631) */
        t->power_next = t->power;
        if (t->up[PM_TECH_LEVEL].state != PM_TECH_UP_MAX)
            t->power_next = rec[6] + t->up[PM_TECH_LEVEL].next * 3 - 3; /* MenuTecTLevUp */
    }
    for (int i = 0; i < PM_TECH_SLOTS; ++i) {
        if (slot_tech(id, i) == tech)
            t->set |= 1 << i;
        if (slot_far(id, i) == MenuTecTrgCheck(tech) && (i >= 2 || MenuTecTypeCheck(id, tech)))
            t->fit |= 1 << i;
    }
    t->used = v[2];
    t->defeated = v[3];
    t->spirits = tech == 0x61; /* Soul Rhapsody (menu_tec.c:2014) */
}

void pm_tech_publish(PmTech *out)
{
    /* the icons of the PS2's two lists (D_004C9210) */
    static const int buttons[PM_TECH_SLOTS][2] = {
        {PM_GLYPH_SQUARE, 0}, {PM_GLYPH_TRIANGLE, 0}, {PM_GLYPH_SQUARE, PM_GLYPH_SQUARE},
        {PM_GLYPH_SQUARE, PM_GLYPH_TRIANGLE}, {PM_GLYPH_TRIANGLE, PM_GLYPH_TRIANGLE},
        {PM_GLYPH_TRIANGLE, PM_GLYPH_SQUARE},
    };
    int ids[PM_TECH_ROSTER];
    const int n = roster(ids);

    out->ready = ready;
    out->members = n;
    for (int i = 0; i < n; ++i) {
        const int id = ids[i];
        PmTechMember *m = &out->member[i];
        PmTechChar *ch;
        int first, last;

        m->id = id;
        m->ok = MenuMainCharCheck(id);
        m->active = PartyAttackerCheck(id) != 0;
        pm_name(m->name, sizeof m->name, PM_PACK(PM_CAT_CHAR, id));
        if (!m->ok)
            continue;
        ch = &out->chars[id];
        ch->points = points_of(id);
        ch->count = 0;
        range_of(id, &first, &last);
        for (int t = first; t <= last && ch->count < PM_TECH_MAX; ++t) /* MenuTecSortSet00 (menu_tec.c:2191) */
            if (dataSpecLearnGet(id, t))
                publish_row(&ch->tech[ch->count++], id, t);
        for (int s = 0; s < PM_TECH_SLOTS; ++s) {
            ch->slot[s].tech = slot_tech(id, s);
            ch->slot[s].hi = s < 2;
            ch->slot[s].far = slot_far(id, s);
            ch->slot[s].button[0] = buttons[s][0];
            ch->slot[s].button[1] = buttons[s][1];
        }
    }
}

static int in_party(int id)
{
    int ids[PM_TECH_ROSTER];
    const int n = roster(ids);
    for (int i = 0; i < n; ++i)
        if (ids[i] == id)
            return 1;
    return 0;
}

/* Circle on a tech of the list with the cursor on a slot (menu_tec.c:2579) */
static int set_slot(PmReply *r, int id, int slot, int tech, const char *name)
{
    if (slot < 0 || slot >= PM_TECH_SLOTS)
        return pm_bad(r, "tech: no such slot");
    if (MenuTecTrgCheck(tech) != slot_far(id, slot)) {
        if (slot_far(id, slot))
            return pm_deny(r, "%s is a Near attack. This slot takes only Far ones.", name);
        return pm_deny(r, "%s is a Far attack. This slot takes only Near ones.", name);
    }
    if (slot < 2 && !MenuTecTypeCheck(id, tech))
        return pm_deny(r, "%s has Low speed. This slot takes only High speed Tech Attacks.", name);
    r->val[0] = slot_tech(id, slot);
    calcSpecEquipOrg(id, slot, tech);
    return r->code = PM_OK;
}

/* The three rows of "Use T.Pts" (menu_tec.c:2656..2708) */
static int upgrade(PmReply *r, int id, int tech, int what, const char *who, const char *name)
{
    /* TR: %s is the tech's name */
    static const char *const most[] = {N_("The level of %s cannot be improved any further."), N_("The speed of %s cannot be improved any further."),
                                       N_("The recovery of %s cannot be improved any further.")};
    const int k = BitToTecNo(tech);
    PmTechUp u;

    if (what < PM_TECH_LEVEL || what > PM_TECH_WAIT)
        return pm_bad(r, "tech: no such upgrade");
    if (!ready)
        return pm_deny(r, "The T.Pts costs could not be read from the disc.");
    upgrade_of(&u, id, k, what);
    if (u.state == PM_TECH_UP_MAX)
        return pm_deny(r, most[what], name);
    if (u.state == PM_TECH_UP_POINTS)
        return pm_deny(r, "This costs %d T.Pts. %s has %d.", (int)u.cost, who, points_of(id));
    if (what == PM_TECH_LEVEL)
        MenuTecTLevUp(id, k);
    else if (what == PM_TECH_SPEED)
        MenuTecSpeedUp(id, k);
    else
        MenuTecWaitUp(id, k);
    r->val[0] = u.next;
    r->val[1] = points_of(id);
    r->val[2] = u.cost;
    return r->code = PM_OK;
}

int pm_tech_cmd(const PmCmd *c, PmReply *r)
{
    const int id = c->arg[0];
    const int tech = c->op == PM_TECH_SET ? c->arg[2] : c->arg[1];
    char who[PM_NAME], name[PM_NAME];
    int first, last;

    if (c->op != PM_TECH_SET && c->op != PM_TECH_UPGRADE)
        return pm_bad(r, "tech: no such op");
    if (!MenuMainCharCheck(id) || id == 4)
        return pm_bad(r, "tech: no such character");
    range_of(id, &first, &last);
    if (tech < first || tech > last)
        return pm_bad(r, "tech: not a tech of this character");
    pm_name(who, sizeof who, PM_PACK(PM_CAT_CHAR, id));
    if (!in_party(id))
        return pm_deny(r, "%s cannot be chosen now.", who);
    if (!dataSpecLearnGet(id, tech))
        return pm_deny(r, "%s does not know this Tech Attack yet.", who);
    pm_name(name, sizeof name, PM_PACK(PM_CAT_TECH, tech));
    if (c->op == PM_TECH_SET)
        return set_slot(r, id, c->arg[1], tech, name);
    return upgrade(r, id, tech, c->arg[2], who, name);
}
