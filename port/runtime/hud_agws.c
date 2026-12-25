/*
 * The A.G.W.S. Battle (ov12) with the modern UI, game side: its title, the choice of a machine and its weapons, and
 * the fight, as data for xsg-gpu (hud_shared.h HudRg, port/gpu/ui/agws.cpp), and what a player on a PC does with the
 * keys and the mouse (HudBack).
 *
 * The minigame runs as ever; the PORT_HOST blocks in src/ov12 leave out its own 2D and call in here.
 */
#include <math.h>
#include <string.h>

#include "gpu_ipc.h"
#include "hud_shared.h"
#include "pcmenu/pm_common.h"
#include "xsg_mouse.h"
#include "xsg_rt.h"
#include "xsg_taps.h"

extern HudShared *xsg_hud_shared(void);     /* hud.c */
extern void xsg_hud_put(HudHead *dst, const HudHead *src, unsigned size);
extern const char *xsg_cfg(const char *key);
extern int xsg_ui_modern(void);

static HudRg rg;                            /* the screen that is up */

static int two_sticks(void)
{
    const char *v = xsg_cfg("game.agws_controls");
    return v && !strcmp(v, "sticks");
}

static void publish(void)
{
    HudShared *sh = xsg_hud_shared();
    rg.two_sticks = two_sticks();
    if (sh)
        xsg_hud_put(&sh->rg.h, &rg.h, sizeof rg);
}
static const HudBack *back(void)
{
    HudShared *sh = xsg_hud_shared();
    return sh ? &sh->back : 0;
}
/* Gamepads there are: a second player needs one */
int xsg_rg_pads(void) { return back() ? (int)back()->pads : 0; }
/* The second player's gamepad, as scePadRead wants it (sdk.c); 0: there is none */
int xsg_pad2_read(unsigned *buttons, unsigned char stick[4])
{
    const HudBack *b = back();
    static XsgTaps taps;
    int i;

    if (!b || !b->pad2)
        return 0;
    *buttons = xsg_taps(&taps, b->buttons2, b->downs2, 16);
    for (i = 0; i < 4; i++)
        stick[i] = (unsigned char)b->stick2[i];
    return 1;
}

/* ---- the machines and the weapons ----------------------------------------------------------------------- */

typedef struct RgSimpleDB RgSimpleDB;
extern RgSimpleDB *InstanceOfRgRobotDB(void);
extern void *RgRobotDBGet(RgSimpleDB *database, const char *name);
extern const char *RgActorCharIDToName(int charId);
extern const char **dataPlayerNameGet(int id);
extern int xsg_rg_steady(const void *shot_essence);         /* rg_shot.c */

/* The story's number of a machine (xrg_event.c XrgEventIsUsablePlayer) */
static int story_id(int chara)
{
    static const signed char id[HUD_RG_FRAMES] = {17, 27, 18, 26, 22, 24};
    return chara >= 0 && chara < HUD_RG_FRAMES ? id[chara] : 0;
}
static void machine_name(char *dst, int size, int chara)
{
    const char **name = story_id(chara) ? dataPlayerNameGet(story_id(chara)) : 0;
    pm_text(dst, size, name ? *name : 0);
}

/* RgRobotSpecFull (rg_robot_spec.c), as floats from its beginning */
enum { SPEC_SPEED = 3, SPEC_BOOST = 4, SPEC_TURN = 5, SPEC_WEIGHT = 7, SPEC_FUEL = 12, SPEC_ARMOR = 19 };

static void frame(HudRgFrame *f, int chara, int have)
{
    const float *spec = RgRobotDBGet(InstanceOfRgRobotDB(), RgActorCharIDToName(chara));

    memset(f, 0, sizeof *f);
    f->have = have;
    f->id = story_id(chara);
    machine_name(f->name, sizeof f->name, chara);
    if (!spec)
        return;
    f->armor = (int)spec[SPEC_ARMOR];
    f->speed = (int)(spec[SPEC_SPEED] * 3.6f + 0.5f);
    f->boost = (int)(spec[SPEC_BOOST] * 3.6f + 0.5f);
    f->turn = (int)(spec[SPEC_TURN] * 57.29578f + 0.5f);
    f->fuel = (int)(spec[SPEC_FUEL] * 10.0f + 0.5f);
    f->weight = (int)spec[SPEC_WEIGHT];
}

