/*
 * The native PC menu, game side: the U.M.N.  See pm_umn.h; the rules' sources are in port/docs/spec/umn.md.
 *
 * The PS2 page is in overlay 2, and the menu runs with overlay 1.  Nothing is switched here: on the host the
 * code and data of both are always linked, and "active" only decides what func_00A..... addresses mean and whose
 * .data is reset.  So this reads the disc files itself, and uses from overlay 2 only constant tables and five
 * functions that touch nothing but those tables and SaveData (UmnMail...Check / Attach...).
 */
#include "pm_umn.h"
#include "pm_common.h"

#include <stdarg.h>
#include <stdlib.h>

#include "../xsg_rt.h"

/* window_tex_load.c, menu_1.c, party.c, data.c, xgl_flags.c, xgl_cd.c, xgl_font.c */
extern unsigned char SaveData[];
extern struct { unsigned char pad_00[0x10]; int flags; } GameLoopState;
extern int UmnSimulationNo;
extern void UmnMailBoxSet(int mail_id);
extern unsigned char *UmnMailDataGet(int box_id);
extern int UmnDataBaseMonsterCheck(int monster_id);
extern int UmnDataBaseAnalisisCheck(int monster_id);
extern int MenuScenarioNoGet(void);
extern int PartyFriendLockCheck(int id, int flag);
extern int dataMoneyBoxChk(void);
extern int dataMoneyBoxDec(int amount);
extern int xglFlagsGet(int bit_offset, int bit_count);
extern int xglCdSync(void);
extern int xglCdGetFileSize(const char *path);
extern int xglCdReadFile(const char *name, void *buffer, int mode, int flags);
extern unsigned char xglFontGetSPcodeSize(unsigned char code, unsigned char *text);
extern const short D_004C32F8[11];                      /* a drop's kind -> PM_CAT_* (UmnInterface) */
extern const unsigned short *const D_004C39A8[10];      /* the weaknesses' abbreviations (eBattleWinOpen3) */
/* ov01: data_unit_org_get.c, data_eth_name_get.c */
extern void *dataUnitInitGet(int id);
extern unsigned char *dataGainGet(int index);
extern const char **dataEnemyNameGet(int index);
extern void dataSpecLearnSet(int cid, int specialId);
/* ov02: umn_event_text_symbol_check.c, tsk_umn_simulation_pas.c, tya_uml.c.  None of the data is ever written. */
extern int UmnMailEventCheck(int mail_id);              /* its talk, 1..18; 0: none, or held already */
extern int UmnEventEndMailCheck(int mail_id);
extern int UmnMailCompulsionDownLoadCheck(int mail_id);
extern unsigned char *UmnMailAttachGet(int box_id);
extern void UmnMailAttachSet(int box_id);
extern signed char event_end_mail[2];
extern unsigned char kosmos_special_tbl[4][4];
extern char *ListText[PM_UMN_AREAS];
extern int UmnSimulationScriptNoTbl[PM_UMN_AREAS];
extern char *idx_7;                                     /* "A\0B\0C\0..." */

#define SAVE_MAIL_BOX 0x1025c   /* 128 ids, oldest first; -1: free */
#define SAVE_DISCOUNT 0x102dc   /* 5 levels (menu_1.c MenuBoxMoneyGet) */
#define SAVE_PLUGINS 0x102e2
#define MAIL_IDS 128            /* the header table's (umn_event_text_symbol_check.c:464) */
#define THREADS 0x51            /* the ids the PS2 looks through for an exchange (tsk_umn_mail_pas.c:1803) */
#define GNOSIS_FIRST 0x22
#define LINE 24
#define KOSMOS 2
#define SHION 3
#define MUST_REPLY_MAIL 0x1e    /* tsk_umn_mail_pas.c:2174 */

/* a mail's two bytes in the save (UmnMailDataGet) */
enum { MAIL_RECEIVED = 1, MAIL_READ = 2, MAIL_TALKED = 4, MAIL_MINE = 8, MAIL_CHOICE = 0x30 };
enum { MAIL_SAVED = 0x80 };     /* in the second one, with the attachment's number */

static int u16(const unsigned char *p) { return p[0] | p[1] << 8; }
static int s32(const unsigned char *p)
{
    int v;
    memcpy(&v, p, 4);
    return v;
}
static int plugins(void) { return u16(SaveData + SAVE_PLUGINS); }

/* ---- the disc ------------------------------------------------------------------------ */

/* The disc is read synchronously, as the PS2 page does; the game refuses while another read is under way.
   malloc'd, with four zeros behind it. */
static unsigned char *read_file(const char *name, int *len)
{
    const int size = xglCdSync() ? -1 : xglCdGetFileSize(name);
    unsigned char *p = size > 0 ? malloc((((unsigned)size + 2047u) & ~2047u) + 4) : 0;

    if (!p)
        return 0;
    if (xglCdReadFile(name, p, 0, 1) < 0) {
        free(p);
        return 0;
    }
    memset(p + size, 0, 4);
    *len = size;
    return p;
}

/* ---- texts --------------------------------------------------------------------------- */

typedef struct {
    char *dst;
    int size, n;
    PmUmnSpan *span;
    int spans, span_max;
    uint32_t rgb, drawn;        /* the text's colour now, and the last one in span[] */
    PmUmnDoc *doc;              /* what only a doc has: marks, words in code */
} Text;

static void put(Text *t, unsigned c)
{
    char *d = t->dst + t->n;

    if (t->n + 4 > t->size)
        return;
    if (t->span && t->rgb != t->drawn && t->spans < t->span_max) {
        t->span[t->spans].at = t->n;
        t->span[t->spans++].rgb = t->drawn = t->rgb;
    }
    if (c < 0x80) {
        t->dst[t->n++] = (char)c;
    } else if (c < 0x800) {
        d[0] = (char)(0xc0 | c >> 6);
        d[1] = (char)(0x80 | (c & 63));
        t->n += 2;
    } else {
        d[0] = (char)(0xe0 | c >> 12);
        d[1] = (char)(0x80 | (c >> 6 & 63));
        d[2] = (char)(0x80 | (c & 63));
        t->n += 3;
    }
}

