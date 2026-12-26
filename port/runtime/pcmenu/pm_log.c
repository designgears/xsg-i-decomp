/* The native PC menu, game side: the Log.  See pm_log.h; port/docs/spec/log.md has the evidence. */
#include "pm_log.h"

#include <stdlib.h>
#include <string.h>

#include "pm_common.h"
#include "pm_progress.h"
#include "pm_save.h"
#include "pm_shop.h"
#include "pm_umn.h"
#include "../xsg_mix.h"
#include "../xsg_rt.h"
#include "../xsg_settings.h"

/* the game's */
extern unsigned char SaveData[], GameLoopState[];
extern int MenuScenarioNoGet(void);
extern int xglFlagsGet(int bit_offset, int bit_count);
extern int dataEvtBoxChk(int event_id);
extern int xglCdSync(void);
extern int xglCdGetFileSize(const char *path);
extern int xglCdReadFile(const char *name, void *buffer, int mode, int flags);
extern int xsg_in_game;

#define GL_SCENE (*(const unsigned *)(GameLoopState + 0x18))
#define EVENT 0xF0000000u       /* in GL_SCENE: a scene of the story, not a room */

/* The story's point for the Log: the menu's (MenuScenarioNoGet), except that the event after the first Gnosis fight (ev1902) sets
   flag 51 at the start of the attack on the Woglinde, which would put the menu's point at the attack's end the whole way (seen in
   route.py's leg "attack"); until a later flag comes, the flags below it tell how far the attack has come. */
static int log_point(void)
{
    int p = MenuScenarioNoGet(), f;

    if (p != 51)
        return p;
    for (f = 50; f > 1 && !xglFlagsGet(f, 1); f--)
        ;
    return f;
}

typedef struct {
    short from;                 /* the story's point (MenuScenarioNoGet) from which it is the goal */
    short scene;                /* the room whose script starts the event that ends it; -1: none */
    const char *title, *text;   /* NULL: the player has no say here (a chain of scenes); the last goal stays */
    const char *hint;           /* what the game itself never says, for the page only (not over the field); NULL */
} Goal;
typedef struct {
    short from;                 /* the goal's point */
    short flag;                 /* set once the step is done */
    short scene;                /* where the step leads */
    const char *text;           /* the goal's text until then */
} Step;
#include "pm_log_table.h"
#include "pm_shop_only.h"
#define SHOPS_MIXED (XSG_MIX_BOXES | XSG_MIX_SHOPS | XSG_MIX_DROPS)     /* a game the table does not know */
#define COUNT(a) ((int)(sizeof(a) / sizeof *(a)))

/* The places' names for the field, in pm_progress_table.h's order of areas: as the Log's Places and the save list have them
   (pm_progress.c area_name, pm_place), so the player meets one name for each */
static const char *const area_word[PM_PROGRESS_AREAS] = {
    N_("Woglinde"), N_("KOS-MOS Simulator"), N_("Elsa"), N_("Pleroma"), N_("Dock Colony"), N_("U-TIC Battleship"), N_("Cathedral Ship"), N_("Durandal"),
    N_("Kukai Foundation"), N_("Encephalon"), N_("Song of Nephilim"), N_("Proto Merkabah")};
static const char *const area_at[PM_PROGRESS_AREAS] = {
    N_("on the Woglinde"), N_("in the simulator"), N_("on the Elsa"), N_("on the Pleroma"), N_("in the Dock Colony"), N_("on the U-TIC battleship"),
    N_("on the Cathedral Ship"), N_("on the Durandal"), N_("at the Kukai Foundation"), N_("in the Encephalon"), N_("on the Song of Nephilim"),
    N_("in the Proto Merkabah")};

#define SEGMENTS PM_PROGRESS_SEGMENTS
#define FLAG_ADDRESS 3201       /* + i: found, decoder, opened (pm_progress.c) */
#define FLAG_DECODER 3221
#define FLAG_OPENED 3241
#define KEY_SEGMENT_FILE 11

static int flag(int bit) { return xglFlagsGet(bit, 1) != 0; }

/* Errands and fights the story does not need, by the flags their room scripts keep (.work/tools/log/errands.py; spec/log.md).
   begun: the flag that says the player has taken it on, and the value it has then at least (a counter); 0: the scripts keep
   none, so it shows only once done, the player may never have met it.  key: a key item that also says it is under way.
   until: the point from which it can no longer be done (999: never).  gift: what it gives (PM_PACK), named in the text. */
