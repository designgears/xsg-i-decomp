/*
 * The modern UI outside the menus, game side: what the PS2's own 2D would show, as data for xsg-gpu
 * (hud_shared.h).
 *
 * The game's windows and HUD tasks run as ever: they time its messages, count its numbers and read the pad.
 * Only their drawing is left out (the PORT_HOST blocks in src/ that call in here), and what they were about to
 * draw is read from the same records instead.  Nothing here changes any state of the game.
 */
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "battle_text.h"
#include "gpu_ipc.h"
#include "hud_shared.h"
#include "pcmenu/pm_common.h"
#include "xsg_mouse.h"
#include "pcmenu/pm_save.h"
#include "xsg_play.h"
#include "xsg_rt.h"

extern void *xsg_gpu_shm_base(void);    /* gpu_client.cpp */

static HudShared *shared(void)
{
    char *base = xsg_gpu_shm_base();
    return base ? (HudShared *)(base + XSG_GPU_HUD_OFF) : 0;
}

/* A part (it starts with its HudHead) goes to the renderer in one piece. */
static void put(HudHead *dst, const HudHead *src, unsigned size)
{
    const unsigned s = dst->seq;
    __atomic_store_n(&dst->seq, s + 1, __ATOMIC_RELAXED);
    __atomic_thread_fence(__ATOMIC_RELEASE);
    memcpy(dst + 1, src + 1, size - sizeof *dst);
    dst->frame = xsg_frame;
    __atomic_store_n(&dst->seq, s + 2, __ATOMIC_RELEASE);
}
#define PUT(part, src) do { HudShared *sh_ = shared(); if (sh_) put(&sh_->part.h, &(src).h, sizeof (src)); } while (0)

static int s16at(const void *p, int off) { short v; memcpy(&v, (const char *)p + off, 2); return v; }
static int u16at(const void *p, int off) { return s16at(p, off) & 0xffff; }
static int s8at(const void *p, int off) { return ((const signed char *)p)[off]; }
static int s32at(const void *p, int off) { int v; memcpy(&v, (const char *)p + off, 4); return v; }
static float f32at(const void *p, int off) { float v; memcpy(&v, (const char *)p + off, 4); return v; }
static void *ptrat(const void *p, int off) { void *v; memcpy(&v, (const char *)p + off, 4); return v; }

/* "R2 Button": the button itself.  A text that is still being typed may end inside the second word. */
static void named_buttons(char *s)
{
    static const struct { const char *name; int glyph; } named[] = {
        {"L1", PM_GLYPH_L1}, {"L2", PM_GLYPH_L2}, {"R1", PM_GLYPH_R1}, {"R2", PM_GLYPH_R2},
        {"START", PM_GLYPH_START}, {"SELECT", PM_GLYPH_SELECT}};
    char *p;
    unsigned i, n, k;

#define LEFT_RIGHT "\xee\x80\x8d / \xee\x80\x8e"     /* PM_GLYPH_LEFT, PM_GLYPH_RIGHT */
#define DPAD "\xee\x80\x8f"                       /* PM_GLYPH_DPAD */
    static const struct { const char *said, *means; } pad[] = {
        {"Left/Right on the Directional Button", LEFT_RIGHT}, {"the Right/Left Directional Button", LEFT_RIGHT},
        {"the Left/Right Directional Button", LEFT_RIGHT}, {"the Directional Button", DPAD}, {"Directional Button", DPAD}};
    for (i = 0; i < sizeof pad / sizeof pad[0]; i++)
        while ((p = strstr(s, pad[i].said)) != 0) {
            n = (unsigned)strlen(pad[i].said), k = (unsigned)strlen(pad[i].means);
            n += p[n] == 's';
            memcpy(p, pad[i].means, k);
            memmove(p + k, p + n, strlen(p + n) + 1);
        }
    for (p = s; *p; p++)
        for (i = 0; i < sizeof named / sizeof named[0]; i++) {
            n = (unsigned)strlen(named[i].name);
            if (strncmp(p, named[i].name, n) || p[n] != ' ' || (p > s && p[-1] != ' ' && p[-1] != '\n' && p[-1] != '('))
                continue;
            for (k = 0; k < 7 && p[n + k] && (p[n + k] | 0x20) == " button"[k]; k++)
                ;
            if (k < 7 && p[n + k])
                continue;               /* another word */
            p[0] = '\xee';              /* U+E0xx: never longer than what it stands for */
            p[1] = '\x80';
            p[2] = (char)(0x80 | (named[i].glyph & 0x3f));
            memmove(p + 3, p + n + k, strlen(p + n + k) + 1);
            p += 2;
            break;
        }
}

/* pm_text, for texts that name buttons: a cross that multiplies nothing is the button */
static void say(char *dst, int size, const char *game)
{
    char *p;

    pm_text(dst, size, game);
    for (p = dst; (p = strstr(p, "\xc3\x97")) != 0; p += 2) {
        const int n = (int)strlen(p + 2);
        if ((p[2] >= '0' && p[2] <= '9') || (p > dst && p[-1] >= '0' && p[-1] <= 'z') || (p - dst) + 3 + n + 1 > size)
            continue;
        memmove(p + 3, p + 2, (unsigned)n + 1);
        memcpy(p, "\xee\x80\x82", 3);        /* PM_GLYPH_CROSS */
    }
    named_buttons(dst);
}

/* The buttons named in another part's texts (src/ov10/xsg_card_hud.c), as in these */
void xsg_hud_buttons(char *s) { named_buttons(s); }

/* A wait that draws nothing while the picture stands still (a paused cutscene or movie): what was on it stays */
static int hold_on;
static unsigned hold_from;
void xsg_hud_hold(int on)
{
    hold_on = on;
    hold_from = xsg_frame;
}
/* Once per flush of the font engine, which goes on in such a wait */
static void hold_tick(HudShared *sh)
{
    HudHead *part[3];
    int i;

    if (!hold_on)
        return;
    part[0] = &sh->text.h;
    part[1] = &sh->pause.h;
    part[2] = &sh->print.h;
    for (i = 0; i < 3; i++)
        if (part[i]->frame && (int)(hold_from - part[i]->frame) <= 4)
            __atomic_store_n(&part[i]->frame, xsg_frame, __ATOMIC_RELEASE);
}

/* ---- text windows ----------------------------------------------------------------------------------- */

/* twsys's component record (twsys_init.c TWindow, TMenu_TD2): the offsets used here */
enum { TW_WIDTH = 0x0c, TW_HEIGHT = 0x0e, TW_STATE = 0x14, TW_X = 0x20, TW_Y = 0x24,
       TWIN_NAME = 0xa8, TWIN_MASK = 0xd4, TWIN_LINES = 0x17c, TWIN_NLINES = 0x187,
       TMENU_SEL = 0x54, TMENU_COUNT = 0x56, TMENU_NQUERY = 0x141, TMENU_QUERY = 0x144, TMENU_ITEMS = 0x14c };

static HudText text;
const void *xsg_item_window;    /* tslider_create.c createItemGetWin's, until its slot is used again (twsys_init.c) */

static void window(HudWin *w, const char *c, int caption)
{
    const int state = u16at(c, TW_STATE);
    char *const *line = ptrat(c, TWIN_LINES);
    int i, nlines = ((const unsigned char *)c)[TWIN_NLINES];

    if (state == 1 || state == 2)       /* opening, closing */
        return;
    w->x = (int)(f32at(c, TW_X) + 16.0f);
    w->y = (int)(f32at(c, TW_Y) + (caption ? 16.0f : 48.0f));
    w->w = s16at(c, TW_WIDTH);
    w->h = s16at(c, TW_HEIGHT);
    w->wait = state == 8 || state == 0xb || state == 0x11 || (caption && state == 0xc);
    if (!caption)
        pm_text(w->name, sizeof w->name, ptrat(c, TWIN_NAME));
    for (i = 0; i < 3 && i < nlines && line; i++) {
        say(w->line[i], sizeof w->line[i], line[i]);
        if (w->line[i][0])
            w->n = i + 1;
    }
    if (!w->n)                          /* left open and empty while a skipped scene ends */
        return;
    if (caption) {
        /* most cutscenes blend the frame's mask as (Cs - Cs) * FIX + Cd, which draws nothing: bare subtitles */
        const char *mask = ptrat(c, TWIN_MASK);
        const unsigned blend = mask ? (unsigned)s32at(mask, 0x10) : 0;
        w->framed = (blend & 3) != ((blend >> 2) & 3);
        w->kind = HUD_WIN_CAPTION;
    } else {
        w->kind = c == xsg_item_window ? HUD_WIN_ITEM : HUD_WIN_TALK;
    }
}

