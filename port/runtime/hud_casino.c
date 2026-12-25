/*
 * The casino's games for the modern UI (hud_shared.h HudPoker, port/gpu/ui/poker.cpp): the PORT_HOST blocks of
 * src/ov11/mini_g.c say what is on the table once per frame, xsg-gpu draws it.  The rules, the sounds and the
 * pictures stay the game's.
 */
#include "hud_shared.h"

extern HudShared *xsg_hud_shared(void);     /* hud.c */
extern void xsg_hud_put(HudHead *dst, const HudHead *src, unsigned size);
extern int xsg_ui_modern(void);

void xsg_poker_put(HudPoker *p)
{
    HudShared *sh = xsg_hud_shared();

    if (sh && xsg_ui_modern())
        xsg_hud_put(&sh->poker.h, &p->h, sizeof *p);
}

/* xsg-gpu wants the pictures (again): once per request */
int xsg_casino_art_asked(void)
{
    static unsigned seen;
    HudShared *sh = xsg_hud_shared();
    unsigned now;

    if (!sh || !xsg_ui_modern())
        return 0;
    now = __atomic_load_n(&sh->casino_art, __ATOMIC_ACQUIRE);
    if (now == seen)
        return 0;
    seen = now;
    return 1;
}
