/*
 * The native PC menu: saves.  Replaces the PS2's memory card screen (src/main/file.c), its card and
 * hard disk checks and its 99 numbered slots with ordinary files in an ordinary folder:
 *
 *   Windows  %USERPROFILE%\Saved Games\Xenosaga Episode I Redux  ([game] save_dir overrides both)
 *   Linux    $XDG_DATA_HOME/xsg/saves  (~/.local/share/xsg/saves)
 *
 *   20261223-231500.xsgsave   a manual save            quick.xsgsave    the quicksave
 *   auto-1.xsgsave ...        the autosaves, in turn   ps2-<sum>.xsgsave  one imported from a PS2 card
 *   scene.xsgsave             the autosave at the start of the last cutscene ([game] autosave_scenes)
 *   X.xsgsave.bak             what X held before it was last written
 *   deleted/ import/ export/  deleted saves; PS2 files to import are looked for here; .psu files written
 *   imported.txt              the PS2 saves already imported (so a deleted one does not come back)
 *
 * A file is a PmSaveFile header, the game's complete save image exactly as the PS2 writes it
 * (0x163B0 bytes, its own checksum included) and a picture.  port/docs/spec/save.md has the rules.
 */
#ifndef XSG_PM_SAVE_H
#define XSG_PM_SAVE_H

#include <stdio.h>

#include "pm.h"

/* ---- the file ---------------------------------------------------------------------------------- */

#define PM_SAVE_EXT ".xsgsave"
#define PM_SAVE_MAGIC "XSGSAVE1"
#define PM_SAVE_VERSION 1
#define PM_SAVE_IMAGE_SIZE 0x163B0

enum { PM_SAVE_MANUAL = 1, PM_SAVE_AUTO = 2, PM_SAVE_QUICKSAVE = 3 };           /* kind */
enum { PM_THUMB_NONE = 0, PM_THUMB_RGB8 = 1 };                                   /* rows top down, w * 3 bytes, no padding */

/* flags.  The first five are stored; the others are what the list found. */
enum {
    PM_SAVEF_IMPORTED = 1,      /* came from a PS2 memory card or a .psu */
    PM_SAVEF_CLEAR = 2,         /* the "Episode 1 End" clear data: it can be kept and exported, never loaded */
    PM_SAVEF_FIELD = 4,         /* made away from a save point (autosave, quicksave) */
    PM_SAVEF_CHEATS = 8,        /* made in a game that has used cheats (xsg_play.h xsg_cheats_used) */
    PM_SAVEF_SCENE = 16,        /* an autosave at the start of a cutscene ([game] autosave_scenes): it starts that scene */
    PM_SAVEF_DAMAGED = 0x100,   /* the file is damaged; with BACKUP set its .bak is good and is what is shown and loaded */
    PM_SAVEF_BACKUP = 0x200,    /* the entry describes the .bak */
    PM_SAVEF_NEWER = 0x400,     /* written by a newer version of the port: not touched, not loadable */
};

/* Where a load puts the player.  EXACT is the PS2's: the saved position, in a room set up as for entrance 0.
   ENTRANCE: at the door the room was entered by, the room set up for that door, as if just walked in. */
enum { PM_RESUME_DEFAULT = 0, PM_RESUME_EXACT = 1, PM_RESUME_ENTRANCE = 2 };

typedef struct {
    int32_t id;                 /* party id (the game's): 1 chaos, 2 KOS-MOS, 3 Shion, 5 Ziggy, 6 MOMO, 7 Jr. */
    int32_t level;
} PmSaveMemberRaw;

/* The room's music a scene went on with (runtime.c jump_sub, flag 0x10000), by its files' names without "ENV_", which
   every one of them has: a scene save plays it again when it is loaded (pm_scene_music.c).  All zero: none. */
typedef struct {
    char bank[10];              /* the room's sound bank (loadse): the waves the sequences play with, and its effects */
    char seq[2][9];             /* the sequences (loadsmd) on channels ch[0] and ch[1]; "": none */
    unsigned char ch[2], volume[2];
} PmSaveMusic;