static void choice(HudChoice *m, const char *c)
{
    static int id, was_on;
    static unsigned last;
    const int state = u16at(c, TW_STATE);
    char *const *item = ptrat(c, TMENU_ITEMS), *const *query = ptrat(c, TMENU_QUERY);
    int i;

    if (state == 1 || state == 2)
        return;
    if (!was_on || xsg_frame - last > 4)
        id++;
    was_on = 1;
    last = xsg_frame;
    m->on = 1;
    m->id = id;
    m->x = (int)f32at(c, TW_X) + 16;
    m->y = (int)f32at(c, TW_Y) + 16;
    m->w = s16at(c, TW_WIDTH);
    m->h = s16at(c, TW_HEIGHT);
    m->n = ((const unsigned char *)c)[TMENU_COUNT];
    m->sel = s8at(c, TMENU_SEL);
    if (m->n > HUD_CHOICES)
        m->n = HUD_CHOICES;
    for (i = 0; i < m->n; i++)
        say(m->item[i], sizeof m->item[i], item ? item[i] : 0);
    m->nquery = ((const unsigned char *)c)[TMENU_NQUERY];
    if (m->nquery > 3)
        m->nquery = 3;
    for (i = 0; i < m->nquery; i++)
        say(m->query[i], sizeof m->query[i], query ? query[i] : 0);
}

/* TWSYS_draw: its four components, then the frame's end (component 0).  kind: its switch's */
void xsg_hud_window(const void *component, int slot, int kind)
{
    if (kind == 1)
        choice(&text.choice, component);
    else if (kind == 0 || kind == 3 || kind == 4)
        window(&text.win[slot & (HUD_WINS - 1)], component, kind == 4);
}
extern unsigned char PadData[];
/* [game] text_auto: a page that waits for the button goes on by itself, after the time it takes to read it.  (A
   voiced scene goes on with its voices anyway.) */
typedef struct {
    unsigned since, tap;                /* the vblank the page was whole (0: it is not), and that of the last press for it */
    int page, letters;
} Turn;
/* page: which one it is, letters: how much there is to read.  Returns how far it has come, in thousandths. */
static int turn(Turn *t, int page, int letters)
{
    extern const char *xsg_cfg(const char *key);
    extern void xsg_mouse_tap(unsigned mask);
    const char *speed = xsg_cfg("game.text_auto_speed");
    const int kind = !speed ? 'n' : speed[0];
    unsigned need, at;

    if (!t->since || t->page != page) {
        t->since = xsg_frame;
        t->tap = 0;
        t->page = page;
        t->letters = letters;
    }
    /* 17, 25 or 43 letters a second, and a moment to look at who speaks */
    need = kind == 's' ? 50 + t->letters * 7 / 2 : kind == 'f' ? 30 + t->letters * 7 / 5 : 45 + t->letters * 12 / 5;
    at = xsg_frame - t->since;
    if (at < need)
        return 1 + (int)(at * 998 / need);
    if (!t->tap || xsg_frame - t->tap > 30) {   /* (again when the press did not get there) */
        t->tap = xsg_frame;
        xsg_mouse_tap(0x20);                    /* circle */
    }
    return 1000;
}
static int read_on(int talking)
{
    extern int xsg_cfg_on(const char *key);
    static Turn t;
    static char read[HUD_WINS * 3][HUD_LINE];   /* the last page: of the next one only what is new takes time, when it moves up a line */
    static unsigned last;
    unsigned page = 2166136261u;
    int i, k, waits = 0, letters = 0;

    if (talking) {
        if (xsg_frame - last > 30)              /* somebody else, or later */
            memset(read, 0, sizeof read);
        last = xsg_frame;
    }
    for (i = 0; i < HUD_WINS; i++)
        waits |= text.win[i].wait;
    if (!talking || !waits || text.choice.on || !xsg_cfg_on("game.text_auto")) {
        t.since = 0;
        return 0;
    }
    for (i = 0; i < HUD_WINS; i++)
        for (k = 0; k < text.win[i].n; k++) {
            const char *line = text.win[i].line[k], *p;
            int j;
            for (p = line; *p; p++)
                page = (page ^ (unsigned char)*p) * 16777619u;
            for (j = 0; j < HUD_WINS * 3 && strcmp(read[j], line); j++)
                ;
            if (j == HUD_WINS * 3)
                letters += (int)(p - line);
        }
    if (!t.since || t.page != (int)page) {
        memset(read, 0, sizeof read);
        for (i = 0; i < HUD_WINS; i++)
            for (k = 0; k < text.win[i].n; k++)
                strcpy(read[i * 3 + k], text.win[i].line[k]);
    }
    return turn(&t, (int)page, letters);
}

void xsg_hud_windows_end(void)
{
    static int drawn, log, autos;
    const int press = u16at(PadData, 0x2a);
    int i, any = text.choice.on, talking = 0;

    for (i = 0; i < HUD_WINS; i++)
        talking |= text.win[i].kind;
    any |= talking;
    if (talking && !(press & 0x100)) {  /* with SELECT it is the soft reset: a load, "Quit to title" (pm_system.c) */
        log += (press & 4) != 0;
        autos += (press & 8) != 0;
    }
    text.log = log;
    text.autos = autos;
    text.turn = read_on(talking);
    if (any || drawn)
        PUT(text, text);
    drawn = any;
    memset(&text, 0, sizeof text);
}

/* ---- [debug] text_log --------------------------------------------------------------------------------------------- */

/* What the original's window code draws, whichever UI is on (the windows run alike in both): a log line when a slot's
   text comes or changes ("[text] game F +S kind|name|line|...") and when it goes ("[text] game F -S").  Slot 4 is a movie's
   caption.  xsg-gpu logs what the modern UI drew of it alike (port/gpu/ui/dialog.cpp); port/docs/MENU.md, Text log. */
enum { TLOG_SLOTS = HUD_WINS + 1, TLOG_LEN = 1024 };
static char tlog_now[TLOG_SLOTS][TLOG_LEN], tlog_was[TLOG_SLOTS][TLOG_LEN];

static int text_log_on(void)
{
    extern int xsg_cfg_on(const char *key);
    static int on = -1;
    if (on < 0)
        on = xsg_cfg_on("debug.text_log");
    return on;
}

static void tlog_add(char *s, const char *game)
{
    char t[HUD_LINE * 2];
    size_t n = strlen(s);
    pm_text(t, sizeof t, game);
    for (char *p = t; *p; p++)
        if (*p == '\n' || *p == '|')
            *p = ' ';
    snprintf(s + n, TLOG_LEN - n, "|%s", t);
}

static void tlog_flush(int slot)
{
    if (strcmp(tlog_now[slot], tlog_was[slot])) {
        if (tlog_now[slot][0])
            xsg_logf("[text] game %u +%d %s\n", xsg_frame, slot, tlog_now[slot]);
        else
            xsg_logf("[text] game %u -%d\n", xsg_frame, slot);
        strcpy(tlog_was[slot], tlog_now[slot]);
    }
    tlog_now[slot][0] = 0;
}

/* TWSYS_draw: a component it would draw (the original's draw functions leave out a window opening or closing) */
void xsg_text_log_window(const void *component, int slot, int kind)
{
    const char *c = component;
    char *s = tlog_now[slot & (HUD_WINS - 1)];
    const int state = u16at(c, TW_STATE);
    int i, n;

    if (!text_log_on() || state == 1 || state == 2)
        return;
    if (kind == 1) {
        char *const *item = ptrat(c, TMENU_ITEMS), *const *query = ptrat(c, TMENU_QUERY);
        strcpy(s, "choice");
        for (i = 0, n = ((const unsigned char *)c)[TMENU_NQUERY]; i < n && query; i++)
            tlog_add(s, query[i]);
        for (i = 0, n = ((const unsigned char *)c)[TMENU_COUNT]; i < n && item; i++)
            tlog_add(s, item[i]);
    } else if (kind == 0 || kind == 3 || kind == 4) {
        char *const *line = ptrat(c, TWIN_LINES);
        int any = 0;
        strcpy(s, kind == 4 ? "caption" : "talk");
        if (kind != 4)
            tlog_add(s, ptrat(c, TWIN_NAME));
        for (i = 0, n = ((const unsigned char *)c)[TWIN_NLINES]; i < n && line; i++) {
            tlog_add(s, line[i]);
            any |= line[i] && line[i][0];
        }
        if (!any)                       /* an empty window: nothing to read */
            s[0] = 0;
    } else {
        snprintf(s, TLOG_LEN, "kind%d", kind);
    }
}

