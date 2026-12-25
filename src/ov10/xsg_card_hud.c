/*
 * PC port only: the card game's table for the modern UI (hud_shared.h HudXenocard, port/gpu/ui/xenocard.cpp).  Once a
 * frame CardMainProc hands its work here; this says what is on the table, xsg-gpu draws it.  The rules, the texts and
 * the cards' pictures stay the game's: the pictures go as they are on the disc, the texts as the game's font would
 * write them.
 */
#ifdef PORT_HOST
#include "port/ps2_types.h"
#include "common.h"
#include "cgp.h"
#include "port/runtime/hud_shared.h"
#include "port/runtime/xsg_mouse.h"
#include <string.h>

typedef struct CGPCursorPosition {   /* as cgp.c has it */
    s16 zone;
    s16 index;
    s16 cardId;
    s16 stackedCard;
} CGPCursorPosition;

extern void CGPCursor2Pos(CGPCursorPosition *position, CardGameWork *work);
extern s32 CardPlayYamaCnt(CardPlaySide *side);
extern s32 CardPlaySuteCnt(CardPlaySide *side);
extern s32 CardPlayHandCnt(CardHand *hand);
extern void xglSoundEffectNormalID(int sound, int flags);

/* The deck builder's two lists (card_play_sound1.h CardListWindow; card_deck_chk.c CsdList reads +2, +3 as the filters) */
typedef struct {
    s16 id, n;
} XsgListEntry;
typedef struct {
    s16 active;
    s8 typeFilter, attrFilter;
    s8 mode;
    u8 cursor;                      /* the row in view; 0x80: the other list has the cursor */
    s16 x, y, lineHeight, top, columns, rows, count;
    XsgListEntry entries[151];
} XsgListWindow;
extern XsgListWindow D_00A56F18;   /* the cards */
extern XsgListWindow D_00A57188;   /* the deck */
extern XsgListWindow D_00A573F8;   /* saving a deck: the cards of the slot under the cursor */
extern int ActiveCursol_0;
extern int ActiveCursol_2, ActiveCursol_4;   /* loading, saving a deck: the cursor is in the slot's cards */
extern char DeckListStr[][16];
extern unsigned int CardCntList(void *work, int id);
extern u8 D_00A57848[HUD_XC_PACK_KINDS];   /* the card packs' screen (card_view_proc.c CardOpenProc): packs of each kind */
extern s16 D_00A57860[HUD_XC_PILE];        /* ... the cards of the pack opened */
extern int D_00A578B0, D_00A578BC, D_00A578C0, D_00A578C4;   /* ... the kind chosen, cards, copies sold, card looked at */
extern char CardConvertNameLst[HUD_XC_PACK_KINDS][24];
typedef struct {                           /* card_disp.c CHPTitleList: the help index's two lists */
    s16 cursor;
    s8 flagA, flagB;
    u8 pad;
    s8 flagC;                              /* the row chosen */
    s16 x, y, rowHeight, scroll, step, count, limit;
} XsgHelpList;
extern XsgHelpList D_00A578C8, D_00A57B38;
extern void CHPTitleInitSub(XsgHelpList *list, int category);
extern s8 SkipStartList[HUD_XC_HELP_CATS];
extern u8 SkipPageLst[HUD_XC_HELP_CATS][HUD_XC_HELP_TOPICS];
extern const u8 TitleMaxList[HUD_XC_HELP_CATS];
extern s8 PageStatusLst[][3];
extern u8 *CardHelpTxtLst[];
extern u8 *CardTitleTxtLst[];
extern char *CardSkipTitleTxtLst[];
extern char *CardBookMarkTxtLst[];
extern int tutopage;
extern char *tutoxtx_tbl[];
extern s16 ModeExit_4;
extern int D_00A57668[], D_00A57728, D_00A57740[];   /* the tournament's opponents and round; an exhibition's */
extern char *EnemyDeckListStr[];
extern s16 MenuNo_1, SubNo_2;   /* the main menu's cursor: its row, the open submenu's (-1 none) */
extern s16 Message_6;
extern char *CardErrorList[];
extern u8 TypeMaskLst[];
extern u8 AttriMaskLst[];
extern s32 CardGetDeckAllCnt(void *deck);
extern void xsg_xeno_put(HudXenocard *x);
extern int xsg_xeno_wants(int card);
extern int xsg_xeno_read(void);
extern void xsg_xeno_sent(int card);
extern void xsg_xtx_stack(int id, const void *xtx, unsigned long long tex0, const short (*rect)[4], int n);
extern unsigned pm_font_glyph(int i);
extern int xsg_ui_modern(void);
extern void pm_text(char *dst, int size, const char *game);
extern void xsg_hud_buttons(char *s);
extern unsigned char xglFontGetSPcodeSize(unsigned char code, unsigned char *text);
extern char *CardPlayTMessList[];
extern char D_00A4C790[], D_00A4C798[], D_00A4C7A8[], D_00A4C7B8[];   /* the match's menu: its rows */
extern char D_00A4C7D8[], D_00A4C7E8[], D_00A4C7F8[], D_00A4C808[];   /* ... its options' words */
extern char D_00A4C818[], D_00A4C830[], D_00A4C848[], D_00A4C858[];

#define CARD_RECORDS 0x01000010     /* CardDataLoad: the records, 0x24 bytes each, names and texts from 0x01000000 on */
#define CARD_TEXTURES 0x0100C000    /* CardGraphicLoad: an XTX a card, 0xBAB0 apart (card_fread.c CardDispCard) */
#define CARD_COUNT 0x94             /* CardDispCard draws no more */

static HudXenocard hud;

/* The match is on the table: the fases that run CardGameProc, at the steps that do: the match, and after it the
   steps that wait for a button and say the prize (card_play_sound1.c CardMainProc) */
static int xsgCardMatch(const CardGameWork *work)
{
    const int s = work->faseStep;

    return work->fase == 6 || (work->fase == 9 && (s == 4 || s == 5)) ||
           (work->fase == 10 && (s == 6 || s == 7 || s == 10 || s == 11 || s == 20 || s == 21)) ||
           (work->fase == 11 && s >= 6 && s <= 8);
}

static int xsgHex(int c)
{
    return c >= '0' && c <= '9' ? c - '0' : c >= 'A' && c <= 'F' ? c - 'A' + 10 : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
}

/* A button's name the help marks as a term (its "START " in colour, then "Button"): unmarked, so that it reads as the
   player's own button as the other names do */
