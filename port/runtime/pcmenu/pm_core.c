/*
 * The native PC menu, game side: the loop that stands where a PS2 menu ran (pm.h).
 *
 * Nothing of the PS2 menu is started: no window textures, no model memory, no camera change, so
 * opening it reads nothing from the disc and closing it has nothing to restore.  The one exception
 * is a new party leader, whose field model has to be loaded (leave()).
 */
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "../gpu_ipc.h"
#include "../xsg_play.h"
#include "../xsg_rt.h"
#include "../xsg_settings.h"
#include "pm_common.h"
#include "pm_resume.h"
#include "pm_scene_music.h"
#include "pm_shared.h"

/* the game's */
extern void xglSleep(void);
extern int xglSoundEffectNormalID(int id, int channel);
extern int xglCdSync(void);
extern int mini_game_no, UmnSimulationNo, MenuDrillCall;
extern int MenuScenarioNo;
extern int MenuScenarioNoGet(void);
extern int xglCdReadFile(const char *name, void *buffer, int mode, int flags);
extern int xglCdGetFileSize(const char *name);
extern unsigned char *PartyDataGet(void);
extern void MenuGameDataPush(void), MenuGameDataPop(void);
extern void GameCfPlayerLoadResource(int use_cache);
extern unsigned char GameLoopState[];
#define LOOP_FLAGS (*(volatile unsigned *)(GameLoopState + 0x10))
#define LEADER (*(unsigned short *)(PartyDataGet() + 0x2c)) /* party.h leader_battle_id */

/* gpu_client.cpp */
extern void *xsg_gpu_pm_base(void); /* the shared block, or NULL */
extern void xsg_gpu_ui_file(const void *data, unsigned size);
extern void xsg_gpu_ui_doc(uint32_t serial, int n, const void *const *file, const int *size);
extern int xsg_gpu_thumb(void *rgb, int w, int h);
extern unsigned xsg_gpu_thumb_ask(int w, int h);
extern int xsg_gpu_thumb_take(unsigned seq, void *rgb, int w, int h);
extern void xsg_gpu_backdrop(void); /* the picture on screen now becomes the menu's backdrop */
extern unsigned xsg_gpu_life(void);  /* xsg-gpus started after a lost graphics card (gpu_client.cpp Relaunch) */
extern int xsg_gpu_lost_minute(void);
extern const char *xsg_gpu_restart_note(void);   /* a crash rather than a lost card (gpu_client.cpp Relaunch) */
/* pm_system.c */
extern int xsg_pm_ask_title(void), xsg_pm_title_asked(void);
extern int xsg_in_game;

#define THUMB_W 480 /* a save's picture */
#define THUMB_H 270
#define CLOCK_EVERY 20 /* vblanks: the play time is the one thing that changes by itself */

_Static_assert(sizeof(PmShared) <= XSG_GPU_PM - sizeof(GpuPic), "the shared block is too small for the menu");

PmShared *xsg_pm_shared; /* also read by the test controller (port/tools/agent/wingame.py pm()) */
#define sh xsg_pm_shared
const int xsg_pm_pages = PM_PAGE_COUNT; /* ... which finds its commands by it */
const int xsg_pm_loghud = (int)offsetof(PmShared, loghud); /* ... and the goal over the field (route.py) */
static int open_screen; /* PM_SCREEN_* while pm_run is in its loop */
static int close_asked;
static int load_done; /* PM_SAVE_LOAD put a save in place: the title starts it */
static char last_words[PM_MSG]; /* a notice for when the screen has closed: what became of a save */

