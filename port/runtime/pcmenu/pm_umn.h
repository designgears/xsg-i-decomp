/*
 * The native PC menu: the U.M.N. (PS2: src/ov02/, tsk_umn_mail_pas.c, umn_guno_data_base_get.c, tya_uml.c,
 * tsk_umn_simulation_pas.c, tsk_umn_plugin_pas.c).  The rules, with their sources, are in port/docs/spec/umn.md.
 *
 * Mail, the database (Gnosis and keywords), the Environmental Simulator (EVS: go back to an earlier area)
 * and the list of plug-ins.  Mail and keyword texts are read from the disc one at a time, by an op, into
 * PmUmn.doc.  No mini-game starts here: the passports do that (PM_ITEMS_USE_KEY).
 */
#ifndef XSG_PM_UMN_H
#define XSG_PM_UMN_H

#include "pm.h"

#define PM_UMN_MAILS 128        /* the save's mail box */
#define PM_UMN_REPLIES 3
#define PM_UMN_GNOSIS 29
#define PM_UMN_KEYWORDS 256     /* the disc has 245 */
#define PM_UMN_PLUGINS 6
#define PM_UMN_AREAS 7
#define PM_UMN_TEXT 8192
#define PM_UMN_SPANS 192
#define PM_UMN_MARKS 16
#define PM_UMN_IMAGES 8
#define PM_UMN_LINES 64
#define PM_UMN_LONG 64

/* PmUmn.locked: why the U.M.N. cannot be opened (every op is denied then) */
enum { PM_UMN_OPEN = 0, PM_UMN_LOCK_STORY, PM_UMN_LOCK_SHION };

/* PmUmnMail.attach: what is attached.  UNKNOWN: the PS2 only says "File attached." until the mail is read */
enum { PM_UMN_ATTACH_NONE = 0, PM_UMN_ATTACH_PLUGIN = 1, PM_UMN_ATTACH_ITEM = 2, PM_UMN_ATTACH_WEAPON = 3,
       PM_UMN_ATTACH_MONEY = 4, PM_UMN_ATTACH_UNKNOWN = 5 };

/* PmUmnOpen.reply: whether the open mail can be answered */
enum {
    PM_UMN_REPLY_NONE = 0,      /* it asks for no answer */
    PM_UMN_REPLY_OK,
    PM_UMN_REPLY_TALK,          /* only after the talk that PM_UMN_BACK starts */
    PM_UMN_REPLY_SENT,          /* answered already */
    PM_UMN_REPLY_LATE,          /* the story has moved on */
    PM_UMN_REPLY_MONEY,         /* the investment costs more than the party has */
};

/* A mail in the box.  There are no dates in the game: the order is the only one. */
typedef struct {
    int32_t id;                 /* 0..80 */
    int32_t read;
    int32_t mine;               /* a reply Shion sent: subject is what she answered */
    int32_t reply_to;           /* mine: the mail it answers (may no longer be of use), else -1 */
    int32_t replied;            /* the choice sent, 1..3; 0: none */
    int32_t attach;             /* PM_UMN_ATTACH_* */
    int32_t attach_id;          /* plug-in 0..5, PM_PACK(PM_CAT_ITEM / PM_CAT_WEAPON, id), or 0 */
    int32_t attach_count;       /* how many, or how much money */
    int32_t attach_lost;        /* how many would be lost if it were saved now: 99 of a thing is the most.  UNKNOWN too */
    int32_t saved;              /* the attachment has been saved (it can be only once) */
    int32_t thread;             /* the first mail of its exchange (its own id: it stands alone) */
    int32_t next;               /* the next received one of the exchange, -1: the last.  The PS2 "History" is
                                   thread, then next, next, ... */
    char sender[PM_NAME];
    char subject[PM_UMN_LONG];
    char attach_name[PM_NAME];
} PmUmnMail;

