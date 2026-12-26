/* The native PC menu, game side: helpers shared by the pages.  See pm_common.h. */
#include "pm_common.h"

#include <stdarg.h>

#include "../xsg_rt.h"
#include "../xsg_mods_game.h"

/* the game's (menu_1.c, xgl_font.c, e_message.c) */
typedef struct {
    const char *name;
    const char *desc;
    const char *sort;
} PmGameText;
extern PmGameText *MenuTextGet(int packed);
extern int MenuBoxChk(int packed);
extern unsigned char xglFontGetSPcodeSize(unsigned char code, unsigned char *text);
extern short D_004DA920[4]; /* the sprite of the inline icons 0..3: uv table 2 (the pad's buttons) << 8 | entry */

static int put_utf8(char *d, int room, unsigned c)
{
    if (c < 0x80) {
        if (room < 1)
            return 0;
        d[0] = (char)c;
        return 1;
    }
    if (c < 0x800) {
        if (room < 2)
            return 0;
        d[0] = (char)(0xc0 | c >> 6);
        d[1] = (char)(0x80 | (c & 63));
        return 2;
    }
    if (room < 3)
        return 0;
    d[0] = (char)(0xe0 | c >> 12);
    d[1] = (char)(0x80 | ((c >> 6) & 63));
    d[2] = (char)(0x80 | (c & 63));
    return 3;
}

/* The JIS X 0208 rows the US text uses: punctuation (row 1), full-width digits and letters (row 3).
   Anything else (a fan translation's own glyph page) is one '?'. */
static unsigned jis(int hi, int lo)
{
    static const struct { unsigned short jis, uni; } row1[] = {
        {0x2121, ' '}, {0x2122, ','}, {0x2123, '.'}, {0x2124, ','}, {0x2125, '.'}, {0x2126, 0xb7}, {0x2127, ':'},
        {0x2128, ';'}, {0x2129, '?'}, {0x212a, '!'}, {0x2131, '~'}, {0x2132, '_'}, {0x213c, '-'}, {0x213d, '-'},
        {0x213e, '-'}, {0x213f, '/'}, {0x2140, '\\'}, {0x2141, '~'}, {0x2143, '|'}, {0x2144, 0x2026}, {0x2146, '\''},
        {0x2147, '\''}, {0x2148, '"'}, {0x2149, '"'}, {0x214a, '('}, {0x214b, ')'}, {0x214e, '['}, {0x214f, ']'},
        {0x215a, '['}, {0x215b, ']'}, {0x222a, 0x2192}, {0x222b, 0x2190}, {0x222c, 0x2191}, {0x222d, 0x2193},
        {0x215c, '+'}, {0x215d, '-'}, {0x215f, 0xd7}, {0x2161, '='}, {0x2163, '<'}, {0x2164, '>'}, {0x2173, '%'},
        {0x2174, '#'}, {0x2175, '&'}, {0x2176, '*'}, {0x2177, '@'},
        {0x217b, PM_GLYPH_CIRCLE}, {0x2222, PM_GLYPH_SQUARE}, {0x2224, PM_GLYPH_TRIANGLE}, /* "Press [] at AP6" */
        {0x224d, 0x2192}, {0x224e, 0x2192}, {0x2169, PM_GLYPH_MALE}, /* the battle's texts */
        {0x2641, 0x3b1}, {0x2642, 0x3b2}, /* alpha, beta */
    };
    const int c = (hi & 0x7f) << 8 | (lo & 0x7f);
    if (c >= 0x2330 && c <= 0x237a)
        return (unsigned)(c & 0x7f);
    for (unsigned i = 0; i < sizeof row1 / sizeof row1[0]; ++i)
        if (row1[i].jis == c)
            return row1[i].uni;
    return '?';
}

/* The game's own font page, 0xD0C1..: "#47" in a text is number 0x47.  Read off font1.tex. */
static const unsigned short font_page[] = {
    0xc6, 0xc0, 0xc2, 0xc4, 0xc1, 0xc5, 0xc3, 0xc7, 0xc9, 0xca, 0xcb, 0xc8, 0xcd, 0xce, 0xcf, 0xcc,
    0xd0, 0xd1, 0x152, 0xd3, 0xd4, 0xd6, 0xd2, 0xd5, 0xd8, 0xda, 0xdb, 0xdc, 0xd9, 0xdd, 0x178, ' ',
    0xe6, 0xe0, 0xe2, 0xe4, 0xe1, 0xe5, 0xe3, 0xe7, 0xe9, 0xea, 0xeb, 0xe8, 0xfb01, 0xfb02, 0xed, 0xee,
    0xef, 0xec, 0xf1, 0x153, 0xf3, 0xf4, 0xf6, 0xf2, 0xf5, 0xf8, 0xfa, 0xfb, 0xfc, 0xf9, 0xfd, 0xff,
    '|', 0xa3, 0xa5, 0x192, '$', 0xa2, 0x20ac, 0x2122, 0xa9, 0xae, '@', 0xaa, 0xba, 0x2020, 0x2021, 0xa7,
    0xb6, '*', '!', 0xa1, '?', 0xbf, '.', ',', ';', ':', '\'', '"', '\'', '\'', '"', '"',
    ',', '"', 0x2026, 0x2025, '<', '>', 0xab, 0xbb, '(', ')', '[', ']', '{', '}', '|', 0xaf,
    '_', '/', '\\', 0xb7, 0xb4, '^', 0xa8, '`', 0xb0, '~', 0xaf, 0x2d8, 0x2d9, 0x2c7, 0x2dd, ' ',
    0xb8, 0x2db, '#', '%', 0x2030, '~', 0x2014, '(', ')', '[', ']', 0x25cb, 0xd7, 0x25b3, 0x25a1, 0xde,
    0xfe, 0x3b2, '^', 0x160, 0x161, 0xb1, 0xb9, 0xb2, 0xb3, '=', '-', '+', 0xd7, 0xf7, ' ', ' ',
    '-', 0xea, 0xe9, '&', '$', 0xf0, 0xb5, 0xbc, 0xbd, 0xbe, 0xa4, 0xa6, 0x20a1, 'I',
};