/* TWSYS_draw's end, in either UI */
void xsg_text_log_end(void)
{
    if (text_log_on())
        for (int i = 0; i < HUD_WINS; i++)
            tlog_flush(i);
}

/* game_movie.c: the caption the movie shows now (0: the movie ended) */
void xsg_text_log_movie(const char *line)
{
    if (!text_log_on())
        return;
    tlog_now[HUD_WINS][0] = 0;
    if (line && line[0]) {
        strcpy(tlog_now[HUD_WINS], "movie");
        tlog_add(tlog_now[HUD_WINS], line);
    }
    tlog_flush(HUD_WINS);
}

/* A movie's own caption (game_movie.c), where no window system runs */
void xsg_hud_movie_caption(const char *line)
{
    HudWin *w = &text.win[0];
    char *nl;

    memset(&text, 0, sizeof text);
    pm_text(w->line[0], sizeof w->line[0], line);
    if (w->line[0][0]) {
        w->kind = HUD_WIN_CAPTION;
        w->x = 64;
        w->y = 317;
        w->w = 384;
        w->h = 48;
        w->n = 1;
        if ((nl = strchr(w->line[0], '\n')) != 0) {
            *nl = 0;
            strcpy(w->line[1], nl + 1);
            w->n = 2;
        }
    }
    PUT(text, text);
    memset(&text, 0, sizeof text);
}

/* ---- battle ------------------------------------------------------------------------------------------- */

/* ov01's */
typedef struct ObjectTask ObjectTask;
extern int unitTblGet(int side, ObjectTask ***table);
extern void *calcUPGet(ObjectTask *unit);
extern int calcStatGetNorm(ObjectTask *unit, int category, int mask);
extern int calcIdol2Chk(ObjectTask *unit), calcBoostChk(ObjectTask *unit, int mode), calcSkillEquChkAll(int skill);
extern int calcLineChk(ObjectTask *unit), calcTuigekiChk(ObjectTask *unit), calcTakeEpGet(ObjectTask *unit, int ep);
extern int menuStatChrIdGet(ObjectTask *unit), menuCmdExecChk(ObjectTask *unit, int cmd), menuChk(void);
extern int calcSpecChk(ObjectTask *unit, int tech), calcAtkChk(ObjectTask *unit, ObjectTask *target, int tech);
extern int keyCmdChk(ObjectTask *unit, ObjectTask *target, int cmd), keyCmdApGet(ObjectTask *unit, int cmd);
extern int keyCmd2tid(ObjectTask *unit, int cmd), keyCmd2wno(ObjectTask *unit, int cmd), battleCtrlHelpGet(void);
extern ObjectTask *actUnitGet(void), *tgtUnitGet(void);
extern void *manWorkGet(void);
extern int *actStockGet(void);
extern int menuTimeGet(void), menuTimeXGet(void);
extern unsigned char *dataTecGet(int id), *dataWpnGet(int id);
extern const char **dataEnemyNameGet(int id), **dataPlayerNameGet(int id), **dataStatNameGet(int category, int index);
extern const char **dataNrmNameGet(int id), **dataSpcNameGet(int id), **dataWepNameGet(int id);
extern float *dataPosTblGet(int id);
extern int OptMntToWpnPos(int mount);
extern char *msg02_3_0036D9A0[6];       /* the weapon positions' names (menu_agws_para_set.c) */
extern void grCalcMatrix(void *command, float matrix[4][4]);
extern float grRotTransPers(int vertex[4], float matrix[4][4], const float point[4], int *clip);
extern struct { int mask, u, v; } *statTbl[];
extern ObjectTask *pMenuBat, *pBoostObj, *pCritObj;
extern int menuSel;
extern int chaTbl_00A3F038[5][4], agwsTbl_00A3F088[5][4];   /* label, command, x, y */
typedef struct { const int (*rows)[2]; const int *pressed; } KeyGuide;
extern KeyGuide keyGuideTblChr[], keyGuideTblAgws[];
extern unsigned char ethWin[], itmWin[];

#define WORK(task) ((char *)ptrat(task, 0x10))
#define FLAGS(task) ((unsigned)s32at(WORK(task), 0))
enum { UNIT_ALIVE = 0x81 /* 1 there, 0x80 gone */, UNIT_ENEMY = 0x40 };
/* the unit's record (calc.h CalcUnitParam) */
enum { UP_HP_MAX = 0, UP_EP_MAX = 2, UP_WEAK = 0x18, UP_FLAGS = 0x1c, UP_HP = 0x34, UP_EP = 0x36, UP_CHARA = 0x38, UP_AP = 0x3a,
       UP_BOOST_MAX = 0x3b, UP_BOOST = 0x3c, UP_GAUGE = 0x3d, UP_PLACE = 0x44, UP_MOUNT = 0x5a, UP_WEAPON = 0x5e, UP_AMMO = 0x70 };
enum { UPF_AGWS = 0x40, UPF_BIO = 0x4000, UPF_GNOSIS = 0x2000 };
enum { SKILL_SEE_HP = 0x41 };

static HudBattle battle;                /* being collected */
static unsigned battle_at;              /* the frame it was collected last ... */
static unsigned long long enemy_actors; /* ... and the actors of its enemies still up, a bit each */
static struct { ObjectTask *unit; int can, x, y, seen; unsigned frame; } aim;
static struct { int which, n, sel, cols; const void *items; unsigned frame; } list;

/* A task's place in the picture (gr_gp_init.c grBBCalc), in sixteenths of its pixels */
static int project(ObjectTask *task, int32_t *x, int32_t *y)
{
    static const float origin[4] = {0, 0, 0, 1};
    float m[4][4];
    int v[4], clip = 0;

    grCalcMatrix(task, m);
    grRotTransPers(v, m, origin, &clip);
    *x = v[0] - 0x7000;
    *y = v[1] - 0x7200;
    return !(clip & 0x8000);
}

/* A status' picture on the PS2 (its place on the sheet) says what kind it is */
static int stat_kind(int u, int v)
{
    static const signed char kind[4][6] = {
        {HUD_ST_STOP, HUD_ST_SLOW, HUD_ST_POISON, HUD_ST_DOWN, HUD_ST_CURSE, HUD_ST_OTHER},
        {HUD_ST_SEAL, HUD_ST_CONFUSED, HUD_ST_SLEEP, HUD_ST_POISON, HUD_ST_OTHER, HUD_ST_CONFUSED},
        {HUD_ST_GUARD, HUD_ST_UP, HUD_ST_FAST, HUD_ST_AP, HUD_ST_REVIVE, HUD_ST_GUARD},
        {HUD_ST_GUARD, HUD_ST_DOUBLE, HUD_ST_DOUBLE, HUD_ST_GUARD, HUD_ST_UP, HUD_ST_GUARD},
    };
    return kind[v / 24 & 3][u / 22 % 6];
}

extern int calcStatBit2Idx(int mask);

static void stats(HudUnit *o, ObjectTask *u)
{
    const unsigned char *up = calcUPGet(u);
    int cat, i;

    for (cat = 0; cat < 7; cat++)
        for (i = 0; statTbl[cat] && statTbl[cat][i].mask; i++) {
            const char **name;
            HudStat *s = &o->stat[o->nstat];
            if (!calcStatGetNorm(u, cat, statTbl[cat][i].mask) || o->nstat >= HUD_STATS)
                continue;
            name = dataStatNameGet(cat, i);
            if (!name)
                continue;
            s->good = cat == 2 || cat == 3 || cat == 6;
            s->kind = stat_kind(statTbl[cat][i].u, statTbl[cat][i].v);
            pm_text(s->name, sizeof s->name, *name);
            s->turns = 0;   /* calc.c calcStatSet / calcStatTurn: a set one counts down in statTurnCount, 0xFF never */
            if (u16at(up, 0xAC + cat * 2) & statTbl[cat][i].mask) {
                const int t = up[0xCC + cat * 16 + calcStatBit2Idx(statTbl[cat][i].mask)];
                s->turns = t != 0xFF ? t : 0;
            }
            o->nstat++;
        }
}

