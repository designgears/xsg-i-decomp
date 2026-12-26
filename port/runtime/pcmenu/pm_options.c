/* The native PC menu, game side: Game Options (src/main/menu_system.c) and the top menu's data
   (src/main/menu_top_command_check.c).  Rules: port/docs/spec/options.md. */
#include "pm_options.h"

#include "pm_common.h"
#include "../xsg_rt.h"

/* the game's */
typedef struct { /* shared.h XglClock */
    unsigned char status, second, minute, hour, day, month;
    unsigned short year;
} Clock;
typedef struct { /* menu_1.c SaveMapText: a record of savemap.bin */
    char place[33];
    char area[33];
    short map;
    char pad[2];
} SaveMap;
typedef struct { /* menu_top_command_check.h MenuTopCommandEntry */
    const char *name;
    int pad;
    signed char locked;
    unsigned char pad_09[3];
} TopCommand;
_Static_assert(sizeof(Clock) == 8 && sizeof(SaveMap) == 70 && sizeof(TopCommand) == 12, "");
extern unsigned char SaveData[], PadData[], GameLoopState[];
extern Clock _CountTime;                /* when the play time in SaveData was last brought up to date */
extern unsigned char *PartyDataGet(void);
extern int PartyFriendLockCheck(int id, int flag);
extern void PartyRadarDispSet(int on);
extern int MenuScenarioNoGet(void);
extern void MenuBibrationSet(unsigned char pad, unsigned char act, unsigned char speed, unsigned char count);
extern void SsdSetOutputMode(int mode);
extern void tyaDisplaySetting(unsigned char *buf);
extern void xglClockRead(Clock *clock);
extern unsigned int xglClockDayTime2UInt(Clock *clock);
extern int dataMoneyBoxChk(void);
extern int xglCdReadFile(const char *name, void *buffer, int mode, int flags);
extern char *msg00_1_0036DD00[7];               /* the options' names, "Default" last */
extern const char *const D_004C9480[8];         /* their help texts */
extern char *msg01_2_0036DD20[2];               /* Stereo, Mono */
extern char *msg02_3_0036DD28[2];               /* On, Off */
extern const unsigned char MenuTopCommand[10];  /* a row's command number */
extern const TopCommand command_0[11];          /* the rows' names */
extern const char *text[12];                    /* the rows' help texts */

enum { SAVE_SOUND = 0x28, SAVE_SCREEN = 0x30, SAVE_VIBRATION = 0x3c, SAVE_HDD = 0x40, SAVE_CURSOR = 0x44,
       SAVE_PLAY_TIME = 0x68, SAVE_RADAR = 0x100a6 };
enum { PLAY_TIME_MAX = 99 * 3600 + 59 * 60 + 59 };      /* party.c PartyTimeLimitCheck */

/* The names of the maps with a save point.  The PS2 loads them only for the file menu, and the pointer it keeps
   (save_map_text) is stale once that menu has closed: a copy of our own. */
static unsigned char save_maps[0x1000] __attribute__((aligned(64)));    /* a read fills whole sectors */
static int save_maps_ready;
enum { SAVE_MAPS = 37 };                        /* menu_1.c:144 */

void pm_options_open(void)
{
    if (!save_maps_ready)
        save_maps_ready = xglCdReadFile("data\\endou\\savemap.bin", save_maps, 0, 1) > 0;
    if (!save_maps_ready)
        xsg_logf("[pm] savemap.bin: cannot read\n");
}

/* Unlike MenuSaveMapNameGet, which answers with the first record for a map it does not know. */
static const SaveMap *save_map(int map)
{
    const SaveMap *m = (const SaveMap *)save_maps;
    int i;

    if (save_maps_ready)
        for (i = 0; i < SAVE_MAPS; i++)
            if (m[i].map == map)
                return &m[i];
    return 0;
}

/* PartyTimeUpDate's sum, without storing it */
static int play_seconds(void)
{
    Clock then, now;
    unsigned int s;

    memcpy(&then, SaveData + SAVE_PLAY_TIME, sizeof then);
    xglClockRead(&now);
    s = xglClockDayTime2UInt(&then) + (xglClockDayTime2UInt(&now) - xglClockDayTime2UInt(&_CountTime));
    return s < PLAY_TIME_MAX ? (int)s : PLAY_TIME_MAX;
}

