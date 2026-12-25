/* The native PC menu, game side: the Progress page.  See pm_progress.h; port/docs/spec/progress.md has the evidence. */
#include "pm_progress.h"

#include <stdlib.h>

#include "pm_common.h"
#include "pm_umn.h"
#include "../xsg_rt.h"
#include "../xsg_settings.h"

/* the game's */
extern unsigned char SaveData[], GameLoopState[];
extern struct { signed char kind, id, count, weight; int money; } ItemBoxTbl[];     /* karakama\itembox.dat */
extern int xglFlagsGet(int bit_offset, int bit_count);
extern int MenuScenarioNoGet(void);
extern int MenuEtherWhoCheck(int id);
extern void *MenuEtherDataGet(int id);
extern char *MenuSegmentMapNameGet(int n);
extern int map_ex_text;
extern int UmnDataBaseMonsterCheck(int monster_id);
extern const char **dataEnemyNameGet(int index);
extern int PartyTakeAgwsCheck(int id);
extern int dataEvtBoxChk(int event_id);
extern int dataEtherLearnGet(int cid, int id);
extern short dataSpecLearnGet(int cid, int id);
extern void *dataEtherInitGet(int cid);         /* 12 ids */
extern void *dataSpecInitGet(int cid);          /* 6 ids */
extern void *dataSpecTblGet(int cid);           /* 8 of {id, level} */
extern unsigned char kosmos_special_tbl[4][4];  /* a mail, the techs it teaches */
extern int xglCdSync(void);
extern int xglCdGetFileSize(const char *path);
extern int xglCdReadFile(const char *name, void *buffer, int mode, int flags);

#define GL_FLAGS (*(const unsigned *)(GameLoopState + 0x10))
#define GL_SCENE (*(const unsigned *)(GameLoopState + 0x18))
#define EVENT 0xF0000000u       /* in GL_SCENE: a scene of the story, not a room */
#define GL_BUSY 0x04029400u     /* a menu, a find being shown, the pad is not the player's, a talk, caught */

#define FIND_FLAG 0x79EC7       /* + ItemBoxTbl's index (create_evt_item_get_task.c taskItemGet) */
#define SAVE_PLUGINS 0x102e2    /* bit 3: the EVS plug-in */
#define SAVE_CARDS 0x15094      /* cgp.h CardSaveData.cardCounts: two bits a card */
#define SAVE_CASINO 0x15190     /* mini_g.c SaveWork: a byte a prize, 1: bought */
#define SCENE_DRILL 160
enum { KEY_SEGMENT_FILE = 11, KEY_CARD_PASSPORT = 13, KEY_CASINO_PASSPORT, KEY_DRILL_PASSPORT };

#define SEGMENTS PM_PROGRESS_SEGMENTS
#define RUNS 4
#include "pm_progress_table.h"
#define COUNT(a) ((int)(sizeof(a) / sizeof *(a)))

/* The drill: a box behind each of its five doors, and what five of its containers can hold, once each (CreateContainer) */
static const short drill[] = {541, 542, 543, 544, 545, 551, 552, 553, 554, 555};
/* The machines a party can end up with: 17, 18 and 24 by the story (which takes them away for a while), the others from the
   shops.  No script or shop gives the rest. */
static const unsigned char machines[] = {17, 18, 22, 24, 26, 27};
/* The area's name: the first line of a Segment Address's place (0: savemap.bin has it) */
static const unsigned char name_from[AREAS] = {7, 10, 8, 4, 2, 11, 9, 0, 1, 5, 12, 6};
#define MAP_DURANDAL 803

_Static_assert(AREAS == PM_PROGRESS_AREAS && COUNT(finds) + COUNT(drill) <= PM_PROGRESS_FINDS, "");

static const unsigned char people[] = {1, 2, 3, 5, 6, 7};
#define ETHERS 80
#define TECHS 100
#define CASINO_FIRST 2          /* init_shpmenu: 0, 1 and 36..38 can be bought again and again */
#define CASINO_LAST 50
#define GNOSIS_FIRST 0x22       /* pm_umn.c; 0x22 and 0x24 never get into the database (battle_init.c:1886) */