/* The battle's own table has no name for the soldier who comes along with Jr. (MC_UTK05): the menu's has */
static void member_name(char *dst, int size, int id)
{
    pm_text(dst, size, *dataPlayerNameGet(id));
    if (!dst[0])
        pm_name(dst, size, PM_PACK(PM_CAT_CHAR, id));
}

/* The radar's grid (menu.c menuMapItemDispSub): some of the enemies' places stand for a neighbour */
static void place(HudUnit *o, const void *up)
{
    int id = s16at(up, UP_PLACE), row, col;

    if (!o->enemy) {
        o->gx = (int)(-dataPosTblGet(id)[2] * 1000.0f / 6.0f);
        o->gy = (int)(dataPosTblGet(id)[0] * 1000.0f / 8.0f);
        return;
    }
    id = id < 0 ? -id : id;
    row = col = id == 0x23 ? 0x1c : id;
    if (row == 0x20 || row == 0x22)
        col = 0x1e;
    else if (row == 0x1f || row == 0x21)
        col = 0x1d;
    o->gx = (int)(-dataPosTblGet(col)[2] * 1000.0f / 7.0f);
    o->gy = (int)(dataPosTblGet(row)[0] * 1000.0f / 16.0f);
}

static void unit(HudUnit *o, ObjectTask *u, int enemy, int number, int see_hp)
{
    const void *up = calcUPGet(u);
    const int flags = u16at(up, UP_FLAGS), chara = s16at(up, UP_CHARA);
    const char **name = 0;

    o->key = (int)(intptr_t)u;
    o->enemy = enemy;
    o->dead = (FLAGS(u) & 0x80) != 0;
    if (calcStatGetNorm(u, 2, 0x180) || calcStatGetNorm(u, 6, 0x6000))
        o->speed = 1;
    else if (calcStatGetNorm(u, 0, 0x1000) || calcStatGetNorm(u, 4, 0x800))
        o->speed = -1;
    place(o, up);
    o->hp = s16at(up, UP_HP);
    o->hp_max = s16at(up, UP_HP_MAX);
    if (enemy) {
        o->id = number;
        o->kind = flags & UPF_BIO ? HUD_KIND_BIO : flags & UPF_GNOSIS ? HUD_KIND_GNOSIS : HUD_KIND_MECH;
        stats(o, u);        /* shown beside the target's box (battle.cpp Target) */
        o->chara = chara;
        const char *act = *(char **)((char *)u + 0x14);
        o->actor = xsg_mouse_actor_index(act);       /* (battle_init.c xsgUnitActor) */
        o->stand = act && (unsigned)*(const int *)(act + 0xF0) < 2;       /* Actor.motion: unitMotSet's 1 or 2, less one */
        if (!see_hp || o->hp >= 10000)
            o->hp = o->hp_max = -1;
        if (chara >= 33 && chara < 33 + 154)
            name = dataEnemyNameGet(chara);
    } else {
        o->id = menuStatChrIdGet(u) + 1;
        o->agws = (flags & UPF_AGWS) != 0;
        o->ep = s16at(up, UP_EP);
        o->ep_max = s16at(up, UP_EP_MAX);
        o->ap = s8at(up, UP_AP);
        o->boost = s8at(up, UP_BOOST);
        o->boost_max = s8at(up, UP_BOOST_MAX);
        o->gauge = o->boost >= o->boost_max ? 0 : s8at(up, UP_GAUGE) * 20;     /* of 50 (calc.c calcBp) */
        o->low = calcIdol2Chk(u) != 0;
        o->can_boost = calcBoostChk(u, 1) != 0;
        stats(o, u);
        if (o->id >= 1 && o->id < 33)
            member_name(o->name, sizeof o->name, o->id);
        return;
    }
    pm_text(o->name, sizeof o->name, name ? *name : 0);
}

/* Who acts now, who has boosted in, then the rest of the round (battle_init.c actStockPick) */
static void turns(void)
{
    const int *st = actStockGet();      /* a[4] the round, b[2] the boosts, max, c next of a, d acting, e 2: by a boost */
    ObjectTask *now = actUnitGet();
    int i;

#define TURN(u, by_boost)                                                                                                      \
    do {                                                                                                                       \
        ObjectTask *u_ = (ObjectTask *)(intptr_t)(u);                                                                          \
        if (u_ && (FLAGS(u_) & UNIT_ALIVE) == 1 && battle.nturn < HUD_TURNS) {                                                 \
            battle.turn[battle.nturn].key = (int)(intptr_t)u_;                                                                 \
            battle.turn[battle.nturn++].boosted = by_boost;                                                                    \
        }                                                                                                                      \
    } while (0)
    TURN((intptr_t)now, st[9] == 2);
    TURN(st[4], 1);
    TURN(st[5], 1);
    for (i = st[7]; i >= 0 && i < st[6] && i < 4; i++)
        TURN(st[i], 0);
#undef TURN
}

static int pad_glyph(int icon)          /* menu.c uvTbl: square, triangle, cross, circle, and the same greyed out */
{
    static const int glyph[4] = {PM_GLYPH_SQUARE, PM_GLYPH_TRIANGLE, PM_GLYPH_CROSS, PM_GLYPH_CIRCLE};
    return glyph[(icon - 1) & 3];
}

/* menu.c menuKeyGuideHelp and menuKeyGuideVal, both of its pages at once */
static void technique(HudMove *m, ObjectTask *u, int cmd)
{
    static const char *const reach[4] = {N_("Near"), N_("Line"), N_("Air"), N_("Air")};
    const int tid = keyCmd2tid(u, cmd), wno = keyCmd2wno(u, cmd);
    const unsigned char *tec = dataTecGet(tid);
    const void *up = calcUPGet(u);
    const char **name = 0;
    const int attr = u16at(tec, 0x12);

    m->kind = s8at(tec, 5) != 0;
    m->ap = keyCmdApGet(u, cmd);
    if (tid >= 1 && tid < 0x2d)
        name = dataNrmNameGet(tid);
    else if (tid >= 0x2d && tid < 0x2d + 0x36)
        name = dataSpcNameGet(tid);
    else if (tid >= 0x2dc && tid < 0x2dc + 0x8c && wno >= 0)
        name = dataWepNameGet(s16at(up, UP_WEAPON + wno * 2));
    pm_text(m->name, sizeof m->name, name ? *name : 0);
    m->out_of_reach = tid && calcAtkChk(u, tgtUnitGet(), tid) == 0;
    /* English here, the battle display translates them (ui/battle.cpp) */
    strcpy(m->reach, reach[tec[0] & 3]);
    strcpy(m->type, attr & 0x80 ? N_("Hit") : attr & 0x40 ? N_("Slash") : attr & 0x20 ? N_("Pierce") : "");
    strcpy(m->element, attr & 0x10 ? N_("Ice") : attr & 8 ? N_("Fire") : attr & 4 ? N_("Lightning") : attr & 2 ? N_("Spirit") : attr & 1 ? N_("Beam") : "");
    if (wno >= 0 && ((u16at(up, UP_FLAGS) & UPF_AGWS) || (tid && s8at(tec, 0x11) == 6))) {
        const unsigned char *wpn = dataWpnGet(s16at(up, UP_WEAPON + wno * 2));
        if (wpn[0x10])
            m->ammo = s16at(up, UP_AMMO + wno * 2);
        m->ep = calcTakeEpGet(u, s16at(wpn, 0x14));
        m->ap = s8at(tec, 0x11) == 6 ? 6 : s8at(wpn, 0xf);
        if (u16at(up, UP_FLAGS) & UPF_AGWS) {   /* two arms may carry the same gun: the place tells them apart */
            const int pos = OptMntToWpnPos(s8at(up, UP_MOUNT + wno));
            if (pos >= 1 && pos <= 6)
                pm_text(m->mount, sizeof m->mount, msg02_3_0036D9A0[pos - 1]);
        }
    }
}

/* The techs that `cmd` leads to: its phase in the key guide is where the next button is chosen, and circle there is
   a tech.  way: the buttons up to and with cmd's, ap: what they cost */