/* ---- the top menu -------------------------------------------------------------------------------- */

/* menu_top_command_check.c:311, which works on bits by command number: 0x332 is Ether (2), Battle Formation (5),
   U.M.N. (6), Tech Attacks (9) and Skills (10). */
static const char *top_locked(int row, int scenario)
{
    const int command = MenuTopCommand[row];
    unsigned short agws;

    if ((unsigned)(scenario - 0x90) < 9u && (0x332 >> (command - 1) & 1))
        return _("This is not available right now.");
    if (command == 4) {
        memcpy(&agws, PartyDataGet() + 0x2a, sizeof agws);
        if (!agws)
            return _("The party has no A.G.W.S.");
    }
    if (command == 6) {
        if (pm_before_fight)
            return _("The U.M.N. cannot be used right before a fight.");
        if (scenario == 1)
            return _("The U.M.N. is not available yet.");
        if (!PartyFriendLockCheck(3, 1)) /* Shion */
            return _("The U.M.N. needs Shion in the party.");
    }
    return 0;
}

const char *pm_top_locked(int row)
{
    return row >= 0 && row < PM_TOP_COUNT ? top_locked(row, MenuScenarioNoGet()) : 0;
}

static void publish_top(PmOptions *out)
{
    static const unsigned char page[PM_TOP_COUNT] = {PM_PAGE_ITEMS, PM_PAGE_ETHER, PM_PAGE_TECH, PM_PAGE_SKILLS,
                                                     PM_PAGE_CHARS, PM_PAGE_AGWS, PM_PAGE_CHARS, PM_PAGE_UMN,
                                                     PM_PAGE_OPTIONS};
    int i;

    for (i = 0; i < PM_TOP_COUNT; i++) {
        PmTopRow *d = &out->top[i];
        const char *why = top_locked(i, out->scenario);

        d->page = page[i];
        pm_text(d->name, sizeof d->name, command_0[i].name);
        pm_text(d->help, sizeof d->help, text[i]);
        d->locked = why != 0;
        if (why)
            snprintf(d->why, sizeof d->why, "%s", why);
    }
}

/* ---- the options --------------------------------------------------------------------------------- */

/* The choice of an option; the byte in SaveData is its complement for sound, radar */
static int option_get(int id)
{
    switch (id) {
    case PM_OPT_SOUND: return !SaveData[SAVE_SOUND];
    case PM_OPT_CURSOR: return SaveData[SAVE_CURSOR] != 0;
    case PM_OPT_VIBRATION: return SaveData[SAVE_VIBRATION] != 0;
    case PM_OPT_RADAR: return !SaveData[SAVE_RADAR];
    case PM_OPT_HDD: return 1;          /* off: menu_system.c:808 without a drive */
    }
    return 0;
}

/* choice 0 is Stereo / On, 1 is Mono / Off (menu_system.c:618) */
static void option_set(int id, int choice)
{
    switch (id) {
    case PM_OPT_SOUND:
        SsdSetOutputMode(!choice);
        SaveData[SAVE_SOUND] = !choice;
        break;
    case PM_OPT_CURSOR:
        SaveData[SAVE_CURSOR] = (unsigned char)choice;
        break;
    case PM_OPT_VIBRATION:              /* off for both pads (game.c:820) */
        PadData[0x56] = PadData[0xbe] = SaveData[SAVE_VIBRATION] = (unsigned char)choice;
        break;
    case PM_OPT_RADAR:
        PartyRadarDispSet(!choice);
        break;
    }
}

static void screen_get(int *x, int *y)
{
    int16_t v[2];

    memcpy(v, SaveData + SAVE_SCREEN, sizeof v);
    *x = v[0], *y = v[1];
}

static int screen_limit(int v)          /* tya_display_setting.c:163 */
{
    return v < -PM_SCREEN_MAX ? -PM_SCREEN_MAX : v > PM_SCREEN_MAX ? PM_SCREEN_MAX : v;
}