enum { A_WOGLINDE = 0, A_ELSA = 2, A_DOCK = 4, A_DURANDAL = 7, A_KUKAI = 8 };     /* pm_progress_table.h's areas */
static const struct {
    signed char kind, area;
    short begun, bits, at_least, key, done, until;
    int gift;
    const char *title, *open, *closed;
} errands[] = {
    /* cf0620: Tony's talk; cf0510/0516: the Captain hands the map from flag 124 (Talk_npc1_3); Tony stands in cf0620 only from 123
       until 125 (npcset_1, npcset_2), so the errand ends at 125 */
    {PM_SIDE_ERRAND, A_ELSA, 7005, 1, 1, 9, 7038, 125, PM_PACK(PM_CAT_ITEM, 3), N_("Tony's map"),
     N_("Tony is looking for the Hazardous Area Map. Find it and bring it to him on the Elsa."), N_("Tony has his map back. He gave you %s.")},
    {PM_SIDE_ERRAND, A_DOCK, 7131, 2, 1, 0, 7136, 999, PM_PACK(PM_CAT_ITEM, 44), N_("Luty's flower"),  /* cf1220; trips count it up */
     N_("Luty is growing the seed you gave her. Look in on her in the Dock Colony after some time away."), N_("Luty's flower bloomed. She gave you %s.")},
    {PM_SIDE_ERRAND, A_KUKAI, 7165, 1, 1, 0, 3228, 999, PM_PACK(PM_CAT_KEY, 23), N_("The Engagement Ring"),   /* cf2020, cf2040 */
     N_("You fished up the ring the woman in the Iron Man lost. Take it back to her."), N_("The ring is back with its owner. She gave you %s.")},
    {PM_SIDE_FIGHT, A_DURANDAL, 0, 0, 0, 0, 3135, 999, 0, N_("Great Joe"),                            /* cf1880..1883 EOB */
     NULL, N_("Beaten in a gunfight. Jr. learned the Tech Attack Soul Rhapsody and the Ether Magnum Joe.")},
    {PM_SIDE_FIGHT, A_KUKAI, 0, 0, 0, 0, 8095, 999, 0, N_("Mintia"),                                  /* cf2041, cf2180 EOB */
     NULL, N_("Beaten. MOMO learned the Tech Attack Dark Scepter.")},
    {PM_SIDE_GAME, A_KUKAI, 0, 0, 0, 0, 7166, 999, PM_PACK(PM_CAT_KEY, 38), N_("Destroy Runner"),     /* cf2120: the quiz machine */
     NULL, N_("Every question answered. It gave you %s.")},
    {PM_SIDE_ERRAND, A_KUKAI, 7127, 1, 1, 0, 7137, 999, 0, N_("Tom's doll"),   /* cf1240 Tom; cf2100 the doll, its photo mail cf2030 */
     N_("Tom's pink ghost doll went missing from his shop in the Dock Colony. Be kind to it if you find it."),
     N_("You found Tom's doll on the Foundation. It sends you a photo by email.")},
    {PM_SIDE_ERRAND, A_KUKAI, 3400, 4, 1, 0, 3399, 999, 0, N_("The Professor's junk"),                /* cf2110: a counter of his talks */
     /* the junk takes shots only on the visit a part is brought (3400 1 to 2), and his line 7 keeps Shion in until it is gone */
     N_("The Professor at the Robot Academy will not work in a mess. Bring him a robot part, and he will have you destroy the junk around his lab."),
     N_("The junk is cleared. The Professor is back at work.")},
    {PM_SIDE_ERRAND, A_KUKAI, 3400, 4, 1, 0, 3305, 999, 0, N_("Robot parts"),  /* cf2110 robo(): 3301..3305 each handed in */
     N_("The Professor is building a giant robot. Bring him the robot parts the Segment Addresses hold."),
     N_("The Professor has every robot part. Shion learned the Ethers he built from them.")},
};
#define ERRANDS ((int)(sizeof errands / sizeof *errands))

/* 0: not met (or no longer to be done), 1: under way, 2: done */
static int errand_state(int i, int point)
{
    if (flag(errands[i].done))
        return 2;
    if (point >= errands[i].until || !errands[i].begun)
        return 0;
    return xglFlagsGet(errands[i].begun, errands[i].bits) >= errands[i].at_least
        || (errands[i].key && dataEvtBoxChk(errands[i].key));
}