/* What each screen shows: the pages worth filling while it is open */
static int page_used(int page)
{
    switch (open_screen) {
    case PM_SCREEN_CAMP: return page != PM_PAGE_SHOP;
    case PM_SCREEN_SHOP: return page == PM_PAGE_SHOP || page == PM_PAGE_ITEMS || page == PM_PAGE_CHARS || page == PM_PAGE_AGWS;
    case PM_SCREEN_SAVE:
    case PM_SCREEN_LOAD: /* a save point writes the randomizer's list too (PM_MIX_LIST): the game runs, its names are there */
        return page == PM_PAGE_SAVE || (open_screen == PM_SCREEN_LOAD ? page == PM_PAGE_NEWGAME : page == PM_PAGE_MIX);
    case PM_SCREEN_MAIL: return page == PM_PAGE_UMN;
    case PM_SCREEN_THEATER: return page == PM_PAGE_THEATER || page == PM_PAGE_MUSIC;
    case PM_SCREEN_NEWGAME: return page == PM_PAGE_NEWGAME || page == PM_PAGE_MIX;
    default: return 0;
    }
}

static void lock_page(int page)
{
    __atomic_store_n(&sh->seq[page], sh->seq[page] + 1, __ATOMIC_RELAXED);
    __atomic_thread_fence(__ATOMIC_RELEASE);
}
static void unlock_page(int page)
{
    __atomic_store_n(&sh->seq[page], sh->seq[page] + 1, __ATOMIC_RELEASE);
}

/* Each page is filled in private memory first: the pages read the game's records for a while, and the
   UI must not wait that long on a lock (nor see a half-filled list). */
static union {
#define X(page, member, publish, cmd) __typeof__(((PmShared *)0)->member) member;
    PM_PAGES(X)
#undef X
} scratch;

/* The pictures of the U.M.N. text being read, whenever that is another one: the background's tile first */
static int umn_sent;
static void send_pictures(void)
{
    const PmUmnDoc *d = &sh->umn.doc;
    const void *file[PM_UMN_IMAGES];
    int size[PM_UMN_IMAGES], n = 0;

    if (d->serial == umn_sent)
        return;
    umn_sent = d->serial;
    for (int i = -1; d->kind && i < d->images; i++, n++)
        file[n] = pm_umn_image(i, &size[n]);
    xsg_gpu_ui_doc((uint32_t)umn_sent, n, file, size);
}

static void publish(int only) /* a page, or -1: every one the screen shows */
{
#define X(page, member, publish_fn, cmd)                                                                                       \
    if (page_used(page) && (only < 0 || only == page)) {                                                                       \
        memset(&scratch.member, 0, sizeof scratch.member);                                                                     \
        publish_fn(&scratch.member);                                                                                           \
        if (memcmp(&sh->member, &scratch.member, sizeof scratch.member)) { /* unchanged: the UI keeps its copy */              \
            lock_page(page);                                                                                                   \
            memcpy(&sh->member, &scratch.member, sizeof scratch.member);                                                       \
            unlock_page(page);                                                                                                 \
        }                                                                                                                      \
    }
    PM_PAGES(X)
#undef X
    if (page_used(PM_PAGE_UMN) && (only < 0 || only == PM_PAGE_UMN))
        send_pictures();
}

static void publish_core(int screen, int arg, int opening)
{
    lock_page(PM_PAGE_CORE);
    sh->core.screen = screen;
    sh->core.arg = arg;
    sh->core.vblank = xsg_frame;
    if (opening)
        sh->core.opened++;
    unlock_page(PM_PAGE_CORE);
}

/* The top menu's own lock on a page (the story): its row there, or -1 */
static int top_row(int op)
{
    switch (op / 100) {
    case PM_PAGE_AGWS: return PM_TOP_AGWS;
    case PM_PAGE_CHARS: return op == PM_CHARS_MOVE || op == PM_CHARS_SWAP ? PM_TOP_FORMATION : PM_TOP_CHARS;
    case PM_PAGE_ETHER: return PM_TOP_ETHER;
    case PM_PAGE_TECH: return PM_TOP_TECH;
    case PM_PAGE_SKILLS: return PM_TOP_SKILLS;
    default: return -1; /* items and options are never locked; the U.M.N. checks its own */
    }
}