/* RgWeaponEssenceFull (rg_weapon_db.c) */
enum { ARM_FLAGS = 0x04, ARM_SHOT = 0x10, ARM_CAPACITY = 0x14, ARM_MASS = 0xac, ARM_MODEL = 0x330, ARM_NAME = 0x350, ARM_BLADE = 0x3b8 };
static float f32at(const void *p, int off) { float v; memcpy(&v, (const char *)p + off, 4); return v; }
static int s32at(const void *p, int off) { int v; memcpy(&v, (const char *)p + off, 4); return v; }
static int tenths(float v) { return v < 1e6f ? (int)(v * 10.0f + 0.5f) : -1; }

static void arm(HudRgArm *a, const void *ess, int clash)
{
    static const signed char kinds[8] = {HUD_ARM_GUN, HUD_ARM_BEAM, HUD_ARM_BLADE, HUD_ARM_SHIELD, HUD_ARM_NONE, 0, 0, 0};
    const void *shot;

    memset(a, 0, sizeof *a);
    a->damage = a->rounds = -1;
    if (!ess)
        return;
    a->kind = kinds[s32at(ess, ARM_FLAGS) & 7];
    a->clash = clash;
    pm_text(a->model, sizeof a->model, (const char *)ess + ARM_MODEL);
    pm_text(a->name, sizeof a->name, (const char *)ess + ARM_NAME);
    if (a->kind == HUD_ARM_NONE)
        return;
    a->weight = (int)f32at(ess, ARM_MASS);
    if (a->kind == HUD_ARM_BLADE) {
        a->damage = tenths(f32at(ess, ARM_BLADE));
        return;
    }
    if (f32at(ess, ARM_CAPACITY) < 1e6f)
        a->rounds = (int)f32at(ess, ARM_CAPACITY);
    shot = (const void *)(intptr_t)s32at(ess, ARM_SHOT);
    if (shot && a->kind != HUD_ARM_SHIELD) {
        a->damage = tenths(f32at(shot, 4));
        a->steady = xsg_rg_steady(shot);
    }
}

/* ---- title and controls (rg_title.c, rg_help.c) ----------------------------------------------------------- */

static void clear(int screen)
{
    memset(&rg, 0, sizeof rg);
    rg.screen = screen;
}

/* sel: a HUD_RG_ROW_*; rows: which there are; fade: 0 dark .. 1 */
void xsg_rg_title(int sel, int rows, float fade)
{
    clear(HUD_RG_TITLE);
    rg.sel = sel;
    rg.rows = rows;
    rg.fade = (int)(fade * 1000.0f);
    publish();
}
void xsg_rg_controls(int sel, float fade)
{
    clear(HUD_RG_CONTROLS);
    rg.sel = sel;
    rg.fade = (int)(fade * 1000.0f);
    publish();
}

/* ---- choosing (rg_select_agws.c) --------------------------------------------------------------------------- */

/* sel: the machine in the list's own order; order: its characters; have: bit per character */
void xsg_rg_choose(int player, int players, int sel, const int *order, int have)
{
    int i;

    clear(HUD_RG_CHOOSE);
    rg.fade = 1000;
    rg.player = player;
    rg.players = players;
    rg.sel = sel;
    for (i = 0; i < HUD_RG_FRAMES; i++)
        frame(&rg.frame[i], order[i], (have >> order[i]) & 1);
    publish();
}

/* list: what the slot can take; clash(essence): bit per slot in the way, were it chosen */
void xsg_rg_arm(int player, int players, int chara, int slot, int ask, int sel, int n, const int *list, const int worn[3],
                const int worn_clash[3], int (*clash)(void *with, int essence), void *with)
{
    int i;

    clear(HUD_RG_ARM);
    rg.fade = 1000;
    rg.player = player;
    rg.players = players;
    frame(&rg.frame[0], chara, 1);
    rg.slot = slot;
    rg.ask = ask;
    rg.sel = sel;
    rg.narm = n < HUD_RG_ARMS ? n : HUD_RG_ARMS;
    for (i = 0; i < rg.narm; i++)
        arm(&rg.arm[i], (const void *)(intptr_t)list[i], clash(with, list[i]));
    for (i = 0; i < 3; i++)
        arm(&rg.worn[i], (const void *)(intptr_t)worn[i], worn_clash[i]);
    publish();
}