static void combos(ObjectTask *u, int cmd, const int *way, int n, int ap)
{
    const KeyGuide *g = &keyGuideTblChr[cmd];
    int i;

    for (i = 0; g->rows && g->rows[i][0]; i++) {
        const int next = g->rows[i][1], tid = next ? keyCmd2tid(u, next) : 0;
        int step[3];
        if (!tid)
            continue;
        memcpy(step, way, sizeof step);
        step[n] = pad_glyph(g->rows[i][0]);
        if (step[n] != PM_GLYPH_CIRCLE) {
            if (n + 1 < 3)
                combos(u, next, step, n + 1, ap + keyCmdApGet(u, next));
        } else if (battle.ncombo < HUD_COMBOS && calcSpecChk(u, tid)) {
            HudCombo *o = &battle.combo[battle.ncombo++];
            const char **name = tid >= 0x2d && tid < 0x2d + 0x36 ? dataSpcNameGet(tid) : tid < 0x2d ? dataNrmNameGet(tid) : 0;
            memcpy(o->glyph, step, sizeof step);
            o->n = n + 1;
            o->ap = ap + keyCmdApGet(u, next);
            pm_text(o->name, sizeof o->name, name ? *name : 0);
        }
    }
}

/* menu.c menuKeyGuideDisp */
static void moves(void)
{
    const void *man = manWorkGet();
    ObjectTask *u = ptrat(man, 0x10);
    const int phase = s32at(man, 0x0c);
    const KeyGuide *g;
    int i;

    battle.moves = -1;
    battle.details = battleCtrlHelpGet() != 2;
    if (!u || !(FLAGS(u) & 8) || menuChk() || phase == 0x1a || (phase >= 0xb && !calcTuigekiChk(u)) || phase < 0)
        return;
    battle.moves = 0;
    g = u16at(calcUPGet(u), UP_FLAGS) & UPF_AGWS ? &keyGuideTblAgws[phase] : &keyGuideTblChr[phase];
    for (i = 0; g->pressed && g->pressed[i] && i < 3; i++)
        battle.pressed[battle.npressed++] = pad_glyph(g->pressed[i]);
    for (i = 0; g->rows && g->rows[i][0] && battle.moves < HUD_MOVES; i++) {
        const int cmd = g->rows[i][1], menu = cmd == 0 || cmd == 0x1c;
        const int can = menu ? 0 : keyCmdChk(u, tgtUnitGet(), cmd);
        HudMove *m = &battle.move[battle.moves];
        if (can < 0 || can > 1)         /* he does not have it */
            continue;
        m->glyph = pad_glyph(g->rows[i][0]);
        m->can = !can;
        m->ammo = m->ep = m->ap = -1;
        m->mount[0] = 0;
        if (menu) {
            m->kind = 2;
            snprintf(m->name, sizeof m->name, "%s", cmd ? _("Menu") : _("End turn"));
        } else {
            technique(m, u, cmd);
            if (cmd < 7 && !(u16at(calcUPGet(u), UP_FLAGS) & UPF_AGWS)) {
                const int way[3] = {m->glyph, 0, 0};
                combos(u, cmd, way, 1, m->ap);
            }
        }
        battle.moves++;
    }
}

extern unsigned char *dataEthGet(int index), *dataItmGet(int index), cfEventGet(void);
extern int dataItmBoxChk(int id), calcTgtUnitTbl(int unit, int flag, int out);

/* ov01 menu.c menuCmdExecChk, by the row's label (the GPU side's names): why a row is off */
extern int calcStatGet(ObjectTask *unit, int category, int flag);
static const char *menu_off(ObjectTask *u, int label)
{
    const unsigned char *up = calcUPGet(u);
    int i, n = 0;

    switch (label) {
    case 0:
        return calcStatGet(u, 1, 0x1000) ? _("Sealed") : _("No Ether set");
    case 1:
        for (i = 1; i < 0x23; i++)
            n += dataItmBoxChk(i);
        return n ? _("Not from an A.G.W.S.") : _("No items");
    case 2:
        return _("Nowhere to move");
    case 3:
        return cfEventGet() & 4 ? _("Not in this fight") : !(u16at(up, UP_FLAGS) & UPF_AGWS) && !s16at(up, 0x54) ? _("No A.G.W.S. set") : _("Can't board now");
    default:
        return _("Can't be used now");
    }
}

static void menu(void)
{
    ObjectTask *u;
    int (*row)[4];
    int i;

    if (!pMenuBat)
        return;
    u = ptrat(WORK(pMenuBat), 0x80);
    row = u16at(calcUPGet(u), UP_FLAGS) & UPF_AGWS ? agwsTbl_00A3F088 : chaTbl_00A3F038;
    battle.menu = 1;
    battle.menu_sel = menuSel;
    for (i = 0; i < 5; i++) {
        battle.menu_row[i].label = row[i][0];
        battle.menu_row[i].can = menuCmdExecChk(u, row[i][1]) != 0;
        snprintf(battle.menu_why[i], sizeof battle.menu_why[i], "%s", battle.menu_row[i].can ? "" : menu_off(u, row[i][0]));
    }
}

/* e_battle_win_open.c eBattleWinMain, while the list takes input.  items: the OpenItem table */
void xsg_hud_list(const void *win, const void *items, int sel, int cols)
{
    list.which = win == (const void *)ethWin ? 1 : 2;
    list.items = items;
    list.sel = sel;
    list.cols = cols;
    list.frame = xsg_frame;
}
/* ov01 calc.c calcEthEnableChk / calcItmEnableChk: why the k-th row (menu.c menuOpenEth / menuOpenItm's order) is off */
static const char *why_off(int which, int k, int cost)
{
    ObjectTask *u = actUnitGet();
    const unsigned char *up = u ? calcUPGet(u) : 0;
    static char s[HUD_NAME];
    int id = 0, i;

    if (!up)
        return "";
    if (which == 1) {
        for (i = 0; i < 12 && !id; i++)
            if (s16at(up, 0x8E + 2 * i) && k-- == 0)
                id = s16at(up, 0x8E + 2 * i);
        if (!id)
            return "";
        if (s16at(up, UP_EP) < cost)
            /* TR: EP is Ether Points, the Ether's cost */
            return TF(s, sizeof s, "%d EP short", cost - s16at(up, UP_EP)), s;
        if (id == 3 && (cfEventGet() & 8))
            return _("Can't be used in this fight");
        if (!calcTgtUnitTbl((int)(intptr_t)u, *dataTecGet(s16at(dataEthGet(id), 6)), 0))
            return _("No one to use it on");
        return _("Can't be used now");
    }
    for (i = 1; i < 0x24 && !id; i++)
        if (dataItmBoxChk(i) > 0 && k-- == 0)
            id = i;
    if (!id)
        return "";
    if (id == 0x10 && (cfEventGet() & 8))
        return _("Can't be used in this fight");
    return calcTgtUnitTbl((int)(intptr_t)u, dataItmGet(id)[8], 0) ? _("Can't be used now") : _("No one to use it on");
}

static void entries(void)
{
    typedef struct { const char *name, *help; signed char off; unsigned char count; short id; } Entry;
    const Entry *e = list.items;
    int i;

    if (!list.which || xsg_frame - list.frame > 3 || !e)
        return;
    battle.list = list.which;
    battle.list_cols = list.cols;
    battle.list_sel = list.sel;
    for (i = 0; e[i].name && i < HUD_LIST; i++) {
        battle.entry[i].can = !e[i].off;
        battle.entry[i].count = e[i].count;
        pm_text(battle.entry[i].name, sizeof battle.entry[i].name, e[i].name);
    }
    battle.list_n = i;
    if (list.sel >= 0 && list.sel < i)
        pm_text(battle.help, sizeof battle.help, e[list.sel].help), pm_words(battle.help, sizeof battle.help);
    snprintf(battle.list_why, sizeof battle.list_why, "%s",
             list.sel >= 0 && list.sel < i && e[list.sel].off ? why_off(list.which, list.sel, e[list.sel].count) : "");
}

/* battle_init.c objDispEnCur: the cursor over the target */
void xsg_hud_aim(void *cursor)
{
    ObjectTask *t = tgtUnitGet();

    aim.unit = t;
    aim.frame = xsg_frame;
    aim.can = 1;
    if (t)
        aim.can = !(FLAGS((ObjectTask *)cursor) & 8) || calcLineChk(t) != 0;
    aim.seen = project(cursor, &aim.x, &aim.y);
}