/* A two-byte character: bullets and frames, which pm_text has no use for; the rest is pm_text's. */
static void put_kanji(Text *t, int hi, int lo)
{
    static const unsigned short bullets[] = {   /* row 2, A1.. */
        0x25c6, 0x25a1, 0x25a0, 0x25b3, 0x25b2, 0x25bd, 0x25bc, 0x203b, 0x3012, 0x2192, 0x2190, 0x2191, 0x2193};
    static const unsigned short frames[] = {    /* row 8, A1.. */
        0x2500, 0x2502, 0x250c, 0x2510, 0x2518, 0x2514, 0x251c, 0x252c, 0x2524, 0x2534, 0x253c,
        0x2501, 0x2503, 0x250f, 0x2513, 0x251b, 0x2517, 0x2523, 0x2533, 0x252b, 0x253b, 0x254b,
        0x2520, 0x252f, 0x2528, 0x2537, 0x253f, 0x251d, 0x2530, 0x2525, 0x2538, 0x2542};
    const unsigned i = (unsigned)lo - 0xa1;
    const char game[3] = {(char)hi, (char)lo, 0};
    char utf8[8];

    if (hi == 0xa2 && i < sizeof bullets / sizeof bullets[0]) {
        put(t, bullets[i]);
    } else if (hi == 0xa8 && i < sizeof frames / sizeof frames[0]) {
        put(t, frames[i]);
    } else if (hi == 0xd0 || hi == 0xd1) {
        put(t, pm_font_glyph((hi - 0xd0) * 94 + (int)i - 0x20));
    } else if (hi == 0xa1 && lo == 0xa1) {
        put(t, ' ');
        put(t, ' ');
    } else if (hi == 0xa1 && lo == 0xbd) {
        put(t, 0x2015);
    } else if (hi == 0xa1 && lo == 0xca) {      /* as wide as two, and written without a space next to it */
        put(t, ' ');
        put(t, '(');
    } else if (hi == 0xa1 && lo == 0xcb) {
        put(t, ')');
        put(t, ' ');
    } else if (hi == 0xa1 && lo == 0xf6) {      /* a rule's "-*-" (mail 5) */
        put(t, '*');
        put(t, ' ');
    } else if (hi == 0xa1 && lo == 0xfa) {
        put(t, 0x2605);
    } else if (hi == 0xa1 && lo == 0xfb) {      /* only in "the O Button" (mail 78) */
        put(t, PM_GLYPH_CIRCLE);
    } else if (hi == 0xa1 && lo == 0xfc) {
        put(t, 0x25cf);
    } else {
        pm_text(utf8, sizeof utf8, game);
        for (const char *p = utf8; *p; p++)
            if (t->n + 1 < t->size)
                t->dst[t->n++] = *p;
    }
}

static int hex(int c)
{
    return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : 0;
}

static uint32_t rgb_of(const unsigned char *p)
{
    uint32_t v = 0;
    for (int i = 0; i < 3; i++)
        v = v << 8 | (p[i] < 0x80 ? p[i] * 2u : 255u);  /* the GS draws 0x80 as it is */
    return v;
}

/* Game text to t->dst: colours to t->span, the UML's "@" codes to t->doc, other codes dropped (a code's
   argument can be 0, so the length counts, not only the terminator).  The first `skip` lines are left out:
   a mail's Subject and Sender, a keyword's name and rule; the PS2 opens a mail below them too. */
static void put_text(Text *t, const unsigned char *p, const unsigned char *end, int skip)
{
    int code_4 = 0, code_45 = 0;

    while (p < end && *p) {
        const int c = *p;
        if (c < 0x20) {
            const int len = 1 + xglFontGetSPcodeSize((unsigned char)c, (unsigned char *)p) + (c == 0x1e);
            if (len > end - p)
                break;
            if (c == '\n') {
                if (skip)
                    skip--;
                else
                    put(t, '\n');
            } else if (c == 0x0b) {
                t->rgb = 0xffffff;
            } else if (c == 0x0c) {
                t->rgb = rgb_of(p + 1);
            } else if (c == 0x15 && t->doc && p[1] == 2 && p[2] == 4 && p[3]) {
                t->doc->fixed = 1;
            }
            p += len;
        } else if (c == '@' && t->doc) {
            /* tya_uml.c tyaUmlDispLoad: words in code, readable with the Code Disarm Key (and its Support) */
            switch (p[1]) {
            case '(': code_4 = !(plugins() & 0x10); break;
            case ')': code_4 = 0; break;
            case '<': code_45 = (plugins() & 0x30) != 0x30; break;
            case '>': code_45 = 0; break;
            case '*':
                if (!skip && t->doc->marks < PM_UMN_MARKS)
                    t->doc->mark[t->doc->marks++] = t->n;
                break;
            }
            p += p[1] ? 2 : 1;
        } else if (skip) {
            p++;
        } else if (code_4 || code_45) {
            put(t, PM_UMN_CIPHER);
            t->doc->ciphered++;
            p++;
        } else if (c == '#' && p[1] == '#') {
            put(t, '#');
            p += 2;
        } else if (c == '#' && p[1] && p[2]) {
            put(t, pm_font_glyph(hex(p[1]) << 4 | hex(p[2])));
            p += 3;
        } else if (c < 0x80) {
            put(t, (unsigned)c);
            p++;
        } else {
            if (p + 1 >= end || !p[1])
                break;
            put_kanji(t, c, p[1]);
            p += 2;
        }
    }
    t->dst[t->n] = 0;
}

static void line_text(char *dst, int size, const unsigned char *p, const unsigned char *end)
{
    Text t = {.dst = dst, .size = size, .rgb = 0xffffff, .drawn = 0xffffff};
    put_text(&t, p, end, 0);
    while (t.n && (dst[t.n - 1] == ' ' || dst[t.n - 1] == '\n'))
        dst[--t.n] = 0;
}

/* ---- the lists: read once, they never change --------------------------------------------- */

static int ready;
static struct {
    int known;
    unsigned char reply[PM_UMN_REPLIES];    /* mails Shion can answer with; 0: none (from the end) */
    unsigned char attach;                   /* 0: none, else UmnMailAttachGet's index + 1 */
    unsigned short deadline;                /* answers only before this scenario number */
    unsigned char discount, discount_levels;/* the shop discount it raises, 1..4 (0: none), by how much */
    int cost;
    signed char child[PM_UMN_REPLIES];      /* histree.bin: what can follow it; -1: none */
    signed char thread;
    char sender[PM_NAME];
    char subject[PM_UMN_LONG];
} head[MAIL_IDS];
static struct {
    short id, flag;
    char letter;
    char name[PM_UMN_LONG];
} keyword[PM_UMN_KEYWORDS];
static int keywords;
static PmUmnPlugin plugin_text[PM_UMN_PLUGINS];