/* Little-endian, 1024 bytes.  CRCs are zlib's crc32; header_crc is taken with the field itself 0. */
typedef struct {
    char magic[8];
    uint32_t version, header_size, header_crc;
    uint32_t image_offset, image_size, image_crc;
    uint32_t thumb_offset, thumb_size, thumb_crc;
    int32_t thumb_w, thumb_h, thumb_format;
    int32_t kind, flags;
    uint32_t time_lo, time_hi;  /* when it was made, seconds since 1970 UTC */
    int32_t clock[6];           /* the same in local time: year, month, day, hour, minute, second */
    int32_t play_seconds;
    int32_t scenario;           /* the story counter, 0..500 (menu_1.c MenuScenarioNoGet) */
    int32_t part;               /* 1..3: scenario from 0 / 101 / 301 (file.c FileSaveDataPush) */
    int32_t disc;               /* 1: the US release is one disc */
    int32_t map, scene;         /* map number; scene id (cfNNNN, or an event's 0x10000000 + NNNN) */
    int32_t money;
    int32_t saves;              /* how often this game was saved by hand */
    int32_t card_slot;          /* imported: the file number the PS2 showed, 1..99; else 0 */
    int32_t resume;             /* what PM_RESUME_DEFAULT means for this save */
    int32_t entrance;           /* ENTRANCE: the door's number, position and rotation (float bits); */
    int32_t entry_valid;        /* only when set */
    uint32_t entry_pos[4], entry_rot[4];
    uint32_t game_sum_lo, game_sum_hi;  /* the save image's own checksum: tells two PS2 saves apart */
    int32_t party_n;
    PmSaveMemberRaw party[6];
    char name[PM_NAME];         /* given by the player, or "" */
    char area[PM_NAME], place[PM_NAME]; /* "Woglinde", "Lab"; place is "" where the game has no name for the room */
    char map_name[16];          /* "MC_VOK01" */
    unsigned char trail[192];   /* what the area map knows (areamap.c); [0] 0: a save from before it */
    int32_t round;              /* 0: the first game; 2, 3, ...: a New Game+ (pm_newgame.h) */
    unsigned char book[312];    /* the enemy book (pm_book.c); [0] 0: a save from before it */
    unsigned char mix[16];      /* the randomizer's seed and options (xsg_mix.h); [0] 0: an ordinary game */
    unsigned char trail_story[72];  /* the area map's doors a script keeps shut for now (areamap.c); 0 in older saves */
    PmSaveMusic music;          /* a scene save's (PM_SAVEF_SCENE); 0 in older saves */
} PmSaveFile;

/* ---- the snapshot ------------------------------------------------------------------------------ */

#define PM_SAVE_MAX 128         /* the newest are published; PmSave.total counts them all */
#define PM_SAVE_FILE 80
#define PM_SAVE_DIR 512

typedef struct {
    int32_t id, level;
    char name[16];              /* Ziggy is "Ziggurat 8" while that save's story still calls him so */
} PmSaveMember;

typedef struct {
    int32_t id;                 /* for the ops; stays the same while the file keeps its name */
    int32_t kind, flags;        /* PM_SAVE_MANUAL.., PM_SAVEF_* */
    int32_t loadable;           /* 0: note says why */
    int32_t resume;             /* what loading it does by default: PM_RESUME_EXACT / _ENTRANCE */
    int32_t can_entrance;       /* PM_RESUME_ENTRANCE is possible */
    uint32_t time_lo, time_hi;
    int32_t year, month, day, hour, minute, second;     /* local time */
    int32_t play_seconds;
    int32_t scenario, part, disc, map, scene;
    int32_t money, saves, card_slot;
    int32_t round;              /* 0, or the New Game+ round it belongs to: 2, 3, ... */
    int32_t party_n;            /* the attack line first, then the reserve */
    PmSaveMember party[6];
    /* The picture: thumb_size bytes at thumb_offset of PmSave.dir "/" thumb_file, PM_THUMB_* */
    int32_t thumb_format, thumb_w, thumb_h, thumb_offset, thumb_size;
    char thumb_file[PM_SAVE_FILE];
    char file[PM_SAVE_FILE];
    char name[PM_NAME], area[PM_NAME], place[PM_NAME];
    char note[128];             /* "This save is damaged. ..." or "" */
    int32_t mix;                /* a randomized game's options (xsg_mix.h XSG_MIX_*), 0: an ordinary one */
    uint32_t mix_seed;
} PmSaveEntry;

/* What the UI is open for.  The lead sets it (pm_save_context). */
enum { PM_SAVE_CTX_NONE = 0,    /* the camp menu, or no menu: the field */
       PM_SAVE_CTX_POINT = 1,   /* a save point (game.c checkTalkPoint) */
       PM_SAVE_CTX_BREAK = 2,   /* a story break or the ending asks to save (game_over.c) */
       PM_SAVE_CTX_TITLE = 3,   /* the title's Continue: only loading */
       PM_SAVE_CTX_PAUSE = 4 }; /* the pause page's Load, over a game held still (pm_system.c): only loading */