/* battle_init.c dmgValPut: the number is a hit where the target is weak (calc.c calcCrit's rule) */
static void *weak_hit[8];
void xsg_hud_weak(ObjectTask *from, ObjectTask *to, int tech, void *number)
{
    extern int calcAtrChg(ObjectTask *unit, int attribute);
    static int at;
    int i;
    unsigned weak;

    for (i = 0; i < 8; i++)             /* a task's place is used again */
        if (weak_hit[i] == number)
            weak_hit[i] = 0;
    weak = u16at(calcUPGet(to), 0x18) & calcAtrChg(from, u16at(dataTecGet(tech), 0x12));
    if (number && weak) {
        weak_hit[at++ & 7] = number;
        xsg_auto_weak(to, weak);        /* the player has seen it now */
    }
}

/* menu.c objDmgNumDraw */
void xsg_hud_number(void *task, int value, int flags, int left)
{
    static const signed char kind[16] = {HUD_NUM_MISS, HUD_NUM_DAMAGE, HUD_NUM_HEAL, HUD_NUM_EP, HUD_NUM_HEAL, -1, -1,
                                         HUD_NUM_DAMAGE, HUD_NUM_DAMAGE, HUD_NUM_EP, HUD_NUM_EP, -1, -1, -1, -1, -1};
    const int type = flags & 0xff, bits = flags >> 8 & 0xff;
    HudNumber *n;
    int i;

    for (i = 0; i < HUD_NUMBERS && battle.number[i].key; i++)
        ;
    if (i == HUD_NUMBERS || type > 15 || kind[type] < 0)
        return;
    n = &battle.number[i];
    if (!project(task, &n->x, &n->y))
        return;
    n->key = (int)(intptr_t)task;
    n->value = value;
    n->kind = kind[type];
    n->tag = bits & 1 ? HUD_TAG_CRITICAL : bits & 2 ? HUD_TAG_BLOCK : bits & 4 ? HUD_TAG_STATUS : bits & 8 ? HUD_TAG_REVIVE : 0;
    n->left = left;
    for (i = 0; i < 8; i++)
        if (weak_hit[i] == task && n->kind == HUD_NUM_DAMAGE)
            n->tag = HUD_TAG_WEAK;
}

/* Whether the models of actor (0..63) are an enemy's in the fight that runs now */
int xsg_hud_enemy_actor(int actor)
{
    return actor >= 0 && actor < 64 && xsg_frame - battle_at <= 30 && (enemy_actors >> actor & 1);
}

/* The first of the HUD's tasks (menu.c menuStatPreObjDraw), once a frame while the HUD is up.  The numbers collected
   are the last frame's: their tasks draw later. */
static void trap_notice(void);

void xsg_hud_battle(void)
{
    static unsigned last;
    static int count;
    ObjectTask **tbl;
    int i, n, see_hp;

    if (xsg_frame - last > 30)
        count++;
    last = xsg_frame;
    battle_at = xsg_frame;
    battle.battle = count;
    see_hp = calcSkillEquChkAll(SKILL_SEE_HP);
    n = unitTblGet(0, &tbl);
    for (i = 0; i < n && i < HUD_PARTY; i++)
        if (tbl[i])
            unit(&battle.party[i], tbl[i], 0, 0, 1);
    n = unitTblGet(1, &tbl);
    for (i = 0; i < n && i < HUD_ENEMIES; i++)
        if (tbl[i])
            unit(&battle.enemy[i], tbl[i], 1, i + 1, see_hp);
    enemy_actors = 0;
    for (i = 0; i < HUD_ENEMIES; i++)
        if (battle.enemy[i].key && !battle.enemy[i].dead && battle.enemy[i].actor >= 0 && battle.enemy[i].actor < 64)
            enemy_actors |= 1ull << battle.enemy[i].actor;
    {   /* the results are drawn over the field as the last enemy falls: when they open, it has faded to black */
        extern void xsg_gpu_backdrop(void);
        static int stood;
        int stand = 0;
        for (i = 0; i < n && i < HUD_ENEMIES; i++)
            stand += tbl[i] && s16at(calcUPGet(tbl[i]), UP_HP) > 0;
        if (stood && !stand)
            xsg_gpu_backdrop();
        stood = stand;
    }
    turns();
    battle.slot = menuTimeGet() & 3;
    battle.slot_mult = menuTimeXGet();
    if (pCritObj && !(FLAGS(pCritObj) & 4)) {
        const int mode = s32at(WORK(pCritObj), 0x80);
        battle.bonus = mode == 0 ? 1 : mode == 1 ? 2 : mode == 2 ? 4 : mode == 3 ? 10 : 0;
    }
    battle.boosting = pBoostObj && !(FLAGS(pBoostObj) & 4);
    if (aim.unit && xsg_frame - aim.frame <= 3) {
        battle.aim = (int)(intptr_t)aim.unit;
        battle.aim_can = aim.can;
        battle.aim_seen = aim.seen;
        battle.aim_x = aim.x;
        battle.aim_y = aim.y;
    }
    moves();
    menu();
    entries();
    trap_notice();
    battle.auto_can = xsg_auto_fight_can();
    battle.auto_on = xsg_auto_fight_on();
    PUT(battle, battle);
    memset(&battle, 0, sizeof battle);
}

/* ---- the battle's messages ----------------------------------------------------------------------------- */

static HudMessage message;
static unsigned said;           /* the vblank the game last showed a message of its own */

/* e_battle_win_open.c: BW2, a notice (title may be 0) */
void xsg_hud_notice(const char *title, const char *line)
{
    static const char *was;
    static unsigned seen;
    static int count;

    (void)title;
    if (line != was || xsg_frame - seen > 3) {
        BattleText t;
        char all[512];
        say(all, sizeof all, line);
        xsg_battle_text(&t, all, 0);
        memset(&message, 0, sizeof message);
        message.kind = 1;
        message.page = ++count;
        message.style = t.kind;
        memcpy(message.title, t.title, sizeof message.title);
        memcpy(message.note, t.note, sizeof message.note);
        memcpy(message.text, t.text, sizeof message.text);
        if (t.kind == BT_PLAIN)
            pm_words(message.title, sizeof message.title), pm_words(message.text, sizeof message.text);
    }
    was = line;
    seen = said = xsg_frame;
    PUT(message, message);
}
/* BW4, pages of the tutorial.  page: the current one's text; typed: how many characters of it show, -1 all */
void xsg_hud_pages(const char *title, const char *page, int typed)
{
    extern int xsg_cfg_on(const char *key);
    static Turn t;
    static const char *was;
    static unsigned seen;
    static int count, of;

    (void)title;
    if (page != was || xsg_frame - seen > 3) {
        BattleText t;
        char all[512];
        say(all, sizeof all, page);
        xsg_battle_text(&t, all, 1);
        memset(&message, 0, sizeof message);
        message.kind = 2;
        message.page = ++count;
        memcpy(message.title, t.title, sizeof message.title);
        memcpy(message.note, t.note, sizeof message.note);
        memcpy(message.text, t.text, sizeof message.text);
        of = xsg_text_letters(all);
    }
    was = page;
    seen = xsg_frame;
    /* as far as the game has come with its text, in this one's length */
    message.typed = typed < 0 || !of ? -1 : typed * xsg_text_letters(message.text) / of;
    message.wait = typed < 0;
    message.turn = message.wait && (xsg_cfg_on("game.text_auto") || xsg_auto_fight_on()) ? turn(&t, message.page, of) : 0;   /* the auto battle reads on too */
    if (!message.turn)
        t.since = 0;
    said = xsg_frame;
    PUT(message, message);
}
/* entry_first_init.c encountEffDisp: the fight begins after a trap in the field (cfEncount's bits).  The PS2 letters
   "FIELD / SLOW, BATTLE / +CRITICAL" over the field; here it is a notice of the battle display's own, for as long. */