/* header.lst and dbheader.lst: {int size; int id; the first 0x60 bytes of the .uml; its first two lines, each
   ending with 0}, the next one at size + 4; size 0: the end.  0x60 bytes: "UML", 0, rgba, then at 8 the replies,
   11 the attachment, 12 a mail's deadline or a keyword's flag, 14 the discount, 16 the cost, 0x20 the images */
#define REC_BODY 8
#define REC_TEXT 0x68
static const unsigned char *rec_next(const unsigned char *p, const unsigned char *end)
{
    if (p + 4 > end || s32(p) <= 0 || s32(p) > end - p - 4)
        return 0;
    return p + s32(p) + 4;
}

/* "Sender: Namco": the part after the label ("  Sender: " in mails 13 and 14) */
static const unsigned char *after_label(const unsigned char *p, const unsigned char *end)
{
    while (p < end && *p && *p != ':')
        p++;
    if (p < end && *p == ':')
        p++;
    if (p < end && *p == ' ')
        p++;
    return p;
}

static const unsigned char *text_end(const unsigned char *p, const unsigned char *end)
{
    while (p < end && *p)
        p += *p < 0x20 ? 1 + xglFontGetSPcodeSize(*p, (unsigned char *)p) : 1;
    return p < end ? p : end;
}

static void heads_set(const unsigned char *p, const unsigned char *end)
{
    for (const unsigned char *next; (next = rec_next(p, end)) != 0; p = next) {
        const unsigned id = (unsigned)s32(p + 4);
        const unsigned char *b = p + REC_BODY, *line = p + REC_TEXT;
        if (id >= MAIL_IDS || line > next)
            continue;
        head[id].known = 1;
        memcpy(head[id].reply, b + 8, PM_UMN_REPLIES);
        head[id].attach = b[11];
        head[id].deadline = (unsigned short)u16(b + 12);
        /* umn_event_text_symbol_check.c:479-484 */
        head[id].discount = b[14] >> 5 <= 4 ? b[14] >> 5 : 0;
        head[id].discount_levels = (b[14] & 3) + 1;
        head[id].cost = s32(b + 16);
        line_text(head[id].subject, PM_UMN_LONG, after_label(line, next), next);
        line = text_end(line, next) + 1;
        if (line < next)
            line_text(head[id].sender, PM_NAME, after_label(line, next), next);
    }
}

static int follows(int from, int id, int depth)
{
    for (int i = 0; i < PM_UMN_REPLIES && depth < 16; i++) {
        const int c = head[from].child[i];
        if (c < 0)
            return 0;
        if (c == id || follows(c, id, depth + 1))
            return 1;
    }
    return 0;
}

static void threads_set(const unsigned char *tree, int len)
{
    for (int id = 0; id < MAIL_IDS; id++)
        for (int i = 0; i < PM_UMN_REPLIES; i++)
            head[id].child[i] = id * 4 + i < len ? (signed char)tree[id * 4 + i] : -1;
    /* UmnMailFolderSet (tsk_umn_mail_pas.c:1802-1810): the first one it follows from, at any distance */
    for (int id = 0; id < MAIL_IDS; id++) {
        head[id].thread = (signed char)id;
        for (int i = 0; i < THREADS; i++)
            if (follows(i, id, 0)) {
                head[id].thread = (signed char)i;
                break;
            }
    }
}

/* db_fileno.txt (tya_uml.c dbfileno_load): a number starts a keyword's line, "-" ends an index letter */
static void keywords_set(const unsigned char *p, const unsigned char *end, const unsigned char *db, const unsigned char *db_end)
{
    int letter = 0;

    keywords = 0;
    while (p < end && *p) {
        if (*p >= '0' && *p <= '9' && keywords < PM_UMN_KEYWORDS) {
            const int id = atoi((const char *)p);
            keyword[keywords].id = (short)id;
            keyword[keywords].flag = -1;
            keyword[keywords].letter = idx_7[letter * 2];
            for (const unsigned char *r = db, *next; (next = rec_next(r, db_end)) != 0; r = next)
                if (s32(r + 4) == id && r + REC_TEXT <= next) {
                    keyword[keywords].flag = (short)u16(r + REC_BODY + 12);
                    line_text(keyword[keywords].name, PM_UMN_LONG, r + REC_TEXT, next);
                    break;
                }
            keywords++;
        } else if (*p == '-' && letter < 25) {
            letter++;
        }
        while (p < end && *p && *p++ != '\n')
            ;
    }
}

static int keyword_find(int id)
{
    for (int i = 0; i < keywords; i++)
        if (keyword[i].id == id)
            return i;
    return -1;
}

static int lists_load(void)
{
    static const char *const name[] = {"data\\umn\\header.lst", "data\\endou\\umn\\histree.bin", "data\\umn\\db_fileno.txt",
                                       "data\\umn\\dbheader.lst", "data\\endou\\umn\\umntxt.bin"};
    unsigned char *f[5] = {0};
    int len[5] = {0}, ok = 1;

    if (ready)
        return 1;
    for (int i = 0; i < 5 && ok; i++)
        ok = (f[i] = read_file(name[i], &len[i])) != 0;
    if (ok) {
        heads_set(f[0], f[0] + len[0]);
        threads_set(f[1], len[1]);
        keywords_set(f[2], f[2] + len[2], f[3], f[3] + len[3]);
        for (int i = 0; i < PM_UMN_PLUGINS && (i + 1) * 0x80 <= len[4]; i++) { /* {name[0x20], text[0x60]} */
            const unsigned char *p = f[4] + i * 0x80;
            line_text(plugin_text[i].name, PM_NAME, p, p + 0x20);
            line_text(plugin_text[i].desc, PM_DESC, p + 0x20, p + 0x80);
        }
        ready = 1;
    } else {
        xsg_logf("[pm] umn: the lists cannot be read now (disc %s)\n", xglCdSync() ? "busy" : "error");
    }
    for (int i = 0; i < 5; i++)
        free(f[i]);
    return ready;
}

/* ---- the mail or keyword being read ---------------------------------------------------- */