static int run_cmd(const PmCmd *c, PmReply *r)
{
    const int page = c->op / 100;
    const char *why;

    if (page == PM_PAGE_CORE) {
        switch (c->op) {
        case PM_CORE_CLOSE:
            if (page_used(PM_PAGE_UMN) && pm_umn_must_stay(r)) /* a mail that has to be answered first */
                return r->code;
            close_asked = 1;
            return PM_OK;
        case PM_CORE_SFX: xglSoundEffectNormalID(c->arg[0], 0); return PM_OK;
        case PM_CORE_REFRESH: return PM_OK;
        case PM_CORE_TITLE:
            if (!xsg_pm_ask_title())
                return pm_deny(r, "This is the title screen.");
            close_asked = 1;
            return PM_OK;
        }
        return pm_bad(r, "core op");
    }
    if (page <= 0 || page >= PM_PAGE_COUNT || !page_used(page))
        return pm_bad(r, "a page that is not open");
    if (open_screen == PM_SCREEN_SHOP && page == PM_PAGE_ITEMS)
        return pm_bad(r, "items are not used in a shop");
    if (open_screen == PM_SCREEN_CAMP && top_row(c->op) >= 0 && (why = pm_top_locked(top_row(c->op))) != 0)
        return pm_deny(r, "%s", why);
    switch (page) {
#define X(p, member, publish_fn, cmd)                                                                                          \
    case p: return cmd(c, r);
        PM_PAGES(X)
#undef X
    }
    return pm_bad(r, "page");
}

/* Previews change nothing: the snapshot stands */
static int reads_only(const PmCmd *c)
{
    switch (c->op) {
    case PM_CORE_SFX:
    case PM_ITEMS_PREVIEW:
    case PM_CHARS_PREVIEW_EQUIP:
    case PM_CHARS_PREVIEW_UPGRADE:
    case PM_SHOP_PREVIEW: return 1;
    default: break;
    }
    if (c->op / 100 == PM_PAGE_ETHER)
        return c->arg[PM_ETHER_ARG_TRY] == 1;
    if (c->op == PM_ITEMS_HEAL)
        return c->arg[0] == 1;
    return c->op >= PM_AGWS_PREVIEW_EQUIP_WEAPON && c->op <= PM_AGWS_PREVIEW_SET_PILOT;
}

/* The commands the UI wrote since the last vblank, in order. */
static void run_cmds(void)
{
    unsigned seq;

    while (!close_asked && (seq = sh->cmd_r + 1) - 1 != __atomic_load_n(&sh->cmd_w, __ATOMIC_ACQUIRE)) {
        PmCmd c = sh->cmd[(seq - 1) % PM_RING];
        PmReply *r = &sh->rep[(seq - 1) % PM_RING];
        if (c.op / 100 == PM_PAGE_SAVE && pm_save_busy()) /* a save of the field's is being written: next vblank */
            break;
        memset(r, 0, sizeof *r);
        r->seq = seq;
        r->code = run_cmd(&c, r);
        if (c.op == PM_SAVE_WRITE && r->code == PM_OK && open_screen == PM_SCREEN_SAVE)
            snprintf(last_words, sizeof last_words, "%s", _("Saved."));
        if (c.op == PM_SAVE_LOAD && r->code == PM_OK) { /* from the title: start it; in the game: back to the title, which does */
            load_done = close_asked = 1;
            snprintf(last_words, sizeof last_words, "%s", r->msg);
        }
        if ((c.op == PM_THEATER_PLAY || c.op == PM_NEWGAME_START || c.op == PM_NEWGAME_OFFER) && r->code == PM_OK)
            close_asked = 1;
        if (!load_done && !reads_only(&c) && r->code != PM_BAD)
            publish(-1); /* before the answer: the UI that sees the reply sees the new state */
        __atomic_store_n(&sh->cmd_r, seq, __ATOMIC_RELEASE);
        if (mini_game_no || UmnSimulationNo) /* a passport, an area to revisit: the menu ends here */
            break;
    }
}

int xsg_pm_on(void)
{
    extern int xsg_ui_modern(void); /* gpu_client.cpp: [display] ui = modern, and xsg-gpu is there to draw it */
    if (!xsg_ui_modern())
        return 0;
    sh = xsg_gpu_pm_base();
    return sh != 0;
}