static void xsgUnmarkButtons(char *s)
{
    char *on, *off, *q;

    for (on = strstr(s, "\x7f" "1"); on; on = strstr(on + 1, "\x7f" "1")) {
        off = strstr(on + 2, "\x7f" "0");
        if (!off || off - on > 10)
            continue;
        for (q = on + 2; q < off && ((*q >= 'A' && *q <= 'Z') || (*q >= '0' && *q <= '9')); q++)
            ;
        if (q == on + 2)
            continue;
        while (q < off && *q == ' ')
            q++;
        if (q != off || strncmp(off + 2 + strspn(off + 2, " "), "Button", 6))
            continue;
        memmove(off, off + 2, strlen(off + 2) + 1);
        memmove(on, on + 2, strlen(on + 2) + 1);
    }
}

/* A text of the game's own screens as pm_text writes it, but a run in a colour of its own (the help's terms) between
   0x7F '1' and 0x7F '0', and the cross button (the font's row 1 "x" in the card game's texts) as its glyph */
/* A button as pm_text writes it: U+E0xx, three bytes */
static int xsgIsButton(const char *s)
{
    return (unsigned char)s[0] == 0xee && (unsigned char)s[1] == 0x80 && s[2];
}

/* One look for every button a text names (the help's CONTROLS had four in its gold terms with "Button" after them and
   two plain): a coloured run of nothing but buttons is plain, "Button" after a button goes, and so does a space between
   a button and a colon ("<START>: Open menu.") */
static void xsgTidyButtons(char *s)
{
    char *p, *q;

    for (p = s; (p = strstr(p, "\x7f" "1")) != NULL;) {
        char *const e = strstr(p + 2, "\x7f" "0");
        int buttons = 0;
        if (!e)
            break;
        for (q = p + 2; q < e;) {
            if (*q == ' ')
                q++;
            else if (xsgIsButton(q))
                q += 3, buttons++;
            else
                break;
        }
        if (q == e && buttons) {
            memmove(e, e + 2, strlen(e + 2) + 1);
            memmove(p, p + 2, strlen(p + 2) + 1);
        } else {
            p += 2;
        }
    }
    for (p = s; *p; p++) {
        if (!xsgIsButton(p))
            continue;
        p += 3;                     /* just past it */
        for (q = p; *q == ' '; q++)
            ;
        if (!strncmp(q, "Button", 6) && !(q[6] >= 'a' && q[6] <= 'z')) {
            memmove(p, q + 6, strlen(q + 6) + 1);
            for (q = p; *q == ' '; q++)
                ;
        }
        if (*q == ':' && q > p)
            memmove(p, q, strlen(q) + 1);
        p--;                        /* the loop's step: the byte after it is looked at next */
    }
}

static void xsgScreenText(char *out, int size, const char *game)
{
    char raw[1600];
    const unsigned char *p = (const unsigned char *)game;
    int n = 0;

    while (p && *p && n < (int)sizeof raw - 3) {
        const unsigned c = *p;
        if (c == 0x0b || c == 0x0c) {      /* the colour back to white, or one set: white is 0x80 0x80 0x80 */
            raw[n++] = 0x7f;
            raw[n++] = c == 0x0c && !(p[1] >= 0x80 && p[2] >= 0x80 && p[3] >= 0x80) ? '1' : '0';
            p += 1 + xglFontGetSPcodeSize((unsigned char)c, (unsigned char *)p);
        } else if (c == '\n') {
            raw[n++] = '\n';
            p++;
        } else if (c < 0x20) {
            p += 1 + xglFontGetSPcodeSize((unsigned char)c, (unsigned char *)p);
        } else if (c >= 0x80) {
            if (!p[1])
                break;
            if (c == 0xa1 && p[1] == 0xdf) {   /* pm_text's inline icon 0x1e is the cross */
                raw[n++] = 0x1e;
                raw[n++] = 0x1e;
            } else {
                raw[n++] = (char)c;
                raw[n++] = (char)p[1];
            }
            p += 2;
        } else if (c == '#' && p[1] == '#') {
            raw[n++] = '#';
            p += 2;
        } else if (c == '#' && xsgHex(p[1]) >= 0 && xsgHex(p[2]) >= 0) {
            /* the font's own page, "#82" its '#': "Card Pack #821" is "#1" on the screen (xgl_font.c xglFontAscii2Euc) */
            const int v = (xsgHex(p[1]) << 4) + xsgHex(p[2]) + 0x20, e = ((v / 0x5E) << 8) + v % 0x5E - 0x2F5F;
            raw[n++] = (char)(e >> 8 & 0xff);
            raw[n++] = (char)(e & 0xff);
            p += 3;
        } else {
            raw[n++] = (char)*p++;
        }
    }
    raw[n] = 0;
    pm_text(out, size, raw);
    xsgUnmarkButtons(out);
    xsg_hud_buttons(out);   /* "the SELECT Button": the player's own */
    xsgTidyButtons(out);
}

/* The match's menu (flowRequest 6): its rows, its options as they stand, the line that says what the cursor's does */
static const unsigned char xsgMenuBit[4] = {8, 4, 2, 0x10};   /* NewCMPGameModeExit: the save's flags each option toggles */

static void xsgCardMenu(CardGameWork *work)
{
    static char *const row[4] = {D_00A4C790, D_00A4C798, D_00A4C7A8, D_00A4C7B8};
    static char *const word[4][2] = {{D_00A4C7E8, D_00A4C7D8}, {D_00A4C808, D_00A4C7F8}, {D_00A4C818, D_00A4C830},
                                     {D_00A4C848, D_00A4C858}};
    HudXcMenu *m = &hud.menu;
    const int flags = work->save ? work->save->flags : 0;
    int i, k;

    m->item = work->command.exitMenuItem;
    m->option = work->command.exitMenuSub;
    for (i = 0; i < 4; i++) {
        const char *s = row[i];
        while (*s == ' ')
            s++;
        pm_text(m->row[i], sizeof m->row[i], s);
        m->second[i] = (flags & xsgMenuBit[i]) != 0;
        for (k = 0; k < 2; k++)
            pm_text(m->word[i][k], sizeof m->word[i][k], word[i][k]);
    }
    k = m->option >= 0 && m->option < 4 ? 75 + m->option : m->item >= 0 && m->item < 4 ? 70 + m->item : 0;
    xsgScreenText(m->guide, sizeof m->guide, k ? CardPlayTMessList[k] : "");
}

/* The mouse on the match's menu: a row (HUD_XC_MENU +) chosen, as the cursor on it and CIRCLE; an option's word
   (HUD_XC_OPTION + option * 2 +) that is not shown now toggles it the same way.  Only for the menu of pad 0's player. */