static int event_mode;      /* pm_umn_open_event */
static int open_mail = -1;
static unsigned char *doc_file;
static int doc_len;
static PmUmnDoc doc;
static PmUmnTalk talk;

/* baseline JPEG: the size is in the start-of-frame segment */
static void jpeg_size(const unsigned char *p, const unsigned char *end, PmUmnImage *im)
{
    for (p += 2; p + 9 < end && p[0] == 0xff; p += 2 + (p[2] << 8 | p[3]))
        if (p[1] >= 0xc0 && p[1] <= 0xc2) {
            im->h = p[5] << 8 | p[6];
            im->w = p[7] << 8 | p[8];
            return;
        }
}

/* image i of the .uml: eight {int offset; u16 x, y} at 0x20; 0 is the background's tile */
static const unsigned char *image_at(int i, int *size)
{
    const int at = doc_file && doc_len >= 0x60 ? s32(doc_file + 0x20 + i * 8) : 0;
    int end = doc_len;

    *size = 0;
    if (at < 0x60 || at > doc_len - 4)   /* (not at + 4: a mod's file can give an offset near INT_MAX) */
        return 0;
    for (int k = 0; k < PM_UMN_IMAGES; k++) {
        const int other = s32(doc_file + 0x20 + k * 8);
        if (other > at && other < end)
            end = other;
    }
    *size = end - at;
    return doc_file + at;
}

const unsigned char *pm_umn_image(int n, int *size)
{
    if (n >= -1 && n < doc.images)
        for (int i = n < 0 ? 0 : 1; i < PM_UMN_IMAGES; i++) {
            const unsigned char *p = image_at(i, size);
            if (n < 0 || (p && n-- == 0))
                return p;
        }
    *size = 0;
    return 0;
}

/* Again after a Code Disarm Key is saved: more of it can be read. */
static void doc_make(int kind, int id)
{
    const int serial = doc.serial;
    Text t = {.dst = doc.text, .size = PM_UMN_TEXT, .span = doc.span, .span_max = PM_UMN_SPANS,
              .rgb = 0xffffff, .drawn = 0xffffff, .doc = &doc};

    memset(&doc, 0, sizeof doc);
    doc.serial = serial + 1;
    doc.kind = kind;
    doc.id = id;
    if (!kind)
        return;
    memcpy(doc.title, kind == PM_UMN_DOC_MAIL ? head[id].subject : keyword[keyword_find(id)].name, sizeof doc.title);
    doc.back_rgb = (uint32_t)(doc_file[4] << 16 | doc_file[5] << 8 | doc_file[6]);
    put_text(&t, doc_file + 0x60, doc_file + doc_len, 2);
    while (t.n && (doc.text[t.n - 1] == ' ' || doc.text[t.n - 1] == '\n'))
        doc.text[--t.n] = 0;
    while (t.spans && doc.span[t.spans - 1].at >= t.n)
        t.spans--;
    doc.spans = t.spans;
    for (int i = 0; i < PM_UMN_IMAGES; i++) {
        PmUmnImage *im = i ? &doc.image[doc.images] : &doc.back;
        int size;
        const unsigned char *p = image_at(i, &size);
        if (!p)
            continue;
        im->size = size;
        if (i) {
            im->x = u16(doc_file + 0x20 + i * 8 + 4);
            im->y = u16(doc_file + 0x20 + i * 8 + 6) - 2 * LINE;
            doc.images++;
        }
        jpeg_size(p, p + size, im);
    }
}

static int doc_load(int kind, int id)
{
    char name[24];
    unsigned char *f;
    int len;

    snprintf(name, sizeof name, "data\\umn\\%04d.uml", id);
    f = read_file(name, &len);
    if (!f || len < 0x60) {
        free(f);
        return 0;
    }
    free(doc_file);
    doc_file = f;
    doc_len = len;
    doc_make(kind, id);
    return 1;
}

static void doc_drop(void)
{
    free(doc_file);
    doc_file = 0;
    doc_len = 0;
    if (doc.kind)
        doc_make(PM_UMN_DOC_NONE, 0);
}

/* ---- the talks ---------------------------------------------------------------------------- */

static void talk_line(Text *pool, int speaker, int motion, int first, const unsigned char *p, int len)
{
    int start = pool->n;

    if (talk.lines >= PM_UMN_LINES || pool->n + 1 >= pool->size)
        return;
    pool->rgb = pool->drawn = 0xffffff;
    put_text(pool, p, p + len, 0);
    while (pool->n > start && pool->dst[pool->n - 1] == '\n')
        pool->dst[--pool->n] = 0;
    while (pool->spans && pool->span[pool->spans - 1].at >= pool->n)
        pool->spans--;
    if (pool->n == start)
        return;
    talk.line[talk.lines].speaker = speaker;
    talk.line[talk.lines].motion = motion;
    talk.line[talk.lines].first = first;
    talk.line[talk.lines++].text = start;
    pool->n++;
}

/* eventNN.txt (UmnEventTextMake): <speech>NN, <char>UKUN or SHION, <mot>N, <msg>text</msg>, </speech>; "\ooo" is
   a byte in octal, \37 waits for a key.  <memo> ... </memo> is not shown. */
static int talk_load(int event)
{
    Text pool = {.dst = talk.pool, .size = (int)sizeof talk.pool, .span = talk.span, .span_max = PM_UMN_LINES};
    unsigned char text[1024], *f;
    const char *p, *end;
    char name[24];
    int len, speaker = PM_UMN_SPEAKER_AI, motion = 0;

    memset(&talk, 0, sizeof talk);
    snprintf(name, sizeof name, "data\\umn\\event%02d.txt", event);
    f = read_file(name, &len);
    if (!f)
        return 0;
    talk.event = event;
    p = (const char *)f;
    end = p + len;
    while (p < end) {
        if (*p != '<') {
            p++;
        } else if (!strncmp(p, "<speech>", 8)) {
            motion = 0;
            p += 8;
        } else if (!strncmp(p, "<char>", 6)) {
            speaker = !strncmp(p + 6, "SHION", 5) ? PM_UMN_SPEAKER_SHION : PM_UMN_SPEAKER_AI;
            p += 6;
        } else if (!strncmp(p, "<mot>", 5)) {
            motion = atoi(p + 5);
            p += 5;
        } else if (!strncmp(p, "<memo>", 6)) {
            p = strstr(p, "</memo>");
            if (!p)
                break;
            p += 7;
        } else if (!strncmp(p, "<msg>", 5)) {
            int n = 0, first = 1;
            for (p += 5; p < end && *p == '\n'; p++)
                ;
            while (p < end && *p != '<') {
                int c = (unsigned char)*p++;
                if (c == '\\')
                    for (c = 0; p < end && *p >= '0' && *p <= '7'; p++)
                        c = (c * 8 + *p - '0') & 0xff;
                if (c == 0x1f) {
                    talk_line(&pool, speaker, motion, first, text, n);
                    n = first = 0;
                    while (p < end && *p == '\n')
                        p++;
                } else if (n < (int)sizeof text) {
                    text[n++] = (unsigned char)c;
                }
            }
            talk_line(&pool, speaker, motion, first, text, n);
        } else {
            p++;
        }
    }
    talk.spans = pool.spans;
    free(f);
    return 1;
}

