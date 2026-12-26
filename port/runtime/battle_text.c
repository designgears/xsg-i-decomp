/*
 * The battle's messages as they were laid out for the game's own font: lines broken by hand, indented with full-width
 * spaces, titles centred with runs of them, a technique's name and its type apart by a gap.  Here they become what
 * they say, and xsg-gpu lays that out for its own type:
 *
 *   title   what the page is about: "<Boost>", "[GUARD] (2 AP consumed)", "Warning!"; who speaks; a technique's name
 *   note    what stands beside it: "2 AP", "Ether, Fire"
 *   text    the rest.  A line feed starts a line, two a paragraph; lines that only ran on are joined again.  In a list
 *           ("[button][button]   Spell Ray") a tab stands between what is pressed and what it does.
 *
 * Input and output are UTF-8 as pm_text() makes it, buttons and pictures as PM_GLYPH_* characters.
 */
#include "battle_text.h"

#include "pcmenu/pm.h"
#include "xsg_lang.h"

#include <stdio.h>
#include <string.h>

#define ARROW "\xe2\x86\x92"
#define DOT "\xc2\xb7"
#define ROOM 49             /* letters in a line of the game's window */

static int glyph(const char *p) { return (unsigned char)p[0] == 0xee && (unsigned char)p[1] == 0x80; }

static const char *past(const char *p)      /* the spaces */
{
    while (*p == ' ')
        p++;
    return p;
}

/* A picture is as wide as two letters */
static int width(const char *s)
{
    int n = 0;
    for (; *s; s++)
        n += ((*s & 0xc0) != 0x80) + glyph(s);
    return n;
}

int xsg_text_letters(const char *s)
{
    int n = 0;
    for (; *s; s++)
        n += (*s & 0xc0) != 0x80;
    return n;
}

/* One space where there were several, none before a comma, one on each side of an arrow; "the [picture] Button" is the
   picture.  In place, in `size` bytes: the arrows' spaces may make it longer, and what does not fit is left out. */
static void tidy(char *s, size_t size)
{
    char out[320], *d = out;
    const char *p = past(s), *const end = out + (size < sizeof out ? size : sizeof out) - 8;   /* (one pass writes up to 5) */

    while (*p && d < end) {
        if (*p == ' ') {
            p = past(p);
            if (*p && !strchr(",.;:!?)", *p))
                *d++ = ' ';
        } else if (!strncmp(p, ARROW, 3)) {
            if (d > out && d[-1] != ' ')
                *d++ = ' ';
            memcpy(d, p, 3);
            d += 3;
            p = past(p + 3);
            if (*p)
                *d++ = ' ';
        } else if (glyph(p)) {
            const char *q = past(p + 3);
            const int button = !strncmp(q, "Button", 6) && !((q[6] | 0x20) >= 'a' && (q[6] | 0x20) <= 'z');
            if (button && d - out >= 4 && !strncmp(d - 4, "the ", 4))
                d -= 4;
            memcpy(d, p, 3);
            d += 3;
            p = button ? q + 6 : p + 3;
        } else {
            *d++ = *p++;
        }
    }
    while (d > out && d[-1] == ' ')
        d--;
    *d = 0;
    while (d - out >= 3 && !strcmp(d - 3, ARROW)) {     /* "This is the Event Slot! =>=>" */
        d -= 3;
        while (d > out && d[-1] == ' ')
            d--;
        *d = 0;
    }
    strcpy(s, out);
}

/* `[picture][picture]   "Name"`, `- [picture] & [letter] <=> "Name"`: the pictures (of two that mean the same the
   last), a tab, the name.  0: some other line. */