static void screen_set(int x, int y)
{
    const int16_t v[2] = {(int16_t)screen_limit(x), (int16_t)screen_limit(y)};

    memcpy(SaveData + SAVE_SCREEN, v, sizeof v);
    tyaDisplaySetting(0);               /* 0: the display registers from SaveData */
}

void pm_options_publish(PmOptions *out)
{
    static const struct { int offset, pc; } info[PM_OPT_COUNT] = {
        [PM_OPT_SOUND] = {SAVE_SOUND, PM_OPT_PC_WORKS},
        [PM_OPT_CURSOR] = {SAVE_CURSOR, PM_OPT_PC_UI},
        [PM_OPT_VIBRATION] = {SAVE_VIBRATION, PM_OPT_PC_NOTHING},       /* sdk.c scePadSetActDirect does nothing */
        [PM_OPT_RADAR] = {SAVE_RADAR, PM_OPT_PC_WORKS},
        [PM_OPT_SCREEN] = {SAVE_SCREEN, PM_OPT_PC_NOTHING},     /* gs_bridge.cpp Displayed ignores DISPLAY's position */
        [PM_OPT_HDD] = {SAVE_HDD, PM_OPT_PC_NOTHING},
    };
    const SaveMap *m;
    int16_t map;
    int i, k, x, y;

    for (i = 0; i < PM_OPT_COUNT; i++) {
        PmOption *d = &out->option[i];

        d->id = i;
        pm_text(d->name, sizeof d->name, msg00_1_0036DD00[i]);
        pm_text(d->help, sizeof d->help, D_004C9480[i]);
        d->choices = i == PM_OPT_SCREEN ? 0 : 2;
        for (k = 0; k < d->choices; k++)
            pm_text(d->choice[k], sizeof d->choice[k], i == PM_OPT_SOUND ? msg01_2_0036DD20[k] : msg02_3_0036DD28[k]);
        d->value = option_get(i);
        d->offset = info[i].offset;
        d->available = i != PM_OPT_HDD;
        d->pc = info[i].pc;
    }
    pm_text(out->defaults_name, sizeof out->defaults_name, msg00_1_0036DD00[6]);
    pm_text(out->defaults_help, sizeof out->defaults_help, D_004C9480[6]);
    screen_get(&x, &y);
    out->screen_x = x, out->screen_y = y;

    out->scenario = MenuScenarioNoGet();
    publish_top(out);
    memcpy(&map, GameLoopState + 0x50, sizeof map);     /* what a save made here would be named after (file.c:594) */
    out->map = map;
    m = save_map(map);
    if (m) {
        pm_text(out->place, sizeof out->place, m->place);
        pm_text(out->area, sizeof out->area, m->area);
        pm_place(out->place);
        pm_place(out->area);
    }
    out->play_seconds = play_seconds();
    out->money = dataMoneyBoxChk();
}

int pm_options_cmd(const PmCmd *c, PmReply *r)
{
    int id, x, y;

    switch (c->op) {
    case PM_OPTIONS_SET:
        id = c->arg[0];
        if (id < 0 || id >= PM_OPT_COUNT || id == PM_OPT_SCREEN || c->arg[1] < 0 || c->arg[1] > 1)
            return pm_bad(r, "options: no such option or choice");
        if (id == PM_OPT_HDD) {
            r->val[0] = option_get(id);
            return pm_deny(r, "There is no hard disk drive.");
        }
        option_set(id, c->arg[1]);
        if (id == PM_OPT_VIBRATION && !c->arg[1])
            MenuBibrationSet(0, 1, 128, 32);    /* menu_system.c:679: played by MenuBibrationMain */
        r->val[0] = option_get(id);
        return r->code = PM_OK;
    case PM_OPTIONS_SCREEN:
        screen_set(c->arg[0], c->arg[1]);
        screen_get(&x, &y);
        r->val[0] = x, r->val[1] = y;
        return r->code = PM_OK;
    case PM_OPTIONS_DEFAULTS:                   /* menu_system.c MenuSystemInitSet */
        for (id = 0; id < PM_OPT_COUNT; id++)
            option_set(id, 0);
        screen_set(0, 0);
        return r->code = PM_OK;
    }
    return pm_bad(r, "options: no such op");
}
