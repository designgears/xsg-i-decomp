/*
 * The card game's table for the modern UI (hud_shared.h HudXenocard, port/gpu/ui/xenocard.cpp): src/ov10/xsg_card_hud.c
 * says what is on it once per frame, xsg-gpu draws it and asks for the cards' pictures it shows (HudShared.xeno_want).
 */
#include "hud_shared.h"

extern HudShared *xsg_hud_shared(void);     /* hud.c */
extern void xsg_hud_put(HudHead *dst, const HudHead *src, unsigned size);
extern int xsg_ui_modern(void);

static uint32_t sent[(HUD_XC_CARDS + 31) / 32];   /* the pictures sent and not let go since */

void xsg_xeno_put(HudXenocard *x)
{
    HudShared *sh = xsg_hud_shared();

    if (sh && xsg_ui_modern())
        xsg_hud_put(&sh->xeno.h, &x->h, sizeof *x);
}

/* xsg-gpu wants card `card`'s picture and has not been sent it; a picture it let go is forgotten here, so that asking
   again sends it again */
int xsg_xeno_wants(int card)
{
    HudShared *sh = xsg_hud_shared();
    uint32_t want, bit;

    if (!sh || card < 0 || card >= HUD_XC_CARDS)
        return 0;
    want = __atomic_load_n(&sh->xeno_want[card >> 5], __ATOMIC_ACQUIRE);
    bit = 1u << (card & 31);
    if (!(want & bit))
        sent[card >> 5] &= ~bit;
    return (want & bit) && !(sent[card >> 5] & bit);
}

void xsg_xeno_sent(int card)
{
    if (card >= 0 && card < HUD_XC_CARDS)
        sent[card >> 5] |= 1u << (card & 31);
}

/* The card whose text xsg-gpu wants, -1 none */
int xsg_xeno_read(void)
{
    HudShared *sh = xsg_hud_shared();

    return sh ? __atomic_load_n(&sh->xeno_read, __ATOMIC_ACQUIRE) : -1;
}