/* ---- rules ----------------------------------------------------------------------------------- */

/* TopMenu (menu_top_command_check.c:311-324): bit 0x20 of MenuTopCommandLock */
static int lock_get(void)
{
    const int scenario = MenuScenarioNoGet();

    if (event_mode)
        return PM_UMN_OPEN;
    if ((unsigned)scenario - 0x90u < 9u || scenario == 1)
        return PM_UMN_LOCK_STORY;
    return PartyFriendLockCheck(SHION, 1) ? PM_UMN_OPEN : PM_UMN_LOCK_SHION;
}

/* UmnTopMenu (task_umn_top_win.c:452-460) */
static int has_database(void) { return !event_mode && plugins() & 2; }
static int has_simulator(void) { return !event_mode && plugins() & 8; }
static int at_evs(void) { return (GameLoopState.flags & 0x400000) != 0; }

/* UmnSimulation (tsk_umn_simulation_pas.c:429-445) */
static int areas_get(void)
{
    const int scenario = MenuScenarioNoGet();
    if (!has_simulator())
        return 0;
    return scenario >= 388 ? 7 : scenario >= 345 ? 6 : scenario >= 301 ? 5 : scenario >= 162 ? 4 : scenario >= 115 ? 3 : 0;
}

static int box_count(void)
{
    int n = 0;
    while (n < PM_UMN_MAILS && (signed char)SaveData[SAVE_MAIL_BOX + n] >= 0)
        n++;
    return n;
}

static int in_box(int id)
{
    for (int i = box_count(); --i >= 0;)
        if (SaveData[SAVE_MAIL_BOX + i] == id)
            return head[id].known;
    return 0;
}

static int choices_get(int id)
{
    int n = 0;
    for (int i = 0; i < PM_UMN_REPLIES; i++)
        n += head[id].reply[i] != 0;
    return n;
}

/* tsk_umn_mail_pas.c:2114-2153 (whether Reply works), 2200-2204 and 2219 (the money) */
static int reply_get(int id, int *missing)
{
    const int data = UmnMailDataGet(id)[0];

    *missing = 0;
    if (data & MAIL_MINE || !choices_get(id))
        return PM_UMN_REPLY_NONE;
    if (data & MAIL_CHOICE)
        return PM_UMN_REPLY_SENT;
    if (head[id].deadline <= MenuScenarioNoGet())
        return PM_UMN_REPLY_LATE;
    if (UmnMailEventCheck(id))
        return PM_UMN_REPLY_TALK;
    if (dataMoneyBoxChk() < head[id].cost) {
        *missing = head[id].cost - dataMoneyBoxChk();
        return PM_UMN_REPLY_MONEY;
    }
    return PM_UMN_REPLY_OK;
}

int pm_umn_waiting(int *mails, int *unread, int *until)
{
    int n = 0;

    *mails = *unread = *until = 0;
    for (int i = ready ? box_count() : 0; --i >= 0;) {
        const int id = SaveData[SAVE_MAIL_BOX + i], data = UmnMailDataGet(id)[0];
        int missing;
        if (data & MAIL_MINE)
            continue;
        ++*mails;
        *unread += !(data & MAIL_READ);
        const int reply = reply_get(id, &missing);
        if (reply != PM_UMN_REPLY_OK && reply != PM_UMN_REPLY_TALK && reply != PM_UMN_REPLY_MONEY)
            continue;
        if (!n++ || head[id].deadline < *until)
            *until = head[id].deadline;
    }
    return n;
}

int pm_umn_closing(int later, int *cost)
{
    int n = 0;

    *cost = 0;
    if (!ready && !xglCdSync()) /* the field's warning may come before the menu was ever opened: the lists are the disc's, not the save's */
        lists_load();
    for (int i = ready ? box_count() : 0; --i >= 0;) {
        const int id = SaveData[SAVE_MAIL_BOX + i];
        int missing;
        if (UmnMailDataGet(id)[0] & MAIL_MINE)
            continue;
        const int reply = reply_get(id, &missing);
        if (reply != PM_UMN_REPLY_OK && reply != PM_UMN_REPLY_TALK && reply != PM_UMN_REPLY_MONEY)
            continue;
        *cost += head[id].cost > 0 ? head[id].cost : 0;
        n += head[id].deadline <= later;
    }
    return n;
}

void pm_umn_keywords(int *found, int *total)
{
    *found = 0;
    *total = keywords;
    for (int i = 0; i < keywords; i++)
        *found += keyword[i].flag >= 0 && xglFlagsGet(keyword[i].flag, 1) != 0;
}

static int must_reply(int id)
{
    return id == MUST_REPLY_MAIL && !(UmnMailDataGet(id)[0] & MAIL_CHOICE);
}

int pm_umn_must_stay(PmReply *r)
{
    if (open_mail < 0)
        return 0;
    if (UmnMailEventCheck(open_mail)) {
        pm_deny(r, "Shion has something to say about this email first.");
        return 1;
    }
    if (must_reply(open_mail)) {
        pm_deny(r, "This email has to be answered first.");
        return 1;
    }
    return 0;
}