/* The gear of the shop lines (shops_out) the party does not have and can no longer buy at the point `later` */
static int gear_closing(int later)
{
    const int point = log_point();
    int n = 0;

    if (xsg_mix_on(NULL) & SHOPS_MIXED)
        return 0;
    for (int p = 0; p < COUNT(shop_phases); p++)
        if (point >= shop_phases[p].first && point < shop_phases[p].until && shop_phases[p].until <= later)
            for (int k = 0; k < COUNT(shop_only); k++)
                n += shop_only[k].shop == shop_phases[p].shop && !pm_shop_held(PM_PACK(shop_only[k].cat, shop_only[k].id));
    return n;
}

/* What is lost for good at the point `later` besides the finds pm_progress_closing counts, which it adds to: the prize of the crew's
   game of tag on the Woglinde (cf0100 Touch_npc23, flag 7040: given by talk, not from a box, so not in the Progress page's table;
   .work/tools/guide/closing_gifts.py finds no other gift of a closing room that is not the story's), the errands that end then
   (*errand: the first one's title), the emails whose answer runs out (*mails), and the gear no shop sells any more (*gear) */
static int closing_more(int later, int *n, int *left, int *closing, int *mails, int *gear, const char **errand)
{
    const int point = log_point();
    int errands_ending = 0, cost;

    if (!flag(7040) && point < 35 && later >= 35)
        ++*n, ++left[A_WOGLINDE], ++closing[A_WOGLINDE];
    *errand = NULL;
    for (int i = 0; i < ERRANDS; i++)
        if (errand_state(i, point) == 1 && errands[i].until <= later && errands_ending++ == 0)
            *errand = _(errands[i].title);
    *mails = pm_umn_closing(later, &cost);
    *gear = gear_closing(later);
    return *n + errands_ending + *mails + *gear;
}

/* The goal of the story now: an index in goals[] whose title is set, or -1 */
static int current(int point)
{
    int i = COUNT(goals);

    while (--i >= 0 && goals[i].from > point)
        ;
    while (i >= 0 && !goals[i].title)
        i--;
    return i;
}

/* The point at which the player next has a say after goal i: what is gone by then was lost in the scenes between */
static int next_point(int i)
{
    for (int k = i + 1; k < COUNT(goals); k++)
        if (goals[k].title && goals[k].from > goals[i].from)
            return goals[k].from;
    return 999;
}

/* The step of goal i that is still to be done (an index in steps[]), or -1 */
static int step_of(int i)
{
    for (int k = 0; i >= 0 && k < COUNT(steps); k++)
        if (steps[k].from == goals[i].from && !xglFlagsGet(steps[k].flag, 1))
            return k;
    return -1;
}

/* Where the current goal i leads, and what it says: its step's while that is to be done */
static int goal_scene(int i)
{
    const int s = step_of(i);
    return s >= 0 ? steps[s].scene : goals[i].scene;
}

static const char *goal_text(int i)
{
    const int s = step_of(i);
    return s >= 0 ? _(steps[s].text) : _(goals[i].text);
}

int pmLogGoalScene(void)
{
    const int i = xsg_in_game ? current(log_point()) : -1;
    return i < 0 ? -1 : goal_scene(i);
}

const char *pmLogGoalTitle(int *point)
{
    *point = xsg_in_game ? log_point() : -1;
    const int i = *point >= 0 ? current(*point) : -1;
    return i < 0 ? "" : _(goals[i].title);
}

/* The party is in the room of goal i, or next door to it: the place to warn before it is reached */
static int close_to(int i, int scene)
{
    if (scene == goals[i].scene)
        return 1;
    for (int k = 0; k < COUNT(nears); k++)
        if (nears[k].scene == goals[i].scene)
            for (int r = 0; r < COUNT(nears[k].room) && nears[k].room[r]; r++)
                if (nears[k].room[r] == scene)
                    return 1;
    return 0;
}

/* now: goal i is the current one (its step and hint), else one done */
static void goal_out(PmLogGoal *d, int i, int now)
{
    d->scene = now ? goal_scene(i) : goals[i].scene;
    d->area = pm_progress_area_of(d->scene);
    snprintf(d->title, sizeof d->title, "%s", _(goals[i].title));
    snprintf(d->text, sizeof d->text, "%s%s%s", now ? goal_text(i) : _(goals[i].text), now && goals[i].hint ? " " : "",
             now && goals[i].hint ? _(goals[i].hint) : "");
}

