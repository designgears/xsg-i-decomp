/* The native PC menu, game side: the Items page and the shared inventory.  See pm_items.h. */
#include "pm_items.h"
#include "pm_ether.h"

#include "pm_common.h"
#include <stdio.h>

/* the game's */
extern int MenuItemUseCheck(short id);                          /* menu_item.c */
extern int subRoboPartsCheck(int segment);
extern int MenuCharHpCheck(int id);                             /* menu_1.c; 1: full, -1: everyone in the party */
extern int MenuCharEpCheck(int id);
extern int MenuBoxDec(int packed);
extern int xsg_cheat_keep_items(void);                         /* cheats.c */
extern int MenuBoxMoneyGet(int packed, int selling);
extern int MenuEquipStealMaskCheck(void);
extern int MenuScenarioNoGet(void);
extern int MenuWeaponEquipCheck(int who, int weapon);
extern int MenuAccessoryEquipCheck(int who, int acc, int slot);
extern int MenuAgwsPilotCheck(int agws);
extern unsigned char *MenuSaveDataGet(void);
extern int MenuMapExTextLoad(int work, int async);
extern char *MenuSegmentInfoTextGet(int n);
extern char *MenuSegmentMapNameGet(int n);
extern char *MenuSegmentItemNameGet(int n);
extern int map_ex_text;
extern const char *msg00_0_0036D670[9];                         /* the page's tab titles */
extern const char *D_004DAAC8[2];                               /* its two "cannot be used" texts */
extern char *dataEvtItmNameGet(int id);                         /* create_evt_item_get_task.c */
extern int xglFlagsGet(int bit, int count);
extern int PartyAllPartyGet(int *out, int mode);                /* party.c */
extern int PartyAgwsGet(int *out);
extern int PartyAttackerCheck(int id);
extern int PartyLeaderCheck(int id);
extern unsigned char *PartyDataGet(void);
typedef struct {
    unsigned char status, second, minute, hour, day, month;
    unsigned short year;
} PmClock;
extern PmClock *PartyTimeUpDate(void);
extern void PartyTimeDispChange(PmClock *t);
extern int dataMoneyBoxChk(void);                               /* data.c */
extern int calcUseItemMenu(int id, int item);                   /* ov01 calc.c */
extern unsigned char *calcTotalParaMenu(int id, int *attack, int *defense);
extern unsigned char *dataUnitOrgGet(int id);                   /* ov01 data_unit_org_get.c */
extern unsigned char *dataPlChaGet(int id);
extern unsigned char *dataItmGet(int id);
extern unsigned char *dataWpnGet(int id);
extern unsigned char *dataAttGet(int id);
extern unsigned char *dataAccGet(int id);
extern unsigned char *dataSklGet(int id);
extern unsigned char GameLoopState[];
extern int mini_game_no;                                        /* window_tex_load.c MainMenu */

#define GAME_FLAG_EVS_POINT 0x00400000u         /* game.c CheckGameSymbol: the leader stands at one */
#define GAME_FLAG_SAVE_POINT 0x20000000u

#define ORG_SIZE 0x180                          /* dataUnitOrgGet's record */
#define CHA_SIZE 0xA8                           /* dataPlChaGet's record, party ids only */
#define POINTS_MAX 9999
#define SKILL_LEVELS 0x13F                      /* PartyDataGet() + this + party id: the skill level */

#define ITEM_BIO_SPHERE 36                      /* menu_item.c MENU_ITEM_SPECIAL_ID */
#define KEY_SEGMENT_FILE 11
#define KEY_PASSPORT_FIRST 12
#define KEY_PASSPORT_LAST 15

/* an item's attributes (dataItmGet + 0xC) that matter in the menu; calc.c calcUseItem applies them */
enum { ATTR_HP = 1, ATTR_EP = 2, ATTR_REVIVE = 8, ATTR_SPTS = 0x200, ATTR_EPTS = 0x400, ATTR_TPTS = 0x800,
       ATTR_SKILL_LEVEL = 0x1000, ATTR_FRAME = 0x2000 };

/* the disc's records are packed: fields can be unaligned */
static int u16at(const unsigned char *p, int off) { return p[off] | p[off + 1] << 8; }
static int s16at(const unsigned char *p, int off) { return (short)u16at(p, off); }
static int s32at(const unsigned char *p, int off)
{
    int32_t v;
    memcpy(&v, p + off, 4);
    return v;
}

static unsigned game_flags(void) { return (unsigned)s32at(GameLoopState, 0x10); }

/* The key items' texts (karakama/evtitem.dat) are typed with xglFontAscii2Euc's escapes: "##" is a '#', "#hh" the
   glyph hh of the game's own page.  The two the disc uses: 8B, the confirm button, and 62.  Shrinks in place. */
