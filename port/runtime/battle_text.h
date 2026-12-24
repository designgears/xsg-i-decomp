/* The battle's messages, taken apart for the modern UI.  See battle_text.c. */
#ifndef XSG_BATTLE_TEXT_H
#define XSG_BATTLE_TEXT_H

enum { BT_PLAIN = 0, BT_SPEECH /* who says it */, BT_CHAPTER /* of the tutorial: a heading alone */ };
typedef struct {
    char title[64], note[40], text[512];
    int kind;               /* BT_*: what the title is */
} BattleText;

/* game: a message's text through pm_text(); page: one of the tutorial's, else a notice */
void xsg_battle_text(BattleText *t, const char *game, int page);
int xsg_text_letters(const char *s);

#endif