/* Shown by the UI whatever is open (a toast) */
static void notice(int code, const char *text)
{
    lock_page(PM_PAGE_CORE);
    snprintf(sh->core.notice_text, sizeof sh->core.notice_text, "%s", text);
    sh->core.notice_code = code;
    sh->core.notice++;
    unlock_page(PM_PAGE_CORE);
}

/* The same from elsewhere in the runtime (mods_models.c: a mod's model being made) */
void xsg_pm_notice(const char *text)
{
    if (xsg_pm_on())
        notice(PM_OK, text);
}

/* ---- saves in the field ------------------------------------------------------------------------- */

static unsigned field_frame; /* the vblank of the game loop's last turn */
static int quick_begun;      /* the command at cmd_r is a quicksave that is being written */
static int cheats_on;        /* a game started with a cheat switched on: say so once */
static int lost_save;        /* the graphics card was lost three times in a minute: 1 a quicksave is due, 2 it is being written */

static void answer(PmReply *r)
{
    const unsigned seq = sh->cmd_r + 1;
    if (r->code != PM_BAD)
        notice(r->code, r->msg);
    r->seq = seq;
    sh->rep[(seq - 1) % PM_RING] = *r;
    __atomic_store_n(&sh->cmd_r, seq, __ATOMIC_RELEASE);
}

/* The save that was being written while the game went on is done: its kind */
static int scene_saving;        /* what is being written is the scene autosave (xsg_pm_scene_start) */
static unsigned scene_at;       /* the vblank it began at: its picture is taken a moment into the scene */
static unsigned probe_at;       /* [debug] scene_probe: the vblank a scene began at, to log what plays a moment later */

static int field_saved(void)
{
    PmReply r;
    const int kind = pm_save_ended(&r);

    if (!kind)
        return 0;
    if (kind == PM_SAVE_AUTO && r.code == PM_OK && scene_saving) {  /* a word over a cutscene would only be in the way */
        scene_saving = 0;
        return kind;
    }
    scene_saving = 0;
    if (r.code == PM_OK)
        snprintf(r.msg, sizeof r.msg, "%s", kind == PM_SAVE_AUTO ? _("Autosaved.")
                 : lost_save == 2 ? _("Quicksaved, because the graphics card stopped working three times. F9 loads it.") : _("Quicksaved."));
    if (kind == PM_SAVE_QUICKSAVE)
        lost_save = 0;
    if (kind == PM_SAVE_QUICKSAVE && quick_begun)
        answer(&r);
    else
        notice(r.code, r.msg);
    quick_begun = 0;
    return kind;
}

static PmSavePicture field_picture(void)
{
    PmSavePicture p = {xsg_gpu_thumb_take, 0, THUMB_W, THUMB_H};
    p.seq = xsg_gpu_thumb_ask(THUMB_W, THUMB_H);
    return p;
}

/* F5 and F9, with no menu open.  in_field: in the game loop, where a save can be made if the game allows it; else
   the game is in a battle, a movie, a room change or a mini-game, or at the title. */
static void quick_heal(const PmCmd *c, PmReply *r, int in_field)
{
    char used[PM_MSG];

    /* where a quicksave may be made the party is the player's: no fight, no event, no menu, nothing loading */
    if (!in_field || !pm_save_safe(0, NULL, 0, NULL)) {
        pm_deny(r, xsg_in_game ? N_("You cannot heal right now.") : N_("There is no game in progress."));
    } else if (pm_items_cmd(c, r) == PM_OK) {
        snprintf(used, sizeof used, "%s", r->msg);
        TF(r->msg, sizeof r->msg, r->val[2] ? N_("Used %s. Somebody is still hurt.") : N_("Party healed: %s."), used);
        xglSoundEffectNormalID(PM_SFX_OK, 0);
        return;
    }
    xglSoundEffectNormalID(PM_SFX_DENY, 0);
}

