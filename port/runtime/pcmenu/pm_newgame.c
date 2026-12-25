/* The native PC menu: the new game's screen and New Game+ (pm_newgame.h; the rule: port/docs/spec/newgameplus.md). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../xsg_mix.h"
#include "../xsg_rt.h"
#include "pm_book.h"
#include "pm_common.h"
#include "pm_newgame.h"
#include "pm_save.h"

extern unsigned char SaveData[];
extern unsigned short itmBox[255], wpnBox[255], bltBox[255], accBox[255];
extern long long moneyBox;
extern unsigned char orgData[33][0x180];        /* dataUnitOrgGet(id): id - 1; 1..16 people, 17..32 A.G.W.S. */
extern unsigned char plChaData[16][0xA8];       /* dataPlChaGet(id): id - 1 */
extern void CharactorAllRecovery(int unused, int again), AgwsAllRecovery(int unused, int again);
extern void xsg_pm_run(int screen, int arg);
extern int xsg_in_game;

/* Where the save image keeps what is kept (game.c GamePopSaveDataUser, party.h): the live state's own places, but
   for the records, which the image holds copies of */
enum { SV_ORG = 0x10404, SV_CHA = 0x13584, SV_BOXES = 0x14684 /* items, weapons, ammunition, accessories, 0x200 each */,
       SV_MONEY = 0x15088, SV_PARTY = 0x10078, SV_UMN = 0x1025C, SV_CARDS = 0x15094, SV_DECK = 0x150BC };
/* In the party state: the Tech Attacks' levels, 0x20 a person; the skills' levels and points; the A.G.W.S. taken */
enum { PARTY_TECH = 0x3C, PARTY_TECH_END = 0x13C, PARTY_SKILL = 0x140, PARTY_END = 0x188, PARTY_AGWS = 0x2A };
/* In a person's record (CharRec, pm_chars.c): the stats and the level up to the A.G.W.S. they pilot, which the story
   sets (0x1C, a flag of the A.G.W.S.' records, is left as well); what is equipped; the Tech Attacks, Ethers and skills
   set */
enum { ORG_FLAGS = 0x1C, ORG_PILOT = 0x54, ORG_GEAR = 0x5A, ORG_GEAR_END = 0x70, ORG_SET = 0x82, ORG_SET_END = 0xAC };
/* In a person's points (PointRec): experience; the points not spent; what the levels gave; what was learned */
enum { CHA_POINTS = 0x0C, CHA_GROWTH = 0x18, CHA_LEARNED = 0x28, CHA_END = 0xA8 };
enum { UMN_MET = 0x88, UMN_ANALYSED = 0x98 };   /* window_tex_load.h UmnDataBase: 4 bytes each */

static const unsigned char people[] = {1, 2, 3, 5, 6, 7};
static const unsigned char bought[] = {22, 26, 27};     /* the A.G.W.S. only shops sell; the story gives and takes the rest */

static PmNewGame list;
static int offered;             /* the save list asked for New Game+ from this clear data */
static int asked;               /* ... and the title is to open this screen at once */
static int start, left;
static int difficulty;
static unsigned keep;
static unsigned char *from;     /* the clear data's image, until the game starts */
static unsigned char *records;  /* ... and until Game() has set the people's records anew */
static int from_round;
static unsigned char from_book[sizeof ((PmSaveFile *)0)->book];     /* its enemy book */
static int round_now;
static int heal_due;            /* the kept people come in with full HP and EP, once the field's tables are there */

int pm_newgame_round(void) { return round_now; }
void pm_newgame_round_set(int round) { round_now = round > 1 ? round : 0; }

void pm_newgame_open(void)
{
    pm_save_context(PM_SAVE_CTX_TITLE);
    pm_save_open();
    pm_save_context(PM_SAVE_CTX_NONE);
    list.n = pm_save_clears(list.clears, PM_NEWGAME_CLEARS);
    list.at = -1;
    for (int i = 0; i < list.n; ++i)
        if (list.clears[i].id == offered)
            list.at = i;
    offered = 0;
    static PmSave save;         /* for its folder's name */
    memset(&save, 0, sizeof save);
    pm_save_publish(&save);
    memcpy(list.dir, save.dir, sizeof list.dir);
}

void pm_newgame_publish(PmNewGame *out) { *out = list; }

int pm_newgame_cmd(const PmCmd *c, PmReply *r)
{
    PmSaveFile h;
    switch (c->op) {
    case PM_NEWGAME_START:
        free(from);
        from = NULL;
        if (c->arg[1]) {
            if (!(from = pm_save_image(c->arg[1], &h)))
                return pm_deny(r, "This save cannot be read.");
            if (h.map != 10) {  /* pm_save.c MAP_CLEAR */
                free(from);
                from = NULL;
                return pm_deny(r, "Only the clear data of a finished game can start a New Game+.");
            }
            from_round = h.round > 1 ? h.round + 1 : 2;
            memcpy(from_book, h.book, sizeof from_book);
        }
        difficulty = c->arg[0];
        keep = (unsigned)c->arg[2] & PM_NG_ALL;
        start = 1;
        return PM_OK;
    case PM_NEWGAME_OFFER:
        list.n = pm_save_clears(list.clears, PM_NEWGAME_CLEARS);
        for (int i = 0; i < list.n; ++i)
            if (list.clears[i].id == c->arg[0]) {
                offered = c->arg[0];
                asked = 1;
                return PM_OK;
            }
        return pm_deny(r, "Only the clear data of a finished game can start a New Game+.");
    }
    return pm_bad(r, "newgame op");
}

/* The save list chose New Game+ from a clear data: the title opens this screen first */
int xsg_newgame_asked(void)
{
    const int a = asked;
    asked = 0;
    return a;
}