static void xsgCardMenuPick(CardGameWork *work)
{
    const XsgMouse *m = xsg_mouse();
    const int flags = work->save ? work->save->flags : 0;
    int i;

    xsg_mouse_capture();
    i = m->ui_index;
    if (work->menuPlayer != 0 || m->ui_kind != XSG_UI_XENOCARD ||
        !((i >= HUD_XC_MENU && i < HUD_XC_MENU + 4) || (i >= HUD_XC_OPTION && i < HUD_XC_OPTION + 8)))
        return;
    xsg_mouse_hot();
    if (!xsg_mouse_click(XSG_MB_LEFT))
        return;
    if (i < HUD_XC_OPTION) {
        work->command.exitMenuSub = -1;
        work->command.exitMenuItem = (s16)(i - HUD_XC_MENU);
    } else {
        i -= HUD_XC_OPTION;
        if (((flags & xsgMenuBit[i / 2]) != 0) == (i & 1))
            return;               /* it says that already */
        work->command.exitMenuSub = (s16)(i / 2);
    }
    xsg_mouse_tap(XSG_PAD_CIRCLE);
}

int xsgCardHudUp(void)
{
    return hud.screen != HUD_XC_NONE;
}

/* The board's cursor place under the pointer (cgp.c CGPCursorMove2; XSG_UI_XENOCARD zone * 16 + index): a click puts the
   cursor there and is CIRCLE, as a press would be on it; the pointer only over a card leaves the cursor (xsg-gpu lights
   the card and shows its text).  A click on a junk pile (HUD_XC_JUNK + side) opens it, as CIRCLE does with the cursor on
   it. */
int xsgCardHudPick(CardGameWork *work, int sel)
{
    const XsgMouse *m = xsg_mouse();
    int side;

    xsg_mouse_capture();
    if (m->ui_kind != XSG_UI_XENOCARD || m->ui_index < 0)
        return sel;
    side = m->ui_index - HUD_XC_JUNK;
    if (m->ui_index >= 160 && (side < 0 || side > 1))
        return sel;
    xsg_mouse_hot();
    if (!xsg_mouse_click(XSG_MB_LEFT))
        return sel;
    if (side == 0 || side == 1) {
        if (CardPlayJunkCnt((CardPlayHand *)(side ? &work->enemy : &work->player)) == 0)
            return sel;
        work->cursorMoveStep[side] = 1;   /* where the cursor goes on to it from the situation column */
        work->cursorZone = side ? 0 : 9;
        work->cursorIndex = side ? 0 : 3;
        xsg_mouse_tap(XSG_PAD_CIRCLE);
        return work->cursorZone * 16 + work->cursorIndex;
    }
    xsg_mouse_tap(XSG_PAD_CIRCLE);
    return m->ui_index;
}

/* Looking through a junk pile: a click on one of its cards (HUD_XC_JUNK_CARD + side * 64 + its place) looks at it */
static void xsgCardJunkPick(CardGameWork *work)
{
    const XsgMouse *m = xsg_mouse();
    int side, k;

    for (side = 0; side < 2; side++)
        if (work->cursorMoveStep[side] == 2)
            break;
    if (side == 2)
        return;
    xsg_mouse_capture();
    k = m->ui_index - HUD_XC_JUNK_CARD - side * 64;
    if (m->ui_kind != XSG_UI_XENOCARD || k < 0 || k >= CardPlayJunkCnt((CardPlayHand *)(side ? &work->enemy : &work->player)))
        return;
    xsg_mouse_hot();
    if (xsg_mouse_click(XSG_MB_LEFT) && work->unmodeled_5B5A[side] != k) {
        work->unmodeled_5B5A[side] = (u8)k;
        xglSoundEffectNormalID(3, 0);
    }
}

/* The hand strip shown this frame (card_fread.c): whose hand, its cards, the one chosen */
static int stripFresh, stripSide, stripAt, stripN;
static s16 stripCards[HUD_XC_HAND];

void xsgCardHudStrip(int side, const s16 *cards, int n, int sel)
{
    int i;

    stripFresh = 2;   /* the strip is drawn each frame it is up; the logic may run every other one */
    stripSide = side;
    stripAt = sel;
    stripN = n < HUD_XC_HAND ? n : HUD_XC_HAND;
    for (i = 0; i < stripN; i++)
        stripCards[i] = cards[i];
}

/* A row of a list put under the cursor, the list scrolled as the game scrolls it */
static void xsgListSelect(XsgListWindow *w, int k, int rows)
{
    int top = w->top;

    if (rows < 1)
        rows = 1;
    if (k < top)
        top = k;
    else if (k >= top + rows)
        top = k - rows + 1;
    w->top = (s16)top;
    w->cursor = (u8)((w->cursor & 0x80) | (k - top));
}

/* A list's window moved by n rows, the cursor kept on the same row of the window */
static void xsgListScroll(XsgListWindow *w, int n)
{
    int top = w->top + n, last = w->count - w->rows, at;

    if (top > last)
        top = last;
    if (top < 0)
        top = 0;
    at = w->cursor & 0x7f;
    if (top + at >= w->count)
        at = w->count - 1 - top;
    if (at < 0)
        at = 0;
    w->top = (s16)top;
    w->cursor = (u8)((w->cursor & 0x80) | at);
}

/* The mouse in the deck builder: a card of the list (HUD_XC_LIST + its row) added by a click, taken out again by a right
   click; a row of the deck (HUD_XC_DECK_ROW +) taken out by a click, its "+" (HUD_XC_DECK_ADD +) adds one more; the
   filters' tabs (HUD_XC_TYPE +, HUD_XC_ATTR +) chosen.  Each as the pad would: the cursor on it, then its button. */
static void xsgCardEditPick(CardGameWork *work)
{
    const XsgMouse *m = xsg_mouse();
    XsgListWindow *list = &D_00A56F18, *deck = &D_00A57188;
    int i, left, right;

    xsg_mouse_capture();
    if (ModeExit_4 || Message_6 || m->ui_kind != XSG_UI_XENOCARD)
        return;
    i = m->ui_index;
    if (!((i >= HUD_XC_LIST && i < HUD_XC_LIST + list->count) || (i >= HUD_XC_DECK_ROW && i < HUD_XC_DECK_ROW + deck->count) ||
          (i >= HUD_XC_DECK_ADD && i < HUD_XC_DECK_ADD + deck->count) || (i >= HUD_XC_TYPE && i < HUD_XC_TYPE + 4) ||
          (i >= HUD_XC_ATTR && i < HUD_XC_ATTR + 7) || (i >= HUD_XC_PAGE && i < HUD_XC_PAGE + 4)))
        return;
    if (m->wheel && i < HUD_XC_TYPE) {   /* the wheel over a pane scrolls it, three rows a notch, and moves no cursor */
        xsgListScroll(i < HUD_XC_DECK_ROW ? list : deck, -3 * m->wheel);
        xsg_mouse_claim_wheel();
    }
    xsg_mouse_hot();
    left = xsg_mouse_click(XSG_MB_LEFT);
    right = xsg_mouse_click(XSG_MB_RIGHT);
    if (!left && !right)
        return;
    if (i >= HUD_XC_PAGE) {
        XsgListWindow *w = i < HUD_XC_PAGE + 2 ? list : deck;
        xsgListScroll(w, (i & 1 ? 1 : -1) * (w->rows - 1));
        xglSoundEffectNormalID(3, 0);
        return;
    }
    if (i >= HUD_XC_TYPE && i < HUD_XC_ATTR + 7) {
        if (i < HUD_XC_TYPE + 4)
            list->typeFilter = (s8)(i - HUD_XC_TYPE);
        else
            list->attrFilter = (s8)(i - HUD_XC_ATTR);
        list->mode = 2;           /* CARD_ACTION_REFRESH, as L1 / R1 / L2 / R2 */
        xglSoundEffectNormalID(3, 0);
        return;
    }
    if (i < HUD_XC_DECK_ROW) {
        ActiveCursol_0 = 0;
        xsgListSelect(list, i - HUD_XC_LIST, list->rows);
        xsg_mouse_tap(right ? XSG_PAD_CROSS : XSG_PAD_CIRCLE);
        return;
    }
    ActiveCursol_0 = 1;
    i -= i >= HUD_XC_DECK_ADD ? HUD_XC_DECK_ADD - HUD_XC_DECK_ROW : 0;
    xsgListSelect(deck, i - HUD_XC_DECK_ROW, deck->columns > 1 && deck->columns < deck->rows ? deck->columns : deck->rows);
    xsg_mouse_tap(m->ui_index >= HUD_XC_DECK_ADD && left ? XSG_PAD_CIRCLE : XSG_PAD_CROSS);
}

