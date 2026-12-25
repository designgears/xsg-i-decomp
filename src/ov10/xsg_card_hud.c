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
extern int ActiveCursol_0;
extern s16 ModeExit_4;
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

#define CARD_RECORDS 0x01000010     /* CardDataLoad: the records, 0x24 bytes each, names and texts from 0x01000000 on */
#define CARD_TEXTURES 0x0100C000    /* CardGraphicLoad: an XTX a card, 0xBAB0 apart (card_fread.c CardDispCard) */
#define CARD_COUNT 0x94             /* CardDispCard draws no more */

static HudXenocard hud;

/* The match is on the table: the fases that run CardGameProc, at the step that does (card_play_sound1.c xsgCardMarks) */
static int xsgCardMatch(const CardGameWork *work)
{
    return work->fase == 6 || (work->fase == 9 && work->faseStep == 4) ||
           ((work->fase == 10 || work->fase == 11) && work->faseStep == 6);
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
    if (m->wheel && i < HUD_XC_TYPE)   /* the wheel over a pane scrolls it, three rows a notch */
        xsgListScroll(i < HUD_XC_DECK_ROW ? list : deck, -3 * m->wheel);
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
    /* the help pages, the START menu and the match's end are still the game's own pictures: the table steps aside */
    {
        int flow = work->command.flowRequest;
        hud.screen = xsgCardMatch(work) && !work->helpState && (flow < 3 || flow > 6) ? HUD_XC_MATCH : HUD_XC_NONE;
        if (work->fase == 7 && work->faseStep == 11 && !work->helpState)
            hud.screen = HUD_XC_DECK;
    }
    hud.fase = work->fase;
    hud.step = work->faseStep;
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