static int ready, cards;
static char durandal[PM_NAME];
static unsigned char ether_of[ETHERS], tech_of[TECHS];  /* whose own it is, when there is a way to it */
static unsigned char gnosis_as[PM_UMN_GNOSIS];           /* the first of the same name, + 1; 0: not counted */

static int flag(int bit) { return xglFlagsGet(bit, 1) != 0; }
static int casino_once(int i) { return i < 36 || i > 38; }

/* ---- what there is: read once, when the menu first opens ---------------------------------------- */

static int read_file(const char *name, unsigned char **data)
{
    const int size = xglCdSync() ? -1 : xglCdGetFileSize(name);

    *data = size > 0 ? malloc(((unsigned)size + 2047u) & ~2047u) : 0;
    if (*data && xglCdReadFile(name, *data, 0, 1) > 0)
        return size;
    free(*data);
    return 0;
}

static void ether_add(int cid, int id, int depth)
{
    const unsigned char *child;

    if (id <= 0 || id >= ETHERS || depth > 16 || MenuEtherWhoCheck(id) != cid)
        return;
    ether_of[id] = (unsigned char)cid;
    child = MenuEtherDataGet(id);
    for (int i = 0; child && i < 4; i++)
        ether_add(cid, child[i], depth + 1);
}

static void tech_add(int cid, int id)
{
    if (id > 0 && id < TECHS)
        tech_of[id] = (unsigned char)cid;
}

void pm_progress_open(void)
{
    static const struct { unsigned char cid, ether, tech; } event[] = {        /* data_unit_org_get.c dataEtherTecSet */
        {3, 13, 0}, {3, 14, 0}, {3, 15, 0}, {3, 16, 0}, {6, 43, 90}, {6, 46, 89}, {7, 57, 97}, {6, 0, 88}};
    unsigned char *f;
    int size;

    if (ready)
        return;
    if (!(size = read_file("data\\carddata\\card.dat", &f)))
        return;
    cards = f[0] | f[1] << 8;
    free(f);
    if (!(size = read_file("data\\endou\\savemap.bin", &f)))
        return;
    for (int i = 0; i + 0x46 <= size; i += 0x46)       /* area[33], place[33], map (menu_1.c SaveMapText) */
        if ((f[i + 0x42] | f[i + 0x43] << 8) == MAP_DURANDAL)
            pm_text(durandal, sizeof durandal, (const char *)f + i);
    free(f);

    for (unsigned p = 0; p < sizeof people; p++) {
        const int cid = people[p];
        const short *e = dataEtherInitGet(cid), *t = dataSpecInitGet(cid), *l = dataSpecTblGet(cid);
        for (int i = 0; i < 12; i++)
            ether_add(cid, e[i], 0);
        for (int i = 0; i < 6; i++)
            tech_add(cid, t[i]);
        for (int i = 0; i < 8; i++)
            if (l[i * 2 + 1])
                tech_add(cid, l[i * 2]);
    }
    for (int i = 0; i < COUNT(event); i++) {
        ether_add(event[i].cid, event[i].ether, 0);
        tech_add(event[i].cid, event[i].tech);
    }
    for (int i = 0; i < 4; i++)
        for (int k = 1; k < 4 && kosmos_special_tbl[i][k]; k++)
            tech_add(2, kosmos_special_tbl[i][k]);
    for (int i = 0; i < PM_UMN_GNOSIS; i++)
        for (int k = 0; k <= i && !gnosis_as[i] && i + GNOSIS_FIRST != 0x22 && i + GNOSIS_FIRST != 0x24; k++)
            if (k == i || (gnosis_as[k] && !strcmp(*dataEnemyNameGet(GNOSIS_FIRST + k), *dataEnemyNameGet(GNOSIS_FIRST + i))))
                gnosis_as[i] = (unsigned char)(k + 1);
    ready = 1;
}

/* ---- where and when ----------------------------------------------------------------------------- */

