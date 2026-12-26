/*
 * The game standing still: the system screen over it (F1, Esc, View: settings, controls, quit), or the
 * window in the background ([game] unfocused = pause).
 *
 * Both can be asked for at any moment, so the game is not brought to a menu loop: it is held inside a
 * vblank (kernel.c xsg_vblank), where every thread of it waits and nothing is half done.  Meanwhile the
 * renderer gets ticks (xsg_gpu_tick) to draw and read its input with.  Sequenced music plays on under the
 * screen; a stream (a cutscene's voices, a movie) stops with the picture it belongs to (iop_sound.c).
 */
#include <string.h>
#include <time.h>

#include "../gpu_ipc.h"
#include "../xsg_rt.h"
#include "pm_common.h"
#include "pm_shared.h"

/* the game's */
extern unsigned char GameLoopState[];
extern int xsg_pm_on(void); /* pm_core.c */
extern int xglSoundEffectNormalID(int id, int channel);
extern void xglSendSePacket(void);
extern void *PartyTimePauseStart(void);
extern void PartyTimePauseEnd(void);

/* the runtime's */
extern void *xsg_gpu_pm_base(void);     /* gpu_client.cpp */
extern unsigned xsg_gpu_hold(void);
extern void xsg_gpu_tick(unsigned frame);
extern void xsg_gpu_backdrop(void);
extern void xsg_gpu_rumble(unsigned motors);
extern void xsg_settings_poll(void);    /* kernel.c */
extern void xsg_ach_held(void);         /* achievements.c */
extern int xsg_sound_hold(int what);    /* iop_sound.c */
extern int xsg_theater_on(void);        /* pm_theater.c */
extern int xsg_photo_step(unsigned hold);  /* photo.c */
extern int xsg_agent_pad(unsigned *mask, unsigned char st[4]);  /* agent.c */

int xsg_in_game;                        /* Game() runs: there is a party and SaveData is its own (0: the title) */
volatile unsigned xsg_held_ticks;       /* counts on while xsg_frame stands still: the hang watchdog's sign of life */
static unsigned reset_at;               /* the vblank a return to the title was asked for, 0: none */

/* ---- back to the title --------------------------------------------------------------------------- */

int xsg_pm_ask_title(void)
{
    if (!xsg_in_game)
        return 0;
    reset_at = xsg_frame ? xsg_frame : 1;
    return 1;
}

/* An open menu ends for it: the system screen may be over a shop. */
int xsg_pm_title_asked(void) { return reset_at != 0; }

/* The game's soft reset is a chord on the pad, L1 + R1 + SELECT and then START, which the field, events, movies
   and battles each look for in their own loop (game.c:2214, :2550, game_movie.c, entry_first_init.c:71).  It is
   pressed for them until one has taken it.  scePadRead's mask, active high. */
unsigned xsg_pm_reset_chord(void)
{
    unsigned flags, at;

    if (!reset_at)
        return 0;
    memcpy(&flags, GameLoopState + 0x10, 4);
    at = xsg_frame - reset_at;
    if ((flags & 0x90000000u) || !xsg_in_game || at > 1800) {
        reset_at = 0;
        return 0;
    }
    return at % 16 < 8 ? 0x010c : 0x090c;
}

/* ---- the screen ---------------------------------------------------------------------------------- */

static PmShared *sh;

static void lock_page(int page)
{
    __atomic_store_n(&sh->seq[page], sh->seq[page] + 1, __ATOMIC_RELAXED);
    __atomic_thread_fence(__ATOMIC_RELEASE);
}
static void unlock_page(int page)
{
    __atomic_store_n(&sh->seq[page], sh->seq[page] + 1, __ATOMIC_RELEASE);
}

/* The game's own options; at the title there is no save they would belong to.  The cheats with them. */
static void publish_options(void)
{
    static PmOptions o;
    PmCheats ch = {0};

    pm_cheats_publish(&ch);
    if (memcmp(&sh->cheats, &ch, sizeof ch)) {
        lock_page(PM_PAGE_CHEATS);
        memcpy(&sh->cheats, &ch, sizeof ch);
        unlock_page(PM_PAGE_CHEATS);
    }
    if (!xsg_in_game)
        return;
    memset(&o, 0, sizeof o);
    pm_options_publish(&o);
    if (!memcmp(&sh->options, &o, sizeof o))
        return;
    lock_page(PM_PAGE_OPTIONS);
    memcpy(&sh->options, &o, sizeof o);
    unlock_page(PM_PAGE_OPTIONS);
}

/* The battle tutorial's pages for the Help view, also at the title: read once, then the same each time */
static void publish_help(void)
{
    static PmHelp h;

    pm_help_publish(&h);
    if (!memcmp(&sh->help, &h, sizeof h))
        return;
    lock_page(PM_PAGE_HELP);
    memcpy(&sh->help, &h, sizeof h);
    unlock_page(PM_PAGE_HELP);
}

static void publish_screen(int screen, int arg)
{
    lock_page(PM_PAGE_CORE);
    sh->core.screen = screen;
    sh->core.arg = arg;
    unlock_page(PM_PAGE_CORE);
}

/* The saves, for the pause page's Load: listed when it asks (PM_SAVE_REFRESH), not each time the game pauses */
static int saves_listed;
static int under_screen;                /* the native menu below the system screen: its save list is not touched */

static void publish_saves(void)
{
    static PmSave s;

    memset(&s, 0, sizeof s);
    pm_save_publish(&s);
    lock_page(PM_PAGE_SAVE);
    memcpy(&sh->save, &s, sizeof s);
    unlock_page(PM_PAGE_SAVE);
}