/* ---- the fight (rg_main.c _OneBattle) ----------------------------------------------------------------------- */

typedef struct RgStatus RgStatus;           /* a machine in the fight */
extern float RgRobotGetLife(RgStatus *robot), RgRobotGetLifeMax(RgStatus *robot), RgRobotGetDashTime(RgStatus *robot);
extern void *RgRobotGetSpec(RgStatus *robot), *RgRobotGetGeom(RgStatus *robot), *RgRobotGetWeapon(RgStatus *robot, unsigned slot);
extern int RgRobotGetCharID(RgStatus *robot), RgRobotIsConfused(RgStatus *robot);
extern unsigned RgRobotGetStatusFlags(RgStatus *robot);
extern void __RgGeomPointGetPos(void *point, float *pos, const char *file, int line);
extern void RgGeomPointGetVel(void *point, float *velocity);
extern float RgWeaponGetShotNum(void *weapon);
extern int RgWeaponIsTargetting(void *weapon), RgWeaponIsNotBusy(void *weapon), RgWeaponGetRestUnit(void *weapon);
extern char *RgWeaponGetEss(void *weapon);
extern void *xglStudioSelectGetActiveCamera(int studio);

static void side(HudRgSide *s, RgStatus *robot, int wins, int won)
{
    machine_name(s->name, sizeof s->name, RgRobotGetCharID(robot));
    s->armor = (int)(RgRobotGetLife(robot) * 10.0f + 0.5f);
    s->armor_max = (int)(RgRobotGetLifeMax(robot) * 10.0f + 0.5f);
    s->wins = wins;
    s->won = won;
}

static void gun(HudRgGun *g, void *weapon)
{
    char *ess = weapon ? RgWeaponGetEss(weapon) : 0;
    float full;

    if (!ess || (s32at(ess, ARM_FLAGS) & 7) == 4)
        return;
    g->have = 1;
    pm_text(g->model, sizeof g->model, ess + ARM_MODEL);
    full = f32at(ess, ARM_CAPACITY);
    g->left = full > 0 && full < 1e6f ? (int)(RgWeaponGetShotNum(weapon) / full * 1000.0f + 0.5f) : 1000;
    g->full = RgWeaponGetRestUnit(weapon) == 0 ? (int)full : RgWeaponGetRestUnit(weapon) == 1 ? -1 : 0;
    g->aimed = RgWeaponIsTargetting(weapon) != 0;
    g->ready = RgWeaponIsNotBusy(weapon) != 0;
}

static void view(HudRgView *v, RgStatus *me, RgStatus *foe, int studio)
{
    const char *cam = xglStudioSelectGetActiveCamera(studio);
    const float *m = (const float *)(cam + 0x470), *off = (const float *)(cam + 0x70), *scale = (const float *)(cam + 0x80);
    float at[4], to[4], vel[4], p[4], d;
    int i;

    RgGeomPointGetVel(RgRobotGetGeom(me), vel);
    /* the game's own figure (rg_disp.c), which is not metres a second */
    v->speed = (int)((float)(int)sqrtf(vel[0] * vel[0] + vel[2] * vel[2]) * 3.6f);
    d = ((const float *)RgRobotGetSpec(me))[SPEC_FUEL];
    v->fuel = d > 0 ? (int)(RgRobotGetDashTime(me) / d * 1000.0f + 0.5f) : 0;
    for (i = 0; i < 3; i++)
        gun(&v->gun[i], RgRobotGetWeapon(me, (unsigned)i));
    __RgGeomPointGetPos(RgRobotGetGeom(me), at, __FILE__, __LINE__);
    __RgGeomPointGetPos(RgRobotGetGeom(foe), to, __FILE__, __LINE__);
    d = sqrtf((at[0] - to[0]) * (at[0] - to[0]) + (at[1] - to[1]) * (at[1] - to[1]) + (at[2] - to[2]) * (at[2] - to[2]));
    v->nearness = d < 50.0f ? (int)((1.0f - d / 50.0f) * 1000.0f) : 0;
    v->dazed = RgRobotIsConfused(me);
    v->seen = RgRobotGetStatusFlags(me) & 1;
    for (i = 0; i < 4; i++)
        p[i] = to[0] * m[i] + to[1] * m[4 + i] + to[2] * m[8 + i] + m[12 + i];
    if (p[3] > -1e-4f && p[3] < 1e-4f)
        p[3] = 1e-4f;
    v->behind = p[3] < 0;
    v->x = (int)((p[0] / p[3] * scale[0] + off[0] - (2048.0f - 256.0f)) * 16.0f);
    v->y = (int)((p[1] / p[3] * scale[1] + off[1] - (2048.0f - 224.0f)) * 16.0f);
}