unsigned pm_font_glyph(int i)
{
    return i >= 0 && i < (int)(sizeof font_page / sizeof font_page[0]) ? font_page[i] : '?';
}

/* The pictures inside the battle's messages (e_message.c eMessageDrawType01), by their code */
static unsigned message_icon(int code)
{
    static const unsigned short icon[] = {PM_GLYPH_CIRCLE, PM_GLYPH_SQUARE, PM_GLYPH_TRIANGLE, PM_GLYPH_CROSS,      /* 0x1b.. */
        PM_GLYPH_SLOT_CRITICAL, PM_GLYPH_SLOT_BOOST, PM_GLYPH_SLOT_POINTS, PM_GLYPH_SLOT_NONE};
    static const unsigned short type[] = {PM_GLYPH_BIO, PM_GLYPH_MECH, PM_GLYPH_GNOSIS, PM_GLYPH_BIO1, PM_GLYPH_MECH1,
        PM_GLYPH_GNOSIS1};                                                                                          /* 0x3a.. */
    return code >= 0x1b && code <= 0x22 ? icon[code - 0x1b] : code >= 0x3a && code <= 0x3f ? type[code - 0x3a] : 0;
}

static void convert(char *dst, int size, const char *game)
{
    static const unsigned short pad[4] = {PM_GLYPH_CIRCLE, PM_GLYPH_SQUARE, PM_GLYPH_TRIANGLE, PM_GLYPH_CROSS}; /* pad_uv's order */
    const unsigned char *p = (const unsigned char *)game;
    int n = 0;

    if (size <= 0)
        return;
    while (p && *p) {
        unsigned c = *p, u;
        if (c == 0x1e) { /* an inline icon (e_message.c eMessageDrawType01) */
            u = p[1] < 4 ? pad[D_004DA920[p[1]] & 3] : message_icon(p[1]);
            p += p[1] ? 2 : 1;
            if (!u)
                continue;
        } else if (c == 0x1f) {
            break; /* waits for a key: another page */
        } else if (c == '\n') {
            u = c;
            p++;
        } else if (c < 0x20) {
            p += 1 + xglFontGetSPcodeSize((unsigned char)c, (unsigned char *)p);
            continue;
        } else if (c < 0x80) {
            u = c;
            p++;
        } else {
            if (!p[1])
                break;
            u = c >= 0xd8 ? xsg_text_glyph((int)c, p[1]) /* a translation's own letters (mods_text.c) */
              : c >= 0xd0 ? pm_font_glyph(((int)c - 0xd0) * 94 + p[1] - 0xc1) : jis((int)c, p[1]);
            p += 2;
        }
        c = (unsigned)put_utf8(dst + n, size - 1 - n, u);
        if (!c)
            break;
        n += (int)c;
    }
    while (n && (dst[n - 1] == ' ' || dst[n - 1] == '\n'))
        n--;
    dst[n] = 0;
}

int pm_text_as(char *dst, int size, const char *game, const char *kind)
{
    char named[1024];   /* a mod's name for it (mods_text.c, text/ "name: ..."): read here, never written into the game's data */
    const int is = xsg_text_name(game, kind, named, sizeof named);
    convert(dst, size, is ? named : game);
    return is;
}

void pm_text(char *dst, int size, const char *game)
{
    pm_text_as(dst, size, game, 0);
}

/* a packed id's kind of name, as xsg_text.py names.po has it (MenuTextGet's categories, PM_CAT_*) */
static const char *kind_of(int packed)
{
    static const char *const kind[] = {0, "item", "key item", "weapon", "ammo", "accessory", "character", "character",
        "skill", "ether", "tech", "frame", "engine"};
    const unsigned c = (unsigned)PM_CAT_OF(packed);
    return c < sizeof kind / sizeof kind[0] ? kind[c] : 0;
}

