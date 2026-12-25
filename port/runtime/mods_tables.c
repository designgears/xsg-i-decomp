/*
 * Mods, game side: tables (port/docs/MODS.md, "Tables").  A mod's .csv files in tables/ give, row by row,
 * values of the game's own tables; port/tools/mods/xsg_tables.py exports the disc's as they are.  They sit in two disc
 * files, which get a mod's rows as the game loads them (mods_game.c xsg_mod_open), as texts do: without a mod
 * that has one of these .csv files the game reads the disc's file untouched, and a value no mod names stays
 * the disc's.  When two mods have the same value, the first mod's is taken.
 *
 * This is the one place where a mod changes enemies' values: enemies.csv, put into yamamoto\batdat.bin's
 * unit and gain records by apply_csv below.
 */
#include "xsg_mods.h"
#include "xsg_mods_game.h"
#include "xsg_rt.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#define BATDAT "yamamoto\\batdat.bin"   /* ov01 dataBatDatLoad: the battle data, read once at boot */
#define SHOPS "endou\\shop\\shopdata.bin" /* menu_shop.c: 20 shops of 0x170 bytes */

/* A table's records in a file: where they start (the file's word at header, or the file's start when -1), the
   size of one, the id of the first.  A .csv may fill two kinds of record of the same id (enemies.csv: a unit's
   values and what it gives); the second's own columns are named with its prefix. */
typedef struct { const char *csv, *file; int header, size, first; const char *prefix; } Part;
static const Part kPart[] = {
    {"items.csv", BATDAT, 0x24, 20, 1, ""},
    {"weapons.csv", BATDAT, 0x1C, 32, 1, ""},
    {"ammo.csv", BATDAT, 0x28, 14, 1, ""},
    {"accessories.csv", BATDAT, 0x2C, 16, 1, ""},
    {"enemies.csv", BATDAT, 0x08, 0x34, 1, ""},          /* ov01 dataUnitInitGet: what a battle starts from */
    {"enemies.csv", BATDAT, 0x34, 20, 33, "gain_"},     /* ov01 dataGainGet: experience, money, points, drops */
    {"shops.csv", SHOPS, -1, 0x170, 1, ""},
};
#define PARTS (int)(sizeof kPart / sizeof kPart[0])
#define BATDAT_WORDS 20     /* the header's offsets of batdat.bin's parts: 0x08 .. 0x4C */

/* The columns that have a name (the game's code reads them so: the comments say where); every other byte of a
   record is a column of its own, prefix + "x" + its offset in hex (x0B), so all of a record can be changed.
   type: 'B' byte, 'b' signed byte, 'H' 16 bits, 'h' signed 16 bits, 'i' signed 32 bits, 'L' a list of n ids
   (16 bits each, 0 after the last).  port/tools/mods/xsg_tables.py reads this list: one column a line. */