typedef struct {
    int32_t context;
    int32_t can_write;          /* PM_SAVE_WRITE is allowed now; else why_write */
    int32_t can_quick;          /* PM_SAVE_QUICK is allowed now; else why_quick */
    int32_t quick_exact;        /* 0: loading the quicksave made now would start at the room's entrance (a lift) */
    char why_write[PM_MSG], why_quick[PM_MSG];

    int32_t gen;                /* changes when the list does: pictures can be cached by (gen, id) */
    int32_t n, total;           /* entries[0..n-1], newest first */
    int32_t newest_id;          /* the newest loadable save of any kind, 0: none (the title's Continue) */
    int32_t quick_id;           /* the quicksave, 0: none */
    int32_t last_id;            /* the save the game in progress belongs to: loaded, or written by hand, last; 0: none */
    int32_t damaged;            /* entries with PM_SAVEF_DAMAGED */
    int32_t deleted_id;         /* deleted last in this session, for PM_SAVE_UNDELETE; 0: none */
    int32_t pending;            /* a load waits for the game to reach the title (pm_save_pending) */
    char dir[PM_SAVE_DIR];      /* the save folder, UTF-8 */
    char import_path[PM_SAVE_DIR];      /* what PM_SAVE_PATH has put together so far */
    char problem[PM_MSG];       /* the folder cannot be used, or "" */

    /* the game in progress, for the "new save" row; party_n 0 at the title */
    int32_t here_play_seconds, here_scenario, here_part, here_money, here_party_n;
    int32_t here_clear;         /* the ending: what is saved now is clear data */
    PmSaveMember here_party[6];
    char here_area[PM_NAME], here_place[PM_NAME];

    PmSaveEntry entries[PM_SAVE_MAX];
} PmSave;

/* ---- the ops ----------------------------------------------------------------------------------- */

enum {
    /* arg0: the save to write over, 0: a new one.  text: its name ("" keeps the old name).
       val0: its id.  The UI asks before writing over one.  Denied: nothing to save (title), not at a
       save point (unless [game] save_anywhere) or not safe there, an autosave or the quicksave as
       the target, the disk. */
    PM_SAVE_WRITE = PM_OP(PM_PAGE_SAVE, 1),
    /* The quicksave.  val0: its id.  Denied: not safe now (why_quick). */
    PM_SAVE_QUICK = PM_OP(PM_PAGE_SAVE, 2),
    /* arg0: id; 0 the quicksave, -1 the newest.  arg1: PM_RESUME_*.
       val0: 1 it is in place, start the game (title); 2 it waits, the game is on its way back to the
       title, which starts it: close the menu.  val1: 1 the file was damaged, its .bak was loaded (msg
       says so).  val2: the PM_RESUME_* used.  Denied: damaged with no good .bak, clear data, a newer
       version's, no entrance recorded, at a story break. */
    PM_SAVE_LOAD = PM_OP(PM_PAGE_SAVE, 3),
    /* arg0: id.  Moves it (and its .bak) to deleted/.  val0: the id PM_SAVE_UNDELETE takes. */
    PM_SAVE_DELETE = PM_OP(PM_PAGE_SAVE, 4),
    /* arg0: what PM_SAVE_DELETE returned, 0: the last one.  val0: its id in the list. */
    PM_SAVE_UNDELETE = PM_OP(PM_PAGE_SAVE, 5),
    /* arg0: id, text: the new name ("" removes it).  Denied: damaged, a newer version's. */
    PM_SAVE_RENAME = PM_OP(PM_PAGE_SAVE, 6),
    /* Reads the folder again. */
    PM_SAVE_REFRESH = PM_OP(PM_PAGE_SAVE, 7),
    /* Puts a path together for IMPORT (PmCmd.text is short): text goes to byte arg0 and ends it there;
       arg0 0 starts over.  val0: the length now.  Denied: too long, or a gap before arg0. */
    PM_SAVE_PATH = PM_OP(PM_PAGE_SAVE, 8),
    /* Imports the PS2 saves at import_path: a memory card image (.ps2 / .mcd / .bin, with or without
       ECC), a .psu, a .max, a .psv / .sps / .xps (the save found inside by its checksum), one save's data
       file, or a folder of any of them.  "" is the port's own memory card (its folder, or the card image
       game.memcard_dir names) and import/.  The originals are only read.  val0: imported, val1: already here,
       val2: unusable, val3: the id of the last one imported.  msg sums it up.  Denied: nothing there. */
    PM_SAVE_IMPORT = PM_OP(PM_PAGE_SAVE, 9),
    /* arg0: id, arg1: the PS2 file number 1..99 (0: the one it came from, else 1).  Writes a .psu to
       export/ for a real PS2 or an emulator.  msg: its path.  Denied: damaged, the disc is busy. */
    PM_SAVE_EXPORT = PM_OP(PM_PAGE_SAVE, 10),
    /* Every save that reads, newest first, onto a memory card image (8 MB with ECC, numbered from file 1):
       export/saves.ps2, and saves-2.ps2 and on when one card is not enough.  val0: saves, val1: cards.  msg says
       where.  Denied: no saves, the disc is busy. */
    PM_SAVE_EXPORT_CARD = PM_OP(PM_PAGE_SAVE, 11),
};