/* Where the game has a deck chosen (card_play_sound1.c CardMainProc: the steps that run CardLoadDeckProc or
   CardSaveDeckProc): 1 to load one, 2 the slot to save the deck built in, 0 neither */
static int xsgCardSlotsUp(const CardGameWork *work)
{
    const int s = work->faseStep;

    if (work->fase == 7)
        return s == 5 ? 1 : s == 13 ? 2 : 0;
    return (work->fase == 9 && (s == 1 || s == 2)) || ((work->fase == 10 || work->fase == 11) && s == 2);
}

/* The mouse on the slots: a slot not under the cursor goes there as UP or DOWN would take it, from the one next to it
   (the game then lists its cards); the one under it is CIRCLE.  A row of its cards takes the cursor there, and the wheel
   over them scrolls them. */
static void xsgCardSlotsPick(CardGameWork *work, int saving)
{
    const XsgMouse *m = xsg_mouse();
    XsgListWindow *slots = &D_00A56F18, *list = saving ? &D_00A573F8 : &D_00A57188;
    int *pane = saving ? &ActiveCursol_4 : &ActiveCursol_2;
    int i, at;

    xsg_mouse_capture();
    i = m->ui_index;
    if (ModeExit_4 || work->command.step != 0 || m->ui_kind != XSG_UI_XENOCARD ||
        !((i >= HUD_XC_SLOT && i < HUD_XC_SLOT + HUD_XC_SLOTS_N) || (i >= HUD_XC_SLOT_ROW && i < HUD_XC_SLOT_ROW + list->count)))
        return;
    if (m->wheel && i >= HUD_XC_SLOT_ROW) {
        xsgListScroll(list, -3 * m->wheel);
        xsg_mouse_claim_wheel();
    }
    xsg_mouse_hot();
    if (!xsg_mouse_click(XSG_MB_LEFT))
        return;
    if (i >= HUD_XC_SLOT_ROW) {
        *pane = 1;
        xsgListSelect(list, i - HUD_XC_SLOT_ROW, list->rows);
        xglSoundEffectNormalID(3, 0);
        return;
    }
    i -= HUD_XC_SLOT;
    at = slots->top + (slots->cursor & 0x7f);
    *pane = 0;
    if (i == at) {
        xsg_mouse_tap(XSG_PAD_CIRCLE);
        return;
    }
    xsgListSelect(slots, i > 0 ? i - 1 : 1, slots->rows);
    slots->mode = (s8)(i > 0 ? 1 : -1);
    xglSoundEffectNormalID(3, 0);
}

/* The slots as they stand */
static void xsgCardSlots(CardGameWork *work, int saving)
{
    HudXcSlots *d = &hud.slots;
    const XsgListWindow *slots = &D_00A56F18, *list = saving ? &D_00A573F8 : &D_00A57188;
    const unsigned char *kept = (const unsigned char *)work->save + 0x2C;   /* CardSaveData: the decks, 42 bytes apart */
    int i, k;

    d->saving = saving;
    d->step = work->command.step;
    d->pane = (saving ? ActiveCursol_4 : ActiveCursol_2) != 0;
    d->slot = slots->top + (slots->cursor & 0x7f);
    d->asking = ModeExit_4 != 0;
    for (k = 0; k < HUD_XC_SLOTS_N; k++) {
        pm_text(d->name[k], sizeof d->name[k], DeckListStr[k]);
        for (i = 0; i < HUD_XC_PILE; i++)
            d->deck[k][i] = work->save && kept[k * 42 + i] < CARD_COUNT ? kept[k * 42 + i] : -1;
    }
    d->rows_n = list->count < HUD_XC_PILE ? list->count : HUD_XC_PILE;
    d->rows_top = list->top;
    d->rows_cursor = list->cursor & 0x7f;
    d->rows_rows = list->rows;
    for (i = 0; i < HUD_XC_PILE; i++) {
        d->row[i] = i < d->rows_n ? list->entries[i].id : -1;
        d->row_copies[i] = i < d->rows_n ? list->entries[i].n : 0;
    }
    k = d->rows_top + d->rows_cursor;
    hud.cursor_card = d->pane && k < d->rows_n ? d->row[k] : d->rows_n > 0 ? d->row[0] : -1;
}

/* The card viewer (fase 3, card_view_proc.c CardViewProc): a row clicked is the one looked at, the wheel scrolls */
static void xsgCardViewPick(void)
{
    const XsgMouse *m = xsg_mouse();
    XsgListWindow *list = &D_00A56F18;
    int i;

    xsg_mouse_capture();
    i = m->ui_index - HUD_XC_VIEW_ROW;
    if (ModeExit_4 || m->ui_kind != XSG_UI_XENOCARD || i < 0 || i >= list->count)
        return;
    if (m->wheel) {
        xsgListScroll(list, -3 * m->wheel);
        xsg_mouse_claim_wheel();
    }
    xsg_mouse_hot();
    if (xsg_mouse_click(XSG_MB_LEFT) && i != list->top + list->cursor) {
        xsgListSelect(list, i, list->rows);
        xglSoundEffectNormalID(3, 0);
    }
}