void pm_key_text(char *s)
{
    char *d = s;
    while (*s) {
        if (*s != '#') {
            *d++ = *s++;
        } else if (s[1] == '#') {
            *d++ = '#';
            s += 2;
        } else if (s[1] && s[2]) {
            const char *u = !memcmp(s + 1, "8B", 2) ? "\xee\x80\x81" /* PM_GLYPH_CIRCLE */ : !memcmp(s + 1, "62", 2) ? "..." : "?";
            const size_t n = strlen(u);
            s += 3;
            memcpy(d, u, n);
            d += n;
        } else {
            break;
        }
    }
    *d = 0;
}

int pm_look(int packed)
{
    const int id = PM_ID_OF(packed);

    if (PM_CAT_OF(packed) == PM_CAT_ITEM) {
        const unsigned char *d = dataItmGet(id);
        const int attr = u16at(d, 0xC);
        if (attr & ATTR_FRAME)
            return PM_LOOK_REPAIR;
        if (attr & (ATTR_TPTS | ATTR_EPTS | ATTR_SPTS | ATTR_SKILL_LEVEL))
            return PM_LOOK_POINTS;
        if (attr & (ATTR_HP | ATTR_REVIVE))
            return attr & ATTR_EP ? PM_LOOK_HEAL_EP : PM_LOOK_HEAL;
        if (attr & ATTR_EP)
            return PM_LOOK_EP;
        return u16at(d, 4) & 0x4000 ? PM_LOOK_BATTLE : PM_LOOK_THING;
    }
    if (PM_CAT_OF(packed) == PM_CAT_ACC) {
        const int kind = u16at(dataAccGet(id), 0xA);
        return id > 128 ? PM_LOOK_PART : kind == PM_ACC_BODY ? PM_LOOK_BODY : kind == PM_ACC_HEAD ? PM_LOOK_HEAD : PM_LOOK_TRINKET;
    }
    return PM_LOOK_NONE;
}

/* ---- the lists the page works on -------------------------------------------------------------- */

/* The members the page lists: the attack party, then the reserves (menu_item.c:2745) */
static int party_get(int ids[16])
{
    const int n = PartyAllPartyGet(ids, 0);
    return n < PM_ITEMS_PARTY ? n : PM_ITEMS_PARTY;
}

/* The A.G.W.S. a Frame Repair can go to (menu_item.c:2749): while scenes 0x90..0x98 play it is always these three */
static int agws_get(int ids[16])
{
    if ((unsigned)MenuScenarioNoGet() - 0x90u < 9u) {
        ids[0] = 18;
        ids[1] = 19;
        ids[2] = 20;
        return 3;
    }
    const int n = PartyAgwsGet(ids);
    return n < PM_ITEMS_PARTY ? n : PM_ITEMS_PARTY;
}

/* MenuItemUseCheck's answers: 1 one member, 2 the whole party, 10 an A.G.W.S., 0 never, -1 not here */
static int use_of(int check)
{
    return check == 1 ? PM_USE_ONE : check == 2 || check == -1 ? PM_USE_ALL : check == 10 ? PM_USE_AGWS : PM_USE_NONE;
}

/* Why a target cannot take an item: 0 it can, else the attribute that is full (menu_item.c:2932-2982).  id -1:
   the whole party.  An item with several attributes is judged by the first alone, so a Rejuvenator is refused to
   someone with full HP whatever their EP.  A Skill Upgrade is never refused. */
static int full_attr(int item, int id)
{
    const int attr = u16at(dataItmGet(item), 0xC);

    if (item == ITEM_BIO_SPHERE)
        return MenuCharHpCheck(-1) != 0 && MenuCharEpCheck(-1) != 0 ? ATTR_HP | ATTR_EP : 0;
    if (id > 16)
        return MenuCharHpCheck(id) != 0 ? ATTR_FRAME : 0; /* menu_item.c:2878 */
    if (attr & ATTR_HP)
        return MenuCharHpCheck(id) != 0 ? ATTR_HP : 0;
    if (attr & ATTR_EP)
        return MenuCharEpCheck(id) != 0 ? ATTR_EP : 0;
    if (id < 0)
        return 0;
    if (attr & ATTR_TPTS)
        return s32at(dataPlChaGet(id), 0x0C) >= POINTS_MAX ? ATTR_TPTS : 0;
    if (attr & ATTR_EPTS)
        return s32at(dataPlChaGet(id), 0x10) >= POINTS_MAX ? ATTR_EPTS : 0;
    if (attr & ATTR_SPTS)
        return s32at(dataPlChaGet(id), 0x14) >= POINTS_MAX ? ATTR_SPTS : 0;
    return 0;
}

/* ---- publishing ------------------------------------------------------------------------------- */