static void quick_keys(int in_field)
{
    PmReply r;

    while (!quick_begun && sh->cmd_r != __atomic_load_n(&sh->cmd_w, __ATOMIC_ACQUIRE)) {
        const PmCmd c = sh->cmd[sh->cmd_r % PM_RING];
        memset(&r, 0, sizeof r);
        r.code = PM_BAD;
        if (c.op == PM_SAVE_QUICK && !xsg_in_game) {
            pm_deny(&r, "There is no game in progress to save.");
        } else if (c.op == PM_SAVE_QUICK && !in_field) {
            if (pm_save_safe(0, r.msg, sizeof r.msg, 0))
                snprintf(r.msg, sizeof r.msg, "%s", _("You cannot save right now."));
            r.code = PM_DENIED;
        } else if (c.op == PM_SAVE_QUICK) {
            if (pm_save_busy()) /* an autosave: next */
                return;
            if (pm_save_safe(0, r.msg, sizeof r.msg, 0)) {
                const PmSavePicture p = field_picture();
                if (pm_save_quick(&r, &p) == PM_OK) { /* answered when it is on the disk */
                    quick_begun = 1;
                    return;
                }
            } else {
                r.code = PM_DENIED;
                xglSoundEffectNormalID(PM_SFX_DENY, 0);
            }
        } else if (c.op == PM_SAVE_LOAD && !xsg_in_game) {
            pm_deny(&r, "Choose Continue to load a save.");
        } else if (c.op == PM_SAVE_LOAD && (LOOP_FLAGS & 0x04000000)) {
            pm_deny(&r, "You cannot load during a mini-game."); /* they do not know the soft reset */
        } else if (c.op == PM_SAVE_LOAD) {
            pm_save_cmd(&c, &r);
            if (r.code == PM_OK && !r.msg[0])
                snprintf(r.msg, sizeof r.msg, "%s", _("Loading…"));
        } else if (c.op == PM_ITEMS_HEAL) {
            quick_heal(&c, &r, in_field);
        }
        answer(&r);
    }
}

/* A scene is jumped to (runtime.c jump_sub), its resources read and its script not yet run: the scene autosave.
   keep_music: it goes on with the room's music, which a loaded scene save has to start again. */
void xsg_pm_scene_start(unsigned id, int keep_music)
{
    PmReply r;
    int rc;

    pm_save_scene_jumped();
    keep_music |= pm_scene_music_again();
    if (!xsg_pm_on() || !xsg_in_game)
        return;
    const PmSavePicture p = {xsg_gpu_thumb_take, 0, THUMB_W, THUMB_H};
    if (xsg_cfg_on("debug.scene_probe"))
        rc = pm_save_probe(&r, &p, id, keep_music), probe_at = xsg_frame;
    else if ((id & 0xF0000000u) == 0x10000000u && xsg_cfg_on("game.autosave_scenes"))
        rc = pm_save_scene(&r, &p, keep_music);
    else
        return;
    if (rc == PM_OK)
        scene_saving = 1, scene_at = xsg_frame;
    else
        xsg_logf("[save] scene autosave: %s\n", r.msg);
}

/* Every frame of the game loop, whatever its mode (game.c Game): autosaves, and the quicksave keys. */
void xsg_pm_field_tick(void)
{
    PmReply r;
    const int fresh = !xsg_in_game;

    if (xsg_cheats_game())
        cheats_on = 1;
    xsg_in_game = 1;
    xsg_book_tick();
    if (!xsg_pm_on())
        return;
    pm_log_tick(&sh->loghud, fresh);
    if (cheats_on) {    /* the switches are settings, not the save's: one word, so no clean game gets the mark unawares */
        cheats_on = 0;
        notice(PM_OK, _("Cheats are on (Settings, Cheats): saves of this game will carry the cheats mark."));
    }
    field_frame = xsg_frame;
    pm_theater_tick();
    pm_newgame_tick();
    if (probe_at && (xsg_frame - probe_at == 90 || xsg_frame - probe_at >= 600)) {
        if (xsg_frame - probe_at >= 600)
            probe_at = 0;
        pm_scene_music_log(*(const unsigned *)(GameLoopState + 0x18));
    }
    if (scene_saving && scene_at && xsg_frame - scene_at >= 90) {
        scene_at = 0;
        pm_save_scene_picture(xsg_gpu_thumb_ask(THUMB_W, THUMB_H));
    }
    field_saved();
    if (pm_resume_tick(r.msg, sizeof r.msg))
        notice(PM_OK, r.msg);
    if (pm_save_tick()) {
        const PmSavePicture p = field_picture();
        if (pm_save_auto(&r, &p) != PM_OK)
            xsg_logf("[save] autosave: %s\n", r.msg);
    }
    if (pm_progress_hint(r.msg, sizeof r.msg))
        notice(PM_OK, r.msg);
    if (lost_save == 1 && !quick_begun && !pm_save_busy() && pm_save_safe(0, NULL, 0, NULL)) {
        const PmSavePicture p = field_picture();
        if (pm_save_quick(&r, &p) == PM_OK)
            lost_save = 2;
        else
            lost_save = 0, notice(r.code, r.msg);
    }
    quick_keys(1);
}