/* ---- the page ----------------------------------------------------------------------------------- */

static PmProgress progress;     /* the Progress page's figures: counted there, read here */

static PmLogSide *side_add(PmLog *out, int kind, int done, int area)
{
    PmLogSide *s;

    if (out->n_sides >= PM_LOG_SIDES)
        return NULL;
    s = &out->side[out->n_sides++];
    s->kind = kind;
    s->done = done;
    s->area = area;
    return s;
}

/* How many goals of the story are still to come before the point `until`: by number, not by title (a goal's title would tell
   what has not happened yet) */
static int goals_before(int until)
{
    const int now = current(log_point()), last = current(until - 1);
    int n = 0;

    for (int k = now + 1, at = now; now >= 0 && k <= last; k++)
        if (goals[k].title && strcmp(goals[k].title, goals[at].title) != 0)
            n++, at = k;
    return n;
}

/* One line for each shop that sells gear no other shop sells and nothing else gives (pm_shop_only.h), with the pieces the party
   does not have: while that shop can be reached, or once it no longer can.  Not before: that would tell of places still to come.
   Not in a game whose boxes, shops or drops are mixed (xsg_mix.c), which the table does not know. */
static void shops_out(PmLog *out)
{
    const int point = log_point();
    PmLogSide *s;

    if (xsg_mix_on(NULL) & SHOPS_MIXED)
        return;
    for (int p = 0; p < COUNT(shop_phases); p++) {
        const int gone = point >= shop_phases[p].until, a = shop_phases[p].area[0], b = shop_phases[p].area[1];
        char list[PM_DESC] = "", name[PM_NAME], when[96] = "", where[96] = "";
        int n = 0;
        if (point < shop_phases[p].first)
            continue;
        for (int k = 0; k < COUNT(shop_only); k++) {
            const int packed = PM_PACK(shop_only[k].cat, shop_only[k].id);
            if (shop_only[k].shop != shop_phases[p].shop || pm_shop_held(packed))
                continue;
            pm_name(name, sizeof name, packed);
            snprintf(list + strlen(list), sizeof list - strlen(list), "%s%s", n++ ? xsg_lang_sep() : "", name);
        }
        if (!n || !(s = side_add(out, PM_SIDE_SHOP, 0, a)))
            continue;
        s->ref = shop_phases[p].shop;
        s->count = gone ? 0 : n;
        /* (a title of two places would not fit a row of the list at the largest text size: the text names them) */
        if (b >= 0)
            TF(where, sizeof where, "Sold %s and %s. ", _(area_at[a]), _(area_at[b]));   /* TR: %s: places, as "on the Woglinde" */
        TF(s->title, sizeof s->title, b >= 0 ? N_("Sold only in two places") : N_("Sold only %s"), _(area_at[a]));
        if (!gone && shop_phases[p].until <= goals[COUNT(goals) - 1].from) {
            const int left = goals_before(shop_phases[p].until);
            if (left)
                TFN(when, sizeof when, left, " Only until the next goal is done.", " Only for %d more goals of the story.", left);
            else
                TF(when, sizeof when, " Only until this goal is done.");
        }
        if (gone)
            TFN(s->text, sizeof s->text, n, "%sNo longer sold, and nothing else gives it: %s.", "%sNo longer sold, and nothing else gives them: %s.", where, list);
        else
            TFN(s->text, sizeof s->text, n, "%sNo other shop sells this, and nothing else gives it: %s.%s", "%sNo other shop sells these, and nothing else gives them: %s.%s", where, list, when);
    }
}