typedef struct { const char *csv; int part; const char *name; int off; char type; int n; } Col;
static const Col kCol[] = {
    {"items.csv", 0, "price", 0x00, 'i', 1},              /* menu_1.c MenuBoxMoneyGet */
    {"items.csv", 0, "use", 0x04, 'H', 1},                /* 0x4000: in battle (pm_items.c consumable) */
    {"items.csv", 0, "amount", 0x0A, 'B', 1},
    {"items.csv", 0, "effect", 0x0C, 'H', 1},             /* 1 HP, 2 EP, 8 revive, 0x200 S, 0x400 E, 0x800 T points */
    {"weapons.csv", 0, "price", 0x02, 'i', 1},
    {"weapons.csv", 0, "who", 0x08, 'H', 1},              /* who may equip it, a bit each */
    {"weapons.csv", 0, "kind", 0x0C, 'H', 1},             /* 0x4000: an A.G.W.S.'s */
    {"weapons.csv", 0, "mounts", 0x0E, 'B', 1},
    {"weapons.csv", 0, "ap", 0x0F, 'B', 1},               /* pm_agws.c */
    {"weapons.csv", 0, "weight", 0x11, 'B', 1},
    {"weapons.csv", 0, "wagl", 0x12, 'h', 1},
    {"weapons.csv", 0, "ammo", 0x1A, 'H', 1},
    {"ammo.csv", 0, "price", 0x06, 'i', 1},
    {"ammo.csv", 0, "weapon", 0x0C, 'H', 1},
    {"accessories.csv", 0, "price", 0x00, 'i', 1},
    {"accessories.csv", 0, "kind", 0x0A, 'H', 1},         /* pm_items.c pm_look */
    {"accessories.csv", 0, "armor", 0x0C, 'B', 1},        /* an A.G.W.S. part's (pm_agws.c) */
    {"accessories.csv", 0, "skill", 0x0E, 'H', 1},        /* the skill it teaches (pm_shop.c) */
    {"enemies.csv", 0, "hp", 0x00, 'H', 1},               /* pm_agws.c Org: the same shape */
    {"enemies.csv", 0, "ep", 0x02, 'H', 1},
    {"enemies.csv", 0, "str", 0x04, 'H', 1},
    {"enemies.csv", 0, "vit", 0x06, 'H', 1},
    {"enemies.csv", 0, "eatk", 0x08, 'H', 1},
    {"enemies.csv", 0, "edef", 0x0A, 'H', 1},
    {"enemies.csv", 0, "dex", 0x0C, 'b', 1},
    {"enemies.csv", 0, "eva", 0x0D, 'b', 1},
    {"enemies.csv", 0, "agl", 0x0E, 'b', 1},
    {"enemies.csv", 0, "weak", 0x18, 'H', 1},             /* pm_umn.c publish_gnosis: a bit each */
    {"enemies.csv", 0, "flags", 0x1C, 'H', 1},
    {"enemies.csv", 1, "exp", 0x00, 'i', 1},              /* pm_umn.c publish_gnosis */
    {"enemies.csv", 1, "money", 0x04, 'H', 1},
    {"enemies.csv", 1, "tpts", 0x06, 'B', 1},
    {"enemies.csv", 1, "epts", 0x07, 'B', 1},
    {"enemies.csv", 1, "spts", 0x08, 'B', 1},
    {"enemies.csv", 1, "item_kind", 0x0D, 'B', 1},
    {"enemies.csv", 1, "rare_kind", 0x0E, 'B', 1},
    {"enemies.csv", 1, "item", 0x10, 'B', 1},
    {"enemies.csv", 1, "rare", 0x11, 'B', 1},
    {"shops.csv", 0, "items", 0x000, 'L', 20},             /* menu_shop.c MenuShopSortSet, D_004C7738 */
    {"shops.csv", 0, "character_weapons", 0x028, 'L', 20},
    {"shops.csv", 0, "character_accessories", 0x050, 'L', 20},
    {"shops.csv", 0, "character_ammo", 0x078, 'L', 20},
    {"shops.csv", 0, "agws_weapons", 0x0A0, 'L', 20},
    {"shops.csv", 0, "agws_accessories", 0x0C8, 'L', 20},
    {"shops.csv", 0, "agws_ammo", 0x0F0, 'L', 20},
    {"shops.csv", 0, "frames", 0x118, 'L', 20},
    {"shops.csv", 0, "engines", 0x140, 'L', 20},
    {"shops.csv", 0, "agws", 0x168, 'L', 4},
};
#define COLS (int)(sizeof kCol / sizeof kCol[0])

static uint32_t le32(const unsigned char *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }

/* A part's records in data: their start and count; 0 when the file does not have them */
static int records(const Part *p, const unsigned char *data, uint32_t size, uint32_t *start)
{
    uint32_t from = 0, to = size;
    if (p->header >= 0) {
        if (size < 4 * BATDAT_WORDS)
            return 0;
        from = le32(data + p->header);
        for (int w = 2; w < BATDAT_WORDS; w++) {   /* the part after it starts where this one ends */
            const uint32_t o = le32(data + w * 4);
            if (o > from && o < to)
                to = o;
        }
    }
    *start = from;
    return from < to && to <= size ? (int)((to - from) / (uint32_t)p->size) : 0;
}

/* ---- the .csv files ---- */

typedef struct {
    const char *file;
    int line, problems, rows, values;
} Csv;