static int listed(char *s)
{
    char out[320], *d = out;
    const char *p = past(s), *q;
    int n = 0, gap = 0;

    if (!strncmp(p, DOT, 2))
        p = past(p + 2);
    for (;; n++) {
        q = past(p);
        gap = (int)(q - p);
        if (n && *q == '&') {
            q = past(q + 1);
            if (!glyph(q))
                return 0;
            d -= 3, n--;
        }
        if (!glyph(q) || n == 8 || (n && gap > 1))
            break;
        memcpy(d, q, 3);
        d += 3, p = q + 3;
    }
    if (!n || glyph(q) || !*q)
        return 0;
    if (!strncmp(q, ARROW, 3)) {
        q = past(q + 3);
        if (glyph(q))
            return 0;
    } else if (gap < 2 || strchr(",.;:!?)&", *q)) {
        return 0;
    }
    *d++ = '\t';
    for (; *q && d < out + sizeof out - 1; q++)
        if (*q != '"')
            *d++ = *q;
    *d = 0;
    char *const name = strchr(out, '\t') + 1;
    tidy(name, sizeof out - (size_t)(name - out));
    strcpy(s, out);
    return 1;
}

/* "[GUARD] (2 AP consumed)" */
static void titled(BattleText *t, const char *line)
{
    const char close = *line == '<' ? '>' : *line == '[' ? ']' : 0;
    char *p;
    int ap, i, caps = 1;

    snprintf(t->title, sizeof t->title, "%s", line + (close != 0));
    if (close && (p = strchr(t->title, close)) != 0) {
        *p = 0;
        line = strchr(line, close) + 1;
        line = past(line);
        if (*line == '(') {
            snprintf(t->note, sizeof t->note, "%s", line + 1);
            if ((p = strrchr(t->note, ')')) != 0)
                *p = 0;
            if (sscanf(t->note, "%d AP", &ap) == 1)
                snprintf(t->note, sizeof t->note, "%d AP", ap);
        }
    }
    p = t->title;
    i = (int)strlen(p);
    if (i && p[i - 1] == '!')
        p[--i] = 0;
    for (i = 0; p[i]; i++)
        caps &= p[i] >= 'A' && p[i] <= 'Z';
    for (i = 1; caps && p[i]; i++)          /* "GUARD": as the menu here writes it */
        p[i] |= 0x20;
}

/* "Thunder    E/L": the type's letters stand apart from the name */
static int technique(BattleText *t, const char *raw)
{
    static const struct { const char *code, *means; } kind[] = {
        {"E", N_("Ether")}, {"P", N_("Physical")}, {"S", N_("Status")}, {"B", N_("Beam")}, {"L", N_("Lightning")}, {"F", N_("Fire")}, {"I", N_("Ice")},
        {"Sp", N_("Spirit")}, {"SP", N_("Spirit")}};
    char line[160], *code, *part;
    int n = (int)strlen(past(raw)), said = 0;
    unsigned i;

    if (n >= (int)sizeof line)
        return 0;
    strcpy(line, past(raw));
    while (n && line[n - 1] == ' ')
        line[--n] = 0;
    code = strrchr(line, ' ');
    if (!code || code == line || strlen(code + 1) > 5 || (code[-1] != ' ' && (!code[1] || code[2] != '/')))
        return 0;
    *code++ = 0;
    t->note[0] = 0;
    for (part = strtok(code, "/"); part; part = strtok(0, "/")) {
        for (i = 0; i < sizeof kind / sizeof kind[0] && strcmp(part, kind[i].code); i++)
            ;
        if (i == sizeof kind / sizeof kind[0]) {
            if (*part != '?')
                return 0;
            continue;
        }
        n = (int)strlen(t->note);
        snprintf(t->note + n, sizeof t->note - (unsigned)n, said++ ? ", %s" : "%s", _(kind[i].means));
    }
    tidy(line, sizeof line);
    snprintf(t->title, sizeof t->title, "%.60s", line);
    return 1;
}

static int lower(char c) { return c >= 'a' && c <= 'z'; }

/* A notice's first line stands for itself: a name over what it does.  0: a sentence that goes on */
static int heads(const char *line, const char *rest)
{
    const char *p = past(line);
    int n = (int)strlen(p), r = (int)strlen(rest);

    while (n && p[n - 1] == ' ')
        n--;
    rest = past(rest);
    while (r && (rest[r - 1] == ' ' || rest[r - 1] == '\n' || !rest[r - 1]))
        r--;
    return n && *p != '"' && *rest && !lower(*rest) && !strchr(".,", p[n - 1]) && !(r > 0 && rest[r - 1] == '.' && !strchr("!?]", p[n - 1]));
}