/* The portraits' texture page as it was sent (xsg_pm_portraits) */
static unsigned char portraits[0x40800] __attribute__((aligned(64)));
static int portraits_size;

/* A new xsg-gpu, after a lost graphics card (gpu_client.cpp Relaunch): it is sent again what goes once, and the player is told */
static void renderer_new(void)
{
    static unsigned life;

    if (xsg_gpu_life() == life)
        return;
    life = xsg_gpu_life();
    if (portraits_size > 0)
        xsg_gpu_ui_file(portraits, (unsigned)portraits_size);
    umn_sent = -1;
    if (xsg_gpu_restart_note()) {
        notice(PM_DENIED, _(xsg_gpu_restart_note()));   /* (marked in gpu_client.cpp) */
    } else if (xsg_gpu_lost_minute() >= 3 && xsg_in_game) {
        lost_save = 1;
        notice(PM_DENIED, _("The graphics card stopped working three times in a minute. The game makes a quicksave as soon as it can."));
    } else {
        notice(PM_DENIED, _("The graphics card stopped working. The game started it again and goes on."));
    }
}

/* Every vblank (kernel.c): the same where the game loop does not come round.  Nothing is half done then: every
   thread of the game waits. */
void xsg_pm_vblank(void)
{
    if (sh)
        renderer_new();
    if (!sh || open_screen || xsg_frame - field_frame < 6)
        return;
    pm_log_still(&sh->loghud);
    field_saved();
    quick_keys(0);
}

/* The portraits' texture page, once per run: the HUD's too, so the title asks for it (ov02/title.c) */
void xsg_pm_portraits(void)
{
    unsigned char *const xtx = portraits;
    static int page_sent;
    int n;

    if (page_sent)
        return;
    page_sent = 1;
    while (xglCdSync())
        xglSleep();
    n = xglCdGetFileSize("data\\endou\\menu01.xtx");
    if (n > 0 && n <= (int)sizeof portraits && xglCdReadFile("data\\endou\\menu01.xtx", xtx, 0, 1) > 0)
        xsg_gpu_ui_file(xtx, (unsigned)(portraits_size = n));
    else
        xsg_logf("[pm] no portraits: data\\endou\\menu01.xtx, %d bytes\n", n);
}

/* 0: the screen has nothing to show (a shop that could not be read) */
static int open_pages(int screen, int arg)
{
    while (xglCdSync()) /* the pages' small tables are read synchronously: let a pending async read finish */
        xglSleep();
    MenuScenarioNo = MenuScenarioNoGet(); /* the shared rule functions read it (MainMenu set it) */
    xsg_pm_portraits();
    if (screen == PM_SCREEN_CAMP) {
        pm_items_open();
        pm_ether_open();
        pm_tech_open();
        pm_skills_open();
        pm_chars_open();
        pm_options_open();
        pm_umn_open();
        pm_progress_open();
    } else if (screen == PM_SCREEN_MAIL) {
        pm_umn_open_event(arg);
    } else if (screen == PM_SCREEN_THEATER) {
        pm_theater_open();
        pm_music_open();
    } else if (screen == PM_SCREEN_NEWGAME) {
        pm_newgame_open();
    } else if (screen == PM_SCREEN_SHOP) {
        pm_items_open();
        pm_chars_open();
        if (!pm_shop_open(arg)) {
            xsg_logf("[pm] shop %d could not be read from the disc\n", arg);
            return 0;
        }
    }
    if (page_used(PM_PAGE_SAVE)) {
        unsigned char *rgb = screen == PM_SCREEN_LOAD ? 0 : pm_save_thumb(THUMB_W, THUMB_H);
        if (rgb && !xsg_gpu_thumb(rgb, THUMB_W, THUMB_H)) /* the scene, before the menu covers it */
            pm_save_thumb(0, 0);
        pm_save_open();
    }
    return 1;
}