static void xsgCardView(CardGameWork *work)
{
    HudXcView *v = &hud.view;
    const XsgListWindow *list = &D_00A56F18;
    int i;

    v->n = list->count < HUD_XC_CARDS ? list->count : HUD_XC_CARDS;
    v->top = list->top;
    v->cursor = list->cursor & 0x7f;
    v->rows = list->rows;
    v->complete = 1;
    for (i = 0; i < HUD_XC_CARDS; i++) {
        v->list[i] = i < v->n ? list->entries[i].id : -1;
        v->owned[i] = i < CARD_COUNT ? work->ownedCount[i] : 0;
    }
    for (i = 0; i < work->cardCount; i++)
        if (!CardCntList(work, i)) {
            v->complete = 0;
            break;
        }
    v->asking = ModeExit_4 != 0;
    i = v->top + v->cursor;
    hud.cursor_card = i < v->n && v->list[i] >= 0 && v->list[i] < CARD_COUNT && work->ownedCount[v->list[i]] ? v->list[i] : -1;
}

/* The card packs: a pack of the shelf clicked is chosen, the chosen one (or the pack itself) opens; the arrows go
   to the pack before and after; a card drawn clicked is the one looked at */
static void xsgCardPacksPick(CardGameWork *work)
{
    const XsgMouse *m = xsg_mouse();
    const int step = work->faseStep;
    int i;

    xsg_mouse_capture();
    i = m->ui_index;
    if (ModeExit_4 || m->ui_kind != XSG_UI_XENOCARD || i < HUD_XC_PACK || i >= HUD_XC_DRAWN + HUD_XC_PILE)
        return;
    xsg_mouse_hot();
    if (!xsg_mouse_click(XSG_MB_LEFT))
        return;
    if (step == 5 && i < HUD_XC_PACK + HUD_XC_PACK_KINDS && D_00A57848[i - HUD_XC_PACK]) {
        if (i - HUD_XC_PACK == D_00A578B0) {
            xsg_mouse_tap(XSG_PAD_CIRCLE);
        } else {
            D_00A578B0 = i - HUD_XC_PACK;
            xglSoundEffectNormalID(3, 0);
        }
    } else if (step == 5 && i == HUD_XC_PACK_OPEN) {
        xsg_mouse_tap(XSG_PAD_CIRCLE);
    } else if (step == 5 && (i == HUD_XC_PACK_ARROW || i == HUD_XC_PACK_ARROW + 1)) {
        xsg_mouse_tap(i == HUD_XC_PACK_ARROW ? XSG_PAD_LEFT : XSG_PAD_RIGHT);
    } else if ((step == 9 || step == 13) && i >= HUD_XC_DRAWN && i - HUD_XC_DRAWN < D_00A578BC &&
               i - HUD_XC_DRAWN != D_00A578C4) {
        D_00A578C4 = i - HUD_XC_DRAWN;
        xglSoundEffectNormalID(3, 0);
    }
}

static void xsgCardPacks(CardGameWork *work)
{
    static unsigned char had[HUD_XC_CARDS];   /* the copies owned before the pack: its cards new to the player */
    static int drawn = -1;                    /* the pack whose cards drawn[] holds */
    HudXcPacks *d = &hud.packs;
    const int step = work->faseStep;
    int i, k;

    d->step = step;
    d->kind = D_00A578B0;
    for (i = 0; i < HUD_XC_PACK_KINDS; i++) {
        d->packs[i] = D_00A57848[i];
        xsgScreenText(d->name[i], sizeof d->name[i], CardConvertNameLst[i]);
    }
    if (step == 5 || step == 6) {
        d->opened = D_00A578B0;
        for (i = 0; i < HUD_XC_CARDS && i < CARD_COUNT; i++)
            had[i] = (unsigned char)work->ownedCount[i];
    }
    if ((step == 8 || step == 9) && drawn != d->serial) {   /* the pack is open: its cards as drawn, before any is sold */
        drawn = d->serial;
        d->drawn_n = D_00A578BC < HUD_XC_PILE ? D_00A578BC : HUD_XC_PILE;
        for (i = 0; i < d->drawn_n; i++) {
            const int id = D_00A57860[i];
            d->drawn[i] = id;
            d->fresh[i] = id >= 0 && id < CARD_COUNT && !had[id];
            for (k = 0; k < i && d->fresh[i]; k++)
                if (d->drawn[k] == id)
                    d->fresh[i] = 0;
        }
    }
    if (step == 10 && drawn == d->serial)
        d->serial++;   /* the next pack opened is another */
    d->n = D_00A578BC < HUD_XC_PILE ? D_00A578BC : HUD_XC_PILE;
    for (i = 0; i < HUD_XC_PILE; i++)
        d->cards[i] = i < d->n ? D_00A57860[i] : -1;
    d->at = D_00A578C4;
    d->sold = D_00A578C0;
    d->asking = ModeExit_4 != 0;
    hud.cursor_card = step >= 8 && step <= 13 && d->at >= 0 && d->at < d->n ? d->cards[d->at] : -1;
}

/* The help: a category clicked is chosen, a topic clicked opens its page (as circle on it does) */
static void xsgCardHelpPick(CardGameWork *work)
{
    const XsgMouse *m = xsg_mouse();
    int i, page;

    xsg_mouse_capture();
    i = m->ui_index;
    if (work->menuPlayer != 0 || m->ui_kind != XSG_UI_XENOCARD || i < HUD_XC_HELP_CAT ||
        i >= HUD_XC_HELP_TOPIC + HUD_XC_HELP_TOPICS || !(work->helpState & 0x30))
        return;
    xsg_mouse_hot();
    if (!xsg_mouse_click(XSG_MB_LEFT))
        return;
    if (i < HUD_XC_HELP_CAT + HUD_XC_HELP_CATS) {
        if (i - HUD_XC_HELP_CAT != D_00A578C8.flagC || work->helpState != 0x10) {
            D_00A578C8.flagC = (s8)(i - HUD_XC_HELP_CAT);
            CHPTitleInitSub(&D_00A57B38, D_00A578C8.flagC);
            work->helpState = 0x10;
            xglSoundEffectNormalID(3, 0);
        }
        return;
    }
    i -= HUD_XC_HELP_TOPIC;
    if (i >= D_00A57B38.count)
        return;
    D_00A57B38.flagC = (s8)i;       /* CardHelpProc 0x20, circle: */
    xglSoundEffectNormalID(1, 0);
    page = SkipPageLst[D_00A578C8.flagC][i];
    work->helpState = 1;
    work->helpTopic = (s8)page;
    if (work->activeHelpPage < 100)
        work->activeHelpPage++;
    work->helpPage[work->activeHelpPage] = (u8)page;
}