static struct { int bits, count; unsigned until; } trap;
void xsg_hud_encounter(int bits)
{
    trap.bits = bits & 7;
    trap.until = xsg_frame + 150;
    trap.count++;
}
static void trap_notice(void)
{
    /* TR: field: what a trap does in the field (Slow, Stop, No effect); fight: what it gives in battle (+Critical, +1 Boost, Skill Lock).
       trap: the effect's name, as the statuses are named */
    static const char *const field[] = {NC_("trap", "Slow"), NC_("trap", "Stop"), N_("No effect")}, *const fight[] = {N_("+Critical"), N_("+1 Boost"), N_("Skill Lock")};
    HudMessage m;

    if (!trap.bits || (int)(trap.until - xsg_frame) < 0 || xsg_frame - said <= 3)
        return;
    memset(&m, 0, sizeof m);
    m.kind = 1;
    m.page = -trap.count;       /* the notices count up from 1: never one of theirs */
    snprintf(m.title, sizeof m.title, "%s", _("Trap"));
    snprintf(m.text, sizeof m.text, "%s", _("In battle:"));
    for (int i = 0, n = 0; i < 3; i++)
        if (trap.bits >> i & 1) {
            snprintf(m.note + strlen(m.note), sizeof m.note - strlen(m.note), "%s%s", n ? xsg_lang_sep() : "", i < 2 ? C_("trap", field[i]) : _(field[i]));
            snprintf(m.text + strlen(m.text), sizeof m.text - strlen(m.text), "%s %s", n++ ? "," : "", _(fight[i]));
        }
    PUT(message, m);
}

/* BW3, the analysis (BattleWinAnalysisParams): read when it opens, shown until it closes */
static HudMessage analysis;
extern const char **dataItmNameGet(int id), **dataWepNameGet(int id), **dataBltNameGet(int id), **dataAccNameGet(int id);
static void thing(char *dst, int size, int code)     /* category << 8 | id */
{
    const int id = code & 0xff;
    const char **name = !id ? 0 : code >> 8 == 0 ? dataItmNameGet(id) : code >> 8 == 1 ? dataWepNameGet(id)
                                : code >> 8 == 2 ? dataBltNameGet(id) : code >> 8 == 3 ? dataAccNameGet(id) : 0;
    pm_text(dst, size, name ? *name : 0);
}
void xsg_hud_analysis_open(const void *params)
{
    static const char *const weak[8] = {N_("Beam"), N_("Spirit"), N_("Lightning"), N_("Fire"), N_("Ice"), N_("Pierce"), N_("Slash"), N_("Hit")};
    const char *p = params;
    const int w = u16at(p, 0x14);
    int i, n = 0;

    memset(&analysis, 0, sizeof analysis);
    analysis.kind = 3;
    pm_text(analysis.title, sizeof analysis.title, ptrat(p, 0x0c));
    analysis.hp = u16at(p, 0x10);
    analysis.hp_max = u16at(p, 0x12);
    for (i = 7; i >= 0; i--)
        if (w >> i & 1)
            n += snprintf(analysis.weak + n, n < (int)sizeof analysis.weak ? sizeof analysis.weak - (unsigned)n : 0, "%s%s", n ? xsg_lang_sep() : "", _(weak[i]));
    analysis.tpts = s32at(p, 0x18);
    analysis.epts = s32at(p, 0x1c);
    analysis.spts = s32at(p, 0x20);
    analysis.exp = s32at(p, 0x24);
    analysis.money = s32at(p, 0x28);
    thing(analysis.drop, sizeof analysis.drop, u16at(p, 0x30));
    thing(analysis.steal, sizeof analysis.steal, u16at(p, 0x32));
}
void xsg_hud_analysis(void) { PUT(message, analysis); }

/* ---- the battle's results (seisan_count_init1.c) ------------------------------------------------------- */

typedef struct { int id, exp, pts[3], level, hp, ep, learned[6], nlearned; } Gain;     /* SeisanHissatuEntry */
typedef struct { int level, hp, ep, next, exp, pts[3]; } Goal;                          /* SeisanCountTarget */
extern void *dataUnitOrgGet(int id), *dataPlChaGet(int id);
extern int *dataExpTblGet(int kind);
extern int dataMoneyBoxChk(void);
extern int escapeFlag;                                  /* battle_init.c specEscapeProc; cleared as a battle starts */

/* gain: SeisanResult's three rows; goal: what the count ends at; box: {packed id, how many} */
void xsg_hud_result(int state, int counting, const void *gains, const void *goals, int money, int counted, const int (*box)[2], int nbox)
{
    static HudResult r;
    static unsigned last;
    static int shown;
    const Gain *gain = gains;
    const Goal *goal = goals;
    int i, k;

    if (xsg_frame - last > 30)
        shown++;
    last = xsg_frame;
    memset(&r, 0, sizeof r);
    r.shown = shown;
    r.counting = counting;
    r.closing = state >= 0xf0;
    r.money_gain = counted;
    r.money = dataMoneyBoxChk() - money + counted;
    r.escaped = escapeFlag != 0;
    for (i = 0; i < 3; i++) {
        HudGain *o = &r.gain[i];
        const void *org, *cha;
        if (gain[i].id < 1 || gain[i].id > 12)
            continue;
        org = dataUnitOrgGet(gain[i].id);
        cha = dataPlChaGet(gain[i].id);
        o->id = gain[i].id;
        member_name(o->name, sizeof o->name, o->id);
        o->level = s8at(org, 0x14);
        o->level_up = gain[i].level - (goal[i].level - o->level);
        o->hp = s16at(org, 0);
        o->hp_up = gain[i].hp - (goal[i].hp - o->hp);
        o->ep = s16at(org, 2);
        o->ep_up = gain[i].ep - (goal[i].ep - o->ep);
        o->exp = s32at(cha, 0);
        o->exp_gain = gain[i].exp - (goal[i].exp - o->exp);
        o->next = o->level < 99 ? s32at(cha, 4) : 0;
        o->next_of = o->level < 99 ? dataExpTblGet(0)[o->level] : 0;
        for (k = 0; k < 3; k++) {
            o->pts[k] = s32at(cha, 0xc + k * 4);
            o->pts_gain[k] = gain[i].pts[k] - (goal[i].pts[k] - o->pts[k]);
        }
        for (k = 0; k < gain[i].nlearned && k < 6; k++)
            pm_text(o->learned[o->nlearned++], sizeof o->learned[0], *dataSpcNameGet(gain[i].learned[k]));
    }
    for (i = 0; i < nbox && i < 8; i++)
        if (box[i][1]) {
            r.item[r.nitem].packed = box[i][0];
            r.item[r.nitem].n = box[i][1];
            pm_name(r.item[r.nitem].name, sizeof r.item[0].name, box[i][0]);
            r.nitem++;
        }
    PUT(result, r);
}

/* ---- the field's radar (game_radar.c) ------------------------------------------------------------------- */

static HudRadar radar;

/* dx, dz: world units from the player; the radar reaches 14 across */
void xsg_hud_blip(int kind, float dx, float dz, float angle)
{
    if (radar.n >= HUD_BLIPS)
        return;
    radar.blip[radar.n].kind = kind;
    radar.blip[radar.n].x = (int)(dx * (1000.0f / 14.0f));
    radar.blip[radar.n].y = (int)(dz * (1000.0f / 14.0f));
    radar.blip[radar.n++].angle = (int)(angle * 1000.0f);
}
void xsg_hud_radar(int alpha, float angle, int alert)
{
    radar.alpha = alpha;
    radar.alert = alert;
    radar.angle = (int)(angle * 1000.0f);
    {
        extern int xsg_freecam_yaw(float *yaw);
        float yaw;
        radar.yaw = xsg_freecam_yaw(&yaw) ? (int)(yaw * 1000.0f) : 0;
    }
    PUT(radar, radar);
    memset(&radar, 0, sizeof radar);
}

/* ---- whole screens ------------------------------------------------------------------------------------- */