static void attach_get(int id, int *kind, int *what, int *count)
{
    const unsigned char *a = head[id].attach ? UmnMailAttachGet(head[id].attach - 1) : 0;

    *kind = a ? a[0] : PM_UMN_ATTACH_NONE;
    *what = *count = 0;
    switch (*kind) { /* UmnMailAttachSet */
    case PM_UMN_ATTACH_PLUGIN:
        *what = a[1];
        *count = 1;
        break;
    case PM_UMN_ATTACH_ITEM:
    case PM_UMN_ATTACH_WEAPON:
        *what = PM_PACK(*kind == PM_UMN_ATTACH_ITEM ? PM_CAT_ITEM : PM_CAT_WEAPON, a[1]);
        *count = a[2];
        break;
    case PM_UMN_ATTACH_MONEY:
        *count = a[1] * 100;
        for (int i = a[2]; i > 0; i--)
            *count *= 10;
        break;
    }
}

/* What saving it would lose: dataBoxInc (data.c:34) stops at 99 */
static int attach_lost(int kind, int what, int count)
{
    const int over = kind == PM_UMN_ATTACH_ITEM || kind == PM_UMN_ATTACH_WEAPON ? pm_owned(what) + count - 99 : 0;
    return over < 0 ? 0 : over > count ? count : over;
}

static void attach_name(char *dst, int size, int kind, int what)
{
    dst[0] = 0;
    if (kind == PM_UMN_ATTACH_PLUGIN && what < PM_UMN_PLUGINS)
        snprintf(dst, (size_t)size, "%s", plugin_text[what].name);
    else if (kind == PM_UMN_ATTACH_ITEM || kind == PM_UMN_ATTACH_WEAPON)
        pm_name(dst, size, what);
}

/* ---- ops ------------------------------------------------------------------------------------- */

/* PM_UMN_READ's message: what the first reading did.  The PS2 leaves it to the mail's text. */
static void note(PmReply *r, const char *fmt, ...)
{
    const size_t n = strlen(r->msg);
    va_list ap;
    va_start(ap, fmt);
    if (n + 1 < sizeof r->msg) {
        if (n)
            r->msg[n] = ' ';
        xsg_vtrf(r->msg + n + (n != 0), sizeof r->msg - n - (n != 0), NULL, fmt, NULL, 0, ap);
    }
    va_end(ap);
}

#define DISC_BUSY N_("It cannot be read from the disc right now. Try again.")

/* tsk_umn_mail_pas.c:2111-2160.  The text is read first: when that fails nothing has happened. */
static int do_read(PmReply *r, int id)
{
    unsigned char *data;

    if (id < 0 || id >= MAIL_IDS || !in_box(id))
        return pm_bad(r, "no such mail");
    if (open_mail != id && pm_umn_must_stay(r))
        return r->code;
    if (!doc_load(PM_UMN_DOC_MAIL, id))
        return pm_deny(r, DISC_BUSY);
    open_mail = id;
    memset(&talk, 0, sizeof talk);

    data = UmnMailDataGet(id);
    if (!(data[0] & MAIL_READ)) {
        r->val[0] = 1;
        if (head[id].discount) {
            /* TR: what a discount is on, as the subject of "... are 10% cheaper in shops from now on." */
            static const char *const what[4] = {N_("Items"), N_("A.G.W.S."), N_("A.G.W.S. weapons"), N_("A.G.W.S. accessories")}; /* menu_1.c:709-770 */
            SaveData[SAVE_DISCOUNT + head[id].discount - 1] += head[id].discount_levels;
            r->val[6 + head[id].discount - 1] = head[id].discount_levels;
            note(r, N_("%s are %d%% cheaper in shops from now on."), _(what[head[id].discount - 1]), head[id].discount_levels * 10);
        }
        /* UmnKosmosSpecialGetCheck puts these into a box that is emptied after the U.M.N. (overlay 1 has the
           function); a second such mail in one visit overwrites the first one's there, and they are lost.  Taught
           at once instead. */
        for (int i = 0; i < 4; i++)
            if (kosmos_special_tbl[i][0] == id) {
                char tech[3][PM_NAME];
                int n = 0;
                for (int k = 1; k < 4 && kosmos_special_tbl[i][k]; k++, n++) {
                    dataSpecLearnSet(KOSMOS, kosmos_special_tbl[i][k]);
                    r->val[3 + r->val[2]++] = kosmos_special_tbl[i][k];
                    pm_name(tech[n], sizeof tech[n], PM_PACK(PM_CAT_TECH, kosmos_special_tbl[i][k]));
                }
                /* TR: %s are Tech Attacks */
                if (n == 1) note(r, N_("KOS-MOS learned %s."), tech[0]);
                if (n == 2) note(r, N_("KOS-MOS learned %s and %s."), tech[0], tech[1]);
                if (n == 3) note(r, N_("KOS-MOS learned %s, %s and %s."), tech[0], tech[1], tech[2]);
                break;
            }
    }
    data[0] |= MAIL_READ;
    data[1] |= head[id].attach;
    if (UmnMailCompulsionDownLoadCheck(id) == 1) {
        char name[PM_NAME];
        int kind, what, count;
        data[1] |= MAIL_SAVED;
        UmnMailAttachSet(head[id].attach);
        r->val[1] = 1;
        attach_get(id, &kind, &what, &count);
        attach_name(name, sizeof name, kind, what);
        if (kind == PM_UMN_ATTACH_MONEY) {
            char g[32];
            xsg_lang_group(g, sizeof g, count);   /* 4,000 .. 200,000, grouped as the language does */
            note(r, N_("%s G received."), g);
        }
        else
            note(r, count > 1 ? N_("%s x%d saved.") : N_("%s saved."), name, count);
    }
    return r->code = PM_OK;
}

/* tsk_umn_mail_pas.c:2164-2187, 2306-2313 */
static int do_back(PmReply *r)
{
    const int event = open_mail >= 0 ? UmnMailEventCheck(open_mail) : 0;

    r->val[1] = -1;
    if (event) {
        if (!talk_load(event) && xglCdSync())
            return r->val[1] = 0, pm_deny(r, DISC_BUSY);
        UmnMailDataGet(open_mail)[0] |= MAIL_TALKED;
        if (UmnEventEndMailCheck(open_mail))
            r->val[1] = event_end_mail[1];
        r->val[0] = 1;
        return r->code = PM_OK;
    }
    if (pm_umn_must_stay(r))
        return r->val[1] = 0, r->code;
    open_mail = -1;
    memset(&talk, 0, sizeof talk);
    doc_drop();
    return r->code = PM_OK;
}