static void publish_member(PmItemMember *m, int id)
{
    const unsigned char *para = calcTotalParaMenu(id, 0, 0); /* with skills and accessories; also caps the record's HP, EP */
    const unsigned char *org = dataUnitOrgGet(id), *cha = dataPlChaGet(id);

    m->id = id;
    m->in_battle = PartyAttackerCheck(id) != 0;
    m->leader = PartyLeaderCheck(id) != 0;
    m->level = (signed char)para[0x14];
    m->hp_max = s16at(para, 0);
    m->ep_max = s16at(para, 2);
    m->hp = s16at(org, 0x34);
    m->ep = s16at(org, 0x36);
    m->exp = s32at(cha, 0);
    m->exp_next = m->level == 99 ? -1 : s32at(cha, 4);
    m->tpts = s32at(cha, 0x0C);
    m->epts = s32at(cha, 0x10);
    m->spts = s32at(cha, 0x14);
    m->skill_level = id < 8 ? PartyDataGet()[SKILL_LEVELS + id] : 0;
    m->status = (uint32_t)u16at(org, 0xAC) | (uint32_t)u16at(org, 0xAE) << 16;
    pm_name(m->name, sizeof m->name, PM_PACK(PM_CAT_CHAR, id));
}

static void publish_agws(PmItemAgws *a, int id)
{
    a->id = id;
    a->hp_max = s16at(calcTotalParaMenu(id, 0, 0), 0);
    a->hp = s16at(dataUnitOrgGet(id), 0x34);
    a->pilot = MenuAgwsPilotCheck(id);
    pm_name(a->name, sizeof a->name, PM_PACK(PM_CAT_AGWS, id));
}

static void consumable(PmItem *it, const PmItems *out, int id)
{
    const unsigned char *d = dataItmGet(id);
    const int attr = u16at(d, 0xC), val = d[0xA], check = MenuItemUseCheck((short)id);

    it->use = use_of(check);
    if (u16at(d, 4) & 0x4000)
        it->flags |= it->use ? PM_ITEM_BATTLE : PM_ITEM_BATTLE | PM_ITEM_BATTLE_ONLY;
    if (it->use == PM_USE_AGWS)
        it->flags |= PM_ITEM_AGWS;
    else if (it->use || it->flags & PM_ITEM_BATTLE)
        it->flags |= PM_ITEM_CHARS;
    if (it->use)
        it->flags |= PM_ITEM_MENU;

    if (check == 0)
        it->why = PM_WHY_NOT_HERE;
    else if (check == -1)
        it->why = PM_WHY_SAVE_POINT;
    else if (check == 10 && out->agws_count == 0)
        it->why = PM_WHY_NO_AGWS;
    else
        it->flags |= PM_ITEM_NOW;

    if (it->flags & PM_ITEM_NOW) {
        if (it->use == PM_USE_ALL) {
            it->targets = full_attr(id, -1) ? 0 : (1u << out->party_count) - 1;
        } else if (it->use == PM_USE_AGWS) {
            /* MenuCharHpCheck's test on what is already here: calcTotalParaMenu prints to the log for a piloted A.G.W.S. */
            for (int i = 0; i < out->agws_count; ++i)
                it->targets |= (uint32_t)(out->agws[i].hp != out->agws[i].hp_max) << i;
        } else {
            for (int i = 0; i < out->party_count; ++i)
                it->targets |= (uint32_t)!full_attr(id, out->party[i].id) << i;
        }
    }

    /* calcDmgItem's base amounts */
    if (attr & ATTR_HP)
        it->gives.hp = val * 50;
    if (attr & ATTR_EP)
        it->gives.ep = val * 10;
    if (attr & (ATTR_REVIVE | ATTR_FRAME))
        it->gives.hp_pct = val * 5;
    if (attr & ATTR_TPTS)
        it->gives.tpts = val;
    if (attr & ATTR_EPTS)
        it->gives.epts = val;
    if (attr & ATTR_SPTS)
        it->gives.spts = val;
    if (attr & ATTR_SKILL_LEVEL)
        it->gives.skill_level = val;
}

static void key_item(PmItem *it, const PmItems *out, int id)
{
    if (id == KEY_SEGMENT_FILE) {
        it->flags |= PM_ITEM_MENU | PM_ITEM_NOW | PM_ITEM_SEGMENT;
    } else if (id >= KEY_PASSPORT_FIRST && id <= KEY_PASSPORT_LAST) {
        it->flags |= PM_ITEM_MENU | PM_ITEM_MINIGAME;
        if (out->at_evs_point)
            it->flags |= PM_ITEM_NOW;
        else
            it->why = PM_WHY_EVS_POINT;
    }
    pm_key_text(it->name);
    pm_key_text(it->desc);
}

