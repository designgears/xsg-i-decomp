/* The native PC menu, game side: Skills (src/main/menu_skill.c).  Rules: port/docs/spec/skills.md. */
#include "pm_skills.h"

#include "pm_common.h"
#include "../xsg_rt.h"

/* the game's */
extern unsigned char *PartyDataGet(void);
extern int PartyAttackerCheck(int id);
extern int PartyFriendLockCheck(int id, int flag);
extern int MenuMaryIdChange(int id);
extern int MenuMainCharCheck(int id);
extern int MenuEquipStealMaskCheck(void);
extern int xglCdReadFile(const char *name, void *buffer, int mode, int flags);
extern void *dataUnitOrgGet(int id);
extern void *dataPlChaGet(int id);
extern unsigned char *dataAccGet(int acc);
extern int dataSkillLearnGet(int id, int skill);
extern void dataSkillLearnSet(int id, int skill);
extern short *calcTotalParaMenu(int id, int *attack, int *defense);
extern int SkillSetLvGet(int acc); /* the accessory's: skill level and S.Pts it takes */
extern int SkillGetPtGet(int acc);
extern unsigned short SkillNextLvGet(int level);
extern int SkillCharSkillLvGet(int id);
extern int SkillCharPointPlus(int id, int cost); /* spends S.Pts; raises the skill level */
extern int MenuSkillEquipCheck(short id, short skill); /* its slot + 1, 0: not set */
extern void MenuSkillEquip(short id, short skill, int slot);
extern unsigned char *SkillDataBuf; /* the cost table, 392 bytes */

/* The PS2 page read the file into the menu's work memory each time it opened (menu_skill.c:1269). */
static unsigned char cost_table[2048] __attribute__((aligned(64))); /* a read fills whole sectors */
static int ready;

void pm_skills_open(void)
{
    if (!ready)
        ready = xglCdReadFile("data\\endou\\skill\\skilldat.bin", cost_table, 0, 1) > 0;
    if (ready)
        SkillDataBuf = cost_table;
    else
        xsg_logf("[pm] skilldat.bin: cannot read\n");
}

/* The characters the page lists (menu_skill.c:1303): the attack line, then every friend who is with the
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
    memcpy(&v, (char *)dataPlChaGet(id) + 0x14, sizeof v);
    return v;
}

static int slot_skill(int id, int slot)
{
    short v;
    memcpy(&v, (char *)dataUnitOrgGet(id) + 0xa6 + slot * 2, sizeof v);
    return v;
}

static int skill_of(int acc)
{
    unsigned short v;
    memcpy(&v, dataAccGet(acc) + 0x0e, sizeof v);
    return v;
}

/* menu_skill.c:1481 */
static int extract_state(int id, int acc)
{
    if (dataSkillLearnGet(id, skill_of(acc)))
        return PM_SKILLS_KNOWN;
    if (!ready)
        return PM_SKILLS_POINTS;
    if (SkillCharSkillLvGet(id) < SkillSetLvGet(acc))
        return PM_SKILLS_LEVEL;
    if (points_of(id) < SkillGetPtGet(acc))
        return PM_SKILLS_POINTS;
    return PM_SKILLS_OK;
}

static void publish_text(PmSkills *out, int skill)
{
    if (skill < 1 || skill > PM_SKILLS_MAX || out->skill[skill].name[0])
        return;
    pm_name(out->skill[skill].name, PM_NAME, PM_PACK(PM_CAT_SKILL, skill));
    pm_desc(out->skill[skill].desc, PM_DESC, PM_PACK(PM_CAT_SKILL, skill));
}

static void publish_char(PmSkills *out, int id)
{
    PmSkillsChar *ch = &out->chars[id];
    long long next; /* PartySkillPoints */

    memcpy(&next, PartyDataGet() + 0x148 + (id - 1) * 8, sizeof next);
    ch->level = SkillCharSkillLvGet(id);
    ch->points = points_of(id);
    if (ch->level < 5) {
        ch->next = (int)next;
        ch->next_total = ready ? SkillNextLvGet(ch->level) : 0;
    }
    for (int i = 0; i < PM_SKILLS_SLOTS; ++i) {
        ch->set[i] = slot_skill(id, i);
        publish_text(out, ch->set[i]);
    }
    for (int s = 1; s <= PM_SKILLS_MAX; ++s)
        if (dataSkillLearnGet(id, s)) {
            ch->known[s] = 1;
            publish_text(out, s);
        }
}

void pm_skills_publish(PmSkills *out)
{
    int ids[PM_SKILLS_ROSTER];
    const int n = roster(ids);

    out->ready = ready;
    out->stolen = MenuEquipStealMaskCheck();
    out->members = n;
    for (int i = 0; i < n; ++i) {
        PmSkillsMember *m = &out->member[i];
        m->id = ids[i];
        m->ok = MenuMainCharCheck(ids[i]);
        m->active = PartyAttackerCheck(ids[i]) != 0;
        pm_name(m->name, sizeof m->name, PM_PACK(PM_CAT_CHAR, ids[i]));
        if (m->ok)
            publish_char(out, ids[i]);
    }
    /* MenuSortSet(0, 16, tab + 256) (menu_1.c:1682): owned, holding a skill, equipment not stolen */
    for (int acc = 1; acc <= PM_SKILLS_SOURCES && !out->stolen; ++acc) {
        const int count = pm_owned(PM_PACK(PM_CAT_ACC, acc));
        PmSkillsSource *s = &out->source[out->sources];
        unsigned short category;

        if (count <= 0 || !skill_of(acc))
            continue;
        out->sources++;
        memcpy(&category, dataAccGet(acc) + 0x0a, sizeof category);
        s->acc = acc;
        s->count = count;
        s->kind = category;
        s->skill = skill_of(acc);
        if (ready) {
            s->level = SkillSetLvGet(acc);
            s->cost = SkillGetPtGet(acc);
        }
        for (int i = 0; i < n; ++i)
            if (out->member[i].ok)
                s->state[ids[i]] = extract_state(ids[i], acc);
        pm_name(s->name, sizeof s->name, PM_PACK(PM_CAT_ACC, acc));
        publish_text(out, s->skill);
    }
}