static int area_of(int scene)
{
    static const struct { short first; signed char area; } from[] = {
        {0, A_WOGLINDE}, {160, -1}, {180, A_WOGLINDE}, {210, A_SIMULATOR}, {270, A_WOGLINDE}, {510, A_ELSA}, {810, A_PLEROMA},
        {1010, A_UTIC}, {1210, A_DOCK}, {1410, A_CATHEDRAL}, {1710, A_DURANDAL}, {2010, A_KUKAI}, {2410, A_ENCEPHALON},
        {2710, A_NEPHILIM}, {3010, A_MERKABAH}, {9000, -1}};
    int i = COUNT(from) - 1;

    while (i > 0 && scene < from[i].first)
        i--;
    return from[i].area;
}

static int here(void) { return GL_SCENE & EVENT ? -1 : (int)(GL_SCENE & 0xffff); }

/* The simulator's rooms are numbered ...9; it keeps the story's point */
static int simulator(int scene) { return scene % 10 == 9; }

static int spell_state(int s, int point)
{
    int last = 0;

    for (int i = 0; i < RUNS && spells[s].open[i][1]; i++) {
        if (point >= spells[s].open[i][0] && point < spells[s].open[i][1])
            return PM_FIND_OPEN;
        last = spells[s].open[i][1];
    }
    if (spells[s].sim)
        return point >= spells[s].sim && SaveData[SAVE_PLUGINS] & 8 ? PM_FIND_SIM : PM_FIND_LATER;
    return point >= last ? PM_FIND_LOST : PM_FIND_LATER;
}

static int decoder_lost(int i, int point)
{
    return !flag(3221 + i) && spell_state(segments[i].spell[1], point) == PM_FIND_LOST;
}

/* finds[i].  scene: where the party is */
static int find_state(int i, int point, int scene, int *segment, int *room)
{
    const int s = finds[i].spell;
    int state = spell_state(s, point);

    *segment = *room = 0;
    for (int k = 0; k < 4 && finds[i].scene[k]; k++)
        *room |= finds[i].scene[k] == scene;
    for (int k = 0; k < SEGMENTS; k++)
        if (segments[k].find == finds[i].no)
            *segment = k + 1;
    if (flag(FIND_FLAG + finds[i].no)) {
        *room = 0;
        return PM_FIND_FOUND;
    }
    if (*segment && decoder_lost(*segment - 1, point))
        state = PM_FIND_LOST;
    if (*room || (scene >= 0 && simulator(scene) && spells[s].sim && spells[s].area == area_of(scene)))
        return PM_FIND_OPEN;
    return state;
}

static void area_name(char *dst, int area)
{
    char place[PM_NAME * 2] = "";

    if (!name_from[area])
        snprintf(place, sizeof place, "%s", durandal);
    else if (map_ex_text)
        pm_text(place, sizeof place, MenuSegmentMapNameGet(name_from[area]));
    snprintf(dst, PM_NAME, "%.*s", (int)strcspn(place, "\n"), place);
    pm_place(dst);              /* the save list's names and these the same */
}

/* ---- the page ----------------------------------------------------------------------------------- */

static void publish_find(PmProgressFind *d, int no, int area, int state, int segment, int room)
{
    /* data.c dataBoxPtrGet's categories */
    static const unsigned char cat[4] = {PM_CAT_ITEM, PM_CAT_WEAPON, PM_CAT_AMMO, PM_CAT_ACC};
    const int kind = ItemBoxTbl[no].kind, id = (unsigned char)ItemBoxTbl[no].id;

    d->area = area;
    d->state = state;
    d->segment = segment;
    d->room = room;
    if (ItemBoxTbl[no].money) {
        d->count = ItemBoxTbl[no].money;
        return;
    }
    d->count = (unsigned char)ItemBoxTbl[no].count;
    d->packed = PM_PACK(kind == 10 ? PM_CAT_KEY : kind >= 0 && kind < 4 ? cat[kind] : PM_CAT_ITEM, id);
    d->look = pm_look(d->packed);
    pm_name(d->name, sizeof d->name, d->packed);
    if (kind == 10)
        pm_key_text(d->name);
}

static void count(PmProgressKind *k, int state)
{
    k->total++;
    k->found += state == PM_FIND_FOUND;
    k->open += state == PM_FIND_OPEN || state == PM_FIND_SIM;
    k->lost += state == PM_FIND_LOST;
}

static void one(PmProgressKind *k, int have)
{
    k->total++;
    k->found += have != 0;
}

static int part(PmProgressPart *p, int have)
{
    p->total++;
    p->found += have != 0;
    return have != 0;
}

