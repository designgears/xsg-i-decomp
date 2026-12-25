/* The randomizer's list for the player: what a mixed game has where, as a text file beside the saves (xsg_mix.h,
 * port/docs/spec/randomizer.md).  Made from the disc's own tables, mixed again with the save's seed, so it is the same for
 * any save of that game; the names are the game's, so a game has to be running. */
#include "xsg_mix.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pcmenu/pm_common.h"
#include "pcmenu/pm_mix.h"
#include "pcmenu/pm_progress.h"
#include "pcmenu/pm_save.h"
#include "xsg_mix_fights.h"

/* the game's */
extern const char D_004C9FB0[];         /* karakama\itembox.dat (InitUwamonoSys) */
extern const char D_00A46008[];         /* yamamoto\batdat.bin (dataBatDatLoad) */
extern const char D_004C7AA8[];         /* endou\shop\shopdata.bin (pm_shop.c) */
extern char *thinkName, *thinkNameBase, *thinkNameExt;
extern const char D_00A46028[];         /* the battle file's number (dataThinkLoad) */
extern const short D_004C32F8[11];      /* a drop's kind -> PM_CAT_* (UmnInterface) */
extern const struct { short *list; int high; int count; } D_004C7738[11];  /* a shop's rows: high is their PM_CAT_* */
extern const char **dataEnemyNameGet(int index);
extern int xglCdSync(void), xglCdGetFileSize(const char *path);
extern int xglCdReadFile(const char *name, void *buffer, int mode, int flags);

#define BOX_ROWS XSG_MIX_BOX_ROWS
#define GAIN_FIRST 33                   /* dataGainGet: row 0 is the enemy of this id */
#define SHOP_ROWS 7                     /* the rows a shop's stock has (xsg_mix_rules.c MIXED_ROWS) */
#define AREAS 12                        /* PmProgress.area[] */

static unsigned char *read_disc(const char *name, int *size)
{
    const int n = xglCdGetFileSize(name);
    unsigned char *b = n > 0 ? calloc(((unsigned)n + 2047u) & ~2047u, 1) : 0;

    if (b && xglCdReadFile(name, b, 0, 1) > 0) {
        *size = n;
        return b;
    }
    free(b);
    return 0;
}
static int le16(const unsigned char *p) { return (short)(p[0] | p[1] << 8); }
static int le32(const unsigned char *p) { return (int)((unsigned)p[0] | (unsigned)p[1] << 8 | (unsigned)p[2] << 16 | (unsigned)p[3] << 24); }

/* A container's row as words: "Medical Kit S x2", "500 G" */
static void what(char *s, int size, const unsigned char *row)
{
    static const unsigned char cat[4] = {PM_CAT_ITEM, PM_CAT_WEAPON, PM_CAT_AMMO, PM_CAT_ACC};  /* publish_find */
    const int kind = (signed char)row[0];
    char name[PM_NAME];

    if (le32(row + 4)) {
        snprintf(s, (size_t)size, "%d G", le32(row + 4));
        return;
    }
    pm_name(name, sizeof name, PM_PACK(kind == 10 ? PM_CAT_KEY : kind >= 0 && kind < 4 ? cat[kind] : PM_CAT_ITEM, row[1]));
    if (kind == 10)
        pm_key_text(name);
    snprintf(s, (size_t)size, row[2] > 1 ? "%s x%d" : "%s", name[0] ? name : "(nothing)", row[2]);
}

