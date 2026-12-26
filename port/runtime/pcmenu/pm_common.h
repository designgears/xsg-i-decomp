/* The native PC menu, game side: helpers shared by the pages (pm.h is the contract). */
#ifndef XSG_PM_COMMON_H
#define XSG_PM_COMMON_H

#include <stdio.h>
#include <string.h>

#include "pm.h"
#include "../xsg_lang.h"

/* Game text (EUC pairs, 0xD1xx symbols, 0x19 style codes, 0x1E inline icons) -> UTF-8 (pm.h).  Always
   terminates; NULL gives "".  Never copy a game string into a snapshot any other way. */
void pm_text(char *dst, int size, const char *game);
/* pm_text of a name of a kind ("item", "enemy", ... as xsg_text.py names.po has them): a mod's name for it is
   taken before any other kind's; 1 when a mod renamed it.  pm_text takes the first kind that has it. */
int pm_text_as(char *dst, int size, const char *game, const char *kind);
unsigned pm_font_glyph(int i);  /* character i of the game's own font page (0xD0C1 is 0), as Unicode */

/* Name / description of a packed id (PM_PACK), by the game's MenuTextGet: it hides what the story hides
   (stolen equipment, the M.W.S. before Shion has it, Ziggy's name). */
void pm_name(char *dst, int size, int packed);
void pm_desc(char *dst, int size, int packed);
/* The abbreviations the game's small windows needed, written out: "Phys Def" is "Physical defense", "F-type" "Fire-type" */
void pm_words(char *s, int size);
/* A place of savemap.bin, "ShionRm.", as the game writes it out elsewhere; s is PM_NAME long.  Others stay as they are. */
void pm_place(char *s);
/* The escapes of a key item's name or description, in place (pm_items.c) */
void pm_key_text(char *s);
int pm_look(int packed);                    /* PM_LOOK_* */

/* How many of a packed id the party owns (MenuBoxChk). */
int pm_owned(int packed);

/* return pm_deny(r, "No one needs healing.");  The text is translated (TF, xsg_lang.h): xsg_lang.py collects it. */
int pm_deny(PmReply *r, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
int pm_bad(PmReply *r, const char *what);   /* logged; the UI has a bug */

extern int pm_before_fight;     /* the menu is open before a lost fight starts again (pm_core.c) */

#endif