int xsg_newgame_left(void)
{
    const int l = left;
    left = 0;
    return l;
}

/* Title(): the screen, until the game is to start (1) or it is left (0) */
int xsg_newgame(void)
{
    if (xsg_mix_test()) {
        difficulty = 2;
        return 1;
    }
    xsg_in_game = 0;
    start = 0;
    xsg_pm_run(PM_SCREEN_NEWGAME, 0);
    if (!start) {
        free(from);
        from = NULL;
        left = 1;
        return 0;
    }
    return 1;
}

static void part(unsigned char *to, const unsigned char *img, int at, int from_at, int n) { memcpy(to + at, img + from_at + at, (size_t)n); }

/* Title(), the game's state just cleared (TitleGameInit): what is kept of the finished game, but for the people's
   records, which Game() sets anew (xsg_newgame_records) */
void xsg_newgame_begin(void)
{
    static const char *const names[] = {"story", "easy", "original", "hard", "expert"};
    unsigned char *img = from, *party = SaveData + SV_PARTY;

    from = NULL;
    pm_newgame_round_set(0);
    xsg_logf("[newgame] difficulty %s%s\n", names[difficulty >= 0 && difficulty < 5 ? difficulty : 2], img ? ", New Game+" : "");
    if (!img)
        return;
    if (keep & PM_NG_GROWTH) {
        part(party, img, PARTY_TECH, SV_PARTY, PARTY_TECH_END - PARTY_TECH);
        part(party, img, PARTY_SKILL, SV_PARTY, PARTY_END - PARTY_SKILL);
    }
    if (keep & PM_NG_ITEMS) {
        memcpy(itmBox, img + SV_BOXES, sizeof itmBox);
        memcpy(wpnBox, img + SV_BOXES + 0x200, sizeof wpnBox);
        memcpy(bltBox, img + SV_BOXES + 0x400, sizeof bltBox);
        memcpy(accBox, img + SV_BOXES + 0x600, sizeof accBox);
    }
    if (keep & PM_NG_MONEY)
        memcpy(&moneyBox, img + SV_MONEY, sizeof moneyBox);
    if (keep & PM_NG_AGWS) {
        unsigned short taken, had;
        memcpy(&taken, party + PARTY_AGWS, 2);
        memcpy(&had, img + SV_PARTY + PARTY_AGWS, 2);
        for (int i = 0; i < (int)sizeof bought; ++i)
            taken |= had & (1u << (bought[i] - 17));
        memcpy(party + PARTY_AGWS, &taken, 2);
    }
    if (keep & PM_NG_CARDS) {
        memcpy(SaveData + SV_CARDS, img + SV_CARDS, 38);
        memcpy(SaveData + SV_DECK, img + SV_DECK, 40);
    }
    if (keep & PM_NG_RECORDS) {
        memcpy(SaveData + SV_UMN + UMN_MET, img + SV_UMN + UMN_MET, 4);
        memcpy(SaveData + SV_UMN + UMN_ANALYSED, img + SV_UMN + UMN_ANALYSED, 4);
        xsg_book_restore(from_book, (int)sizeof from_book);
    }
    pm_newgame_round_set(from_round);
    records = img;
    xsg_logf("[newgame] round %d, kept %#x; money %lld\n", from_round, keep, moneyBox);
}

/* Game(), right after entryFirstInit has given everyone the disc's records (dataPlUnitInit), as at every start of a
   game, new or loaded: the kept parts of the people's records go over them.  Who joins later only gets a bit in the
   party's mask (setFriend), so the kept growth is what they bring. */
void xsg_newgame_records(void)
{
    unsigned char *img = records;

    if (!img)
        return;
    records = NULL;
    for (int i = 0; i < (int)sizeof people; ++i) {
        unsigned char *o = orgData[people[i] - 1], *p = plChaData[people[i] - 1];
        const int so = SV_ORG + (people[i] - 1) * 0x180, sp = SV_CHA + (people[i] - 1) * 0xA8;
        if (keep & PM_NG_LEVELS) {
            part(o, img, 0, so, ORG_FLAGS);
            part(o, img, ORG_FLAGS + 2, so, ORG_PILOT - ORG_FLAGS - 2);
            part(p, img, 0, sp, CHA_POINTS);
            part(p, img, CHA_GROWTH, sp, CHA_LEARNED - CHA_GROWTH);
        }
        if (keep & PM_NG_GROWTH) {
            part(p, img, CHA_POINTS, sp, CHA_GROWTH - CHA_POINTS);
            part(p, img, CHA_LEARNED, sp, CHA_END - CHA_LEARNED);
            part(o, img, ORG_SET, so, ORG_SET_END - ORG_SET);
        }
        if (keep & PM_NG_ITEMS)
            part(o, img, ORG_GEAR, so, ORG_GEAR_END - ORG_GEAR);
    }
    if (keep & PM_NG_AGWS)
        memcpy(orgData[16], img + SV_ORG + 16 * 0x180, 16 * 0x180);
    free(img);
    heal_due = (keep & (PM_NG_LEVELS | PM_NG_ITEMS | PM_NG_AGWS)) != 0;
    xsg_logf("[newgame] records kept: chaos level %d, Shion %d, MOMO %d\n", orgData[0][0x14], orgData[2][0x14],
             orgData[5][0x14]);
}

/* Every frame of the field (pm_core.c xsg_pm_field): the HP and EP the kept levels and equipment allow.  The
   calculation reads the field's tables, which are not there at the title. */
void pm_newgame_tick(void)
{
    if (!heal_due)
        return;
    heal_due = 0;
    CharactorAllRecovery(0, 0);
    AgwsAllRecovery(0, 0);
}