/* The loop.  Returns when the UI closes the menu or something chosen in it takes over. */
void xsg_pm_run(int screen, int arg)
{
    struct timespec t0, t1;
    unsigned last;

    field_saved();   /* one still being written is not waited for: the loop takes it in */
    quick_begun = 0; /* its key's command is dropped with the rest below; its result comes as a notice */
    xsg_gpu_backdrop();
    open_screen = screen;
    close_asked = load_done = 0;
    last_words[0] = 0;
    sh->cmd_r = sh->cmd_w; /* nothing left over from an earlier menu is run */
    if (!open_pages(screen, arg)) {
        open_screen = PM_SCREEN_NONE;
        return;
    }
    clock_gettime(CLOCK_MONOTONIC, &t0);
    publish(-1);
    clock_gettime(CLOCK_MONOTONIC, &t1);
    publish_core(screen, arg, 1);
    xsg_logf("[pm] vblank %u: screen %d open (%d), its snapshot took %ld us\n", xsg_frame, screen, arg,
             (long)(t1.tv_sec - t0.tv_sec) * 1000000 + (t1.tv_nsec - t0.tv_nsec) / 1000);
    last = xsg_frame;
    unsigned lang = xsg_lang_gen();
    while (!close_asked && !mini_game_no && !UmnSimulationNo && !xsg_pm_title_asked()) {
        if (field_saved() && page_used(PM_PAGE_SAVE))
            publish(PM_PAGE_SAVE);
        if (lang != xsg_lang_gen())   /* [display] language changed: the pages' words again */
            lang = xsg_lang_gen(), publish(-1);
        run_cmds();
        if (xsg_frame - last >= CLOCK_EVERY) {
            publish(PM_PAGE_OPTIONS);
            last = xsg_frame;
        }
        if (screen == PM_SCREEN_THEATER && pm_theater_work())
            publish(PM_PAGE_THEATER);
        if (screen == PM_SCREEN_THEATER && pm_music_work())
            publish(PM_PAGE_MUSIC);
        sh->core.vblank = xsg_frame;
        xglSleep();
    }
    if (screen == PM_SCREEN_SHOP)
        pm_shop_close();
    if (screen == PM_SCREEN_THEATER)
        pm_music_close();
    if (page_used(PM_PAGE_UMN)) {
        pm_umn_close();
        xsg_gpu_ui_doc(0, 0, 0, 0);
    }
    if (page_used(PM_PAGE_SAVE))
        pm_save_thumb(0, 0);
    publish_core(PM_SCREEN_NONE, 0, 0);
    open_screen = PM_SCREEN_NONE;
    xsg_logf("[pm] vblank %u: screen %d closed (mini-game %d, area %#x)\n", xsg_frame, screen, mini_game_no, UmnSimulationNo);
}

/* Another character walks the field now */
void xsg_pm_new_leader(void)
{
    LOOP_FLAGS |= 0x40;
    GameCfPlayerLoadResource(1);
    MenuGameDataPop();
    LOOP_FLAGS &= ~0x40u;
}

/* The main menu between a lost fight and the same one again (pm_fight.c): nothing in it can lead somewhere else. */
int pm_before_fight;
void xsg_pm_fight_menu(void)
{
    LOOP_FLAGS |= 0x04000000;
    mini_game_no = 0;
    UmnSimulationNo = 0;
    MenuDrillCall = 0;
    pm_before_fight = 1;
    notice(PM_OK, _("The fight starts when you close the menu."));
    xsg_pm_run(PM_SCREEN_CAMP, 0);
    pm_before_fight = 0;
    LOOP_FLAGS &= 0xfbffffffu;
}