static void xsgCardHelp(CardGameWork *work)
{
    HudXcHelp *h = &hud.manual;
    int i;

    h->state = work->helpState & 0xF0 ? work->helpState & 0xF0 : 1;
    h->category = D_00A578C8.flagC;
    h->topic = D_00A57B38.flagC;
    h->topics = h->category >= 0 && h->category < HUD_XC_HELP_CATS ? TitleMaxList[h->category] : 0;
    for (i = 0; i < HUD_XC_HELP_CATS; i++)
        xsgScreenText(h->cats[i], sizeof h->cats[i], CardBookMarkTxtLst[i]);
    for (i = 0; i < HUD_XC_HELP_TOPICS; i++)
        xsgScreenText(h->topic_name[i], sizeof h->topic_name[i],
                      i < h->topics ? CardSkipTitleTxtLst[SkipStartList[h->category] + i] : "");
    h->page = work->helpTopic >= 0 && work->helpTopic <= 0x3A ? work->helpTopic : 0;
    h->page_cat = PageStatusLst[h->page][0];
    h->page_at = h->page_n = 0;
    for (i = 0; i <= 0x3A; i++)
        if (PageStatusLst[i][0] == h->page_cat) {
            h->page_n++;
            if (i <= h->page)
                h->page_at++;
        }
    h->history = work->activeHelpPage;
    xsgScreenText(h->title, sizeof h->title, (const char *)CardTitleTxtLst[h->page]);
    xsgScreenText(h->body, sizeof h->body, (const char *)CardHelpTxtLst[h->page]);
}

static void xsgCardTutorial(void)
{
    HudXcTutorial *t = &hud.tutorial;

    t->page = tutopage;
    for (t->pages = 0; t->pages < 0x2F && tutoxtx_tbl[t->pages]; t->pages++)
        ;
}

/* The deck builder as it stands */
static void xsgCardEdit(CardGameWork *work)
{
    HudXcEdit *e = &hud.edit;
    const XsgListWindow *list = &D_00A56F18, *deck = &D_00A57188;
    int i, said = Message_6;

    e->pane = ActiveCursol_0 != 0;
    e->type_filter = list->typeFilter >= 0 && list->typeFilter < 4 ? list->typeFilter : 0;
    e->attr_filter = list->attrFilter >= 0 && list->attrFilter < 7 ? list->attrFilter : 0;
    for (i = 0; i < 4; i++)
        e->type_mask[i] = TypeMaskLst[i];
    for (i = 0; i < 7; i++)
        e->attr_mask[i] = AttriMaskLst[i];
    e->list_n = list->count < HUD_XC_CARDS ? list->count : HUD_XC_CARDS;
    e->list_top = list->top;
    e->list_cursor = list->cursor & 0x7f;
    e->list_rows = list->rows;
    for (i = 0; i < HUD_XC_CARDS; i++) {
        e->list[i] = i < e->list_n ? list->entries[i].id : -1;
        e->owned[i] = i < CARD_COUNT ? work->ownedCount[i] : 0;
    }
    e->deck_n = deck->count < HUD_XC_PILE ? deck->count : HUD_XC_PILE;
    e->deck_top = deck->top;
    e->deck_cursor = deck->cursor & 0x7f;
    e->deck_rows = deck->rows;
    e->deck_total = CardGetDeckAllCnt((void *)deck);
    for (i = 0; i < HUD_XC_PILE; i++) {
        e->deck[i] = i < e->deck_n ? deck->entries[i].id : -1;
        e->deck_copies[i] = i < e->deck_n ? deck->entries[i].n : 0;
    }
    e->asking = ModeExit_4 != 0;
    e->said = said;
    pm_text(e->message, sizeof e->message, said > 0 && CardErrorList[said] ? CardErrorList[said] : "");
    {
        const XsgListWindow *w = e->pane ? deck : list;
        int k = w->top + (w->cursor & 0x7f);
        hud.cursor_card = k >= 0 && k < w->count ? w->entries[k].id : -1;
        if (hud.cursor_card >= 0 && hud.cursor_card < CARD_COUNT && !work->ownedCount[hud.cursor_card])
            hud.cursor_card = -1;   /* "?????": the game shows nothing of a card not owned */
    }
}

/* One code point as UTF-8 */
static int xsgPut(char *out, int room, unsigned u)
{
    if (u < 0x80 && room > 1) {
        out[0] = (char)u;
        return 1;
    }
    if (u < 0x800 && room > 2) {
        out[0] = (char)(0xC0 | u >> 6);
        out[1] = (char)(0x80 | (u & 0x3F));
        return 2;
    }
    if (u < 0x10000 && room > 3) {
        out[0] = (char)(0xE0 | u >> 12);
        out[1] = (char)(0x80 | (u >> 6 & 0x3F));
        out[2] = (char)(0x80 | (u & 0x3F));
        return 3;
    }
    return 0;
}

/* A card's name or text as the game writes it: CardNameConvert's codes ('@' a comma, '#' an apostrophe, '$' a new
   line, three backslashes the font's #73, two and '%' its #23), the font's own page for those */
static void xsgCardText(char *out, int size, const unsigned char *s)
{
    int n = 0;

    while (*s && n < size - 1) {
        unsigned u = *s++;
        if (u == '@')
            u = ',';
        else if (u == '#')
            u = '\'';
        else if (u == '$')
            u = '\n';
        else if (u == '\\' && s[0] == '\\' && s[1] == '\\') {
            u = pm_font_glyph(0x73);
            s += 2;
        } else if (u == '\\' && s[0] == '\\' && s[1] == '%') {
            u = pm_font_glyph(0x23);
            s += 2;
        } else if (u < 0x20 || u >= 0x80)
            continue;
        n += xsgPut(out + n, size - n, u);
    }
    out[n] = 0;
}

/* Choosing the match: who the game's plates name (written in the font's codes, as the screens' texts), and which round
   is next */
static void xsgCardFoes(CardGameWork *work)
{
    HudXcFoes *f = &hud.foes;
    const int tour = work->fase == 10;
    int i;

    f->n = tour ? HUD_XC_FOES_N : 1;
    f->at = tour ? D_00A57728 : 0;
    f->quitting = ModeExit_4 != 0;
    for (i = 0; i < f->n; i++)
        xsgScreenText(f->name[i], sizeof f->name[i], EnemyDeckListStr[tour ? D_00A57668[i] : D_00A57740[0]]);
}

/* The main menu (fase 1): where the cursor is, and what its row does in the game's words */
static void xsgCardTitle(CardGameWork *work)
{
    HudXcTitle *t = &hud.title;
    const int sub = SubNo_2;

    t->main = MenuNo_1;
    t->sub = MenuNo_1 >= 0 && MenuNo_1 < 3 ? sub : -1;
    t->bg = work->save ? work->save->background : 0;
    t->bg_n = 6;
    xsgScreenText(t->guide, sizeof t->guide,
                  sub < 0 ? CardPlayTMessList[50 + MenuNo_1] : CardPlayTMessList[55 + MenuNo_1 * 5 + sub]);
}