static void publish_finds(PmProgress *out, int point, int scene)
{
    for (int a = 0; a < AREAS; a++) {
        PmProgressArea *d = &out->area[a];
        area_name(d->name, a);
        d->here = area_of(scene) == a;
        d->seen = d->here || point >= area_from[a];
        for (int i = 0; i < COUNT(finds); i++) {
            int segment, room, state;
            if (spells[finds[i].spell].area != a)
                continue;
            state = find_state(i, point, scene, &segment, &room);
            publish_find(&out->find[out->finds++], finds[i].no, a, state, segment, room);
            d->total++;
            d->found += state == PM_FIND_FOUND;
            d->open += state == PM_FIND_OPEN || state == PM_FIND_SIM;
            d->sim += state == PM_FIND_SIM;
            d->lost += state == PM_FIND_LOST;
            d->room += room;
            if (state == PM_FIND_FOUND)
                d->seen = 1;
            if (!segment)
                count(&out->kind[PM_PROG_FINDS], state);
        }
    }
    for (int i = 0; i < COUNT(drill); i++) {   /* its passport leads there from any E.V.S. point */
        const int state = flag(FIND_FLAG + drill[i]) ? PM_FIND_FOUND
                        : scene == SCENE_DRILL || dataEvtBoxChk(KEY_DRILL_PASSPORT) ? PM_FIND_OPEN : PM_FIND_LATER;
        publish_find(&out->find[out->finds++], drill[i], -1, state, 0, 0);
        count(&out->kind[PM_PROG_DRILL], state);
    }
}

static void publish_segments(PmProgress *out, int point)
{
    for (int i = 0; i < SEGMENTS; i++) {
        PmProgressSegment *d = &out->segment[i];
        const int have[3] = {flag(3201 + i), flag(3221 + i), flag(3241 + i)};

        d->area = spells[segments[i].spell[2]].area;
        d->decoder_area = spells[segments[i].spell[1]].area;
        d->address = have[0];
        d->decoder = have[1];
        d->opened = have[2];
        d->lost_decoder = !have[2] && decoder_lost(i, point);
        d->state = PM_FIND_FOUND;
        for (int k = 0; k < 3 && !have[2]; k++) {
            const int s = have[k] ? PM_FIND_FOUND : spell_state(segments[i].spell[k], point);
            if (s > d->state)
                d->state = s;
        }
        count(&out->kind[PM_PROG_SEGMENTS], d->state);
    }
}

void pm_progress_publish(PmProgress *out)
{
    const int point = MenuScenarioNoGet(), scene = here();
    PmProgressKind *k = out->kind;
    long long sum = 0;
    int kinds = 0, full = 1, until;

    if (!ready)
        return;
    out->ready = 1;
    publish_finds(out, point, scene);
    publish_segments(out, point);
    for (int i = 0; i < COUNT(story); i++)
        one(&k[PM_PROG_STORY], story[i] <= point);
    for (int i = CASINO_FIRST; i <= CASINO_LAST; i++)
        if (casino_once(i))
            one(&k[PM_PROG_CASINO], SaveData[SAVE_CASINO + i]);
    for (int i = 0; i < cards; i++)
        one(&k[PM_PROG_CARDS], SaveData[SAVE_CARDS + i / 4] >> i % 4 * 2 & 3);
    for (int i = 0; i < PM_UMN_GNOSIS; i++) {
        int have = 0;
        for (int n = i; n < PM_UMN_GNOSIS; n++)
            have |= gnosis_as[n] == i + 1 && UmnDataBaseMonsterCheck(GNOSIS_FIRST + n);
        if (gnosis_as[i] == i + 1)
            one(&k[PM_PROG_GNOSIS], have);
    }
    pm_umn_keywords(&k[PM_PROG_KEYWORDS].found, &k[PM_PROG_KEYWORDS].total);
    for (int i = 0; i < ETHERS; i++)
        if (ether_of[i])
            one(&k[PM_PROG_ETHER], part(&out->ether[ether_of[i]], dataEtherLearnGet(ether_of[i], i)));
    for (int i = 0; i < TECHS; i++)
        if (tech_of[i])
            one(&k[PM_PROG_TECH], part(&out->tech[tech_of[i]], dataSpecLearnGet(tech_of[i], i)));
    for (int i = 0; i < COUNT(machines); i++)
        one(&k[PM_PROG_AGWS], PartyTakeAgwsCheck(machines[i]));

    k[PM_PROG_SEGMENTS].seen = dataEvtBoxChk(KEY_SEGMENT_FILE);
    k[PM_PROG_DRILL].seen = dataEvtBoxChk(KEY_DRILL_PASSPORT);
    k[PM_PROG_CASINO].seen = dataEvtBoxChk(KEY_CASINO_PASSPORT);
    k[PM_PROG_CARDS].seen = dataEvtBoxChk(KEY_CARD_PASSPORT);
    k[PM_PROG_FINDS].seen = k[PM_PROG_ETHER].seen = k[PM_PROG_TECH].seen = 1;
    for (int i = 0; i < PM_PROG_KINDS; i++) {
        k[i].seen |= k[i].found != 0;
        if (i != PM_PROG_FINDS && i != PM_PROG_SEGMENTS && i != PM_PROG_DRILL)
            k[i].open = -1;
        if (!k[i].total)
            continue;
        sum += 100000ll * k[i].found / k[i].total;
        full &= k[i].found == k[i].total;
        kinds++;
    }
    out->permille = (int)(sum / kinds / 100);
    if (!full && out->permille > 999)
        out->permille = 999;

    out->mails_waiting = pm_umn_waiting(&out->mails, &out->mails_unread, &until);
    for (int i = 0; out->mails_waiting && i < COUNT(story); i++)
        out->mails_until += story[i] > point && story[i] <= until;
}