/* tsk_umn_mail_pas.c:2264-2273 */
static int do_reply(PmReply *r, int id, int choice)
{
    int missing, sent;

    if (id < 0 || id != open_mail)
        return pm_bad(r, "not the open mail");
    if (choice < 0 || choice >= PM_UMN_REPLIES || !head[id].reply[choice])
        return pm_bad(r, "no such reply");
    switch (reply_get(id, &missing)) {
    case PM_UMN_REPLY_OK: break;
    case PM_UMN_REPLY_SENT: return pm_deny(r, "This email has already been answered.");
    case PM_UMN_REPLY_LATE: return pm_deny(r, "It is too late to answer this email.");
    case PM_UMN_REPLY_TALK: return pm_deny(r, "Shion has something to say about this email first.");
    case PM_UMN_REPLY_MONEY: return pm_deny(r, "Not enough money: %d more is needed.", missing);
    default: return pm_deny(r, "This email needs no answer.");
    }
    sent = head[id].reply[choice];
    UmnMailDataGet(id)[0] |= (unsigned char)((choice + 1) << 4);
    UmnMailDataGet(sent)[0] |= MAIL_RECEIVED | MAIL_MINE;
    UmnMailBoxSet(sent);
    if (head[id].cost > 0)
        dataMoneyBoxDec(head[id].cost);
    r->val[0] = sent;
    r->val[1] = dataMoneyBoxChk();
    return r->code = PM_OK;
}

/* tsk_umn_mail_pas.c:2044-2050, 2083, 2287-2292 */
static int do_save_file(PmReply *r, int id)
{
    unsigned char *data;
    int kind, what, count, before, after;

    if (id < 0 || id >= MAIL_IDS || !in_box(id))
        return pm_bad(r, "no such mail");
    data = UmnMailDataGet(id);
    if (!head[id].attach)
        return pm_deny(r, "Nothing is attached to this email.");
    if (data[1] & MAIL_SAVED)
        return pm_deny(r, "This attachment has already been saved.");
    attach_get(id, &kind, &what, &count);
    before = kind == PM_UMN_ATTACH_MONEY ? dataMoneyBoxChk() : kind == PM_UMN_ATTACH_PLUGIN ? 0 : pm_owned(what);
    data[1] |= MAIL_SAVED | head[id].attach;
    UmnMailAttachSet(head[id].attach);
    after = kind == PM_UMN_ATTACH_MONEY ? dataMoneyBoxChk() : kind == PM_UMN_ATTACH_PLUGIN ? 1 : pm_owned(what);
    if (kind == PM_UMN_ATTACH_PLUGIN && doc.kind)
        doc_make(doc.kind, doc.id);
    r->val[0] = kind;
    r->val[1] = what;
    r->val[2] = after - before;
    return r->code = PM_OK;
}

static int do_peek(PmReply *r, int id)
{
    if (id < 0 || id >= MAIL_IDS || !in_box(id))
        return pm_bad(r, "no such mail");
    if (open_mail >= 0)
        return pm_deny(r, "Another email is open.");
    if (!(UmnMailDataGet(id)[0] & (MAIL_READ | MAIL_MINE)))
        return pm_deny(r, "This email has not been read yet.");
    if (!doc_load(PM_UMN_DOC_MAIL, id))
        return pm_deny(r, DISC_BUSY);
    return r->code = PM_OK;
}

static int do_keyword(PmReply *r, int id)
{
    const int i = keyword_find(id);

    if (i < 0)
        return pm_bad(r, "no such keyword");
    if (!has_database())
        return pm_deny(r, "This needs the Database Plug-in.");
    if (keyword[i].flag < 0 || !xglFlagsGet(keyword[i].flag, 1)) /* tya_uml.c find_text */
        return pm_deny(r, "Shion has not come across this keyword yet.");
    if (pm_umn_must_stay(r))
        return r->code;
    if (!doc_load(PM_UMN_DOC_KEYWORD, id))
        return pm_deny(r, DISC_BUSY);
    open_mail = -1;
    memset(&talk, 0, sizeof talk);
    return r->code = PM_OK;
}

/* tsk_umn_simulation_pas.c:462-469, 484 */
static int do_simulate(PmReply *r, int area)
{
    if (area < 0 || area >= PM_UMN_AREAS)
        return pm_bad(r, "no such area");
    if (!has_simulator())
        return pm_deny(r, "This needs the EVS Plug-in.");
    if (area >= areas_get())
        return pm_bad(r, "no such area yet");
    if (!at_evs())
        return pm_deny(r, "This works only at an EVS point.");
    if (pm_umn_must_stay(r))
        return r->code;
    r->val[0] = UmnSimulationNo = UmnSimulationScriptNoTbl[area];
    return r->code = PM_OK;
}

int pm_umn_cmd(const PmCmd *c, PmReply *r)
{
    if (c->op == PM_UMN_TALK_END) {
        memset(&talk, 0, sizeof talk);
        return r->code = PM_OK;
    }
    switch (lock_get()) {
    case PM_UMN_LOCK_STORY: return pm_deny(r, "The U.M.N. cannot be reached right now.");
    case PM_UMN_LOCK_SHION: return pm_deny(r, "The U.M.N. cannot be used without Shion.");
    }
    if (!lists_load())
        return pm_deny(r, DISC_BUSY);
    switch (c->op) {
    case PM_UMN_READ: return do_read(r, c->arg[0]);
    case PM_UMN_BACK: return do_back(r);
    case PM_UMN_REPLY: return do_reply(r, c->arg[0], c->arg[1]);
    case PM_UMN_SAVE_FILE: return do_save_file(r, c->arg[0]);
    case PM_UMN_KEYWORD: return do_keyword(r, c->arg[0]);
    case PM_UMN_SIMULATE: return do_simulate(r, c->arg[0]);
    case PM_UMN_PEEK: return do_peek(r, c->arg[0]);
    }
    return pm_bad(r, "unknown U.M.N. op");
}

/* ---- the snapshot ------------------------------------------------------------------------------ */