static void who_wields(PmItem *it, int weapon)
{
    for (int id = 1; id < PM_CHARS; ++id)
        if (MenuWeaponEquipCheck(id, weapon))
            it->chars |= 1u << id;
    for (int i = 0; i < PM_AGWS; ++i)
        if (MenuWeaponEquipCheck(17 + i, weapon))
            it->agws |= 1u << i;
}

static void weapon(PmItem *it, int id)
{
    const unsigned char *d = dataWpnGet(id);
    const int ammo = s16at(d, 0x1A);

    /* calcWpnAtkGet: with +0x10 set the loaded ammo's attack is the weapon's */
    it->attack = d[0x10] == 0 ? s16at(d, 0) : ammo ? s16at(dataAttGet(ammo), 0) : 0;
    it->defense = s16at(d, 0x1C);
    it->weight = d[0x11];
    it->wagl = s16at(d, 0x12);
    if (u16at(d, 0xC) & 0x2000)
        it->mount = d[0xE];
    if (u16at(d, 6) & 0x100) {
        it->flags |= PM_ITEM_NEEDS_AMMO;
        it->ammo = ammo ? PM_PACK(PM_CAT_AMMO, ammo) : 0;
    }
    who_wields(it, id);
}

static void ammo(PmItem *it, int id)
{
    const unsigned char *d = dataAttGet(id);
    const int w = s16at(d, 0xC);

    it->attack = s16at(d, 0);
    if (w) {
        it->weapon = PM_PACK(PM_CAT_WEAPON, w);
        who_wields(it, w);
    }
}

static void accessory(PmItem *it, int id)
{
    const unsigned char *d = dataAccGet(id);

    it->defense = d[0xC];
    it->ether_defense = d[0xD];
    it->kind = u16at(d, 0xA);
    it->skill = u16at(d, 0xE);
    /* one mask for both: which it means goes by the id, as in the page's two lists (MenuSortSet) */
    if (id <= 128) {
        for (int c = 1; c < PM_CHARS; ++c)
            if (MenuAccessoryEquipCheck(c, id, -1))
                it->chars |= 1u << c;
    } else {
        for (int i = 0; i < PM_AGWS; ++i)
            if (MenuAccessoryEquipCheck(17 + i, id, -1))
                it->agws |= 1u << i;
    }
    if (it->skill) { /* calcSkillInitSub: a skill of type 0x8000 adds to the stats the high bits name */
        const unsigned char *s = dataSklGet(it->skill);
        const int bits = u16at(s, 2), n = bits & 0x7F;
        if (u16at(s, 0) & 0x8000) {
            it->adds.str = bits & 0x8000 ? n : 0;
            it->adds.vit = bits & 0x4000 ? n : 0;
            it->adds.dex = bits & 0x2000 ? n : 0;
            it->adds.eva = bits & 0x1000 ? n : 0;
            it->adds.eatk = bits & 0x800 ? n : 0;
            it->adds.edef = bits & 0x400 ? n : 0;
            it->adds.agl = bits & 0x200 ? n : 0;
            it->adds.hp_pct = bits & 0x100 ? n : 0;
            it->adds.ep_pct = bits & 0x80 ? n : 0;
        }
    }
}

/* One tab: the owned ids first..last of a category (menu_1.c MenuSortSet, as menu_item.c MenuItemListMake00..02 ask) */
static void publish_tab(PmItems *out, int tab, int cat, int first, int last)
{
    out->tab_first[tab] = out->count;
    for (int id = first; id <= last && out->count < PM_ITEMS_MAX; ++id) {
        const int packed = PM_PACK(cat, id), count = pm_owned(packed);
        if (count <= 0)
            continue;
        PmItem *it = &out->item[out->count++];
        it->packed = packed;
        it->count = count;
        it->tab = tab;
        it->buy = MenuBoxMoneyGet(packed, 0);
        it->sell = MenuBoxMoneyGet(packed, 1);
        pm_name(it->name, sizeof it->name, packed);
        pm_desc(it->desc, sizeof it->desc, packed);
        switch (cat) {
        case PM_CAT_ITEM: consumable(it, out, id); break;
        case PM_CAT_KEY: key_item(it, out, id); break;
        case PM_CAT_WEAPON: weapon(it, id); break;
        case PM_CAT_AMMO: ammo(it, id); break;
        case PM_CAT_ACC: accessory(it, id); break;
        }
        if (cat != PM_CAT_ITEM)
            it->flags |= (it->chars ? PM_ITEM_CHARS : 0) | (it->agws ? PM_ITEM_AGWS : 0);
    }
    out->tab_count[tab] = out->count - out->tab_first[tab];
}

