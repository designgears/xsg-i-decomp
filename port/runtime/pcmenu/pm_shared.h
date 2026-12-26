/*
 * The native PC menu: the block both processes map (gpu_ipc.h XSG_GPU_PM_OFF).  See pm.h.
 *
 * Commands: the UI fills cmd[(seq - 1) % PM_RING] and stores cmd_w = seq; the game runs them in order,
 * republishes what they changed, fills rep[] at the same index and stores cmd_r = seq.  So once cmd_r >= seq
 * the reply is there and the snapshot already shows the result.
 *
 * Snapshot: one seqlock per page (seq[page] odd while the game writes that page).
 *
 * With no menu open three of them are run, PM_SAVE_QUICK, PM_SAVE_LOAD (the quicksave keys) and PM_ITEMS_HEAL (the
 * quick heal's), and answered with a notice; the quicksave's when it is on the disk.
 */
#ifndef XSG_PM_SHARED_H
#define XSG_PM_SHARED_H

#include "pm.h"
#include "pm_agws.h"
#include "pm_book.h"
#include "pm_chars.h"
#include "pm_cheats.h"
#include "pm_ether.h"
#include "pm_help.h"
#include "pm_items.h"
#include "pm_log.h"
#include "pm_newgame.h"
#include "pm_mix.h"
#include "pm_music.h"
#include "pm_options.h"
#include "pm_progress.h"
#include "pm_save.h"
#include "pm_shop.h"
#include "pm_skills.h"
#include "pm_tech.h"
#include "pm_theater.h"
#include "pm_umn.h"

#define PM_RING 32u

typedef struct {
    int32_t screen;             /* PM_SCREEN_*: what is open; NONE: no native menu */
    int32_t arg;                /* PM_SCREEN_SHOP: the shop number */
    uint32_t opened;            /* counts openings: a new value is a new menu */
    uint32_t vblank;            /* of the last publish */
    uint32_t notice;            /* counts notices: a new value is a new one, shown over the game or the menu */
    int32_t notice_code;        /* PM_OK / PM_DENIED */
    char notice_text[PM_MSG];   /* "Game saved.", "You cannot save during an event." */
} PmCore;

typedef struct {
    volatile uint32_t cmd_w;    /* the UI's: the last command written */
    volatile uint32_t cmd_r;    /* the game's: the last command answered */
    volatile uint32_t seq[PM_PAGE_COUNT];
    PmCmd cmd[PM_RING];
    PmReply rep[PM_RING];

    PmCore core;
    PmItems items;
    PmEther ether;
    PmTech tech;
    PmSkills skills;
    PmChars chars;
    PmAgws agws;
    PmOptions options;
    PmShop shop;
    PmSave save;
    PmUmn umn;
    PmTheater theater;
    PmProgress progress;
    PmLog log;
    PmLogHud loghud;            /* over the field, not a page: pm_log.h */
    PmCheats cheats;
    PmNewGame newgame;
    PmBook book;                /* shown in the Progress page */
    PmMix mix;
    PmMusic music;
    PmHelp help;                /* the Help page's: the battle tutorial's pages, from the disc */
} PmShared;

/* The pages' game side, in PM_PAGE_* order: X(page, member, publish, cmd) */
#define PM_PAGES(X)                                                                                                            \
    X(PM_PAGE_ITEMS, items, pm_items_publish, pm_items_cmd)                                                                    \
    X(PM_PAGE_ETHER, ether, pm_ether_publish, pm_ether_cmd)                                                                    \
    X(PM_PAGE_TECH, tech, pm_tech_publish, pm_tech_cmd)                                                                        \
    X(PM_PAGE_SKILLS, skills, pm_skills_publish, pm_skills_cmd)                                                                \
    X(PM_PAGE_CHARS, chars, pm_chars_publish, pm_chars_cmd)                                                                    \
    X(PM_PAGE_AGWS, agws, pm_agws_publish, pm_agws_cmd)                                                                        \
    X(PM_PAGE_OPTIONS, options, pm_options_publish, pm_options_cmd)                                                            \
    X(PM_PAGE_SHOP, shop, pm_shop_publish, pm_shop_cmd)                                                                        \
    X(PM_PAGE_SAVE, save, pm_save_publish, pm_save_cmd)                                                                        \
    X(PM_PAGE_UMN, umn, pm_umn_publish, pm_umn_cmd)                                                                            \
    X(PM_PAGE_THEATER, theater, pm_theater_publish, pm_theater_cmd)                                                            \
    X(PM_PAGE_PROGRESS, progress, pm_progress_publish, pm_progress_cmd)                                                    \
    X(PM_PAGE_LOG, log, pm_log_publish, pm_log_cmd) \
    X(PM_PAGE_CHEATS, cheats, pm_cheats_publish, pm_cheats_cmd) \
    X(PM_PAGE_NEWGAME, newgame, pm_newgame_publish, pm_newgame_cmd) \
    X(PM_PAGE_BOOK, book, pm_book_publish, pm_book_cmd) \
    X(PM_PAGE_MIX, mix, pm_mix_publish, pm_mix_cmd) \
    X(PM_PAGE_MUSIC, music, pm_music_publish, pm_music_cmd) \
    X(PM_PAGE_HELP, help, pm_help_publish, pm_help_cmd)

#endif
