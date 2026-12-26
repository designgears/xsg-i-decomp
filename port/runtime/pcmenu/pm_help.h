/*
 * The native PC menu: the Help page's part of the game, the battle tutorial's own pages, read again.
 *
 * The tutorial is said in two fights by their enemies' scripts (yamamoto\think\think001.bin: turns, attacks, the
 * sub-menu, Boost, the event slot, the points; think004.bin: the A.G.W.S.), as cmdMsg commands: a heading shown for a
 * while, then the pages, each waiting for a button (cmd.c cmdMsg: its count 0).  They are read from the disc once and
 * taken apart as the battle shows them (battle_text.c), so the page shows the game's words and no text of the
 * repository's.  The rest of the Help page is the UI's own (port/gpu/pcui/help_text.h).
 */
#ifndef XSG_PM_HELP_H
#define XSG_PM_HELP_H

#include "pm.h"

#define PM_HELP_PAGES 64
#define PM_HELP_SECTIONS 12

typedef struct {
    char title[64];             /* its heading ("" before the file's first heading) */
    int32_t fight;              /* 0 the first fight's (think001), 1 the A.G.W.S.'s (think004) */
    int32_t first, n;           /* its pages */
} PmHelpSection;

typedef struct {
    char title[64], note[40], text[512];    /* as battle_text.h BattleText: UTF-8, the buttons as PM_GLYPH_* */
} PmHelpPage;

typedef struct {
    int32_t ready;              /* read: 1; the disc has no such files: -1 */
    int32_t n_sections, n_pages;
    PmHelpSection section[PM_HELP_SECTIONS];
    PmHelpPage page[PM_HELP_PAGES];
} PmHelp;

/* It has no ops. */
void pm_help_publish(PmHelp *out);
int pm_help_cmd(const PmCmd *c, PmReply *r);

#endif