/* One frame of it.  wins, won: the rounds each has, and who has just won one (bit per side); players: whose picture
   it is, 1 or 2; time: what is left, in seconds */
void xsg_rg_fight(RgStatus *a, RgStatus *b, const int wins[2], int won, int players, float time, int stage, int hard)
{
    const int said = rg.screen == HUD_RG_FIGHT ? rg.say_at : 0, say = rg.screen == HUD_RG_FIGHT ? rg.say : 0;

    clear(HUD_RG_FIGHT);
    rg.say_at = said;
    rg.say = say;
    rg.fade = 1000;
    rg.players = players;
    rg.time = (int)(time * 100.0f);
    rg.stage = stage;
    rg.hard = hard;
    side(&rg.side[0], a, wins[0], won & 1);
    side(&rg.side[1], b, wins[1], won >> 1 & 1);
    view(&rg.view[0], a, b, 0);
    if (players == 2)
        view(&rg.view[1], b, a, 1);
}
/* ... with what is said over it (rg_announce.c's kind, -1 nothing), the table of times under that, and pause */
void xsg_rg_say(int kind)
{
    if (kind + 1 != rg.say) {
        rg.say = kind + 1;
        rg.say_at++;
    }
}
void xsg_rg_table(int which, int n, const unsigned *time, const float *damage)
{
    int i;

    rg.table = which;
    rg.ntable = n < 4 ? n : 4;
    for (i = 0; i < rg.ntable; i++) {
        rg.table_time[i] = (int)time[i];
        rg.table_damage[i] = (int)floorf(damage[i]);
    }
}
void xsg_rg_fight_end(int paused, int pause_sel)
{
    rg.paused = paused;
    rg.pause_sel = pause_sel;
    publish();
}

/* ---- the controls (rg_robot_control.c) --------------------------------------------------------------------- */

extern unsigned char PadData[];             /* xgl_pad.h: 0x68 bytes a pad; +0x28 held, +0x38 the sticks */
extern float RgGeomRobotGetRotate(const void *geometry), RgGeomRobotGetRotVel(const void *geometry);

/* The buttons of XrgInput.flags (init_xrg_input.c) */
enum { DO_LEFT = 0x1, DO_RIGHT = 0x2, DO_BOTH = 0x4, DO_BRAKE = 0x20, DO_JUMP = 0x40, DO_BOOST = 0x80, DO_BOOST_ON = 0x100,
       DO_DROP_LEFT = 0x200, DO_DROP_RIGHT = 0x400, DO_DROP_BOTH = 0x800 };

