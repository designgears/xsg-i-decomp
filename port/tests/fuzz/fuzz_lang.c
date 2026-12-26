/* The translations' reader (port/runtime/lang.c, TRANSLATING.md): a few exact checks, then damaged .po files.
 *   fuzz_lang SEED SECONDS DIR      DIR: a folder for the one file the language is read from (README.md) */
#include <time.h>
#include "lang.c"

const char *xsg_mods_cfg(const char *k) { (void)k; return getenv("FZ_LANG"); }
unsigned xsg_mods_gen(void) { return 1; }
int xsg_mods_find(const char *r, char *o, size_t n) { (void)r; if (n) o[0] = 0; return 0; }
int xsg_mods_find_nth(const char *r, int i, char *o, size_t n)
{
    const char *m = getenv("FZ_MOD");
    if (!m || i || !strstr(r, "xx")) return 0;
    snprintf(o, n, "%s", m);
    return 1;
}
void xsg_mods_each(unsigned k, void (*fn)(void *, const char *, const char *), void *c) { (void)k, (void)fn, (void)c; }
FILE *xsg_mods_fopen(const char *p, const char *m) { return fopen(p, m); }
static void quiet(const char *l) { (void)l; }

static int fails;
static char g_file[1024];
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

static const char kGood[] =
    "# a comment\n"
    "msgid \"\"\n"
    "msgstr \"\"\n"
    "\"Language: de\\n\"\n"
    "\"X-Language-Name: Deutsch\\n\"\n"
    "\"Plural-Forms: nplurals=2; plural=(n != 1);\\n\"\n"
    "\n"
    "#: x.cpp:1\n"
    "msgid \"Equip\"\n"
    "msgstr \"Ausr\xc3\xbcsten\"\n"
    "\n"
    "msgctxt \"verb\"\n"
    "msgid \"Open\"\n"
    "msgstr \"\xc3\x96\"\n"
    "\"ffnen\"\n"
    "\n"
    "msgid \"%s has %d HP\"\n"
    "msgstr \"%2$d KP hat %1$s\"\n"
    "\n"
    "msgid \"%d item\"\n"
    "msgid_plural \"%d items\"\n"
    "msgstr[0] \"ein Gegenstand\"\n"
    "msgstr[1] \"%d Gegenst\xc3\xa4nde\"\n"
    "\n"
    "msgid \"bad %s\"\n"
    "msgstr \"schlecht %d\"\n"
    "\n"
    "#, fuzzy\n"
    "msgid \"Fuzzy\"\n"
    "msgstr \"Unscharf\"\n"
    "\n"
    "msgid \"%.1f s\"\n"
    "msgstr \"%.1f s\"\n"
    "\n"
    "msgctxt \"decimal mark\"\n"
    "msgid \".\"\n"
    "msgstr \",\"\n"
    "\n"
    "msgid \"Bad UTF\"\n"
    "msgstr \"\xc3\x28\"\n"
    "\n"
    "msgid \"%n writes\"\n"
    "msgstr \"%n schreibt\"\n";

