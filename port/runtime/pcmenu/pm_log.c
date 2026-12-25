/* The native PC menu, game side: the Log.  See pm_log.h; port/docs/spec/log.md has the evidence. */
#include "pm_log.h"

#include <stdlib.h>
#include <string.h>

#include "pm_common.h"
#include "pm_progress.h"
#include "pm_save.h"
#include "../xsg_rt.h"
#include "../xsg_settings.h"

/* the game's */
extern unsigned char GameLoopState[];
extern int MenuScenarioNoGet(void);
extern int xglFlagsGet(int bit_offset, int bit_count);
extern int dataEvtBoxChk(int event_id);
extern int xsg_in_game;

#define GL_SCENE (*(const unsigned *)(GameLoopState + 0x18))
#define EVENT 0xF0000000u       /* in GL_SCENE: a scene of the story, not a room */

typedef struct {
    short from;                 /* the story's point (MenuScenarioNoGet) from which it is the goal */
    short scene;                /* the room whose script starts the event that ends it; -1: none */
    const char *title, *text;   /* NULL: the player has no say here (a chain of scenes); the last goal stays */
} Goal;
#include "pm_log_table.h"
#define COUNT(a) ((int)(sizeof(a) / sizeof *(a)))

/* Short names for the field, in pm_progress_table.h's order of areas (the page has the disc's own), and the same as places */
static const char *const area_word[PM_PROGRESS_AREAS] = {
    "the Woglinde", "the simulator", "the Elsa", "the Pleroma", "the Dock Colony", "the U-TIC battleship", "the Cathedral Ship",
    "the Durandal", "the Kukai Foundation", "the Encephalon", "the Song of Nephilim", "the Proto Merkabah"};
static const char *const area_at[PM_PROGRESS_AREAS] = {
    "on the Woglinde", "in the simulator", "on the Elsa", "on the Pleroma", "in the Dock Colony", "on the U-TIC battleship",
    "on the Cathedral Ship", "on the Durandal", "at the Kukai Foundation", "in the Encephalon", "on the Song of Nephilim",
    "in the Proto Merkabah"};

#define SEGMENTS PM_PROGRESS_SEGMENTS
#define FLAG_ADDRESS 3201       /* + i: found, decoder, opened (pm_progress.c) */
#define FLAG_DECODER 3221
#define FLAG_OPENED 3241
#define KEY_SEGMENT_FILE 11

static int flag(int bit) { return xglFlagsGet(bit, 1) != 0; }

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