static void problem(Csv *c, const char *fmt, const char *what)
{
    if (c->problems++ < 8)   /* a broken file is reported, not repeated line by line */
        xsg_logf("[mods] %s:%d: %s%s\n", c->file, c->line, fmt, what);
}

/* the cells of one line, in place (quotes as in RFC 4180, "" for one); the count */
static int cells(char *s, char **cell, int max)
{
    int n = 0;
    while (n < max) {
        while (*s == ' ' || *s == '\t')
            s++;
        char *d = s;
        cell[n++] = s;
        if (*s == '"') {
            const char *r = s + 1;
            for (; *r; r++) {
                if (*r == '"' && r[1] == '"')
                    *d++ = '"', r++;
                else if (*r == '"')
                    break;
                else
                    *d++ = *r;
            }
            s = (char *)(*r ? r + 1 : r);
            while (*s && *s != ',')
                s++;
        } else {
            while (*s && *s != ',')
                s++;
            d = s;
        }
        const int more = *s == ',';
        *d = 0;
        for (char *e = d; e > cell[n - 1] && (e[-1] == ' ' || e[-1] == '\t' || e[-1] == '\r'); e--)
            e[-1] = 0;
        if (!more)
            break;
        s++;
    }
    return n;
}

/* a column by its name: the named ones, then prefix + "x" + offset */
static int column(const char *csv, const char *name, Col *out)
{
    for (int i = 0; i < COLS; i++)
        if (!strcmp(kCol[i].csv, csv) && !strcasecmp(kCol[i].name, name))
            return *out = kCol[i], 1;
    for (int k = 0; k < PARTS; k++) {
        const Part *p = &kPart[k];
        const size_t n = strlen(p->prefix);
        char *end;
        if (strcmp(p->csv, csv) || strncasecmp(name, p->prefix, n) || (name[n] != 'x' && name[n] != 'X') || !name[n + 1])
            continue;
        const long off = strtol(name + n + 1, &end, 16);
        if (*end || off < 0 || off >= p->size)
            continue;
        int part = 0;
        for (int j = 0; j < k; j++)
            part += !strcmp(kPart[j].csv, csv);
        *out = (Col){csv, part, "", (int)off, 'B', 1};
        return 1;
    }
    return 0;
}

static const Part *part_of(const char *csv, int part)
{
    for (int k = 0; k < PARTS; k++)
        if (!strcmp(kPart[k].csv, csv) && !part--)
            return &kPart[k];
    return NULL;
}

/* one value into its record; 0 when it does not fit the column */
static int put_value(Csv *c, const Col *col, unsigned char *rec, const char *text)
{
    if (col->type == 'L') {   /* ids, each perhaps followed by its name in brackets: "1 (Med Kit); 5 (Ether Pack)" */
        int n = 0;
        unsigned char ids[2 * 20] = {0};
        for (const char *s = text; *s;) {
            if (*s == '(') {
                while (*s && *s != ')')
                    s++;
                s += *s == ')';
            } else if (isdigit((unsigned char)*s)) {
                char *e;
                const long v = strtol(s, &e, 0);
                if (v < 0 || v > 0xffff || n == col->n)
                    return problem(c, "too many ids, or one out of range: ", text), 0;
                ids[n * 2] = (unsigned char)v, ids[n * 2 + 1] = (unsigned char)(v >> 8);
                n++;
                s = e;
            } else {
                s++;
            }
        }
        memcpy(rec + col->off, ids, (size_t)col->n * 2);
        return 1;
    }
    char *e;
    const long long v = strtoll(text, &e, 0);
    const int bytes = col->type == 'i' ? 4 : col->type == 'H' || col->type == 'h' ? 2 : 1;
    const long long lo = col->type == 'b' ? -128 : col->type == 'h' ? -32768 : col->type == 'i' ? -2147483647LL - 1 : 0;
    const long long hi = col->type == 'b' ? 127 : col->type == 'B' ? 255 : col->type == 'h' ? 32767 : col->type == 'H' ? 65535 : 2147483647LL;
    if (*e || e == text || v < lo || v > hi)
        return problem(c, "not a number that fits: ", text), 0;
    for (int i = 0; i < bytes; i++)
        rec[col->off + i] = (unsigned char)((unsigned long long)v >> (8 * i));
    return 1;
}