static void publish_items(PmItems *out)
{
    const int hidden = out->equipment_stolen;

    publish_tab(out, PM_TAB_ITEMS, PM_CAT_ITEM, 1, PM_ITEMS_ITEM);
    if (hidden) { /* the M.W.S. (key item 10) is gone too; every equipment list is empty */
        publish_tab(out, PM_TAB_KEY, PM_CAT_KEY, 1, 9);
        const int first = out->tab_first[PM_TAB_KEY];
        publish_tab(out, PM_TAB_KEY, PM_CAT_KEY, 11, PM_ITEMS_KEY);
        out->tab_first[PM_TAB_KEY] = first;
        out->tab_count[PM_TAB_KEY] = out->count - first;
        for (int t = PM_TAB_WEAPONS; t < PM_TABS; ++t)
            out->tab_first[t] = out->count;
        return;
    }
    publish_tab(out, PM_TAB_KEY, PM_CAT_KEY, 1, PM_ITEMS_KEY);
    publish_tab(out, PM_TAB_WEAPONS, PM_CAT_WEAPON, 1, 69);
    publish_tab(out, PM_TAB_ACCS, PM_CAT_ACC, 1, 128);
    publish_tab(out, PM_TAB_AMMO, PM_CAT_AMMO, 1, 63);
    publish_tab(out, PM_TAB_AGWS_WEAPONS, PM_CAT_WEAPON, 70, PM_ITEMS_WEAPON);
    publish_tab(out, PM_TAB_AGWS_ACCS, PM_CAT_ACC, 129, PM_ITEMS_ACC);
    publish_tab(out, PM_TAB_AGWS_AMMO, PM_CAT_AMMO, 64, PM_ITEMS_AMMO);
}

/* The Segment File (menu_item.c MenuItemSegmentMain): 18 locked rooms, the decoders that open them, what was inside.
   Six of the prizes are robot pieces; a finished part of the robot is shown in place of its pieces. */
static void publish_segments(PmItems *out)
{
    /* segment (from 0): the bit of its finished part, that part's text, the piece's key item */
    static const struct { short segment, bit, text, key; } robot[6] = {
        {0, 0x40, 19, 56}, {1, 0x80, 21, 59}, {8, 0x100, 20, 58}, {6, 0x100, 20, 57}, {7, 0x200, 22, 61}, {2, 0x200, 22, 60},
    };

    for (int i = 0; i < PM_ITEMS_SEGMENTS; ++i) {
        PmSegment *s = &out->segment[i];
        s->address = xglFlagsGet(3201 + i, 1) != 0;
        s->decoder = xglFlagsGet(3221 + i, 1) != 0;
        s->opened = xglFlagsGet(3241 + i, 1) != 0;
        s->robot = s->opened ? subRoboPartsCheck(i + 1) : 0;
        out->segment_robot |= s->robot;
    }
    if (!map_ex_text)
        return;
    for (int i = 0; i < PM_ITEMS_SEGMENTS; ++i) {
        PmSegment *s = &out->segment[i];
        const char *name = 0;
        int text = i + 1;

        if (s->address) {   /* "Foundation\nRoof of the Inn": its first line named as everywhere else (pm_place) */
            char place[PM_NAME * 2], *line;
            pm_text(place, sizeof place, MenuSegmentMapNameGet(i + 1));
            line = strchr(place, '\n');
            if (line)
                *line++ = 0;
            pm_place(place);
            snprintf(s->location, sizeof s->location, line ? "%s\n%s" : "%s", place, line);
        }
        if (!s->opened)
            continue;
        for (int k = 0; k < 6; ++k) {
            if (robot[k].segment != i)
                continue;
            if (out->segment_robot & robot[k].bit)
                text = robot[k].text;
            else
                name = dataEvtItmNameGet(robot[k].key);
        }
        pm_text(s->item, sizeof s->item, name ? name : MenuSegmentItemNameGet(text));
        pm_text(s->item_desc, sizeof s->item_desc, MenuSegmentInfoTextGet(text));
    }
}