/* The mail being read (PM_UMN_READ .. PM_UMN_BACK) */
typedef struct {
    int32_t id;                 /* -1: none; every other field is then 0 */
    int32_t reply;              /* PM_UMN_REPLY_* */
    int32_t cost;               /* what any answer costs (an investment); 0: nothing */
    int32_t missing;            /* PM_UMN_REPLY_MONEY: how much is missing */
    int32_t talk;               /* PM_UMN_BACK starts a talk instead of closing it */
    int32_t must_reply;         /* it cannot be closed, nor the U.M.N. left, before it is answered (mail 30) */
    int32_t choices;            /* in use of choice[]; filled for PM_UMN_REPLY_OK and _MONEY only */
    struct {
        int32_t id;             /* the mail Shion would send */
        char subject[PM_UMN_LONG];
    } choice[PM_UMN_REPLIES];
} PmUmnOpen;

/* A colour change in a text, which starts white */
typedef struct {
    int32_t at;                 /* byte offset */
    uint32_t rgb;               /* 0xRRGGBB */
} PmUmnSpan;
typedef struct {
    int32_t x, y, w, h;         /* PS2 pixels: a text line is 24 high, the page 474 wide; y 0 is the first line of text */
    int32_t size;               /* bytes of the JPEG (pm_umn_image()) */
} PmUmnImage;

/*
 * The text of the mail or keyword being read.  UTF-8, broken into lines as on the PS2.
 * `fixed`: the PS2 sets it in columns, and the frames and tables of the business mails only line up that way: 10
 * pixels for ASCII, U+00C0..U+00FF and (tm) (c) (r), 20 for every other character (box drawing U+2500..U+257F,
 * U+00B7, U+2015, the bullets and arrows).  Not fixed: proportional, as any text.
 * A character of a word in code (mail 61) is U+E020 each, for the UI to scramble: PM_UMN_CIPHER.
 */
#define PM_UMN_CIPHER 0xE020
enum { PM_UMN_DOC_NONE = 0, PM_UMN_DOC_MAIL, PM_UMN_DOC_KEYWORD };
typedef struct {
    int32_t kind;               /* PM_UMN_DOC_* */
    int32_t id;                 /* the mail, or the keyword */
    int32_t serial;             /* another number whenever anything in here has changed */
    int32_t fixed;              /* set in columns, see above */
    int32_t ciphered;           /* how many characters are still in code: 2 plug-ins decode them */
    int32_t spans;
    PmUmnSpan span[PM_UMN_SPANS];
    int32_t marks;              /* the places Square jumped to, one after the other */
    int32_t mark[PM_UMN_MARKS]; /* byte offsets */
    PmUmnImage back;            /* a tile that fills the background, times back_rgb / 0x80; size 0: none, */
    uint32_t back_rgb;          /* and back_rgb is the colour itself.  0xRRGGBB; 0x404040 in every one */
    int32_t images;
    PmUmnImage image[PM_UMN_IMAGES - 1];
    char title[PM_UMN_LONG];
    char text[PM_UMN_TEXT];
} PmUmnDoc;

/* Shion and her A.I. ("UKUN" in the game's files) talk about the mail.  The PS2 shows both as models in small windows. */
enum { PM_UMN_SPEAKER_AI = 1, PM_UMN_SPEAKER_SHION = 2 };
typedef struct {
    int32_t event;              /* 1..18; 0: there is no talk */
    int32_t lines;
    struct {
        int32_t speaker;        /* PM_UMN_SPEAKER_* */
        int32_t motion;         /* the model's */
        int32_t first;          /* 1: the speaker starts; 0: goes on, after a key */
        int32_t text;           /* offset of a zero-terminated text in pool[] */
    } line[PM_UMN_LINES];
    int32_t spans;
    PmUmnSpan span[PM_UMN_LINES];   /* `at` is an offset into pool[]; each text starts white */
    char pool[PM_UMN_TEXT - 2048];
} PmUmnTalk;