static void sides_out(PmLog *out, int done)
{
    const PmProgressKind *k = progress.kind;
    PmLogSide *s;

    if (!done && progress.mails_waiting && (s = side_add(out, PM_SIDE_MAIL, 0, -1)) != NULL) {
        int mails, unread, until, cost, n;
        char when[96] = "", price[64] = "";
        pm_umn_waiting(&mails, &unread, &until);
        pm_umn_closing(0, &cost);
        n = goals_before(until);
        if (until <= goals[COUNT(goals) - 1].from) {
            if (n)
                TFN(when, sizeof when, n, " One of them only until the next goal is done.", " One of them only for %d more goals of the story.", n);
            else
                TF(when, sizeof when, " One of them only until this goal is done.");
        }
        if (cost)
            TF(price, sizeof price, " Answering costs %d G.", cost);
        s->count = progress.mails_waiting;
        TFN(s->title, sizeof s->title, progress.mails_waiting, "An email to answer", "Emails to answer");
        /* TR: %2$s and %3$s are whole sentences that may follow ("One of them only until...", "Answering costs...") */
        TFN(s->text, sizeof s->text, progress.mails_waiting, "%d can still be answered in the U.M.N. mail.%s%s",
            "%d can still be answered in the U.M.N. mail.%s%s", progress.mails_waiting, when, price);
    }
    for (int i = 0; i < SEGMENTS && dataEvtBoxChk(KEY_SEGMENT_FILE); i++) {
        const PmProgressSegment *g = &progress.segment[i];
        if (!g->address || (g->opened != 0) != done || (!done && g->state == PM_FIND_LOST && !g->lost_decoder))
            continue;
        if (!(s = side_add(out, PM_SIDE_SEGMENT, done, g->area)))
            break;
        s->ref = i + 1;
        TF(s->title, sizeof s->title, "Segment Address %d", i + 1);
        if (!done && !g->decoder && !g->lost_decoder && progress.area[g->decoder_area].seen)
            /* TR: %s: where, as "on the Woglinde" or "in the Dock Colony" */
            TF(s->text, sizeof s->text, "Its decoder is hidden somewhere %s. The map marks the room with a key.",
                     _(area_at[g->decoder_area >= 0 && g->decoder_area < PM_PROGRESS_AREAS ? g->decoder_area : 0]));
        else
            snprintf(s->text, sizeof s->text, "%s", done ? _("Opened.")
                     : g->decoder ? _("You have its decoder. Open it where it is.")
                     : g->lost_decoder ? _("Its decoder can no longer be had.")
                     : _("Find its decoder. It is in a place you have not been to yet."));
    }
    for (int i = 0; i < ERRANDS; i++) {
        char gift[PM_NAME] = "";
        if (errand_state(i, log_point()) != (done ? 2 : 1) || !(s = side_add(out, errands[i].kind, done, errands[i].area)))
            continue;
        s->ref = -1;
        if (errands[i].gift) {
            pm_name(gift, sizeof gift, errands[i].gift);
            if (PM_CAT_OF(errands[i].gift) == PM_CAT_KEY)
                pm_key_text(gift);
        }
        snprintf(s->title, sizeof s->title, "%s", _(errands[i].title));
        TF(s->text, sizeof s->text, done ? errands[i].closed : errands[i].open, gift);
    }
    if (!done)
        shops_out(out);
    if (!done && progress.ready) {
        static const struct { int kind; const char *title, *one, *many; } game[] = {
            {PM_PROG_DRILL, N_("The drill"), NN_("%d prize it gives only once is still to be won.", "%d prizes it gives only once are still to be won.")},
            {PM_PROG_CASINO, N_("The casino"), NN_("%d prize it sells only once is still to be had.", "%d prizes it sells only once are still to be had.")},
            {PM_PROG_CARDS, N_("Xenocard"), NN_("%d different card is still missing from your collection.", "%d different cards are still missing from your collection.")}};
        int sim = 0;
        for (int i = 0; i < COUNT(game); i++) {
            const PmProgressKind *g = &k[game[i].kind];
            if (!g->seen || g->found >= g->total || !(s = side_add(out, PM_SIDE_GAME, 0, -1)))
                continue;
            s->ref = game[i].kind;
            s->count = g->total - g->found;
            snprintf(s->title, sizeof s->title, "%s", _(game[i].title));
            TFN(s->text, sizeof s->text, g->total - g->found, game[i].one, game[i].many, g->total - g->found);
        }
        for (int a = 0; a < PM_PROGRESS_AREAS; a++)
            sim += progress.area[a].seen ? progress.area[a].sim : 0;
        if (sim && (s = side_add(out, PM_SIDE_SIM, 0, -1)) != NULL) {
            s->count = sim;
            snprintf(s->title, sizeof s->title, "%s", _("Back in the simulator"));
            TFN(s->text, sizeof s->text, sim, "%d thing left in places that are gone is still there in the simulator. An EVS point takes you in.",
            "%d things left in places that are gone are still there in the simulator. An EVS point takes you in.", sim);
        }
    }
}

/* The casino's prizes by name: data\tanaka\CASINO.res (src/ov11/res.h CasinoResourcePrefix), read once */
#define CASINO_FILE "data\\tanaka\\CASINO.res"
#define CASINO_PRIZES 51
#define SAVE_CASINO 0x15190     /* mini_g.c SaveWork: a byte a prize, 1: bought */
#define KEY_CASINO_PASSPORT 14
static char casino[CASINO_PRIZES][PM_NAME];