static void boxes(FILE *f, unsigned char *rows, uint32_t seed)
{
    unsigned char was[BOX_ROWS * 8];
    char area[PM_NAME], now[PM_NAME + 16], old[PM_NAME + 16];
    signed char at[BOX_ROWS];

    memcpy(was, rows, sizeof was);
    xsg_mix_boxes(rows, BOX_ROWS, seed);
    for (int i = 0; i < BOX_ROWS; i++)
        at[i] = (signed char)pm_progress_find_area(i, area, sizeof area);
    fprintf(f, "\nContainers and finds, by area: what it holds now (what the original game has there)\n");
    for (int a = -1; a < AREAS; a++) {
        int head = 0;
        for (int i = 0; i < BOX_ROWS; i++) {
            if (at[i] != a || (a < 0 && !memcmp(rows + 8 * i, was + 8 * i, 8)))
                continue;
            if (!head++) {
                if (a >= 0)
                    pm_progress_find_area(i, area, sizeof area);
                fprintf(f, "\n  %s\n", a >= 0 && area[0] ? area : "Other places");
            }
            what(now, sizeof now, rows + 8 * i);
            what(old, sizeof old, was + 8 * i);
            fprintf(f, "    %s  (%s)\n", now, old);
        }
    }
}

static void shops(FILE *f, const unsigned char *file, int size, uint32_t seed)
{
    uint16_t stock[XSG_MIX_SHOP_U16];
    char name[PM_NAME];

    fprintf(f, "\nShops: what each one sells\n");
    for (int shop = 1; shop <= XSG_MIX_SHOPS_N && shop * XSG_MIX_SHOP_U16 * 2 <= size; shop++) {
        int any = 0;
        memcpy(stock, file + (shop - 1) * XSG_MIX_SHOP_U16 * 2, sizeof stock);
        xsg_mix_shop(stock, shop, (const uint16_t *)file, seed);
        for (int row = 0; row < SHOP_ROWS; row++)
            for (int k = 0; k < 20 && stock[row * 20 + k]; k++) {
                pm_name(name, sizeof name, PM_PACK(D_004C7738[row].high, stock[row * 20 + k]));
                if (!any++)
                    fprintf(f, "\n  Shop %d: %s", shop, name);
                else
                    fprintf(f, ", %s", name);
            }
    }
    fprintf(f, "\n");
}

static void enemy(char *s, int size, int id)
{
    const char **n = id >= GAIN_FIRST ? dataEnemyNameGet(id) : 0;
    pm_text(s, size, n ? *n : 0);
    if (!s[0])
        snprintf(s, (size_t)size, "enemy %d", id);
}

static void drops(FILE *f, unsigned char *gain, int n, uint32_t seed)
{
    static const char *const slot[3] = {"leaves", "rarely leaves", "can be robbed of"};
    unsigned char *was = malloc((size_t)n * 20);
    char who[PM_NAME], now[PM_NAME], old[PM_NAME];

    if (!was)
        return;
    memcpy(was, gain, (size_t)n * 20);
    xsg_mix_gain(gain, n, seed);
    fprintf(f, "\nWhat enemies leave and can be robbed of (what the original game has)\n");
    for (int i = 0; i < n; i++) {
        const unsigned char *g = gain + 20 * i, *o = was + 20 * i;
        if (!memcmp(g + 0x0D, o + 0x0D, 6))
            continue;
        enemy(who, sizeof who, GAIN_FIRST + i);
        fprintf(f, "  %s:", who);
        for (int k = 0, any = 0; k < 3; k++) {
            if (!g[0x10 + k] || g[0x0D + k] >= 11)
                continue;
            pm_name(now, sizeof now, PM_PACK(D_004C32F8[g[0x0D + k]], g[0x10 + k]));
            pm_name(old, sizeof old, PM_PACK(D_004C32F8[o[0x0D + k]], o[0x10 + k]));
            fprintf(f, "%s %s %s (%s)", any++ ? "," : "", slot[k], now, old);
        }
        fprintf(f, "\n");
    }
    free(was);
}