/* A Gnosis (or drone).  Until it is found only id is filled, and until it is analysed only that and its name. */
typedef struct {
    int32_t id;                 /* the game's unit id, 0x22..0x3E; also its model */
    int32_t found;              /* one has been defeated: the PS2 list has it */
    int32_t analysed;           /* by Analyze, in battle */
    int32_t hp;
    int32_t tpts, epts, spts, exp, money;
    uint32_t weak;              /* the game's bits, 0..9: B Sp L F I Pr Sl Ht Ar Cu */
    char weak_text[16];         /* "L Sl": the first two, by the game's abbreviations */
    char name[PM_NAME];
    char item[PM_NAME], rare[PM_NAME];      /* what it drops; "" : nothing */
} PmUmnGnosis;

typedef struct {
    int32_t id;                 /* PM_UMN_KEYWORD's argument */
    int32_t letter;             /* its page of the index: 'A'..'Z', '#' */
    int32_t found;              /* the story has mentioned it.  0: name is "", the PS2 list has an empty line */
    char name[PM_UMN_LONG];
} PmUmnKeyword;

typedef struct {
    int32_t owned;              /* 0: the PS2 does not list it */
    char name[PM_NAME];         /* "" unless owned */
    char desc[PM_DESC];
} PmUmnPlugin;

typedef struct {
    int32_t number;             /* the game's UmnSimulationNo: scene | entrance << 16 */
    char name[PM_NAME];
} PmUmnArea;

typedef struct {
    int32_t ready;              /* the lists have been read from the disc; 0: nothing below is filled */
    int32_t locked;             /* PM_UMN_OPEN / PM_UMN_LOCK_* */
    int32_t event;              /* the story has opened the mail (pm_umn_open_event): there is only mail, and
                                   leaving its list goes back to the story */
    int32_t has_database;       /* the plug-ins those pages need: without, the PS2 shows an empty frame */
    int32_t has_simulator;
    int32_t money;

    int32_t mails;              /* in use of mail[]; newest first */
    int32_t unread;             /* received and not read; Shion's own replies do not count */
    PmUmnMail mail[PM_UMN_MAILS];
    PmUmnOpen open;
    PmUmnDoc doc;
    PmUmnTalk talk;

    int32_t gnosis_found;
    PmUmnGnosis gnosis[PM_UMN_GNOSIS];      /* in the PS2 page's order */
    int32_t keywords;           /* in use of keyword[], in the PS2 page's order */
    int32_t keywords_found;
    PmUmnKeyword keyword[PM_UMN_KEYWORDS];

    PmUmnPlugin plugin[PM_UMN_PLUGINS];

    int32_t at_evs;             /* standing at an E.V.S. point: areas can be entered */
    int32_t areas;              /* in use of area[]: those the story has unlocked */
    PmUmnArea area[PM_UMN_AREAS];
} PmUmn;

/*
 * PM_UMN_READ: open a mail.  arg0: its id.
 *   The first time it has effects the PS2 does not announce: a dividend mail lowers shop prices for good, four
 *   others teach KOS-MOS Tech Attacks, thirteen save their attachment by themselves.
 *   val[0]: 1 the first time; val[1]: 1 when the attachment was saved now; val[2]: how many Tech Attacks
 *   KOS-MOS learned, val[3..5]: their ids (PM_CAT_TECH); val[6..10]: levels added to each shop discount.
 *   msg: the same in words for the player; "" when there is nothing to tell.
 *   Denied: another mail is open and cannot be left yet (as PM_UMN_BACK, or its talk is still to come); the
 *   disc cannot be read now (nothing was changed).  Bad: not in the box.
 * PM_UMN_BACK: leave the mail or keyword being read.
 *   val[0]: 1: a talk has started instead (PmUmn.talk).  The mail stays open, and can be answered after it.
 *   val[1]: the id of a mail that has arrived with the talk, else -1.
 *   Denied: it has to be answered first (open.must_reply).
 * PM_UMN_REPLY: answer the open mail.  arg0: its id, arg1: the choice, 0..2.  Pays open.cost.
 *   The answer goes into the box; what comes of it is the story's.  Cannot be taken back.
 *   val[0]: the id of the mail sent; val[1]: the money left.
 *   Denied: every open.reply but PM_UMN_REPLY_OK.  Bad: not the open mail, no such choice.
 * PM_UMN_SAVE_FILE: save a mail's attachment (the mail need not have been read).  arg0: the mail's id.
 *   val[0]: PM_UMN_ATTACH_*, val[1]: attach_id, val[2]: how many were really added (an item stops at 99 and
 *   the rest is lost, as on the PS2), or how much money.
 *   Denied: nothing attached; saved already.  Bad: not in the box.
 * PM_UMN_KEYWORD: read about a keyword.  arg0: its id.
 *   Denied: not found yet; no Database Plug-in; a mail is open that cannot be left; the disc.  Bad: no such id.
 * PM_UMN_SIMULATE: go to an area.  arg0: its index in area[].  Sets the game's UmnSimulationNo: the core loop must
 *   leave the menu now (port/docs/spec/umn.md, "Leaving the menu").  val[0]: the number.
 *   Denied: not at an E.V.S. point; no EVS plug-in; a mail is open that cannot be left.  Bad: no such area.
 * PM_UMN_TALK_END: the talk has been shown; empties PmUmn.talk.  Never denied.
 * PM_UMN_PEEK: the text of a mail that has been read before, into doc, for looking through the box.  arg0: its id.
 *   Changes nothing in the game, and no mail is open afterwards.
 *   Denied: not read yet (Shion's own replies always can be); a mail is open; the disc.  Bad: not in the box.
 */
