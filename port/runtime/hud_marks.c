/*
 * The buttons in the pictures of Xenocard (ov10) and the casino (ov11): their art and their logic stay, and where the
 * art shows a button of the PS2's pad, the player's own stands instead (hud_shared.h HudMarks, port/gpu/ui/marks.cpp).
 * The PORT_HOST blocks in src/ov10 and src/ov11 call in here once per frame.
 */
#include <string.h>

#include "hud_shared.h"
#include "xsg_rt.h"

extern HudShared *xsg_hud_shared(void);     /* hud.c */
extern void xsg_hud_put(HudHead *dst, const HudHead *src, unsigned size);
extern int xsg_ui_modern(void);

static HudMarks marks;
static int ground_now;

/* light: the picture's own brightness, 0..1 */
void xsg_marks_begin(float light)
{
    marks.n = marks.wide = 0;
    ground_now = 0;
    marks.players = 1;
    marks.light = light <= 0 ? 0 : light >= 1 ? 1000 : (int)(light * 1000);
}

void xsg_marks_two(void) { marks.players = 2; }
void xsg_marks_wide(void) { marks.wide = 1; }
void xsg_marks_ground(int grey) { ground_now = grey; }

static HudMark *mark(int kind, int x, int y, int w, int h, const char *text)
{
    HudMark *m;

    if (marks.n >= HUD_MARKS)
        return 0;
    m = &marks.m[marks.n++];
    memset(m, 0, sizeof *m);
    m->kind = kind;
    m->x = x, m->y = y, m->w = w, m->h = h;
    if (text)
        strncpy(m->text, text, sizeof m->text - 1);
    return m;
}

/* button 0: only the cover, for what the button's round leaves beside its label */
void xsg_mark_key(int x, int y, int w, int h, unsigned button, int grow)
{
    static const struct { unsigned short button; unsigned char glyph; } k[] = {
        {0x0020, 1}, {0x0040, 2}, {0x0080, 3}, {0x0010, 4}, {0x0004, 5}, {0x0008, 6}, {0x0001, 7}, {0x0002, 8}, {0x0800, 9}, {0x0100, 10},
        {0x1000, 11}, {0x4000, 12}, {0x8000, 13}, {0x2000, 14}};
    HudMark *m = mark(HUD_MARK_KEY, x, y, w, h, 0);
    unsigned i;

    if (!m)
        return;
    m->mask = button;
    m->grow = grow;
    m->ground = ground_now;
    for (i = 0; i < sizeof k / sizeof *k; i++)
        if (k[i].button == button)
            m->glyph = 0xE000 + k[i].glyph;     /* PM_GLYPH_* */
}
/* ground: how much of the picture it covers, 0..255 */
void xsg_mark_text(int x, int y, int w, int h, int ground, const char *text)
{
    HudMark *m = mark(HUD_MARK_TEXT, x, y, w, h, text);
    if (m)
        m->ground = ground;
}
void xsg_mark_panel(int x, int y, int w, int h, const char *title) { mark(HUD_MARK_PANEL, x, y, w, h, title); }
void xsg_mark_line(int x, int y, int w, int tab, const char *text) { mark(HUD_MARK_LINE, x, y, w, tab, text); }
/* What a button does now; a click on it presses `button` (0: only told) */
void xsg_mark_foot(const char *text, unsigned button)
{
    HudMark *m = mark(HUD_MARK_FOOT, 0, 0, 0, 0, text);
    if (m)
        m->mask = button;
}

void xsg_marks_end(void)
{
    HudShared *sh = xsg_hud_shared();

    /* with no marks it still goes out for a 2P match: the renderer gives the second pad to player 2 from it */
    if (sh && (marks.n || marks.players > 1) && xsg_ui_modern())
        xsg_hud_put(&sh->marks.h, &marks.h, sizeof marks);
}