void pm_items_publish(PmItems *out)
{
    int ids[16];
    PmClock t = *PartyTimeUpDate(); /* the clock of the PS2 top menu; it only catches up with the real one */

    PartyTimeDispChange(&t);
    out->hours = t.hour;
    out->minutes = t.minute;
    out->seconds = t.second;
    out->money = dataMoneyBoxChk();
    out->at_save_point = (game_flags() & GAME_FLAG_SAVE_POINT) != 0;
    out->at_evs_point = (game_flags() & GAME_FLAG_EVS_POINT) != 0;
    out->equipment_stolen = MenuEquipStealMaskCheck();

    out->party_count = party_get(ids);
    for (int i = 0; i < out->party_count; ++i)
        publish_member(&out->party[i], ids[i]);
    out->agws_count = agws_get(ids);
    for (int i = 0; i < out->agws_count; ++i)
        publish_agws(&out->agws[i], ids[i]);

    for (int i = 0; i < PM_TABS; ++i) {
        const int s = MenuSaveDataGet()[i] / 2; /* stored doubled: the sort function's index */
        out->sort[i] = s < PM_SORTS ? s : 0;
        pm_text(out->tab_name[i], sizeof out->tab_name[i], msg00_0_0036D670[i]);
    }
    pm_text(out->why_text[PM_WHY_NOT_HERE], sizeof out->why_text[0], D_004DAAC8[0]);
    pm_text(out->why_text[PM_WHY_SAVE_POINT], sizeof out->why_text[0], D_004DAAC8[1]);
    snprintf(out->why_text[PM_WHY_EVS_POINT], sizeof out->why_text[0], "%s", _("This item can only be used at EVS points."));
    snprintf(out->why_text[PM_WHY_NO_AGWS], sizeof out->why_text[0], "%s", _("You have no A.G.W.S."));

    publish_items(out);
    out->has_segment_file = pm_owned(PM_PACK(PM_CAT_KEY, KEY_SEGMENT_FILE)) > 0;
    if (out->has_segment_file)
        publish_segments(out);
}

/* ---- commands --------------------------------------------------------------------------------- */

static int deny_text(PmReply *r, const char *game)
{
    char s[96];
    pm_text(s, sizeof s, game);
    return pm_deny(r, "%s", s);
}

static int deny_full(PmReply *r, int attr, int id)
{
    char who[PM_NAME];
    /* TR: T.Pts, E.Pts and S.Pts: the abbreviations of the three point kinds the menus show (Tech, Ether and Skill points) */
    const char *what = attr == ATTR_TPTS ? _("T.Pts") : attr == ATTR_EPTS ? _("E.Pts") : _("S.Pts");

    if (id < 0)
        return pm_deny(r, attr == ATTR_EP ? N_("Everyone's EP is full.") : attr == ATTR_HP ? N_("Everyone's HP is full.")
                                                                                       : N_("Everyone's HP and EP are full."));
    pm_name(who, sizeof who, PM_PACK(id > 16 ? PM_CAT_AGWS : PM_CAT_CHAR, id));
    if (attr == ATTR_HP || attr == ATTR_FRAME)
        return pm_deny(r, "%s's HP is full.", who);
    if (attr == ATTR_EP)
        return pm_deny(r, "%s's EP is full.", who);
    return pm_deny(r, "%s can hold no more %s.", who, what);
}

/* What calcUseItemMenu changes of a target, to take a preview back */
typedef struct {
    unsigned char org[ORG_SIZE], cha[CHA_SIZE], skill_level;
} Target;

static void target_save(Target *t, int id)
{
    memcpy(t->org, dataUnitOrgGet(id), ORG_SIZE);
    if (id > 16)
        return;
    memcpy(t->cha, dataPlChaGet(id), CHA_SIZE);
    t->skill_level = PartyDataGet()[SKILL_LEVELS + id];
}

static void target_restore(const Target *t, int id)
{
    memcpy(dataUnitOrgGet(id), t->org, ORG_SIZE);
    if (id > 16)
        return;
    memcpy(dataPlChaGet(id), t->cha, CHA_SIZE);
    PartyDataGet()[SKILL_LEVELS + id] = t->skill_level;
}

/* The points or skill level an item raises */
static int raised(int attr, int id)
{
    if (id > 16)
        return 0;
    return attr & ATTR_TPTS ? s32at(dataPlChaGet(id), 0x0C) : attr & ATTR_EPTS ? s32at(dataPlChaGet(id), 0x10)
         : attr & ATTR_SPTS ? s32at(dataPlChaGet(id), 0x14)
         : attr & ATTR_SKILL_LEVEL ? PartyDataGet()[SKILL_LEVELS + id] : 0;
}