static void add(BattleText *t, const char *between, const char *line)
{
    const unsigned n = (unsigned)strlen(t->text);
    if (n + strlen(between) + strlen(line) < sizeof t->text)
        snprintf(t->text + n, sizeof t->text - n, "%s%s", between, line);
}

void xsg_battle_text(BattleText *t, const char *game, int page)
{
    char all[640], line[320], *p, *next;
    int n = 0, wide = 0, row = 0, para = 0;

    memset(t, 0, sizeof *t);
    snprintf(all, sizeof all, "%s", game);
    for (p = all; p; p = next) {
        const char *first;
        int w, is_row, is_note, stop;

        next = strchr(p, '\n');
        if (next)
            *next++ = 0;
        first = past(p);
        if (!*first) {
            para = n > 0;
            continue;
        }
        snprintf(line, sizeof line, "%.300s", p);
        w = width(first);
        if (!n && !t->title[0]) {
            if (page && (*first == '<' || *first == '[' || (first - p >= 8 && !glyph(first)) ||
                         (first[strlen(first) - 1] == '!' && !strchr(first, ' ') && next && *past(next)))) {
                tidy(line, sizeof line);
                titled(t, line);
                continue;
            }
            if (!page && !(next && *past(next)) && (first - p >= 8 || (*first == '<' && strchr(first, '>')))) {
                tidy(line, sizeof line);                    /* centred with spaces, between empty lines */
                titled(t, line);
                t->kind = BT_CHAPTER;
                continue;
            }
            if (!page && technique(t, line))
                continue;
            if (!page && next && (*past(next) == '"' || (strchr(next, '"') && strchr(next, '"') == strrchr(next, '"') && *first != '"'))) {
                tidy(line, sizeof line);                    /* somebody speaks */
                snprintf(t->title, sizeof t->title, "%.60s", line);
                t->kind = BT_SPEECH;
                continue;
            }
            if (!page && next && heads(line, next)) {
                tidy(line, sizeof line);
                if (*line == '[' && (p = strchr(line, ']')) != 0)
                    *p = 0;
                snprintf(t->title, sizeof t->title, "%.60s", line + (*line == '['));
                continue;
            }
        }
        is_row = page && listed(line);
        if (!is_row)
            tidy(line, sizeof line);
        if (is_row && !n && !t->title[0] && strchr(first, '"') && !(next && strstr(next, "\""))) {
            *strchr(line, '\t') = ' ';                      /* one picture, and then what it does */
            snprintf(t->title, sizeof t->title, "%.60s", line);
            continue;
        }
        /* It ran on, unless its first word would still have fitted the line before, which ended a sentence */
        is_note = *line == '(' || *line == '[' || *line == '<';
        {
            const char *sp = strchr(first, ' ');
            const char last = n && t->text[0] ? t->text[strlen(t->text) - 1] : 0;
            const int fits = wide + 1 + (sp ? (int)(sp - first) : w) <= ROOM;
            stop = fits && ((last && strchr(".!?:)", last) && !lower(*line)) || is_note);
        }
        add(t, !n ? "" : para ? "\n\n" : is_row || row || stop ? "\n" : " ", line);
        n++;
        wide = w, row = is_row, para = 0;
    }
    if (t->kind == BT_SPEECH) {                                        /* his name stands there: no quotation marks */
        const unsigned len = (unsigned)strlen(t->text);
        if (len && t->text[len - 1] == '"')
            t->text[len - 1] = 0;
        if (*t->text == '"') {
            p = (char *)past(t->text + 1);
            memmove(t->text, p, strlen(p) + 1);
        }
    }
    if (!page && !t->title[0] && !strchr(t->text, '\n') && strlen(t->text) < sizeof t->title) {
        strcpy(t->title, t->text);                          /* a name alone */
        t->text[0] = 0;
    }
}