static int in_party(int id)
{
    int ids[PM_SKILLS_ROSTER];
    const int n = roster(ids);
    for (int i = 0; i < n; ++i)
        if (ids[i] == id)
            return 1;
    return 0;
}

/* menu_skill.c:1475 (the checks), 1533 (the extraction) */
static int extract(PmReply *r, int id, int acc, const char *who)
{
    char name[PM_NAME];
    int skill, level;

    if (acc < 1 || acc > PM_SKILLS_SOURCES)
        return pm_bad(r, "skills: no such accessory");
    if (MenuEquipStealMaskCheck())
        return pm_deny(r, "Your equipment has been taken.");
    if (pm_owned(PM_PACK(PM_CAT_ACC, acc)) <= 0)
        return pm_deny(r, "There is no such accessory in the inventory.");
    skill = skill_of(acc);
    if (!skill)
        return pm_deny(r, "This accessory has no skill to extract.");
    if (!ready)
        return pm_deny(r, "The S.Pts costs could not be read from the disc.");
    pm_name(name, sizeof name, PM_PACK(PM_CAT_SKILL, skill));
    level = SkillCharSkillLvGet(id);
    switch (extract_state(id, acc)) {
    case PM_SKILLS_KNOWN:
        return pm_deny(r, "%s has already extracted %s.", who, name);
    case PM_SKILLS_LEVEL:
        return pm_deny(r, "%s needs skill level %d. %s is at level %d.", name, SkillSetLvGet(acc), who, level);
    case PM_SKILLS_POINTS:
        return pm_deny(r, "%s costs %d S.Pts. %s has %d.", name, SkillGetPtGet(acc), who, points_of(id));
    }
    dataSkillLearnSet(id, skill);
    SkillCharPointPlus(id, SkillGetPtGet(acc));
    r->val[0] = points_of(id);
    r->val[1] = SkillCharSkillLvGet(id);
    r->val[2] = r->val[1] > level;
    r->val[3] = skill;
    return r->code = PM_OK;
}

/* The status card the PS2 page drew every frame clamped HP and EP to the new maximum
   (MenuStatusDisp -> calcTotalParaMenu, calc.c:343): part of setting a skill, not of showing it. */
static int settle(PmReply *r, int id, int slot)
{
    const short *para = calcTotalParaMenu(id, 0, 0);
    const short *org = dataUnitOrgGet(id);

    r->val[0] = slot;
    r->val[1] = org[0x34 / 2];
    r->val[2] = para[0];
    r->val[3] = org[0x36 / 2];
    r->val[4] = para[1];
    return r->code = PM_OK;
}

/* Circle on a skill that is not set (menu_skill.c:1585) */
static int set_skill(PmReply *r, int id, int skill, int slot, const char *who)
{
    char name[PM_NAME];
    int at;

    if (skill < 1 || skill > PM_SKILLS_MAX)
        return pm_bad(r, "skills: no such skill");
    if (slot < -1 || slot >= PM_SKILLS_SLOTS)
        return pm_bad(r, "skills: no such slot");
    pm_name(name, sizeof name, PM_PACK(PM_CAT_SKILL, skill));
    if (!dataSkillLearnGet(id, skill))
        return pm_deny(r, "%s has not extracted %s.", who, name);
    at = MenuSkillEquipCheck(id, skill) - 1;
    if (slot < 0) {
        if (at >= 0)
            return pm_deny(r, "%s is already equipped.", name);
        slot = MenuSkillEquipCheck(id, 0) - 1; /* the first empty one, as MenuSkillEquip(.., -1) */
        if (slot < 0)
            return pm_deny(r, "All three skill slots are in use. Remove a skill first.");
    }
    if (at >= 0 && at != slot)
        MenuSkillEquip(id, slot_skill(id, slot), at);
    MenuSkillEquip(id, skill, slot);
    return settle(r, id, slot);
}

/* Circle on a skill that is set (menu_skill.c:1581) */
static int remove_skill(PmReply *r, int id, int slot)
{
    if (slot < 0 || slot >= PM_SKILLS_SLOTS)
        return pm_bad(r, "skills: no such slot");
    if (!slot_skill(id, slot))
        return pm_deny(r, "This slot is empty.");
    MenuSkillEquip(id, 0, slot);
    return settle(r, id, slot);
}

int pm_skills_cmd(const PmCmd *c, PmReply *r)
{
    const int id = c->arg[0];
    char who[PM_NAME];

    if (!MenuMainCharCheck(id) || id == 4)
        return pm_bad(r, "skills: no such character");
    pm_name(who, sizeof who, PM_PACK(PM_CAT_CHAR, id));
    if (!in_party(id))
        return pm_deny(r, "%s cannot be selected now.", who);
    switch (c->op) {
    case PM_SKILLS_EXTRACT:
        return extract(r, id, c->arg[1], who);
    case PM_SKILLS_SET:
        return set_skill(r, id, c->arg[1], c->arg[2], who);
    case PM_SKILLS_REMOVE:
        return remove_skill(r, id, c->arg[1]);
    }
    return pm_bad(r, "skills: no such op");
}