/* MainMenu() (window_tex_load.c) while the native menu is on.  Returns 1 when the caller has to go on
   with a mini-game, as after the PS2 menu's loop. */
int xsg_pm_main_menu(void)
{
    const int leader = LEADER;

    LOOP_FLAGS |= 0x04000000;
    mini_game_no = 0;
    UmnSimulationNo = 0;
    MenuDrillCall = 0;
    MenuGameDataPush();
    xglSoundEffectNormalID(1, 0);
    xsg_pm_run(PM_SCREEN_CAMP, 0);
    if (mini_game_no == 15) /* the drill: a scene of its own, game.c jumps to it */
        MenuDrillCall = 1;
    else if (mini_game_no)
        return 1;
    if (LEADER != leader && !UmnSimulationNo)
        xsg_pm_new_leader();
    LOOP_FLAGS &= 0xfbffffffu;
    return 0;
}

/* MenuFileMain() (file.c): 0 a save point, 1 the title's Continue; game_over.c's story breaks come as 2, a lost game
   as 3.  Returns 1 when a save is in place and the title has to start it. */
int xsg_pm_file(int mode)
{
    static const unsigned char ctx[4] = {PM_SAVE_CTX_POINT, PM_SAVE_CTX_TITLE, PM_SAVE_CTX_BREAK, PM_SAVE_CTX_TITLE};

    pm_save_context(ctx[mode]);
    xsg_pm_run(mode & 1 ? PM_SCREEN_LOAD : PM_SCREEN_SAVE, mode);
    pm_save_context(PM_SAVE_CTX_NONE);
    if (last_words[0] && mode)
        notice(PM_OK, last_words);
    return load_done;
}

/* The newest save as the title found it: the title shows where and when it was made (hud.c xsg_hud_title) */
static PmSaveEntry newest;
static char newest_dir[PM_SAVE_DIR];

/* The title: does its cursor start on Continue? */
int xsg_pm_have_save(void)
{
    pm_save_context(PM_SAVE_CTX_TITLE);
    pm_save_open();
    memset(&scratch.save, 0, sizeof scratch.save);
    pm_save_publish(&scratch.save);
    pm_save_context(PM_SAVE_CTX_NONE);
    memset(&newest, 0, sizeof newest);
    for (int i = 0; i < scratch.save.n; i++)
        if (scratch.save.entries[i].id == scratch.save.newest_id)
            newest = scratch.save.entries[i];
    memcpy(newest_dir, scratch.save.dir, sizeof newest_dir);
    return scratch.save.newest_id != 0;
}

/* After xsg_pm_have_save: does the folder list anything, clear data too?  The title then says Continue, not
   Import save, as the list is where a New Game+ is started from. */
int xsg_pm_save_listed(void)
{
    return scratch.save.n != 0;
}

const PmSaveEntry *xsg_pm_newest(const char **dir)
{
    *dir = newest_dir;
    return newest.id ? &newest : NULL;
}

/* The top of Title(): a load asked for during the game comes back through here.  take: put it in place. */
int xsg_pm_pending_load(int take)
{
    return take ? pm_save_take_pending() : pm_save_pending();
}

/* MenuShopMain() (menu_shop.c).  The PS2 shop's frozen picture, model memory and reload are not needed. */
void xsg_pm_shop(int shop)
{
    LOOP_FLAGS |= 0x04000000;
    xglSoundEffectNormalID(1, 0);
    xsg_pm_run(PM_SCREEN_SHOP, shop);
    LOOP_FLAGS &= ~0x04000000u;
}

/* UmnMailMain() (window_tex_load.c): the story opens the mail box, on a new mail if there is one. */
void xsg_pm_mail(int newest)
{
    LOOP_FLAGS |= 0x04000000;
    xsg_pm_run(PM_SCREEN_MAIL, newest);
    LOOP_FLAGS &= ~0x04000000u;
}