int pmLogGoalScene(void)
{
    const int i = xsg_in_game ? current(MenuScenarioNoGet()) : -1;
    return i < 0 ? -1 : goals[i].scene;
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

static void goal_out(PmLogGoal *d, int i)
{
    d->scene = goals[i].scene;
    d->area = pm_progress_area_of(goals[i].scene);
    snprintf(d->title, sizeof d->title, "%s", goals[i].title);
    snprintf(d->text, sizeof d->text, "%s", goals[i].text);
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

static void sides_out(PmLog *out, int done)
{
    const PmProgressKind *k = progress.kind;
    PmLogSide *s;

    if (!done && progress.mails_waiting && (s = side_add(out, PM_SIDE_MAIL, 0, -1)) != NULL) {
        s->count = progress.mails_waiting;
        snprintf(s->title, sizeof s->title, progress.mails_waiting == 1 ? "An email to answer" : "Emails to answer");
        if (progress.mails_until <= 1)
            snprintf(s->text, sizeof s->text, "%d can still be answered in the U.M.N. mail. One of them only until the story's next event.",
                     progress.mails_waiting);
        else
            snprintf(s->text, sizeof s->text, "%d can still be answered in the U.M.N. mail. One of them only for %d more events of the story.",
                     progress.mails_waiting, progress.mails_until);
    }
    for (int i = 0; i < SEGMENTS && dataEvtBoxChk(KEY_SEGMENT_FILE); i++) {
        const PmProgressSegment *g = &progress.segment[i];
        if (!g->address || (g->opened != 0) != done || (!done && g->state == PM_FIND_LOST && !g->lost_decoder))
            continue;
        if (!(s = side_add(out, PM_SIDE_SEGMENT, done, g->area)))
            break;
        s->ref = i + 1;
        snprintf(s->title, sizeof s->title, "Segment Address %d", i + 1);
        snprintf(s->text, sizeof s->text, "%s", done ? "Opened."
                 : g->decoder ? "You have its decoder. Open it where it is."
                 : g->lost_decoder ? "Its decoder can no longer be had."
                 : "Find its decoder. The Segment File lists the ones you have.");
    }
    if (!done && progress.ready) {
        static const struct { int kind; const char *title, *what; } game[] = {
            {PM_PROG_DRILL, "The drill", "prizes it gives only once are still to be won"},
            {PM_PROG_CASINO, "The casino", "prizes it sells only once are still to be had"},
            {PM_PROG_CARDS, "Xenocard", "different cards are still missing from your collection"}};
        int sim = 0;
        for (int i = 0; i < COUNT(game); i++) {
            const PmProgressKind *g = &k[game[i].kind];
            if (!g->seen || g->found >= g->total || !(s = side_add(out, PM_SIDE_GAME, 0, -1)))
                continue;
            s->ref = game[i].kind;
            s->count = g->total - g->found;
            snprintf(s->title, sizeof s->title, "%s", game[i].title);
            snprintf(s->text, sizeof s->text, "%d %s.", g->total - g->found, game[i].what);
        }
        for (int a = 0; a < PM_PROGRESS_AREAS; a++)
            sim += progress.area[a].seen ? progress.area[a].sim : 0;
        if (sim && (s = side_add(out, PM_SIDE_SIM, 0, -1)) != NULL) {
            s->count = sim;
            snprintf(s->title, sizeof s->title, "Back in the simulator");
            snprintf(s->text, sizeof s->text, "%d things left in places that are gone are still there in the simulator. An E.V.S. point takes you in.", sim);
        }
    }
}

void pm_log_publish(PmLog *out)
{
    const int point = MenuScenarioNoGet(), i = current(point);
    int left[PM_PROGRESS_AREAS], sim[PM_PROGRESS_AREAS], closing[PM_PROGRESS_AREAS], lost[PM_PROGRESS_AREAS];

    memset(&progress, 0, sizeof progress);
    pm_progress_publish(&progress);
    out->ready = 1;
    if (i >= 0) {
        out->has_goal = 1;
        goal_out(&out->goal, i);
    }
    for (int k = i - 1, last = i; k >= 0 && out->n_done < PM_LOG_DONE; k--) {
        if (!goals[k].title || (last >= 0 && !strcmp(goals[k].title, goals[last].title)))
            continue;           /* a stretch of the same goal: the newest one stands for it */
        goal_out(&out->done[out->n_done++], k);
        last = k;
    }
    out->closing = i >= 0 ? pm_progress_closing(next_point(i), left, sim, closing, lost) : 0;
    if (i < 0)
        pm_progress_closing(point, left, sim, closing, lost);
    if (!xsg_cfg_on("game.log_warnings"))
        out->closing = 0;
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
    int left[PM_PROGRESS_AREAS], sim[PM_PROGRESS_AREAS], closing[PM_PROGRESS_AREAS], lost[PM_PROGRESS_AREAS], a = -1, b = -1;
    const int n = pm_progress_closing(next_point(i), left, sim, closing, lost);
    char msg[PM_MSG];

    if (!n)
        return;
    for (int k = 0; k < PM_PROGRESS_AREAS; k++)
        if (closing[k] && (a < 0 || closing[k] > closing[a]))
            b = a, a = k;
        else if (closing[k] && (b < 0 || closing[k] > closing[b]))
            b = k;
    if (b < 0 && n == 1)
        snprintf(msg, sizeof msg, "Once the story moves on from here, 1 thing %s can no longer be found.", area_at[a]);
    else if (b < 0)
        snprintf(msg, sizeof msg, "Once the story moves on from here, %d things %s can no longer be found.", n, area_at[a]);
    else if (n == closing[a] + closing[b])
        snprintf(msg, sizeof msg, "Once the story moves on from here, %d things you have not found are gone for good: %d %s, %d %s.",
                 n, closing[a], area_at[a], closing[b], area_at[b]);
    else
        snprintf(msg, sizeof msg, "Once the story moves on from here, %d things you have not found are gone for good: %d %s, %d %s, %d elsewhere.",
                 n, closing[a], area_at[a], closing[b], area_at[b], n - closing[a] - closing[b]);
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
    const unsigned f = segments_now(0), o = segments_now(1);
    char msg[PM_MSG];

    for (int i = 0; !fresh && i < SEGMENTS && xsg_cfg_on("game.log_sides") && dataEvtBoxChk(KEY_SEGMENT_FILE); i++)
        if ((o & ~opened) >> i & 1) {
            snprintf(msg, sizeof msg, "Side goal done: Segment Address %d opened.", i + 1);
            note(h, PM_HUD_NOTE_SIDE_DONE, msg);
        } else if ((f & ~found) >> i & 1) {
            snprintf(msg, sizeof msg, "New side goal: Segment Address %d. It needs its decoder.", i + 1);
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
    static int goal = -2, warned = -1;
    static unsigned sides_at;
    const int point = MenuScenarioNoGet(), i = current(point), scene = GL_SCENE & EVENT ? -1 : (int)(GL_SCENE & 0xffff);
    const char *mode = xsg_cfg("game.log_goal");

    /* the field is the player's for half a second: nothing else is about to take the screen */
    calm = pm_save_safe(0, NULL, 0, NULL) ? calm + 1 : 0;
    now.field = calm >= 30;
    now.mode = !strcmp(mode, "off") ? 0 : !strcmp(mode, "always") ? 2 : 1;
    if (i != goal || fresh) {
        if (i >= 0 && (goal != -2 || fresh))
            now.goal_serial++;
        if (i != goal)
            warned = -1;
        goal = i;
        now.title[0] = now.text[0] = now.where[0] = 0;
        if (i >= 0) {
            const int a = pm_progress_area_of(goals[i].scene);
            snprintf(now.title, sizeof now.title, "%s", goals[i].title);
            snprintf(now.text, sizeof now.text, "%s", goals[i].text);
            if (a >= 0)
                snprintf(now.where, sizeof now.where, "%s", area_word[a]);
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