enum {
    PM_UMN_READ = PM_OP(PM_PAGE_UMN, 1),
    PM_UMN_BACK = PM_OP(PM_PAGE_UMN, 2),
    PM_UMN_REPLY = PM_OP(PM_PAGE_UMN, 3),
    PM_UMN_SAVE_FILE = PM_OP(PM_PAGE_UMN, 4),
    PM_UMN_KEYWORD = PM_OP(PM_PAGE_UMN, 5),
    PM_UMN_SIMULATE = PM_OP(PM_PAGE_UMN, 6),
    PM_UMN_TALK_END = PM_OP(PM_PAGE_UMN, 7),
    PM_UMN_PEEK = PM_OP(PM_PAGE_UMN, 8),
};

/* Game side */
#ifndef __cplusplus
void pm_umn_open(void);         /* at every opening of the menu, before the first publish; clears UmnSimulationNo */
void pm_umn_open_event(int newest); /* instead, for the story's UmnMailMain(newest); 1: the newest mail is opened */
void pm_umn_close(void);
void pm_umn_publish(PmUmn *out);
int pm_umn_cmd(const PmCmd *c, PmReply *r);
/* For the Progress page.  waiting: how many received mails can still be answered; *until: the first of their deadlines (a
   scenario number).  keywords: also without the Database Plug-in. */
int pm_umn_waiting(int *mails, int *unread, int *until);
/* For the Log: of the mails pm_umn_waiting counts, how many can no longer be answered from the point `later` on; *cost: what
   answering all of them costs.  Reads the mail lists if the menu has not yet, when the disc is free; 0 while it is busy. */
int pm_umn_closing(int later, int *cost);
void pm_umn_keywords(int *found, int *total);
int pm_umn_must_stay(PmReply *r);   /* 1, with r denied: a mail is open that cannot be left; the menu may not close */
/* The JPEG (baseline JFIF) of doc.back (n = -1) or doc.image[n]; 0: none.  Valid until the next op. */
const unsigned char *pm_umn_image(int n, int *size);
#endif

#ifdef __cplusplus
static_assert(sizeof(PmUmnMail) % 4 == 0 && sizeof(PmUmnDoc) % 4 == 0 && sizeof(PmUmnTalk) % 4 == 0, "");
static_assert(sizeof(PmUmn) % 4 == 0 && sizeof(PmUmn) < 128 * 1024, "");
#else
_Static_assert(sizeof(PmUmnMail) % 4 == 0 && sizeof(PmUmnDoc) % 4 == 0 && sizeof(PmUmnTalk) % 4 == 0, "");
_Static_assert(sizeof(PmUmn) % 4 == 0 && sizeof(PmUmn) < 128 * 1024, "");
#endif

#endif