/* A mod's .csv for this file, put into data: its header names the columns, a row the id it changes; an empty
   cell, a column not given and a row not given keep the values before. */
static void apply_csv(const char *csv, const char *path, unsigned char *data, uint32_t size)
{
    FILE *f = xsg_mods_fopen(path, "rb");
    if (!f) {
        xsg_logf("[mods] %s cannot be read\n", path);
        return;
    }
    Csv c = {path, 0, 0, 0, 0};
    enum { MAXCOL = 48 };
    Col col[MAXCOL];
    int use[MAXCOL] = {0}, ncol = 0, id_at = -1;
    char line[4096], *cell[MAXCOL];
    while (fgets(line, sizeof line, f)) {
        c.line++;
        if (!strchr(line, '\n') && !feof(f)) {
            problem(&c, "the line is too long", "");
            break;
        }
        line[strcspn(line, "\r\n")] = 0;
        const int n = cells(line, cell, MAXCOL);
        if (!line[0] || cell[0][0] == '#')
            continue;
        if (id_at < 0) {   /* the header */
            for (int i = 0; i < n; i++) {
                if (!strcasecmp(cell[i], "id"))
                    id_at = i;
                else if (strcasecmp(cell[i], "name") && column(csv, cell[i], &col[i]))
                    use[i] = 1;
                else if (strcasecmp(cell[i], "name"))
                    problem(&c, "no such column: ", cell[i]);
            }
            ncol = n;
            if (id_at < 0) {
                problem(&c, "the first line names the columns, one of them \"id\"", "");
                break;
            }
            continue;
        }
        char *e;
        const long id = id_at < n ? strtol(cell[id_at], &e, 0) : 0;
        if (id_at >= n || *e || e == cell[id_at]) {
            problem(&c, "no id: ", id_at < n ? cell[id_at] : "");
            continue;
        }
        int changed = 0;
        for (int i = 0; i < n && i < ncol; i++) {
            if (!use[i] || !cell[i][0])
                continue;
            const Part *p = part_of(csv, col[i].part);
            uint32_t start = 0;
            const int count = records(p, data, size, &start);
            if (id < p->first || id >= p->first + count) {
                problem(&c, "no such id in the game's table: ", cell[id_at]);
                break;
            }
            changed += put_value(&c, &col[i], data + start + (uint32_t)(id - p->first) * (uint32_t)p->size, cell[i]);
        }
        c.rows += changed > 0;
        c.values += changed;
    }
    fclose(f);
    xsg_logf("[mods] %s: %d values in %d rows%s\n", path, c.values, c.rows, c.problems ? ", with problems (above)" : "");
}

int xsg_tables_file(const char *path, unsigned char **data, uint32_t *size)
{
    const int batdat = !strcasecmp(path, BATDAT);
    if (!batdat && strcasecmp(path, SHOPS))
        return 0;
    char rel[64], file[1800];
    int any = 0;
    for (int k = 0; k < PARTS && !any; k++) {
        snprintf(rel, sizeof rel, "tables/%s", kPart[k].csv);
        any = !strcmp(kPart[k].file, batdat ? BATDAT : SHOPS) && xsg_mods_find(rel, file, sizeof file);
    }
    if (!any)
        return 0;
    unsigned char *d = xsg_disc_file(path, size);
    if (!d) {
        xsg_logf("[mods] %s has tables in a mod, but it is not in the disc's archives\n", path);
        return 0;
    }
    for (int k = 0; k < PARTS; k++) {
        if (strcmp(kPart[k].file, batdat ? BATDAT : SHOPS) || (k && !strcmp(kPart[k - 1].csv, kPart[k].csv)))
            continue;   /* one .csv once */
        snprintf(rel, sizeof rel, "tables/%s", kPart[k].csv);
        int n = 0;
        while (xsg_mods_find_nth(rel, n, file, sizeof file))
            n++;
        while (n-- > 0)   /* the last mod first, so that the first mod's values are the ones left */
            if (xsg_mods_find_nth(rel, n, file, sizeof file))
                apply_csv(kPart[k].csv, file, d, *size);
    }
    *data = d;
    return 1;
}