static void publish_mail(PmUmnMail *m, int id)
{
    const unsigned char *data = UmnMailDataGet(id);

    m->id = id;
    m->read = (data[0] & MAIL_READ) != 0;
    m->mine = (data[0] & MAIL_MINE) != 0;
    m->replied = (data[0] & MAIL_CHOICE) >> 4;
    m->saved = (data[1] & MAIL_SAVED) != 0;
    m->thread = id;
    m->reply_to = m->next = -1;
    if (!head[id].known)
        return;
    memcpy(m->sender, head[id].sender, sizeof m->sender);
    memcpy(m->subject, head[id].subject, sizeof m->subject);

    attach_get(id, &m->attach, &m->attach_id, &m->attach_count);
    if (!m->saved)
        m->attach_lost = attach_lost(m->attach, m->attach_id, m->attach_count);
    if (head[id].attach && !m->read && !m->saved) {
        m->attach = PM_UMN_ATTACH_UNKNOWN;
        m->attach_id = m->attach_count = 0;
    } else {
        attach_name(m->attach_name, sizeof m->attach_name, m->attach, m->attach_id);
    }

    m->thread = head[id].thread;
    for (int i = 0; i < PM_UMN_REPLIES && m->next < 0; i++) {   /* UmnMailFolderSet: 1816-1825 */
        const int child = head[id].child[i];
        if (child >= 0 && UmnMailDataGet(child)[0] & MAIL_RECEIVED)
            m->next = child;
    }
    for (int from = 0; from < THREADS && m->mine && m->reply_to < 0; from++)    /* tskUmnMailInfo: 291-301 */
        for (int i = 0; i < PM_UMN_REPLIES; i++)
            if (head[from].child[i] == id)
                m->reply_to = from;
}

static void publish_open(PmUmnOpen *o)
{
    const int id = open_mail;

    o->id = id;
    if (id < 0)
        return;
    o->reply = reply_get(id, &o->missing);
    o->cost = head[id].cost;
    o->talk = UmnMailEventCheck(id) != 0;
    o->must_reply = must_reply(id);
    if (o->reply != PM_UMN_REPLY_OK && o->reply != PM_UMN_REPLY_MONEY)
        return;
    for (int i = 0; i < PM_UMN_REPLIES; i++) {
        const int sent = head[id].reply[i];
        if (!sent || sent >= MAIL_IDS)
            continue;
        o->choice[i].id = sent;
        memcpy(o->choice[i].subject, head[sent].subject, sizeof o->choice[i].subject);
        o->choices = i + 1;
    }
}

static void publish_gnosis(PmUmnGnosis *g, int id)
{
    const unsigned char *init, *gain;
    int shown = 0;

    g->id = id;
    g->found = UmnDataBaseMonsterCheck(id);
    if (!g->found)
        return;
    pm_text(g->name, sizeof g->name, *dataEnemyNameGet(id));
    g->analysed = UmnDataBaseAnalisisCheck(id);
    if (!g->analysed)
        return;
    /* UmnInterface (window_tex_load.c:816-855) */
    init = dataUnitInitGet(id);
    gain = dataGainGet(id);
    g->hp = u16(init);
    g->weak = (uint32_t)u16(init + 0x18) & 0x3ff;
    g->exp = s32(gain);
    g->money = u16(gain + 4);
    g->tpts = gain[6];
    g->epts = gain[7];
    g->spts = gain[8];
    if (gain[0x0d] < 11)
        pm_name(g->item, sizeof g->item, PM_PACK(D_004C32F8[gain[0x0d]], gain[0x10]));
    if (gain[0x0e] < 11)
        pm_name(g->rare, sizeof g->rare, PM_PACK(D_004C32F8[gain[0x0e]], gain[0x11]));
    for (int i = 0; i < 10 && shown < 2; i++)
        if (g->weak >> i & 1) {
            const size_t n = strlen(g->weak_text);
            snprintf(g->weak_text + n, sizeof g->weak_text - n, "%s%.2s", shown++ ? " " : "", (const char *)D_004C39A8[i]);
        }
}

void pm_umn_publish(PmUmn *out)
{
    out->locked = lock_get();
    out->event = event_mode;
    out->open.id = -1;
    if (!ready)
        return;
    out->ready = 1;
    out->has_database = has_database();
    out->has_simulator = has_simulator();
    out->money = dataMoneyBoxChk();

    for (int i = box_count(); --i >= 0;) {  /* the newest is the last (tsk_umn_mail_pas.c:1857) */
        PmUmnMail *m = &out->mail[out->mails++];
        publish_mail(m, SaveData[SAVE_MAIL_BOX + i]);
        out->unread += !m->read && !m->mine;
    }
    publish_open(&out->open);
    out->doc = doc;
    out->talk = talk;

    for (int i = 0; i < PM_UMN_GNOSIS; i++) {
        out->gnosis[i].id = GNOSIS_FIRST + i;
        if (out->has_database) {
            publish_gnosis(&out->gnosis[i], GNOSIS_FIRST + i);
            out->gnosis_found += out->gnosis[i].found;
        }
    }
    out->keywords = keywords;
    for (int i = 0; i < keywords; i++) {
        PmUmnKeyword *k = &out->keyword[i];
        k->id = keyword[i].id;
        k->letter = keyword[i].letter;
        if (out->has_database && keyword[i].flag >= 0 && xglFlagsGet(keyword[i].flag, 1)) {
            k->found = 1;
            memcpy(k->name, keyword[i].name, sizeof k->name);
            out->keywords_found++;
        }
    }

    for (int i = 0; i < PM_UMN_PLUGINS; i++)
        if (plugins() >> i & 1) {
            out->plugin[i] = plugin_text[i];
            out->plugin[i].owned = 1;
        }
    out->at_evs = at_evs();
    out->areas = areas_get();
    for (int i = 0; i < out->areas; i++) {
        out->area[i].number = UmnSimulationScriptNoTbl[i];
        pm_text(out->area[i].name, sizeof out->area[i].name, ListText[i]);
    }
}

void pm_umn_open(void)
{
    UmnSimulationNo = 0;
    pm_umn_close();
    lists_load();
}

/* UmnMain2 (tsk_umn_object_task_main.c:267): the story's own way in, whatever the menu's lock says.  1 opens the
   newest mail at once (tsk_umn_mail_pas.c:1937). */
void pm_umn_open_event(int newest)
{
    pm_umn_open();
    event_mode = 1;
    if (newest == 1 && ready && box_count()) {
        PmReply r;
        memset(&r, 0, sizeof r);
        do_read(&r, SaveData[SAVE_MAIL_BOX + box_count() - 1]);
    }
}

void pm_umn_close(void)
{
    event_mode = 0;
    open_mail = -1;
    memset(&talk, 0, sizeof talk);
    doc_drop();
}