/* The mouse on it: a row (HUD_XC_TITLE_ROW +) clicked is the cursor on it and CIRCLE, which opens its submenu (another's
   closes first), or leaves on Exit; a row of the open submenu (HUD_XC_TITLE_SUB +) the same.  The pointer over one only
   lights it, as the menu has it in the modern UI. */
static void xsgCardTitlePick(void)
{
    const XsgMouse *m = xsg_mouse();
    const int i = m->ui_index;

    xsg_mouse_capture();
    if (m->ui_kind != XSG_UI_XENOCARD)
        return;
    if (i >= HUD_XC_TITLE_ROW && i < HUD_XC_TITLE_ROW + 4) {
        xsg_mouse_hot();
        if (!xsg_mouse_click(XSG_MB_LEFT))
            return;
        MenuNo_1 = (s16)(i - HUD_XC_TITLE_ROW);
        SubNo_2 = -1;
    } else if (i >= HUD_XC_TITLE_SUB && i < HUD_XC_TITLE_SUB + 4 && SubNo_2 >= 0) {
        xsg_mouse_hot();
        if (!xsg_mouse_click(XSG_MB_LEFT))
            return;
        SubNo_2 = (s16)(i - HUD_XC_TITLE_SUB);
    } else {
        return;
    }
    xsg_mouse_tap(XSG_PAD_CIRCLE);
}

static const unsigned char *xsgCardRecord(int id)
{
    return (const unsigned char *)(CARD_RECORDS + id * 0x24);
}

static const unsigned char *xsgCardString(int id, int at)
{
    const unsigned char *r = xsgCardRecord(id);
    const int off = r[at] | r[at + 1] << 8 | r[at + 2] << 16 | r[at + 3] << 24;
    return (const unsigned char *)(0x01000000 + off);
}

/* The pictures xsg-gpu asks for, a few a frame: each is its card's 224 x 160, in three bands of a 512-wide PSMT8
   texture (its uploads: 112 x 80, 80 x 32 and the CLUT, as words), which the card's model shows whole */
static void xsgCardPictures(void)
{
    static const short band[3][4] = {{0, 0, 224, 64}, {0, 128, 224, 64}, {0, 256, 224, 32}};
    const unsigned long long tbp = 0x3800, cbp = tbp + 128;    /* hud_picture.cpp uploads from block 0x3800 */
    const unsigned long long tex0 = tbp | 8ull << 14 | 0x13ull << 20 | cbp << 37;
    int i, sent = 0;

    for (i = 0; i < CARD_COUNT && sent < 3; i++)
        if (xsg_xeno_wants(i)) {
            xsg_xtx_stack(HUD_XC_PICTURES + i, (const void *)(CARD_TEXTURES + i * 0xBAB0), tex0, band, 3);
            xsg_xeno_sent(i);
            sent++;
        }
}

static void xsgCardSlot(HudXcSlot *out, const CardBoardSlotView *slot)
{
    const CardLayerStackView *s = &slot->battle;
    int i;

    out->card = s->layers[0].cardId;
    out->top = -1;
    out->stack = 0;
    out->life = s->layers[0].life;
    out->power = s->power;
    out->flags = s->flags;
    out->state = s->layers[0].state;
    out->boost = s->layers[0].boostCount;
    if (out->card < 0)
        return;
    for (i = 1; i < 40 && s->layers[i].cardId >= 0; i++) {
        out->top = s->layers[i].cardId;
        out->stack++;
    }
}

static int xsgCardTop(const s16 *pile)
{
    int i, top = -1;

    for (i = 0; i < 40; i++)
        if (pile[i] >= 0)
            top = pile[i];
    return top;
}

/* One side of the table.  shown: its hand is face up to the player (ours; the opponent's only in a match of two
   players while the table is turned to them) */
static void xsgCardSide(HudXcSide *out, CardPlaySideView *side, int shown)
{
    int i, n = CardPlayHandCnt(&side->hand);

    if (n > HUD_XC_HAND)
        n = HUD_XC_HAND;
    for (i = 0; i < HUD_XC_HAND; i++)
        out->hand[i] = i < n && shown ? side->hand.cards[i] : -1;
    out->hand_n = n;
    out->deck_n = CardPlayYamaCnt(side);
    out->lost_n = CardPlaySuteCnt(side);
    out->junk_n = CardPlayJunkCnt((CardPlayHand *)side);   /* cgp.h names its record so */
    for (i = 0; i < HUD_XC_PILE; i++)
        out->junk[i] = i < out->junk_n ? side->junk[i] : -1;
    out->lost_top = xsgCardTop(side->sute);
    for (i = 0; i < 4; i++) {
        xsgCardSlot(&out->battle[i], &side->battle[i]);
        xsgCardSlot(&out->standby[i], &side->disposal[i]);
        out->situation[i] = side->operations[i];
        out->situation_turns[i] = side->operationDuration[i];
    }
}

/* A card's name and record go out only when the player may see it: owned, or face up on the table now.  The rest of
   the game's cards stay unknown ("?????" in the deck builder) until found. */
static void xsgCardShown(CardGameWork *work, const HudXcCard *all)
{
    static const HudXcCard none;
    unsigned char seen[HUD_XC_CARDS];
    int i, s, k;

    for (i = 0; i < HUD_XC_CARDS; i++)
        seen[i] = i < CARD_COUNT && work->ownedCount[i] > 0;
#define XSG_SEEN(id) do { int id_ = (id); if (id_ >= 0 && id_ < HUD_XC_CARDS) seen[id_] = 1; } while (0)
    if (hud.screen == HUD_XC_PACKS && hud.packs.step >= 8)   /* the pack's cards, sold copies too */
        for (k = 0; k < hud.packs.drawn_n; k++)
            XSG_SEEN(hud.packs.drawn[k]);
    if (hud.screen == HUD_XC_MATCH) {
        XSG_SEEN(hud.cursor_card);
        XSG_SEEN(hud.cursor_stack);
        for (s = 0; s < 2; s++) {
            const HudXcSide *d = &hud.side[s];
            for (k = 0; k < d->hand_n && k < HUD_XC_HAND; k++)
                XSG_SEEN(d->hand[k]);
            for (k = 0; k < d->junk_n && k < HUD_XC_PILE; k++)
                XSG_SEEN(d->junk[k]);
            XSG_SEEN(d->lost_top);
            for (k = 0; k < 4; k++) {
                XSG_SEEN(d->battle[k].card);
                XSG_SEEN(d->battle[k].top);
                XSG_SEEN(d->standby[k].card);
                XSG_SEEN(d->situation[k]);
            }
        }
    }
#undef XSG_SEEN
    for (i = 0; i < HUD_XC_CARDS; i++)
        hud.card[i] = seen[i] ? all[i] : none;
}