/* menu_item.c MenuItem states 0x20 (may it be used at all) and 0x22 (on this target) */
static int use_item(const PmCmd *c, PmReply *r, int preview)
{
    static Target saved[PM_ITEMS_PARTY];
    const int packed = c->arg[0], item = PM_ID_OF(packed);
    int ids[16], n, target;

    if (PM_CAT_OF(packed) != PM_CAT_ITEM || item < 1 || item > PM_ITEMS_ITEM)
        return pm_bad(r, "use: not a consumable");
    if (pm_owned(packed) <= 0)
        return pm_deny(r, "You have none left.");

    const int check = MenuItemUseCheck((short)item), use = use_of(check);
    if (check == 0)
        return deny_text(r, D_004DAAC8[0]);
    if (check == -1)
        return deny_text(r, D_004DAAC8[1]);

    n = use == PM_USE_AGWS ? agws_get(ids) : party_get(ids);
    if (n == 0)
        return use == PM_USE_AGWS ? pm_deny(r, "You have no A.G.W.S.") : pm_bad(r, "use: no party");
    if (use == PM_USE_ALL) {
        target = -1;
    } else {
        int i = 0;
        while (i < n && ids[i] != c->arg[1])
            ++i;
        if (i == n)
            return pm_bad(r, "use: the target is not in the list");
        target = ids[0] = ids[i];
        n = 1;
    }
    const int full = full_attr(item, target);
    if (full)
        return deny_full(r, full, target);

    const int attr = u16at(dataItmGet(item), 0xC);
    for (int i = 0; i < n; ++i) {
        calcTotalParaMenu(ids[i], 0, 0); /* caps HP and EP first, so that only the item's change counts */
        target_save(&saved[i], ids[i]);
    }
    const int before = raised(attr, ids[0]);
    if (!preview && !xsg_cheat_keep_items())
        MenuBoxDec(packed);
    calcUseItemMenu(ids[0], item); /* finds the whole party itself for PM_USE_ALL */

    r->val[0] = n;
    r->val[1] = pm_owned(packed) - (preview ? 1 : 0);
    r->val[21] = before;
    r->val[22] = raised(attr, ids[0]);
    r->val[2] = r->val[21] != r->val[22];
    for (int i = 0; i < n; ++i) {
        const unsigned char *org = dataUnitOrgGet(ids[i]);
        r->val[3 + 3 * i] = ids[i];
        r->val[4 + 3 * i] = s16at(org, 0x34);
        r->val[5 + 3 * i] = s16at(org, 0x36);
        if (memcmp(org + 0x34, saved[i].org + 0x34, 4))
            r->val[2] = 1;
        if (preview)
            target_restore(&saved[i], ids[i]);
    }
    return r->code = PM_OK;
}

/* PM_ITEMS_HEAL */
static int needs_healing(int id)
{
    const int most = s16at(calcTotalParaMenu(id, 0, 0), 0); /* caps the record's HP as well */
    return s16at(dataUnitOrgGet(id), 0x34) * 10 < most * 9;
}

static int hp_with(int id, int item) /* what it would have after one of these */
{
    static Target t;
    int hp;

    target_save(&t, id);
    calcUseItemMenu(id, item);
    hp = s16at(dataUnitOrgGet(id), 0x34);
    target_restore(&t, id);
    return hp;
}

/* The one under 90 % with the least share of its HP, or 0 */
static int most_hurt(const int *ids, int n)
{
    int who = 0;

    for (int i = 0; i < n; ++i)
        if (needs_healing(ids[i]) &&
            (!who || s16at(dataUnitOrgGet(ids[i]), 0x34) * s16at(calcTotalParaMenu(who, 0, 0), 0) <
                         s16at(dataUnitOrgGet(who), 0x34) * s16at(calcTotalParaMenu(ids[i], 0, 0), 0)))
            who = ids[i];
    return who;
}