#ifndef __cplusplus
/* ---- for the lead (game side) ------------------------------------------------------------------ */

void pm_save_open(void);                    /* the UI opens: finds the folder, lists it; the first time also
                                               imports the port's own memory card folder */
void pm_save_context(int context);          /* PM_SAVE_CTX_*, before pm_save_open; NONE again afterwards */
void pm_save_publish(PmSave *out);
int pm_save_cmd(const PmCmd *c, PmReply *r);

/* The picture for the saves made in a menu, the scene before the menu covered it: a buffer of w x h RGB (up to
   640 x 360) to fill, or NULL.  0 x 0 when the menu closes: it is let go. */
unsigned char *pm_save_thumb(int w, int h);

/* Every frame of the field loop, next to xsg_room_tick (game.c Game), before the mode's own function:
   learns by which door the room was entered.  1: an autosave is due and safe: call pm_save_auto. */
int pm_save_tick(void);

/* The field's saves.  They take the game's state now and return at once: PM_OK is "begun", and a thread writes the
   file.  Its picture is take(seq, rgb, w, h), called on that thread, which may wait for it (0: none came). */
typedef struct {
    int (*take)(unsigned seq, void *rgb, int w, int h);
    unsigned seq;
    int w, h;
} PmSavePicture;
int pm_save_auto(PmReply *r, const PmSavePicture *p);   /* [game] autosave_keep files in turn */
int pm_save_quick(PmReply *r, const PmSavePicture *p);  /* a hotkey's PM_SAVE_QUICK */
/* [game] autosave_scenes: scene.xsgsave, written over at the start of every cutscene (runtime.c jump_sub), so that a
   long run of scenes can be left and taken up again there.  It is an autosave, loaded as a story break's save is. */
int pm_save_scene(PmReply *r, const PmSavePicture *p, int keep_music);    /* p: how its picture is taken; p->seq is not used */
/* [debug] scene_probe: every scene change, rooms and fights too, is saved so to probe-SCENE.xsgsave (test runs) */
int pm_save_probe(PmReply *r, const PmSavePicture *p, unsigned scene, int keep_music);
void pm_save_scene_jumped(void);    /* runtime.c jump_sub, through xsg_pm_scene_start: a loaded scene save's map */
void pm_save_scene_picture(unsigned seq);   /* a picture asked for a little after, which p->take is then given */
int pm_save_busy(void);                     /* one is being written: ask for no other */
int pm_save_ended(PmReply *r);              /* every frame: the PM_SAVE_AUTO.. kind of one that is done now, r: how; else 0 */
void pm_save_finish(void);                  /* waits for it (the process is about to end, a menu opens) */
/* Can a save made now be loaded?  in_menu: asked from the camp menu, which only opened because the field
   loop allowed it.  why: a sentence for the player.  *exact 0: only from the room's entrance. */
int pm_save_safe(int in_menu, char *why, int size, int *exact);

/* The state a fight begins with, kept in memory and never in a file; 0: there is no room for it.  Put back, it is as
   before the fight, but for the game's options. */
int pm_save_keep(void);
void pm_save_put_back(void);

/* For what is kept beside the saves (pm_theater.c): a file of a folder in the save folder, made if need be; its path. */
FILE *pm_save_side_file(const char *folder, const char *file, const char *mode);
void pm_save_side_dir(const char *folder, char *out, int size);
/* The story flags 0..size * 8 - 1 that are set in any of the saves, ORed into bits */
void pm_save_story(unsigned char *bits, int size);
/* What the saves call a map, by its name (MC_VOK01) or its number: "Woglinde", "Lab" (PM_NAME each, or "") */
void pm_save_place(const char *map_name, int map, char *area, char *place);

/* For the new game's screen (pm_newgame.c): the clear data in the list, newest first, up to max of them (how many);
   and a save's image, malloc'd (its .bak's where it is damaged), *h its header; NULL: it cannot be read. */
int pm_save_clears(PmSaveEntry *out, int max);
unsigned char *pm_save_image(int id, PmSaveFile *h);

/* A load asked for during the game: Title() starts it, after TitleGameInit(). */
int pm_save_pending(void);
int pm_save_take_pending(void);             /* 1: SaveData is loaded, start the game as Continue does */
#endif

#ifdef __cplusplus
static_assert(sizeof(PmSaveFile) == 1024, "the save file header");
static_assert(sizeof(PmSaveEntry) % 4 == 0 && sizeof(PmSave) % 4 == 0, "");
#else
_Static_assert(sizeof(PmSaveFile) == 1024, "the save file header");
_Static_assert(sizeof(PmSaveEntry) % 4 == 0 && sizeof(PmSave) % 4 == 0, "");
#endif

#endif