int pm_progress_cmd(const PmCmd *c, PmReply *r)
{
    (void)c;
    return pm_bad(r, "progress op");
}

/* The area map's (areamap.c): of the finds in these scenes, how many were found, are still to be had, and are lost for good */
void pm_progress_room(const short *scenes, int n, int *found, int *left, int *lost)
{
    const int point = MenuScenarioNoGet();
    int segment, room;

    *found = *left = *lost = 0;
    for (int i = 0; i < COUNT(finds); i++)
        for (int k = 0; k < 4 && finds[i].scene[k]; k++) {
            int in = 0;
            for (int j = 0; j < n && !in; j++)
                in = finds[i].scene[k] == scenes[j];
            if (!in)
                continue;
            const int state = find_state(i, point, -1, &segment, &room);
            *(state == PM_FIND_FOUND ? found : state == PM_FIND_LOST ? lost : left) += 1;
            break;
        }
}

/* The area map's room card: what pm_progress_room counts as left, by name ("Med Kit S x2", "500 G"), at most max of them */
int pm_progress_room_left(const short *scenes, int n, char (*name)[PM_NAME], int max)
{
    const int point = MenuScenarioNoGet();
    int got = 0, segment, room;

    for (int i = 0; i < COUNT(finds) && got < max; i++)
        for (int k = 0; k < 4 && finds[i].scene[k]; k++) {
            int in = 0;
            for (int j = 0; j < n && !in; j++)
                in = finds[i].scene[k] == scenes[j];
            if (!in)
                continue;
            const int state = find_state(i, point, -1, &segment, &room), no = finds[i].no;
            /* a decoder (key 15 + its address) has a row of its own on the card (pm_progress_room_decoder) */
            const int decoder = ItemBoxTbl[no].kind == 10 && ItemBoxTbl[no].id >= 16 && ItemBoxTbl[no].id <= 15 + SEGMENTS;
            if (state != PM_FIND_FOUND && state != PM_FIND_LOST && !decoder) {
                PmProgressFind d = {0};
                publish_find(&d, no, 0, state, segment, 0);
                if (!d.packed)
                    snprintf(name[got++], PM_NAME, "%d G", (int)d.count);
                else if (d.count > 1)
                    snprintf(name[got++], PM_NAME, "%.34s x%d", d.name, (int)d.count);
                else
                    snprintf(name[got++], PM_NAME, "%s", d.name);
            }
            break;
        }
    return got;
}

