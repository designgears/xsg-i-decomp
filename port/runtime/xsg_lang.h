/*
 * The port's own words in other languages (port/docs/TRANSLATING.md): what the menus, the HUD and the game's answers say
 * that is not read from the disc.  The disc's texts are a mod's text/ (mods_text.c).
 *
 * In the source a text is marked where it stands, in English, and port/tools/xsg_lang.py collects the marks:
 *   _("Equip")                          the translation now
 *   N_("Equip")                         only marked, for a table; translated where it is used: _(row.name)
 *   C_("verb", "Open")                  a short word with two meanings gets a context
 *   TF(buf, size, "%s has %d HP", ...)  snprintf of the translation; its placeholders may change order (%2$d %1$s)
 *   TFN(buf, size, n, "%d item", "%d items", n)   the form the language's Plural-Forms picks for n
 *   TFC(buf, size, "ctx", "...", ...)   TF with a context
 *   TS("%s has %d HP", ...), TNS(n, "%d item", "%d items", n)   the same as a std::string (xsg-gpu)
 * Never hand what _() returns to a printf as its format: TF checks a translation's placeholders against the English ones
 * (their number and kind) and shows the English when they differ, once said in the log.
 *
 * Files: <the program's data>/lang/<code>.po (port/assets/lang), and over them a mod's ui/<code>.po, the first mod in use
 * first.  [display] language: auto (the system's language when there is a file for it), en, or a file's code.
 *
 * Both processes compile this (port/runtime/lang.c), as C; nothing needs a library.  Threads: xsg_lang_poll where the
 * settings are read; the rest from any thread.  A text it returns stays valid for the whole run.
 */
#ifndef XSG_LANG_H
#define XSG_LANG_H

#include <stdarg.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

#if defined(__GNUC__)
#define XSG_LANG_FMT(f, a) __attribute__((format(printf, f, a)))
#else
#define XSG_LANG_FMT(f, a)
#endif

const char *xsg_tr(const char *id);
const char *xsg_trc(const char *ctx, const char *id);
/* The form for n, of a text that is no format */
const char *xsg_trn(const char *one, const char *many, long n);
int xsg_trf(char *buf, size_t size, const char *fmt, ...) XSG_LANG_FMT(3, 4);
int xsg_trcf(char *buf, size_t size, const char *ctx, const char *fmt, ...) XSG_LANG_FMT(4, 5);
int xsg_trnf(char *buf, size_t size, long n, const char *one, const char *many, ...) XSG_LANG_FMT(5, 6);
/* All of them: ctx may be null, many null for no plural */
int xsg_vtrf(char *buf, size_t size, const char *ctx, const char *one, const char *many, long n, va_list ap);

#define _(s) xsg_tr(s)
#define N_(s) s
#define C_(c, s) xsg_trc(c, s)
#define NN_(one, many) one, many   /* a table's plural pair (two of its fields): TN(one, many, n) where used */
#define NC_(c, s) s                /* a table's, with a context: C_(c, table[i]) where used */
#define TN(one, many, n) xsg_trn(one, many, n)
#define TF xsg_trf
#define TFC xsg_trcf
#define TFN xsg_trnf

/* Reads [display] language and the mods again; 1 when the language or its files changed (xsg_lang_gen has risen). */
int xsg_lang_poll(void);
unsigned xsg_lang_gen(void);
/* The language in use: "en" when none */
const char *xsg_lang_code(void);
/* The folder of the program, where the system tells it better than the C library (xsg-gpu: SDL); before the first poll. */
void xsg_lang_set_base(const char *dir);

typedef struct XsgLang {
    char code[16];       /* "de" */
    char name[64];       /* its name in itself, "Deutsch" (the file's X-Language-Name), else the code */
    int texts;           /* translated texts, of all files */
} XsgLang;
/* The languages there are files for, English first, then by code; at most max.  Returns how many there are. */
int xsg_lang_list(XsgLang *out, int max);
/* The system's language as a code ("de"), "" when it says none */
void xsg_lang_system(char *out, size_t size);
/* fn for every translation of the language in use (the letters the fonts must have) */
void xsg_lang_each(void (*fn)(void *ctx, const char *text), void *ctx);

/* By language: a figure with its thousands marks (1,234,567 / 1.234.567), and text in capitals (é É, ü Ü, ß SS). */
void xsg_lang_group(char *out, size_t size, long long v);
void xsg_lang_upper(char *out, size_t size, const char *s);
/* The decimal mark: "." or the language's */
const char *xsg_lang_decimal(void);
/* What stands between the items of a list: ", ", or the language's own (Japanese "、") */
const char *xsg_lang_sep(void);

/* ---- the reader, for tests (the fuzz test: .work/tools/translate/fuzz) */
typedef struct XsgPo XsgPo;
/* A .po file's bytes; null when nothing in it can be used.  name: for the log. */
XsgPo *xsg_po_read(const char *data, size_t len, const char *name);
void xsg_po_free(XsgPo *po);
int xsg_po_count(const XsgPo *po);
/* The translation, or null; n picks a plural form when many is given. */
const char *xsg_po_find(const XsgPo *po, const char *ctx, const char *id, const char *many, long n);
/* 1 when a translation's placeholders fit the English's: may be used as its format (plural: one may leave some out). */
int xsg_po_fits(const char *english, const char *translation, int plural);
/* Where the reader's complaints go (default: stderr) */
void xsg_lang_set_log(void (*fn)(const char *line));

#ifdef __cplusplus
}

/* xsg-gpu: TF into a std::string (port/gpu/pcui/lang_ui.cpp) */
#include <string>
std::string xsg_trs(const char *fmt, ...) XSG_LANG_FMT(1, 2);
std::string xsg_trns(long n, const char *one, const char *many, ...) XSG_LANG_FMT(3, 4);
#define TS xsg_trs
#define TNS xsg_trns
#endif

#endif