void pm_name(char *dst, int size, int packed)
{
    const PmGameText *t = PM_ID_OF(packed) ? MenuTextGet(packed) : 0;
    pm_text_as(dst, size, t ? t->name : 0, kind_of(packed));
}

static int letter(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }
void pm_words(char *s, int size)
{
    /* English: these words go into the disc's English texts (a translation of those is a mod's text/, with its own words) */
    static const struct { const char *is, *means; } word[] = {
        {"Phys Atk", "Physical attack"}, {"Phys atk", "Physical attack"}, {"Phys Def", "Physical defense"}, {"Phys def", "Physical defense"},
        {"Phys Status Clear", "Cures physical status ailments"}, {"Phys", "Physical"}, {"Ether Atk", "Ether attack"}, {"Ether Def", "Ether defense"},
        {"counteratk", "counterattack"}, {"Atk", "Attack"}, {"atk", "attack"}, {"Def", "Defense"}, {"def", "defense"},
        {"Slsh", "Slash"}, {"Prce", "Pierce"}, {"F-type", "Fire-type"}, {"L-type", "Lightning-type"}, {"I-type", "Ice-type"},
        {"B-type", "Beam-type"}, {"Sp-type", "Spirit-type"}, {"St-type", "Status-type"}, {"St changes", "status changes"},
        {"St abnormalities", "status ailments"}, {"M enemies", "Mech enemies"}, {"B & G enemies", "Bio and Gnosis enemies"},
        {"B, G types", "Bio and Gnosis types"}, {"M types", "Mech types"}, {"B types", "Bio types"}, {"G types", "Gnosis types"},
        {"BG", "Boost Gauge"}, {"recovery/Low", "recovery (low)"}, {"recovery/Mid", "recovery (medium)"}, {"recovery/High", "recovery (high)"},
        {"recovery/Max", "recovery (full)"}};
    unsigned i;
    char *p;

    for (p = s; *p; p++)
        for (i = 0; i < sizeof word / sizeof word[0]; i++) {
            if (*p != *word[i].is) /* most letters start no word: every item's text goes through here each time a menu opens */
                continue;
            const int n = (int)strlen(word[i].is), m = (int)strlen(word[i].means), rest = (int)strlen(p);
            if (strncmp(p, word[i].is, (unsigned)n) || (p > s && letter(p[-1])) || letter(p[n]) || (p - s) + rest - n + m + 1 > size)
                continue;
            memmove(p + m, p + n, (unsigned)(rest - n) + 1);
            memcpy(p, word[i].means, (unsigned)m);
            p += m - 1;
            break;
        }
}

void pm_place(char *s)
{
    /* All of these are in endou\mapex.bin, the places of the Segment Addresses.  CrewQtr, ComCtr and CmdCtr are written
       out nowhere on the disc.  The save list (savemap.bin) says "Kukai", "Nephilim" and "Gnosis" where mapex.bin says
       "Foundation", "Song of Nephilim" and "Cathedral Ship": one name each for the player, the Kukai Foundation's as the
       story's own words have it. */
    static const struct { const char *is, *means; } place[] = {
        {"Enc.", N_("Encephalon")}, {"P.M.", N_("Proto Merkabah")}, {"U-TIC BS", N_("U-TIC Battleship")},
        {"ShionRm.", N_("Shion's Quarters")}, {"Control Rm.", N_("Control Room")}, {"Kukai", N_("Kukai Foundation")},
        {"Foundation", N_("Kukai Foundation")}, {"Nephilim", N_("Song of Nephilim")}, {"Gnosis", N_("Cathedral Ship")}};
    for (unsigned i = 0; i < sizeof place / sizeof place[0]; i++)
        if (!strcmp(s, place[i].is))
            snprintf(s, PM_NAME, "%s", _(place[i].means));
    const char *t = _(s);       /* the disc's own names of the places the Log names too (pm_log.c area_word): one name each */
    if (t != s)
        snprintf(s, PM_NAME, "%s", t);
    for (char *p = s; (p = strstr(p, "##")) != 0; ++p)      /* the font's escape for one '#': "Lab ##1" */
        memmove(p, p + 1, strlen(p));
}

void pm_desc(char *dst, int size, int packed)
{
    const PmGameText *t = PM_ID_OF(packed) ? MenuTextGet(packed) : 0;
    char kind[40];
    snprintf(kind, sizeof kind, "%s description", kind_of(packed) ? kind_of(packed) : "");
    if (!pm_text_as(dst, size, t ? t->desc : 0, kind))
        pm_words(dst, size);    /* the original's shorthand; a mod's own words are its own */
}

int pm_owned(int packed)
{
    return PM_ID_OF(packed) ? MenuBoxChk(packed) : 0;
}

int pm_deny(PmReply *r, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    xsg_vtrf(r->msg, sizeof r->msg, NULL, fmt, NULL, 0, ap);
    va_end(ap);
    return r->code = PM_DENIED;
}

int pm_bad(PmReply *r, const char *what)
{
    xsg_logf("[pm] bad command: %s\n", what);
    snprintf(r->msg, sizeof r->msg, "%s", what);
    return r->code = PM_BAD;
}