/* The area map's: the Segment Address whose prize lies in these scenes, 1..18, 0 none; *state: PM_SEG_* bits */
int pm_progress_room_segment(const short *scenes, int n, int *state)
{
    for (int i = 0; i < SEGMENTS; i++)
        for (int j = 0; j < COUNT(finds); j++) {
            if (finds[j].no != segments[i].find)
                continue;
            for (int k = 0; k < 4 && finds[j].scene[k]; k++)
                for (int m = 0; m < n; m++)
                    if (finds[j].scene[k] == scenes[m]) {
                        *state = (flag(3201 + i) ? PM_SEG_ADDRESS : 0) | (flag(3221 + i) ? PM_SEG_DECODER : 0) |
                                 (flag(3241 + i) ? PM_SEG_OPENED : 0);
                        return i + 1;
                    }
        }
    *state = 0;
    return 0;
}

/* The area map's: the Segment Address whose decoder a script in these scenes hands out, 1..18, 0 none; *state: PM_SEG_* bits */
int pm_progress_room_decoder(const short *scenes, int n, int *state)
{
    for (int i = 0; i < SEGMENTS; i++)
        for (int k = 0; k < 4 && segments[i].decoder[k]; k++)
            for (int m = 0; m < n; m++)
                if (segments[i].decoder[k] == scenes[m]) {
                    *state = (flag(3201 + i) ? PM_SEG_ADDRESS : 0) | (flag(3221 + i) ? PM_SEG_DECODER : 0) |
                             (flag(3241 + i) ? PM_SEG_OPENED : 0);
                    return i + 1;
                }
    *state = 0;
    return 0;
}

/* ---- in the field ------------------------------------------------------------------------------- */

int pm_progress_hint(char *msg, int size)
{
    static int area = -1, quiet;
    const int scene = here(), now = scene < 0 ? -1 : area_of(scene);
    int left = 0, segment, room;

    if (now < 0 || GL_FLAGS & GL_BUSY) {        /* a scene or a fight between two rooms of an area changes nothing */
        quiet = 0;
        return 0;
    }
    if (now == area || ++quiet < 90)
        return 0;
    area = now;
    if (!xsg_cfg_on("game.progress_hints"))
        return 0;
    for (int i = 0; i < COUNT(finds); i++)
        if (spells[finds[i].spell].area == now)
            left += find_state(i, MenuScenarioNoGet(), scene, &segment, &room) == PM_FIND_OPEN;
    if (!left)
        return 0;
    snprintf(msg, (unsigned)size, left == 1 ? "There is still something to find in this area." : "There are still %d things to find in this area.", left);
    return 1;
}

/* ---- for the Log -------------------------------------------------------------------------------- */

int pm_progress_closing(int later, int *left, int *sim, int *closing, int *lost)
{
    const int point = MenuScenarioNoGet(), scene = here();
    int sum = 0, segment, room;

    memset(left, 0, sizeof *left * AREAS);
    memset(sim, 0, sizeof *sim * AREAS);
    memset(closing, 0, sizeof *closing * AREAS);
    memset(lost, 0, sizeof *lost * AREAS);
    for (int i = 0; i < COUNT(finds); i++) {
        const int a = spells[finds[i].spell].area, now = find_state(i, point, scene, &segment, &room);
        int then;
        if (now == PM_FIND_LOST)
            lost[a]++;
        if (now != PM_FIND_OPEN && now != PM_FIND_SIM)
            continue;
        left[a]++;
        sim[a] += now == PM_FIND_SIM;
        then = spell_state(finds[i].spell, later);
        if (segment && !flag(3221 + segment - 1) && spell_state(segments[segment - 1].spell[1], later) == PM_FIND_LOST)
            then = PM_FIND_LOST;    /* its decoder goes */
        if (then == PM_FIND_LOST) {
            closing[a]++;
            sum++;
        }
    }
    return sum;
}

int pm_progress_area_of(int scene)
{
    return scene < 0 ? -1 : area_of(scene);
}

int pm_progress_find_area(int no, char *name, int size)
{
    char n[PM_NAME];

    for (int i = 0; i < COUNT(finds); i++)
        if (finds[i].no == no) {
            area_name(n, spells[finds[i].spell].area);
            snprintf(name, (size_t)size, "%s", n);
            return spells[finds[i].spell].area;
        }
    return -1;
}