/* Every frame of the card game (CardMainProc) */
void xsgCardHud(CardGameWork *work)
{
    static int named;
    static HudXcCard all[HUD_XC_CARDS];
    CGPCursorPosition pos;
    int i;

    if (!xsg_ui_modern()) {
        hud.screen = HUD_XC_NONE;   /* the PS2's screens and their mouse again, should the look change in a match */
        return;
    }
    if (!named) {       /* the cards' names and records: the same all the game long */
        for (i = 0; i < HUD_XC_CARDS && i < CARD_COUNT; i++) {
            const unsigned char *r = xsgCardRecord(i);
            int k;
            for (k = 0; k < 24; k++)
                all[i].rec[k] = r[k];
            xsgCardText(all[i].name, sizeof all[i].name, xsgCardString(i, 0x18));
        }
        named = 1;
    }
    xsgCardPictures();
    if (hud.screen == HUD_XC_MATCH)
        xsgCardJunkPick(work);
    /* the screen up: the help over whichever it was opened from */
    {
        hud.screen = xsgCardMatch(work) && !work->helpState ? HUD_XC_MATCH : HUD_XC_NONE;
        if (work->fase == 7 && (work->faseStep == 11 || work->faseStep == 4) && !work->helpState)
            hud.screen = HUD_XC_DECK;   /* step 4: "Load deck?" before building */
        if (xsgCardSlotsUp(work) && !work->helpState)
            hud.screen = HUD_XC_SLOTS;
        if (work->fase == 3 && work->faseStep >= 1 && !work->helpState)
            hud.screen = HUD_XC_VIEW;
        if (work->fase == 2 && work->faseStep >= 3 && !work->helpState)
            hud.screen = HUD_XC_PACKS;
        if (work->fase == 12 && work->faseStep >= 2)
            hud.screen = HUD_XC_TUTORIAL;
        if ((work->fase == 10 || work->fase == 11) && (work->faseStep == 4 || work->faseStep == 5) && !work->helpState)
            hud.screen = HUD_XC_FOES;   /* step 5: held while the game fades to the table */
        if (work->fase == 1 && !work->helpState)
            hud.screen = HUD_XC_TITLE;
        if (work->helpState)
            hud.screen = HUD_XC_HELP;
    }
    hud.fase = work->fase;
    hud.step = work->faseStep;
    if (hud.screen != HUD_XC_MATCH)
        hud.junk_step[0] = hud.junk_step[1] = 0;   /* no pile looked through: the other screens' questions show */
    if (hud.screen == HUD_XC_MATCH) {
        const char *m = work->permanentMess ? work->permanentMess : work->interruptMess ? work->interruptMess : work->mess;
        hud.phase = (s16)work->command.phase;
        hud.turn = work->command.turn;
        hud.flow = work->command.flowRequest;
        hud.turned = work->rotStageId;
        hud.cursor_zone = work->cursorZone;
        hud.cursor_index = work->cursorIndex;
        CGPCursor2Pos(&pos, work);
        hud.cursor_area = pos.zone;
        hud.cursor_slot = pos.index;
        hud.cursor_card = pos.cardId;
        hud.cursor_stack = pos.stackedCard;
        if (pos.zone == 0 && !(work->fase == 9 && work->rotStageId))
            hud.cursor_card = -1;     /* the opponent's hand: face down */
        for (i = 0; i < 2; i++) {     /* the junk piles (cgp.c CGPCursorMove2): their top, or the card looked at */
            const s16 *junk = i ? work->enemy.junk : work->player.junk;
            int n = CardPlayJunkCnt((CardPlayHand *)(i ? &work->enemy : &work->player));
            hud.junk_step[i] = work->cursorMoveStep[i];
            hud.junk_at[i] = work->unmodeled_5B5A[i];
            if (hud.junk_step[i] && n > 0) {
                hud.cursor_card = junk[hud.junk_step[i] == 2 && hud.junk_at[i] < n ? hud.junk_at[i] : n - 1];
                hud.cursor_stack = -1;
            }
        }
        hud.error = work->errorMessKind;
        hud.help = work->helpState;
        {   /* the match's end (cgp.c CardGameProc: flow 3 the opponent's deck ran out, 4 ours, 5 the tournament won) */
            const int flow = work->command.flowRequest, two = work->fase == 9;
            hud.ended = flow == 3 ? (two ? 4 : 1) : flow == 4 ? (two ? 5 : 2) : flow == 5 ? 3 : 0;
            hud.wait = work->resultWait;
            xsgScreenText(hud.winner, sizeof hud.winner, hud.ended >= 4 ? CardPlayTMessList[hud.ended == 4 ? 20 : 21] : "");
        }
        if (work->command.flowRequest == 6) {
            xsgCardMenuPick(work);
            xsgCardMenu(work);
        }
        pm_text(hud.mess, sizeof hud.mess, m ? m : "");
        xsgCardSide(&hud.side[0], &work->player, 1);
        xsgCardSide(&hud.side[1], &work->enemy, work->fase == 9 && work->rotStageId);
        hud.strip_side = -1;
        hud.strip_at = -1;
        if (stripFresh > 0) {
            stripFresh--;
            hud.strip_side = stripSide;
            hud.strip_at = stripAt;
            for (i = 0; i < stripN && stripSide; i++)   /* the game shows the opponent's cards to choose from */
                hud.side[1].hand[i] = stripCards[i];
        }
    }
    if (hud.screen == HUD_XC_DECK) {
        xsgCardEditPick(work);
        xsgCardEdit(work);
    }
    if (hud.screen == HUD_XC_SLOTS) {
        const int saving = xsgCardSlotsUp(work) == 2;
        xsgCardSlotsPick(work, saving);
        xsgCardSlots(work, saving);
    }
    if (hud.screen == HUD_XC_VIEW) {
        xsgCardViewPick();
        xsgCardView(work);
    }
    if (hud.screen == HUD_XC_PACKS) {
        xsgCardPacksPick(work);
        xsgCardPacks(work);
    }
    if (hud.screen == HUD_XC_HELP) {
        xsgCardHelpPick(work);
        xsgCardHelp(work);
    }
    if (hud.screen == HUD_XC_TUTORIAL)
        xsgCardTutorial();
    if (hud.screen == HUD_XC_TITLE) {
        xsgCardTitlePick();
        xsgCardTitle(work);
    }
    if (hud.screen == HUD_XC_FOES) {
        xsg_mouse_capture();   /* only its keys take a click; a click elsewhere is not the PS2's CIRCLE here */
        xsgCardFoes(work);
    }
    xsgCardShown(work, all);
    i = xsg_xeno_read();
    hud.read = i >= 0 && i < CARD_COUNT && hud.card[i].name[0] ? i : hud.cursor_card;
    if (hud.read >= 0 && hud.read < CARD_COUNT)
        xsgCardText(hud.text, sizeof hud.text, xsgCardString(hud.read, 0x1C));
    else
        hud.text[0] = 0;
    xsg_xeno_put(&hud);
}
#endif