static int save_cmd(const PmCmd *c, PmReply *r)
{
    if (!xsg_in_game)
        return pm_bad(r, "not on the system screen");
    if (!xsg_pm_on()) /* the classic UI's title starts no load of these (title.c) */
        return pm_deny(r, "The classic interface loads from its memory cards, at the title.");
    if (under_screen != PM_SCREEN_NONE)
        return pm_deny(r, "Close this screen first to load a save.");
    if (pm_save_busy())
        return pm_deny(r, "A save is being written. Try again in a moment.");
    if (c->op == PM_SAVE_REFRESH) {
        pm_save_context(PM_SAVE_CTX_PAUSE);
        pm_save_open();
        saves_listed = 1;
        publish_saves();
        return PM_OK;
    }
    if (!saves_listed)
        return pm_bad(r, "save: the list was not asked for");
    if (*(volatile unsigned *)(GameLoopState + 0x10) & 0x04000000)
        return pm_deny(r, "You cannot load during a mini-game."); /* as pm_core.c: they do not know the soft reset */
    return pm_save_cmd(c, r);   /* in the game: back to the title, which starts it (pm_save.c load) */
}

static int run_cmd(const PmCmd *c, PmReply *r, int heard)
{
    switch (c->op) {
    case PM_CORE_SFX:
        if (heard) {
            xglSoundEffectNormalID(c->arg[0], 0);
            xglSendSePacket();          /* the frame's end sends them, and there is none now */
        }
        return PM_OK;
    case PM_CORE_REFRESH:
    case PM_CORE_CLOSE: return PM_OK;   /* it closes when the renderer lets go (GpuSettings.hold) */
    case PM_CORE_TITLE:
        return xsg_pm_ask_title() ? PM_OK : pm_deny(r, "This is the title screen.");
    }
    if (c->op / 100 == PM_PAGE_OPTIONS && xsg_in_game)
        return pm_options_cmd(c, r);
    if (c->op / 100 == PM_PAGE_CHEATS)
        return pm_cheats_cmd(c, r);
    if (c->op == PM_SAVE_REFRESH || c->op == PM_SAVE_LOAD)
        return save_cmd(c, r);
    return pm_bad(r, "not on the system screen");
}

static void run_cmds(int heard)
{
    while (sh->cmd_r != __atomic_load_n(&sh->cmd_w, __ATOMIC_ACQUIRE)) {
        const unsigned seq = sh->cmd_r + 1;
        const PmCmd c = sh->cmd[(seq - 1) % PM_RING];
        PmReply *r = &sh->rep[(seq - 1) % PM_RING];

        memset(r, 0, sizeof *r);
        r->seq = seq;
        r->code = run_cmd(&c, r, heard);
        if (c.op != PM_CORE_SFX)
            publish_options();
        __atomic_store_n(&sh->cmd_r, seq, __ATOMIC_RELEASE);
    }
}

/* Once per vblank (kernel.c).  Returns 1 when the game was held: the frame pacing starts afresh. */
int xsg_pm_hold(void)
{
    unsigned hold = xsg_gpu_hold(), mask;
    const unsigned t0 = xsg_frame;
    int under = 0, under_arg = 0, shown = 0, ticks = 0, heard = 1;
    unsigned char sticks[4];
    struct timespec next;

    if (xsg_photo_step(hold) || !hold)
        return 0;
    sh = xsg_gpu_pm_base();
    if (!sh)
        return 0;
    if (xsg_in_game)
        PartyTimePauseStart();
    xsg_gpu_rumble(0);
    clock_gettime(CLOCK_MONOTONIC, &next);
    for (; hold; hold = xsg_gpu_hold(), ticks++) {
        const int screen = (hold & XSG_GPU_HOLD_SCREEN) != 0;

        if (xsg_photo_step(hold))
            break;                      /* photo mode: one step on */

        heard = !xsg_sound_hold(hold & XSG_GPU_HOLD_AWAY ? 2 : 1);
        if (screen && !shown) {
            under = under_screen = sh->core.screen;   /* a shop, the save screen: it waits below */
            under_arg = sh->core.arg;
            if (under == PM_SCREEN_NONE)
                xsg_gpu_backdrop();     /* else the menu below has its own already */
            publish_options();
            publish_help();
            publish_screen(PM_SCREEN_SYSTEM, xsg_in_game ? 1 + xsg_theater_on() : 0);
        } else if (!screen && shown) {
            publish_screen(under, under_arg);
        }
        shown = screen;
        if (shown)
            run_cmds(heard);
        xsg_gpu_tick(xsg_frame);
        xsg_held_ticks++;
        xsg_settings_poll();
        xsg_ach_held();                 /* a login goes on while the game stands still */
        xsg_agent_pad(&mask, sticks);   /* the test controller drives the screen too */
        /* In the background with no screen up only the "Paused" box is drawn: 15 ticks a second spare the battery,
           and the window coming back is seen within one of them. */
        next.tv_nsec += (hold & XSG_GPU_HOLD_AWAY) && !screen ? 66666667 : 16666667;
        if (next.tv_nsec >= 1000000000L) {
            next.tv_nsec -= 1000000000L;
            next.tv_sec++;
        }
        while (clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &next, NULL) != 0) {}
    }
    if (shown) {
        run_cmds(heard);                /* what was sent together with the closing */
        publish_screen(under, under_arg);
    }
    if (saves_listed) {
        pm_save_context(PM_SAVE_CTX_NONE);
        saves_listed = 0;
    }
    xsg_sound_hold(0);
    if (xsg_in_game)
        PartyTimePauseEnd();
    xsg_logf("[pm] vblank %u: held for %d ticks\n", t0, ticks);
    return 1;
}