void xsg_hud_title(int sel, int fade, int have_save)
{
    extern const PmSaveEntry *xsg_pm_newest(const char **dir);
    static HudTitle t;              /* static: 700 bytes, every frame */
    const char *dir;
    const PmSaveEntry *e = have_save ? xsg_pm_newest(&dir) : NULL;

    memset(&t, 0, sizeof t);
    t.sel = sel, t.fade = fade, t.have_save = have_save;
    if (e) {
        t.play_seconds = e->play_seconds;
        t.year = e->year, t.month = e->month, t.day = e->day, t.hour = e->hour, t.minute = e->minute;
        if (e->name[0])
            snprintf(t.where, sizeof t.where, "%s", e->name);
        else if (e->place[0] && e->area[0])
            snprintf(t.where, sizeof t.where, "%.46s, %.46s", e->place, e->area);   /* each half of where[] */
        else
            snprintf(t.where, sizeof t.where, "%s", e->place[0] ? e->place : e->area);
        if (e->thumb_format == PM_THUMB_RGB8 && snprintf(t.thumb, sizeof t.thumb, "%s/%s", dir, e->thumb_file) < (int)sizeof t.thumb) {
            t.thumb_w = e->thumb_w, t.thumb_h = e->thumb_h, t.thumb_offset = e->thumb_offset;
        }
    }
    PUT(title, t);
}
/* the logos before the title play (logo.c ipuplay): 1 the first, 2 the second */
void xsg_hud_logo(int which)
{
    static HudTitle t;
    memset(&t, 0, sizeof t);
    t.logo = which;
    PUT(title, t);
}
void xsg_hud_over(int sel, int have_save, int again)
{
    HudTitle t = {{0, 0}, sel, 0, have_save, again ? 2 : 1};
    PUT(title, t);
}
void xsg_hud_pause(int scene)
{
    HudPause p = {{0, 0}, scene};
    PUT(pause, p);
}

/* The screen's fade (xgl_render.c), and one drawn on top of it (nml_model_set.c): the stronger one counts */
void xsg_hud_fade(unsigned rgba)
{
    HudShared *sh = shared();
    if (!sh)
        return;
    __atomic_store_n(&sh->fade, rgba, __ATOMIC_RELAXED);
    __atomic_store_n(&sh->fade_own, rgba, __ATOMIC_RELAXED);
    __atomic_store_n(&sh->fade_frame, xsg_frame, __ATOMIC_RELEASE);
}
void xsg_hud_fade_add(unsigned rgba, int own)
{
    HudShared *sh = shared();
    if (sh && rgba >> 24 > sh->fade >> 24)
        __atomic_store_n(&sh->fade, rgba, __ATOMIC_RELEASE);
    if (sh && own && rgba >> 24 > sh->fade_own >> 24)
        __atomic_store_n(&sh->fade_own, rgba, __ATOMIC_RELEASE);
}

/* ---- text the game prints by itself (xgl_font.c) -------------------------------------------------------- */

extern int xsg_ui_modern(void), xsg_print_quiet;
extern unsigned char xglFontGetSPcodeSize(unsigned char code, unsigned char *text);
extern int xglFontGetStringWidth(const char *text);

static HudPrint print;
/* Where the next piece goes, for a print that goes on, and what the texts of this frame have set (xglFontFlushCore's
   state, which outlasts a print) */
static struct { int x, y, x0, more; unsigned rgb, frame; int wrap, line; } pen = {.rgb = 0xffffff, .line = 24};

static int hex_digit(int c)
{
    return c >= '0' && c <= '9' ? c - '0' : c >= 'A' && c <= 'F' ? c - 'A' + 10 : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
}
/* The font's '#' in place (xgl_font.c xglFontAscii2Euc): "##" is one '#', "#XY" character XY of its own page, as the
   pair pm_text reads ("Card Pack #821" is "#1" on the screen).  Returns the new length. */
static int font_escapes(char *s, int n)
{
    int i, o = 0;

    for (i = 0; i < n; i++) {
        const unsigned char c = (unsigned char)s[i];
        if (c >= 0x80 && i + 1 < n) {   /* a pair: its second byte is no '#' of ours */
            s[o++] = s[i++];
            s[o++] = s[i];
        } else if (c == '#' && i + 1 < n && s[i + 1] == '#') {
            s[o++] = '#';
            i++;
        } else if (c == '#' && i + 2 < n && hex_digit(s[i + 1]) >= 0 && hex_digit(s[i + 2]) >= 0) {
            const int v = (hex_digit(s[i + 1]) << 4) + hex_digit(s[i + 2]) + 0x20, e = ((v / 0x5E) << 8) + v % 0x5E - 0x2F5F;
            s[o++] = (char)(e >> 8 & 0xff);
            s[o++] = (char)(e & 0xff);
            i += 2;
        } else {
            s[o++] = s[i];
        }
    }
    return o;
}

/* One piece in one colour; its bytes are the game's */
static void run(const unsigned char *text, int n, int w)
{
    char raw[256], *out = print.pool + print.used;
    HudRun *r = &print.run[print.n];
    int len;

    if (n <= 0)
        return;
    if (print.n < HUD_RUNS && print.used + 3 * n + 2 < HUD_RUN_POOL && n < (int)sizeof raw - 1) {
        memcpy(raw, text, (unsigned)n);
        n = font_escapes(raw, n);
        raw[n] = '.';                   /* pm_text trims the end, where the next piece goes on */
        raw[n + 1] = 0;
        say(out, HUD_RUN_POOL - print.used, raw);
        len = (int)strlen(out);
        if (len > 1) {
            out[len - 1] = 0;
            r->x = pen.x;
            r->y = pen.y;
            r->w = pen.wrap ? 0 : w;
            r->wrap = pen.wrap;
            r->line = pen.line;
            r->more = pen.more;
            r->rgb = pen.rgb;
            r->at = print.used;
            print.used += len;
            print.n++;
        }
    }
    pen.more = 1;
}

static void pieces(const char *game)
{
    const unsigned char *p = (const unsigned char *)game, *from = p;
    const int w = strchr(game, '\n') ? 0 : xglFontGetStringWidth(game);

    while (*p) {
        const int c = *p;
        if (c >= 0x20) {
            p += c >= 0x80 && p[1] ? 2 : 1;
            continue;
        }
        run(from, (int)(p - from), w);
        if (c >= 1 && c <= 5) {         /* a place: x, or y */
            const int v = (c << 8 | p[1]) - (c <= 3 ? 0x100 : 0x400);
            if (c <= 3)
                pen.x = v;
            else
                pen.y = v;
            pen.more = 0;
        } else if (c == '\n') {
            pen.x = pen.x0;
            pen.y += pen.line;
            pen.more = 0;
        } else if (c == '\t') {
            pen.x = pen.x0 + 64;
            pen.more = 0;
        } else if (c == 0x0b) {
            pen.rgb = 0xffffff;
            pen.wrap = 0;
        } else if (c == 0x15 && p[2] == 1 && p[1] == 2) {
            pen.line = p[3] * 2;
        } else if (c == 0x15 && p[2] == 3 && p[1] == 3) {
            pen.wrap = p[3] << 8 | p[4];
        } else if (c == 0x0c) {
            pen.rgb = (p[1] >= 0x80 ? 255u : p[1] * 2u) | (p[2] >= 0x80 ? 255u : p[2] * 2u) << 8 | (p[3] >= 0x80 ? 255u : p[3] * 2u) << 16;
        }
        p += 1 + xglFontGetSPcodeSize((unsigned char)c, (unsigned char *)p);
        from = p;
    }
    run(from, (int)(p - from), w);
}

/* xglFontPrint: 1 when the modern UI has it */
int xsg_hud_print(int x, int y, const char *game)
{
    if (!xsg_ui_modern() || !game)
        return 0;
    if (xsg_print_quiet)
        return 1;
    pen.x = pen.x0 = x;
    pen.y = y;
    pen.more = 0;
    pen.frame = xsg_frame;
    pieces(game);
    return 1;
}
/* xglFontPrintDirect after it: goes on there */
int xsg_hud_print_more(const char *game)
{
    if (!xsg_ui_modern() || !game)
        return 0;
    if (pen.frame == xsg_frame && !xsg_print_quiet)
        pieces(game);
    return 1;
}
/* The end of the frame's text (xglFontFlush) */
void xsg_hud_print_end(void)
{
    HudShared *sh = shared();
    if (!sh)
        return;
    __atomic_store_n(&sh->frame, xsg_frame, __ATOMIC_RELEASE);
    hold_tick(sh);
    if (print.n)
        PUT(print, print);
    print.n = print.used = 0;
    pen.rgb = 0xffffff;
    pen.wrap = 0;
    pen.line = 24;
}

/* For the parts in files of their own (hud_agws.c) */
HudShared *xsg_hud_shared(void) { return shared(); }
void xsg_hud_put(HudHead *dst, const HudHead *src, unsigned size) { put(dst, src, size); }

_Static_assert(XSG_GPU_HUD_OFF >= XSG_GPU_SETTINGS_OFF + sizeof(GpuSettings) && XSG_GPU_HUD_OFF + sizeof(HudShared) <= XSG_GPU_HDR,
               "the HUD's block does not fit in the header");
