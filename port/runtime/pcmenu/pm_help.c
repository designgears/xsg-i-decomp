/* The native PC menu: the battle tutorial's pages for the Help page.  See pm_help.h. */
#include "pm_help.h"

#include <stdlib.h>
#include <string.h>

#include "../battle_text.h"
#include "../xsg_mods_game.h"
#include "../xsg_rt.h"
#include "pm_common.h"

extern void xsg_hud_buttons(char *s);   /* hud.c: "the R1 Button" as the player's own */

enum { CMD_MSG = 33 };                  /* cmdMsg's place in cmdTbl (asm__data__ov01__cmd.data.s) */

static PmHelp help;                     /* read once: the files do not change */

/* heading: shown as the fight shows it, a notice (a chapter's name when it is one) */
static void add_page(const char *game, int fight, int heading)
{
    char all[512];
    BattleText t;

    pm_text(all, sizeof all, game);
    xsg_hud_buttons(all);
    xsg_battle_text(&t, all, !heading);
    if (t.kind == BT_CHAPTER || !help.n_sections || help.section[help.n_sections - 1].fight != fight) {
        if (help.n_sections == PM_HELP_SECTIONS)
            return;
        PmHelpSection *s = &help.section[help.n_sections++];
        s->fight = fight;
        s->first = help.n_pages;
        if (t.kind == BT_CHAPTER) {
            memcpy(s->title, t.title, sizeof s->title);
            return;
        }
    }
    if (help.n_pages == PM_HELP_PAGES)
        return;
    PmHelpPage *p = &help.page[help.n_pages++];
    memcpy(p->title, t.title, sizeof p->title);
    memcpy(p->note, t.note, sizeof p->note);
    memcpy(p->text, t.text, sizeof p->text);
    help.section[help.n_sections - 1].n++;
}

/* A think file's messages in their order.  A command is a 16-bit number, cmdMsg's followed by its text (to an even
   length) and a count: 0 a page that waits for a button, else the frames it stays (a heading, a notice in the fight). */
static void read_fight(const char *path, int fight)
{
    uint32_t size = 0;
    unsigned char *d = xsg_disc_file(path, &size);

    for (uint32_t at = 0; d && at + 4 <= size; at += 2) {
        if (d[at] != CMD_MSG || d[at + 1])
            continue;
        const char *s = (const char *)d + at + 2;
        const unsigned char *end = memchr(s, 0, size - at - 2);
        if (!end || end - (const unsigned char *)s < 4)
            continue;
        uint32_t next = (uint32_t)(end - d) + 1;
        next += next & 1;
        if (next + 2 > size)
            break;
        const int count = d[next] | d[next + 1] << 8;
        const int heading = s[0] == '\n' || s[0] == ' ';
        if (count == 0 || heading)
            add_page(s, fight, count != 0);
        at = next;
    }
    free(d);
}

void pm_help_publish(PmHelp *out)
{
    if (!help.ready) {
        read_fight("yamamoto\\think\\think001.bin", 0);
        read_fight("yamamoto\\think\\think004.bin", 1);
        help.ready = help.n_pages ? 1 : -1;
        xsg_logf("[pm] help: %d pages of the battle tutorial in %d sections\n", help.n_pages, help.n_sections);
    }
    *out = help;
}

int pm_help_cmd(const PmCmd *c, PmReply *r)
{
    (void)c;
    return pm_bad(r, "the help page has no commands");
}