/* A group of a battle file as words: "Gnosis A x2, Gnosis B" */
static void group(char *s, int size, int think, int set)
{
    char path[256], num[16], who[PM_NAME];
    int n = 0, len = 0, id[5] = {0}, count[5] = {0};
    unsigned char *b;

    snprintf(num, sizeof num, D_00A46028, think);
    snprintf(path, sizeof path, "%s%s%s%s", thinkNameBase, thinkName, num, thinkNameExt);
    s[0] = 0;
    if (!(b = read_disc(path, &len)))
        return;
    const int top = le16(b) & ~1, row = top + 10 * set;
    for (int k = 0, at = row + 2 <= len ? le16(b + row) & ~1 : len; k < 5 && at + 8 <= len && le16(b + at + 8 * k); k++) {
        const int u = le16(b + at + 8 * k);
        int j = 0;
        while (j < n && id[j] != u)
            j++;
        if (j == n)
            id[n++] = u;
        count[j]++;
    }
    free(b);
    for (int j = 0; j < n; j++) {
        const int at = (int)strlen(s);
        enemy(who, sizeof who, id[j]);
        snprintf(s + at, (size_t)(size - at), count[j] > 1 ? "%s%s x%d" : "%s%s", j ? ", " : "", who, count[j]);
    }
}

static void fights(FILE *f, uint32_t seed)
{
    char a[160], b[160];

    fprintf(f, "\nOrdinary fights: where the original game has these enemies, these come instead\n");
    for (int i = 0; i < XSG_MIX_FIGHT_N; i++) {
        const int to = xsg_mix_fight(xsg_mix_fight_group[i].think, xsg_mix_fight_group[i].set, seed);
        if (to < 0 || to == (xsg_mix_fight_group[i].think << 8 | xsg_mix_fight_group[i].set))
            continue;
        group(a, sizeof a, xsg_mix_fight_group[i].think, xsg_mix_fight_group[i].set);
        group(b, sizeof b, to >> 8, to & 0xFF);
        if (strcmp(a, b))
            fprintf(f, "  %s  ->  %s\n", a, b);
    }
}

int xsg_mix_list(uint32_t seed, int what, PmReply *r)
{
    static const char *const part[] = {"containers", "shops", "drops", "enemies"};
    char seed_text[10], file[64], dir[PM_SAVE_DIR];
    unsigned char *box = 0, *bat = 0, *shop = 0;
    int nbox = 0, nbat = 0, nshop = 0;
    FILE *f;
    int ok = 0;

    if (!(what &= XSG_MIX_ALL))
        return pm_deny(r, "This save is not randomized.");
    if (xglCdSync())
        return pm_deny(r, "The disc is busy. Try again in a moment.");
    box = what & XSG_MIX_BOXES ? read_disc(D_004C9FB0, &nbox) : 0;
    bat = what & XSG_MIX_DROPS ? read_disc(D_00A46008, &nbat) : 0;
    shop = what & XSG_MIX_SHOPS ? read_disc(D_004C7AA8, &nshop) : 0;
    xsg_mix_seed_text(seed, seed_text);
    snprintf(file, sizeof file, "Seed %s, %d.txt", seed_text, what);
    if ((f = pm_save_side_file("Randomizer", file, "w"))) {
        fprintf(f, "The randomizer's list: seed %s, mixing", seed_text);
        for (int k = 0, any = 0; k < 4; k++)
            if (what & 1 << k)
                fprintf(f, "%s %s", any++ ? "," : "", part[k]);
        fprintf(f, ".\nIt gives away what is where in every game of this seed and these options.\n");
        if (box && nbox >= BOX_ROWS * 8)
            boxes(f, box, seed);
        if (shop)
            shops(f, shop, nshop, seed);
        if (bat && nbat >= 0x3C) {
            const int gain = le32(bat + 0x34), end = le32(bat + 0x38);
            if (gain > 0 && end > gain && end <= nbat && (end - gain) % 20 == 0)
                drops(f, bat + gain, (end - gain) / 20, seed);
        }
        if (what & XSG_MIX_FIGHTS)
            fights(f, seed);
        ok = fclose(f) == 0;
    }
    free(box), free(bat), free(shop);
    pm_save_side_dir("Randomizer", dir, sizeof dir);
    if (!ok)
        return pm_deny(r, "The list could not be written to %s.", dir);
    snprintf(r->msg, sizeof r->msg, "Written to %.180s/%s", dir, file);
    return PM_OK;
}