static int casino_names(void)
{
    static int have;
    unsigned char *f;
    int size;

    if (have || xglCdSync() || (size = xglCdGetFileSize(CASINO_FILE)) < 8 + CASINO_PRIZES * 124)
        return have;
    if (!(f = malloc(((unsigned)size + 2047u) & ~2047u)))
        return 0;
    if (xglCdReadFile(CASINO_FILE, f, 0, 1) > 0) {
        for (int i = 0; i < CASINO_PRIZES; i++)         /* CasinoPrize: coin_cost, name[40], description[80] */
            pm_text(casino[i], sizeof casino[i], (const char *)f + 8 + i * 124 + 4);
        have = 1;
    }
    free(f);
    return have;
}

static void prize_add(PmLog *out, int game, int later, const char *name)
{
    PmLogPrize *p;

    if (out->n_prizes >= PM_LOG_PRIZES || !*name)
        return;
    p = &out->prize[out->n_prizes++];
    p->game = game;
    p->later = later;
    snprintf(p->name, sizeof p->name, "%s", name);
}

/* The prizes of the games whose side goals are shown: what the Progress page counts, by name */
static void prizes_out(PmLog *out, int point)
{
    for (int i = 0; i < progress.finds; i++) {
        const PmProgressFind *f = &progress.find[i];
        if (f->area < 0 && f->state != PM_FIND_FOUND && progress.kind[PM_PROG_DRILL].seen)
            prize_add(out, PM_PROG_DRILL, f->state == PM_FIND_LATER, f->name);
    }
    if (!progress.kind[PM_PROG_CASINO].seen || !casino_names())
        return;
    /* mini_g.c init_shpmenu: 0, 1 and 36..38 are sold again and again; 39..49 from the point 389 on, 50 from 391 */
    for (int i = 2; i < CASINO_PRIZES; i++)
        if ((i < 36 || i > 38) && !SaveData[SAVE_CASINO + i])
            prize_add(out, PM_PROG_CASINO, (i >= 39 && point < 389) || (i == 50 && point < 391), casino[i]);
}

void pm_log_publish(PmLog *out)
{
    const int point = log_point(), i = current(point);
    int left[PM_PROGRESS_AREAS], sim[PM_PROGRESS_AREAS], closing[PM_PROGRESS_AREAS], lost[PM_PROGRESS_AREAS];

    memset(&progress, 0, sizeof progress);
    pm_progress_publish(&progress);
    out->ready = 1;
    if (i >= 0) {
        out->has_goal = 1;
        goal_out(&out->goal, i, 1);
    }
    for (int k = i - 1, last = i; k >= 0 && out->n_done < PM_LOG_DONE; k--) {
        if (!goals[k].title || (last >= 0 && !strcmp(goals[k].title, goals[last].title)))
            continue;           /* a stretch of the same goal: the newest one stands for it */
        goal_out(&out->done[out->n_done++], k, 0);
        last = k;
    }
    out->closing = i >= 0 ? pm_progress_closing(next_point(i), left, sim, closing, lost) : 0;
    if (i < 0)
        pm_progress_closing(point, left, sim, closing, lost);
    else {
        const char *errand;
        closing_more(next_point(i), &out->closing, left, closing, &out->closing_mails, &out->closing_gear, &errand);
        snprintf(out->closing_errand, sizeof out->closing_errand, "%s", errand ? errand : "");
    }
    if (!xsg_cfg_on("game.log_warnings"))
        out->closing = out->closing_mails = out->closing_gear = 0, out->closing_errand[0] = 0;
    for (int pass = 0; pass < 2; pass++)        /* where the party is first */
        for (int a = 0; a < PM_PROGRESS_AREAS && out->n_places < PM_LOG_PLACES; a++) {
            PmLogPlace *d = &out->place[out->n_places];
            if ((progress.area[a].here != 0) != (pass == 0) || !progress.area[a].seen || (!left[a] && !lost[a]))
                continue;
            d->area = a;
            d->here = progress.area[a].here;
            d->left = left[a];
            d->sim = sim[a];
            d->closing = out->closing ? closing[a] : 0;
            d->lost = lost[a];
            out->n_places++;
        }
    if (xsg_cfg_on("game.log_sides")) {
        sides_out(out, 0);
        sides_out(out, 1);
        prizes_out(out, point);
    }
}