static void exact(void)
{
    XsgPo *po = xsg_po_read(kGood, sizeof kGood - 1, "good");
    CHECK(po);
    CHECK(!strcmp(xsg_po_find(po, NULL, "Equip", NULL, 0), "Ausr\xc3\xbcsten"));
    CHECK(!strcmp(xsg_po_find(po, "verb", "Open", NULL, 0), "\xc3\x96" "ffnen"));
    CHECK(!xsg_po_find(po, NULL, "Open", NULL, 0));
    CHECK(!xsg_po_find(po, NULL, "Fuzzy", NULL, 0));
    CHECK(!xsg_po_find(po, NULL, "Bad UTF", NULL, 0));
    CHECK(!strcmp(xsg_po_find(po, NULL, "%d item", "%d items", 1), "ein Gegenstand"));
    CHECK(!strcmp(xsg_po_find(po, NULL, "%d item", "%d items", 5), "%d Gegenst\xc3\xa4nde"));
    CHECK(!strcmp(po->lang_name, "Deutsch"));
    CHECK(po->nplurals == 2);
    CHECK(xsg_po_fits("%s has %d HP", "%2$d KP hat %1$s", 0));
    CHECK(!xsg_po_fits("bad %s", "schlecht %d", 0));
    CHECK(!xsg_po_fits("%s", "%s %s", 0));
    CHECK(!xsg_po_fits("%s %d", "%s", 0));
    CHECK(xsg_po_fits("%d items", "ein Gegenstand", 1));
    CHECK(!xsg_po_fits("%n", "%n", 0));
    CHECK(!xsg_po_fits("%s %d", "%1$s %d", 0));
    CHECK(!xsg_po_fits("%d", "%2$d", 0));
    CHECK(xsg_po_fits("%5.2f%%", "%5.2f %%", 0));
    CHECK(xsg_po_fits("%-*s|", "%-*s|", 0));
    CHECK(!xsg_po_fits("%s", "%p", 0));
    CHECK(!xsg_po_fits("%ld", "%d", 0));
    CHECK(xsg_po_fits("%lld", "%1$lld", 0));
    xsg_po_free(po);

    /* the language in use, through a mod's file */
    FILE *f = fopen(g_file, "wb");
    fwrite(kGood, 1, sizeof kGood - 1, f);
    fclose(f);
    setenv("FZ_LANG", "xx", 1);
    setenv("FZ_MOD", g_file, 1);
    CHECK(xsg_lang_poll());
    CHECK(!strcmp(xsg_lang_code(), "xx"));
    CHECK(!strcmp(_("Equip"), "Ausr\xc3\xbcsten"));
    CHECK(!strcmp(_("Unknown"), "Unknown"));
    char b[128];
    TF(b, sizeof b, "%s has %d HP", "Shion", 42);
    CHECK(!strcmp(b, "42 KP hat Shion"));
    TF(b, sizeof b, "bad %s", "x");
    CHECK(!strcmp(b, "bad x"));
    TFN(b, sizeof b, 1, "%d item", "%d items", 1);
    CHECK(!strcmp(b, "ein Gegenstand"));
    TFN(b, sizeof b, 3, "%d item", "%d items", 3);
    CHECK(!strcmp(b, "3 Gegenst\xc3\xa4nde"));
    TF(b, sizeof b, "%.1f s", 2.5);
    CHECK(!strcmp(b, "2,5 s"));
    TF(b, 6, "%s has %d HP", "Shion", 42);
    CHECK(!strcmp(b, "42 KP"));
    CHECK(TF(b, 6, "%s has %d HP", "Shion", 42) == 15);
    xsg_lang_upper(b, sizeof b, "stra\xc3\x9f" "e \xc3\xa9t\xc3\xa9 \xc3\xbc");
    CHECK(!strcmp(b, "STRASSE \xc3\x89T\xc3\x89 \xc3\x9c"));
    xsg_lang_group(b, sizeof b, -1234567);
    CHECK(!strcmp(b, "-1,234,567"));
    remove(g_file);
}

static const char *kExpr[] = {"n != 1", "n>1", "0", "n==1 ? 0 : n==2 ? 1 : 2",
    "(n%10==1 && n%100!=11 ? 0 : n%10>=2 && n%10<=4 && (n%100<10 || n%100>=20) ? 1 : 2)", "n/0", "n%0", "!!!!n", "((((n))))",
    "n==0 ? 0 : n==1 ? 1 : n==2 ? 2 : n%100>=3 && n%100<=10 ? 3 : n%100>=11 ? 4 : 5"};