static int heal_party(const PmCmd *c, PmReply *r)
{
    static Target saved[PM_ITEMS_PARTY];
    static unsigned char all[16][ORG_SIZE];     /* everybody a cast can touch (pm_ether.c cmd_cast): party ids 1..16 */
    const int plan = c->arg[0] == 1;
    int left[PM_ITEMS_ITEM + 1] = {0}, used[PM_ITEMS_ITEM + 1] = {0}, eth[8] = {0}, eth_n[8] = {0}, kinds = 0;
    int ids[16], n = party_get(ids), stock = 0, len = 0;

    /* First what costs only EP, which a save point gives back: the healing Ethers, the best HP for the EP each time,
       on the most hurt; the items then for what is left */
    memcpy(all, dataUnitOrgGet(1), sizeof all);
    for (int k = 0, who; c->arg[1] != 1 && k < 40 && (who = most_hurt(ids, n)) != 0; ++k) {
        const int id = pm_ether_heal(who);
        int j = 0;
        if (!id)
            break;
        while (j < kinds && eth[j] != id)
            ++j;
        if (j == kinds && kinds < 8)
            eth[kinds++] = id;
        if (j < kinds)
            ++eth_n[j];
    }

    for (int i = 1; i <= PM_ITEMS_ITEM; ++i) {
        const int own = pm_owned(PM_PACK(PM_CAT_ITEM, i));
        if (own > 0 && u16at(dataItmGet(i), 0xC) == ATTR_HP && use_of(MenuItemUseCheck((short)i)) == PM_USE_ONE)
            stock += left[i] = own;
    }
    for (int i = 0; i < n; ++i) {
        target_save(&saved[i], ids[i]);
        if (!needs_healing(ids[i]))
            continue;
        const int most = s16at(calcTotalParaMenu(ids[i], 0, 0), 0);
        int helped = 0;
        while (needs_healing(ids[i])) {
            int best = 0, best_hp = s16at(dataUnitOrgGet(ids[i]), 0x34);
            for (int k = 1; k <= PM_ITEMS_ITEM; ++k) {
                const int hp = left[k] ? hp_with(ids[i], k) : 0;
                if (hp > best_hp)
                    best = k, best_hp = hp;
                if (hp >= most) /* by id they get stronger: the first that is enough */
                    break;
            }
            if (!best) {
                r->val[2] = 1;
                break;
            }
            calcUseItemMenu(ids[i], best);
            --left[best];
            ++used[best];
            helped = 1;
        }
        r->val[1] += helped;
    }
    for (int i = 0; i < n && plan; ++i)
        target_restore(&saved[i], ids[i]);
    if (plan)
        memcpy(dataUnitOrgGet(1), all, sizeof all);
    for (int j = 0; j < kinds; ++j) {
        char name[PM_NAME];
        r->val[0] += eth_n[j];
        pm_name(name, sizeof name, PM_PACK(PM_CAT_ETHER, eth[j]));
        if (len < PM_MSG - PM_NAME - 16)
            len += snprintf(r->msg + len, (size_t)(PM_MSG - len), "%s%d \xc3\x97 %s", len ? xsg_lang_sep() : "", eth_n[j], name);
    }
    for (int k = 1; k <= PM_ITEMS_ITEM; ++k) {
        char name[PM_NAME];
        if (!used[k])
            continue;
        r->val[0] += used[k];
        for (int i = 0; i < used[k] && !plan && !xsg_cheat_keep_items(); ++i)
            MenuBoxDec(PM_PACK(PM_CAT_ITEM, k));
        pm_name(name, sizeof name, PM_PACK(PM_CAT_ITEM, k));
        if (len < PM_MSG - PM_NAME - 16)
            len += snprintf(r->msg + len, (size_t)(PM_MSG - len), "%s%d \xc3\x97 %s", len ? xsg_lang_sep() : "", used[k], name);
    }
    if (!r->val[0]) {
        const int hurt = r->val[2];
        memset(r->val, 0, sizeof r->val);
        return hurt && !stock ? pm_deny(r, "There are no healing items left.") : pm_deny(r, "Nobody needs healing.");
    }
    return r->code = PM_OK;
}

/* menu_item.c:2839 */
static int use_key(const PmCmd *c, PmReply *r)
{
    const int packed = c->arg[0], id = PM_ID_OF(packed);

    if (PM_CAT_OF(packed) != PM_CAT_KEY || id < 1 || id > PM_ITEMS_KEY)
        return pm_bad(r, "use key item: not a key item");
    if (pm_owned(packed) <= 0)
        return pm_deny(r, "You do not have this item.");
    if (id == KEY_SEGMENT_FILE) {
        r->val[0] = PM_KEY_SEGMENT;
        return r->code = PM_OK;
    }
    if (id < KEY_PASSPORT_FIRST || id > KEY_PASSPORT_LAST)
        return deny_text(r, D_004DAAC8[0]);
    if (!(game_flags() & GAME_FLAG_EVS_POINT) || pm_before_fight)
        return pm_deny(r, "This item can only be used at EVS points.");
    mini_game_no = id; /* MainMenu starts it once the menu is closed */
    r->val[0] = PM_KEY_MINIGAME;
    r->val[1] = id;
    return r->code = PM_OK;
}

int pm_items_cmd(const PmCmd *c, PmReply *r)
{
    switch (c->op) {
    case PM_ITEMS_USE:
        return use_item(c, r, 0);
    case PM_ITEMS_PREVIEW:
        return use_item(c, r, 1);
    case PM_ITEMS_USE_KEY:
        return use_key(c, r);
    case PM_ITEMS_HEAL:
        return heal_party(c, r);
    case PM_ITEMS_SET_SORT: /* menu_item.c:3028 */
        if (c->arg[0] < 0 || c->arg[0] >= PM_TABS || c->arg[1] < 0 || c->arg[1] >= PM_SORTS)
            return pm_bad(r, "sort: no such tab or order");
        MenuSaveDataGet()[c->arg[0]] = (unsigned char)(c->arg[1] * 2);
        return r->code = PM_OK;
    }
    return pm_bad(r, "items: no such op");
}

/* The Segment File's texts (endou/mapex.bin, 1920 bytes), which MainMenu read at every opening of the PS2 menu into
   memory of its own.  Kept here: the pointer the game reads them through is stale once a PS2 menu has closed. */
void pm_items_open(void)
{
    static unsigned char text[0x2000 + 16] __attribute__((aligned(16)));

    if (text[0])
        map_ex_text = (int)text;
    else
        MenuMapExTextLoad((int)text, 0);
}