int pm_log_cmd(const PmCmd *c, PmReply *r)
{
    (void)c;
    return pm_bad(r, "log op");
}

/* ---- over the field ----------------------------------------------------------------------------- */

static void hud_write(PmLogHud *hud, const PmLogHud *now)
{
    if (!memcmp((const char *)now + sizeof now->seq, (const char *)hud + sizeof hud->seq, sizeof *hud - sizeof hud->seq))
        return;
    __atomic_store_n(&hud->seq, hud->seq + 1, __ATOMIC_RELEASE);
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    memcpy((char *)hud + sizeof hud->seq, (const char *)now + sizeof now->seq, sizeof *hud - sizeof hud->seq);
    __atomic_store_n(&hud->seq, hud->seq + 1, __ATOMIC_RELEASE);
}

static void note(PmLogHud *h, int kind, const char *text)
{
    h->note_serial++;
    h->note_kind = kind;
    snprintf(h->note, sizeof h->note, "%s", text);
}

/* Before a point of no return: once, on coming into the room that ends the goal or one next to it, when the next point closes
   places with things left.  The places with the most are named, two at most. */
static void warn(PmLogHud *h, int i)
{
    int left[PM_PROGRESS_AREAS], sim[PM_PROGRESS_AREAS], closing[PM_PROGRESS_AREAS], lost[PM_PROGRESS_AREAS], a = -1, b = -1, mails, gear;
    int n = pm_progress_closing(next_point(i), left, sim, closing, lost);
    const char *errand;
    char msg[PM_MSG] = "", side[PM_NAME + 128] = "", mail[128] = "", shop[128] = "";

    if (!closing_more(next_point(i), &n, left, closing, &mails, &gear, &errand))
        return;
    for (int k = 0; k < PM_PROGRESS_AREAS; k++)
        if (closing[k] && (a < 0 || closing[k] > closing[a]))
            b = a, a = k;
        else if (closing[k] && (b < 0 || closing[k] > closing[b]))
            b = k;
    if (!n)
        ;
    else if (b < 0)
        TFN(msg, sizeof msg, n, "Once the story moves on from here, %d thing %s can no longer be found.",
            "Once the story moves on from here, %d things %s can no longer be found.", n, _(area_at[a]));
    else if (n == closing[a] + closing[b])
        TFN(msg, sizeof msg, n, "Once the story moves on from here, %d thing you have not found is lost for good: %d %s, %d %s.",
            "Once the story moves on from here, %d things you have not found are lost for good: %d %s, %d %s.",
                 n, closing[a], _(area_at[a]), closing[b], _(area_at[b]));
    else
        TFN(msg, sizeof msg, n, "Once the story moves on from here, %d thing you have not found is lost for good: %d %s, %d %s, %d elsewhere.",
            "Once the story moves on from here, %d things you have not found are lost for good: %d %s, %d %s, %d elsewhere.",
                 n, closing[a], _(area_at[a]), closing[b], _(area_at[b]), n - closing[a] - closing[b]);
    /* the side goal, the emails and the shops' gear: sentences of their own after the finds, else the warning's only words */
    if (!n) {
        if (errand)
            TF(side, sizeof side, "the side goal %s can no longer be finished", errand);
        if (mails)
            TFN(mail, sizeof mail, mails, "an email can no longer be answered", "%d emails can no longer be answered", mails);
        if (gear)
            TFN(shop, sizeof shop, gear, "%d piece of gear is no longer sold anywhere", "%d pieces of gear are no longer sold anywhere", gear);
        const char *t[3];
        int k = 0;
        char list[PM_MSG];
        if (*side) t[k++] = side;
        if (*mail) t[k++] = mail;
        if (*shop) t[k++] = shop;
        if (k == 3)
            /* TR: a list of three things that can no longer be done */
            TFC(list, sizeof list, "list of three", "%s, %s, and %s", t[0], t[1], t[2]);
        else if (k == 2)
            /* TR: a list of two things that can no longer be done */
            TFC(list, sizeof list, "list of two", "%s, and %s", t[0], t[1]);
        else
            snprintf(list, sizeof list, "%s", k ? t[0] : "");
        TF(msg, sizeof msg, "Once the story moves on from here, %s.", list);
    } else {
        const size_t at = strlen(msg);
        if (errand)
            TF(msg + at, sizeof msg - at, " The side goal %s can no longer be finished.", errand);
        const size_t at2 = strlen(msg);
        if (mails)
            TFN(msg + at2, sizeof msg - at2, mails, " An email can no longer be answered.", " %d emails can no longer be answered.", mails);
        const size_t at3 = strlen(msg);
        if (gear)
            TFN(msg + at3, sizeof msg - at3, gear, " %d piece of gear is no longer sold anywhere.", " %d pieces of gear are no longer sold anywhere.", gear);
    }
    note(h, PM_HUD_NOTE_WARN, msg);
}