static void mutate(char *d, size_t *n, size_t cap)
{
    const int k = rand() % 6;
    if (!*n) return;
    if (k == 0) d[rand() % *n] = (char)rand();
    else if (k == 1 && *n > 1) { size_t a = rand() % *n, l = rand() % (*n - a); memmove(d + a, d + a + l, *n - a - l); *n -= l; }
    else if (k == 2 && *n + 64 < cap) { size_t a = rand() % *n, l = rand() % 64; memmove(d + a + l, d + a, *n - a); for (size_t i = 0; i < l; i++) d[a + i] = "\"\\%$*.0123456789n\n#[]msgidstr \xc3\xe2\x80\xff"[rand() % 34]; *n += l; }
    else if (k == 3) *n = rand() % *n;
    else if (k == 4 && *n + 32 < cap) { const char *ins[] = {"\\x", "\\0", "\\777", "%2$s", "%99$d", "%*d", "%.*s", "%n", "msgstr[7] \"", "msgstr[9] \"", "\"\n\"", "nplurals=9; plural=n", "plural=((((((((((((", "msgid_plural \"x\"\n", "%hhd", "%Lf", "%ls"}; const char *s = ins[rand() % 17]; size_t l = strlen(s), a = rand() % *n; memmove(d + a + l, d + a, *n - a); memcpy(d + a, s, l); *n += l; }
    else d[rand() % *n] = "\"\\%\n "[rand() % 5];
}

int main(int argc, char **argv)
{
    if (argc != 4) return fprintf(stderr, "usage: fuzz_lang SEED SECONDS DIR\n"), 2;
    const unsigned seed = (unsigned)strtoul(argv[1], NULL, 10);
    const int secs = atoi(argv[2]);
    snprintf(g_file, sizeof g_file, "%s/fz_xx.po", argv[3]);
    xsg_lang_set_log(quiet);
    exact();
    if (fails) return printf("translations: %d exact checks failed\n", fails), 1;
    srand(seed);
    const time_t end = time(0) + secs;
    static char d[1 << 20];
    long files = 0, texts = 0;
    const char *ids[] = {"Equip", "%s has %d HP", "%d item", "bad %s", "%.1f s", "Open", "x", "%n writes"};
    while (time(0) < end) {
        size_t n;
        if (rand() % 3) {
            memcpy(d, kGood, sizeof kGood - 1), n = sizeof kGood - 1;
            if (rand() % 2) {   /* another Plural-Forms */
                char hd[300];
                snprintf(hd, sizeof hd, "msgid \"\"\nmsgstr \"Plural-Forms: nplurals=%d; plural=%s;\\n\"\n", rand() % 10, kExpr[rand() % 10]);
                const size_t l = strlen(hd);
                memmove(d + l, d, n), memcpy(d, hd, l), n += l;
            }
        } else {   /* bytes of anything */
            n = rand() % 4096;
            for (size_t i = 0; i < n; i++) d[i] = (char)rand();
        }
        for (int m = rand() % 8; m > 0; m--) mutate(d, &n, sizeof d);
        if (rand() % 50 == 0) {   /* one enormous text */
            const char *h = "msgid \"big\"\nmsgstr \"";
            memcpy(d, h, strlen(h));
            n = strlen(h);
            const size_t big = 60000 + rand() % 20000;
            memset(d + n, 'a', big), n += big;
            d[n++] = '"', d[n++] = '\n';
        }
        XsgPo *po = xsg_po_read(d, n, "fuzz");
        files++;
        if (!po) continue;
        texts += xsg_po_count(po);
        char out[64];
        for (int i = 0; i < 8; i++) {
            const char *t = xsg_po_find(po, rand() % 2 ? NULL : "verb", ids[i], rand() % 2 ? "%d items" : NULL, rand() - RAND_MAX / 2);
            if (t && xsg_po_fits("%s has %d HP", t, 0)) {
                snprintf(out, sizeof out, "%s", t);
            }
            if (t && xsg_po_fits("%d items", t, 1)) {
                /* through the formatter itself, as TF does */
                Cat c = {"zz", 1, {po}, ',', ","};
                Cat *keep = g_cat;
                g_cat = &c;
                xsg_trnf(out, (size_t)(rand() % 64), rand() % 30, "%d item", "%d items", rand() % 30);
                xsg_trf(out, sizeof out, "%s has %d HP", "Shion", 7);
                g_cat = keep;
            }
        }
        xsg_po_free(po);
    }
    printf("translations: seed %u, %ld damaged files read, %ld texts kept: no fault\n", seed, files, texts);
    return 0;
}
