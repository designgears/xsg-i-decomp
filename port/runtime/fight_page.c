/*
 * A page of the fight's tutorial (e_battle_win_open.c, BW4) whose typing stands still.
 *
 * While a page types, every call of eBattleWinMain4 goes through eMessageMain, which counts one more character
 * (e_message.c, mode 35); the page is whole when its drawing reaches the end (flags 0x80).  On Windows the count was
 * seen to stop for good in cf9002, in the A.G.W.S. turn's "Guard" page at 70 characters, the window still open and
 * the game going on (t3box1, 2026-12-25, two runs of three; Linux on the same path types it out).  A page that is not
 * whole never turns, by a button or by [game] text_auto, and battleMsgEndChk holds the fight and the auto battle
 * (auto_fight.c calm) until it does: a still fight.  So such a page is shown whole, as a press of Circle shows it, and
 * a line in the log says how the message stood, to find the cause by.
 */
#include "xsg_rt.h"

extern int eMessageNextPage(void *message, int reset_page);

#define STILL 60                        /* calls (two seconds of a fight) with the count unchanged */

/* message: BW4's (flags, mode, +0x16 the characters so far); open: the window is up and its message went on */
void xsg_fight_page_watch(unsigned char *message, int open)
{
    static unsigned short was;
    static int still;
    const unsigned short typed = *(const unsigned short *)(message + 0x16);

    if (!open || !(message[0] & 0x10) || (message[0] & 0x80) || typed != was) {
        was = typed;
        still = 0;
        return;
    }
    if (++still < STILL)
        return;
    still = 0;
    xsg_logf("[fight] a page of the tutorial stood still at %u characters (mode %d, flags %#x): shown whole\n",
             typed, message[1], message[0]);
    eMessageNextPage(message, 0);
}