/* What the pad's buttons do here; the port's own keys come on top (xsg_input.cpp) */
static unsigned doing(int pad)
{
    static const struct { unsigned short button, act; } map[] = {
        {0x0001, HUD_DO_LEFT}, {0x0002, HUD_DO_RIGHT}, {0x0008, HUD_DO_BOTH}, {0x0004, HUD_DO_BOOST}, {0x0200, HUD_DO_BOOST},
        {0x0020, HUD_DO_JUMP}, {0x0040, HUD_DO_BRAKE}, {0x0010, HUD_DO_THROW}, {0x0080, HUD_DO_BOTH}};
    const unsigned char *p = PadData + 0x68 * pad;
    const unsigned held = p[0x28] | p[0x29] << 8;
    static XsgTaps taps;
    unsigned act = 0, i;

    for (i = 0; i < sizeof map / sizeof map[0]; i++)
        if (held & map[i].button)
            act |= map[i].act;
    if (pad == 0 && back())
        act |= xsg_taps(&taps, back()->doing, back()->doing_downs, 9);
    return act;
}

/* Everything but walking, for a player who does not steer with two sticks.  Returns XrgInput.flags; *turn: which way to
   turn, 1 to the left, -1 to the right, 0.  The machine turns at its own speed: the mouse says how far, and it follows. */
unsigned xsg_rg_controls_read(int pad, RgStatus *robot, float *turn)
{
    static struct { int turned; float left; unsigned was; int dropping; unsigned drop; int spent, boosting; } st[2], *s;
    const unsigned act = doing(pad), hit = act & ~st[pad & 1].was;
    const signed char stick = (signed char)PadData[0x68 * pad + 0x38];
    const float vel = RgGeomRobotGetRotVel(RgRobotGetGeom(robot));
    const int dashing = (RgRobotGetStatusFlags(robot) & 4) != 0;
    unsigned flags = 0;

    s = &st[pad & 1];
    s->was = act;
    *turn = 0;
    if (pad == 0 && back()) {
        const int now = back()->turned;
        s->left -= (float)(now - s->turned) * 0.001f;       /* to the right is the smaller angle */
        s->turned = now;
    }
    if ((act & (HUD_DO_TURN_LEFT | HUD_DO_TURN_RIGHT)) || stick > 40 || stick < -40) {
        *turn = (act & HUD_DO_TURN_LEFT) || stick < -40 ? 1.0f : -1.0f;
        s->left = 0;
    } else if (s->left != 0) {
        const float coast = vel * 0.12f;                    /* what it still turns by itself */
        s->left -= vel / 30.0f;
        if (s->left > 2.0f) s->left = 2.0f;                 /* a swing of the mouse is not a pirouette */
        if (s->left < -2.0f) s->left = -2.0f;
        if (s->left - coast > 0.03f) *turn = 1.0f;
        else if (s->left - coast < -0.03f) *turn = -1.0f;
        else if (vel < 0.05f && vel > -0.05f) s->left = 0;
    }

    if (act & HUD_DO_THROW) {                               /* with a weapon's button: throw that one away */
        if (hit & (HUD_DO_LEFT | HUD_DO_RIGHT | HUD_DO_BOTH)) {
            s->drop = hit & HUD_DO_LEFT ? DO_DROP_LEFT : hit & HUD_DO_RIGHT ? DO_DROP_RIGHT : DO_DROP_BOTH;
            s->dropping = 4;                                /* it may be in the middle of something */
        }
    } else {
        flags |= (act & HUD_DO_LEFT ? DO_LEFT : 0) | (act & HUD_DO_RIGHT ? DO_RIGHT : 0) | (act & HUD_DO_BOTH ? DO_BOTH : 0);
    }
    if (s->dropping > 0 && s->dropping--)
        flags |= s->drop;
    if (act & HUD_DO_JUMP)
        flags |= DO_JUMP;
    if (act & HUD_DO_BRAKE)
        flags |= DO_BRAKE;
    /* a tap is the PS2's short dash, holding it the long one; that one ends by braking, or with the booster empty */
    if (act & HUD_DO_BOOST) {
        if (s->boosting && !dashing)
            s->spent = 1;
        if (!s->spent)
            flags |= DO_BOOST | DO_BOOST_ON;
        s->boosting = dashing;
    } else {
        if (s->boosting && dashing)
            flags |= DO_BRAKE;
        else
            s->boosting = 0;
        s->spent = 0;
    }
    return flags;
}

/* 1: this pad's player steers as on a PC */
int xsg_rg_pc_controls(void) { return xsg_ui_modern() && !two_sticks(); }