/* Segment Addresses found and opened, as bits: a change is a side goal begun or done */
static unsigned segments_now(int opened)
{
    unsigned bits = 0;

    for (int i = 0; i < SEGMENTS; i++)
        bits |= (unsigned)flag((opened ? FLAG_OPENED : FLAG_ADDRESS) + i) << i;
    return bits;
}

static void sides_tick(PmLogHud *h, int fresh)
{
    static unsigned found, opened;
    static signed char was[ERRANDS];
    const unsigned f = segments_now(0), o = segments_now(1);
    char msg[PM_MSG];

    for (int i = 0; i < ERRANDS; i++) {
        const int st = errand_state(i, log_point());
        if (!fresh && st > was[i] && xsg_cfg_on("game.log_sides")) {
            TF(msg, sizeof msg, st == 2 ? N_("Side goal done: %s.") : N_("New side goal: %s."), _(errands[i].title));
            note(h, st == 2 ? PM_HUD_NOTE_SIDE_DONE : PM_HUD_NOTE_SIDE_NEW, msg);
        }
        was[i] = (signed char)st;
    }

    for (int i = 0; !fresh && i < SEGMENTS && xsg_cfg_on("game.log_sides") && dataEvtBoxChk(KEY_SEGMENT_FILE); i++)
        if ((o & ~opened) >> i & 1) {
            TF(msg, sizeof msg, "Side goal done: Segment Address %d opened.", i + 1);
            note(h, PM_HUD_NOTE_SIDE_DONE, msg);
        } else if ((f & ~found) >> i & 1) {
            TF(msg, sizeof msg, "New side goal: Segment Address %d. It needs its decoder.", i + 1);
            note(h, PM_HUD_NOTE_SIDE_NEW, msg);
        }
    found = f;
    opened = o;
}

static PmLogHud now;            /* what *hud should say: written there when it differs */
static int calm;                /* frames in a row the field has been the player's */

void pm_log_still(PmLogHud *hud)
{
    calm = 0;
    now.field = 0;
    hud_write(hud, &now);
}

void pm_log_tick(PmLogHud *hud, int fresh)
{
    static int goal = -2, step = -1, warned = -1;
    static unsigned sides_at;
    const int point = log_point(), i = current(point), s = step_of(i), scene = GL_SCENE & EVENT ? -1 : (int)(GL_SCENE & 0xffff);
    const char *mode = xsg_cfg("game.log_goal");

    /* the field is the player's for half a second: nothing else is about to take the screen */
    calm = pm_save_safe(0, NULL, 0, NULL) ? calm + 1 : 0;
    now.field = calm >= 30;
    now.mode = !strcmp(mode, "off") ? 0 : !strcmp(mode, "always") ? 2 : 1;
    if (i != goal || s != step || fresh) {     /* a step done is news as well: the goal's words change */
        if (i >= 0 && (goal != -2 || fresh))
            now.goal_serial++;
        if (i != goal)
            warned = -1;
        goal = i;
        step = s;
        now.title[0] = now.text[0] = now.where[0] = 0;
        if (i >= 0) {
            const int a = pm_progress_area_of(goal_scene(i));
            snprintf(now.title, sizeof now.title, "%s", _(goals[i].title));
            snprintf(now.text, sizeof now.text, "%s", goal_text(i));
            if (a >= 0)
                snprintf(now.where, sizeof now.where, "%s", _(area_word[a]));
        }
    }
    if (now.field && i >= 0 && close_to(i, scene) && warned != i) {
        warned = i;
        if (xsg_cfg_on("game.log_warnings"))
            warn(&now, i);
    }
    if (fresh || xsg_frame - sides_at >= 30) {   /* the loop does not run every vblank: a modulo can miss for good */
        sides_at = xsg_frame;
        sides_tick(&now, fresh);
    }
    hud_write(hud, &now);
}
