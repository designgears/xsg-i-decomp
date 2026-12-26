/*
 * What the player sees outside the menus, as data: text windows and choices, the battle HUD, the battle's
 * results, the field radar, the title, pause.  The game (hud.c) publishes it at XSG_GPU_HUD_OFF while the
 * modern UI is on, and xsg-gpu draws it (port/gpu/ui/).
 *
 * Each part has its own seqlock (odd while the game writes) and the vblank it was written at: a part that is
 * not republished for a few vblanks is off the screen.  Only 32-bit fields and char arrays: the same layout
 * in an i386 and an x86-64 process.  Texts are UTF-8, converted by pm_text() (pcmenu/pm_common.h); a button in
 * one is a PM_GLYPH_* character.
 *
 * What the player is not meant to know yet is not in here either: an enemy's HP is -1 until the party can see it.
 */
#ifndef XSG_HUD_SHARED_H
#define XSG_HUD_SHARED_H

#include <stdint.h>

#define HUD_NAME 40
#define HUD_LINE 192

typedef struct {
    volatile uint32_t seq;
    volatile uint32_t frame;        /* the vblank of the last publish (0: never) */
} HudHead;

/* ---- text windows (twsys: TWIN, TMENU) -------------------------------------------------------------- */
enum { HUD_WIN_NONE = 0, HUD_WIN_TALK, HUD_WIN_ITEM /* "Obtained ..." */, HUD_WIN_CAPTION /* a cutscene's subtitle */ };
#define HUD_WINS 4
typedef struct {
    int32_t kind;
    int32_t x, y, w, h;             /* where the PS2 had it, in its 512 x 448 */
    int32_t wait;                   /* waits for the confirm button */
    int32_t framed;                 /* a caption with a box around it */
    int32_t n;
    char name[HUD_NAME];            /* who speaks, "" nobody */
    char line[3][HUD_LINE];         /* as far as they are typed out */
} HudWin;
#define HUD_CHOICES 16
typedef struct {
    int32_t on, id;                 /* id: a new value is a new choice */
    int32_t x, y, w, h;
    int32_t n, sel;
    int32_t nquery;
    char query[3][HUD_LINE];
    char item[HUD_CHOICES][96];
} HudChoice;
typedef struct {
    HudHead h;
    HudWin win[HUD_WINS];
    HudChoice choice;
    int32_t log, autos;             /* count the presses of L1 (what was said) and R1 (go on by itself) while somebody talks */
    int32_t turn;                   /* how far a page is on its way to turning by itself, in thousandths; 0 it does not */
} HudText;

/* ---- battle ------------------------------------------------------------------------------------------ */
#define HUD_STATS 6
typedef struct {
    int32_t good;                   /* 1 helps, 0 hurts */
    int32_t kind;                   /* HUD_ST_* */
    char name[24];
    int32_t turns;                  /* its unit's turns until it wears off; 0: it does not by itself */
} HudStat;
enum { HUD_ST_OTHER = 0, HUD_ST_STOP, HUD_ST_SLOW, HUD_ST_POISON, HUD_ST_DOWN, HUD_ST_SEAL, HUD_ST_CONFUSED, HUD_ST_SLEEP,
       HUD_ST_CURSE, HUD_ST_UP, HUD_ST_FAST, HUD_ST_AP, HUD_ST_GUARD, HUD_ST_REVIVE, HUD_ST_DOUBLE };

#define HUD_PARTY 4
#define HUD_ENEMIES 8
enum { HUD_KIND_BIO = 0, HUD_KIND_GNOSIS, HUD_KIND_MECH };
typedef struct {
    int32_t key;                    /* 0: none.  One value per unit for the whole battle */
    int32_t enemy, id;              /* id: the party member (1..12), whose A.G.W.S. it is too; an enemy's number */
    int32_t kind;                   /* an enemy's HUD_KIND_* */
    int32_t chara, actor;           /* an enemy's id in the game's tables (the enemy book's), and its models' actor (-1: none) */
    int32_t stand;                  /* an enemy in its standing motion (unit_cmd.c unitMotStandSet): the book's picture is taken only then */
    int32_t agws;                   /* a member in the A.G.W.S. */
    int32_t dead;
    int32_t gx, gy;                 /* the place on the field, -1000..1000 across and into the own side (0 the front) */
    int32_t speed;                  /* 1 faster, -1 slower, 0 as usual (the radar's colours) */
    int32_t hp, hp_max;             /* -1: not known */
    int32_t ep, ep_max;
    int32_t ap;                     /* 0..6 */
    int32_t boost, boost_max;       /* boosts to spend, and how many it can keep */
    int32_t gauge;                  /* per mille of the next one */
    int32_t low;                    /* HP in the red, by the game's own rule */
    int32_t can_boost;              /* could take the next turn with one */
    int32_t nstat;
    HudStat stat[HUD_STATS];
    char name[HUD_NAME];
} HudUnit;

/* The event slot: what this turn has going for it */
enum { HUD_SLOT_NONE = 0, HUD_SLOT_CRITICAL, HUD_SLOT_BOOST, HUD_SLOT_POINTS };

typedef struct {
    int32_t key;
    int32_t boosted;                /* the turn was taken with a boost */
} HudTurn;
#define HUD_TURNS 7

typedef struct {
    int32_t glyph;                  /* PM_GLYPH_*: its button */
    int32_t can;
    int32_t kind;                   /* 0 an attack, 1 one with Ether, 2 the menu / ending the turn */
    int32_t out_of_reach;           /* the target cannot be reached with it */
    int32_t ammo, ep, ap;           /* -1: does not apply */
    char name[HUD_NAME];
    char reach[12], type[12], element[12];   /* "Near", "Slash", "Fire"; "" none */
    char mount[16];                 /* an A.G.W.S. weapon's place, as the equip page names it ("R. Arm"); "" none */
} HudMove;
#define HUD_MOVES 4
/* A tech, and what is still to press for it */
typedef struct {
    int32_t n, glyph[3];
    int32_t ap;                     /* for all of it */
    char name[HUD_NAME];
} HudCombo;
#define HUD_COMBOS 6

enum { HUD_CMD_ETHER = 0, HUD_CMD_ITEM, HUD_CMD_MOVE, HUD_CMD_BOARD, HUD_CMD_LEAVE, HUD_CMD_GUARD, HUD_CMD_DOUBLE };

#define HUD_LIST 40
typedef struct {
    int32_t can, count;             /* the EP it costs, or how many there are */
    char name[HUD_NAME];
} HudEntry;

/* A number over somebody */
enum { HUD_NUM_MISS = 0, HUD_NUM_DAMAGE, HUD_NUM_HEAL, HUD_NUM_EP };
enum { HUD_TAG_NONE = 0, HUD_TAG_CRITICAL, HUD_TAG_BLOCK, HUD_TAG_STATUS, HUD_TAG_REVIVE, HUD_TAG_WEAK };   /* REVIVE: result bit 0x800, which only revives set (0x802) */
typedef struct {
    int32_t key;                    /* 0: none; one value per number */
    int32_t x, y;                   /* its place in the picture, 512 x 448, x16 */
    int32_t value, kind, tag;
    int32_t left;                   /* vblanks of its 30 */
} HudNumber;
#define HUD_NUMBERS 12

typedef struct {
    HudHead h;
    int32_t battle;                 /* counts battles */
    HudUnit party[HUD_PARTY];
    HudUnit enemy[HUD_ENEMIES];
    int32_t nturn;                  /* turn[0] acts now */
    HudTurn turn[HUD_TURNS];
    int32_t slot, slot_mult;        /* this turn's; the points' multiplier.  Slots follow in their order, a turn each */
    int32_t bonus;                  /* what the slot has just paid out: 0 nothing, 1 critical, 2.. the points' multiplier */

    int32_t aim;                    /* the unit under the target cursor (a key), 0 none */
    int32_t aim_can;                /* it can be reached */
    int32_t aim_x, aim_y;           /* the cursor in the picture, x16 */
    int32_t aim_seen;               /* ... which shows it */
    int32_t boosting;               /* the boost button is held: party[] are chosen with square, triangle, circle */

    int32_t moves;                  /* how many; -1: no attack is being chosen */
    int32_t details;                /* names and costs too */
    int32_t npressed;
    int32_t pressed[3];             /* the combination so far, PM_GLYPH_* */
    HudMove move[HUD_MOVES];
    int32_t ncombo;
    HudCombo combo[HUD_COMBOS];

    int32_t menu;                   /* the battle menu is open: menu_sel among five */
    int32_t menu_sel;
    struct { int32_t label, can; } menu_row[5];

    int32_t list;                   /* 1 Ether, 2 items, 0 none open */
    int32_t list_n, list_sel, list_cols;
    HudEntry entry[HUD_LIST];
    char help[HUD_LINE];            /* the chosen one's */

    HudNumber number[HUD_NUMBERS];
    int32_t auto_can;               /* [game] auto_battle: its button (L3) works now */
    int32_t auto_on;                /* the party fights by itself (port/runtime/auto_fight.c) */
    char list_why[HUD_NAME];        /* why the chosen one of the list can't be used, "" when it can */
    char menu_why[5][24];           /* why each of menu_row can't be used, "" when it can */
} HudBattle;

/* The battle's messages: a technique's name, a line of the tutorial, the analysis of an enemy */
typedef struct {
    HudHead h;
    int32_t kind;                   /* 1 a short notice, 2 pages, 3 an analysis */
    int32_t typed;                  /* pages: how many characters of `text` show, -1 all of them */
    int32_t wait;                   /* pages: the page is typed out */
    int32_t turn;                   /* ... and on its way to turning by itself, as HudText's */
    int32_t page;                   /* counts notices and pages: a new value is a new one */
    int32_t style;                  /* a notice's: 0 plain, 1 title says it, 2 a heading of the tutorial */
    char title[64];                 /* what it is about (battle_text.c), "" nothing; an analysis: the enemy */
    char note[HUD_NAME];            /* ... and what stands beside it: "2 AP", "Ether, Fire" */
    char text[512];
    int32_t hp, hp_max, tpts, epts, spts, exp, money;   /* an analysis */
    char weak[32], drop[HUD_NAME], steal[HUD_NAME];
} HudMessage;

/* ---- the battle's results ---------------------------------------------------------------------------- */
typedef struct {
    int32_t id;                     /* the party member, 0 none */
    int32_t level, level_up;        /* as counted so far; how many the battle gives */
    int32_t hp, hp_up, ep, ep_up;
    int32_t exp, exp_gain, next;    /* next: still to go */
    int32_t next_of;                /* ... of this many in the whole level, 0 at the last one */
    int32_t pts[3], pts_gain[3];    /* T.Pts, E.Pts, S.Pts */
    int32_t nlearned;
    char learned[6][HUD_NAME];
    char name[HUD_NAME];
} HudGain;
typedef struct {
    HudHead h;
    int32_t shown;                  /* counts results */
    int32_t counting;               /* 1 while the numbers run */
    int32_t closing;
    int32_t money, money_gain;
    int32_t seconds;
    HudGain gain[3];
    int32_t nitem;
    struct { int32_t packed, n; char name[HUD_NAME]; } item[8];
    int32_t escaped;                /* the party fled (an Escape Pack): the game shows its results all the same */
} HudResult;

/* ---- the field's radar ------------------------------------------------------------------------------- */
#define HUD_BLIPS 48
enum { HUD_BLIP_PERSON = 0, HUD_BLIP_ENEMY, HUD_BLIP_BOSS };
typedef struct {
    HudHead h;
    int32_t alpha;                  /* 0..128 */
    int32_t angle;                  /* the player's heading, milliradians, 0 down the screen's z */
    int32_t yaw;                    /* the third-person camera's direction: what is ahead of it is up.  0 with the game's own */
    int32_t alert;                  /* an enemy has noticed her (also with no radar: alpha 0) */
    int32_t n;
    struct { int32_t kind, x, y, angle; } blip[HUD_BLIPS];   /* -1000..1000 of the radar's half width */
} HudRadar;

/* ---- whole screens ----------------------------------------------------------------------------------- */
enum { HUD_TITLE_NEW = 0, HUD_TITLE_CONTINUE, HUD_TITLE_THEATER, HUD_TITLE_SETTINGS, HUD_TITLE_QUIT, HUD_TITLE_ROWS };
enum { HUD_OVER_RETRY = 0, HUD_OVER_EQUIP, HUD_OVER_LOAD, HUD_OVER_TITLE, HUD_OVER_ROWS };
typedef struct {
    HudHead h;
    int32_t sel;
    int32_t fade;                   /* 128 black .. 0 */
    int32_t have_save;
    int32_t over;                   /* not the title but the end of a lost game (HUD_OVER_*): 1 from HUD_OVER_LOAD on,
                                       2 all of it, a fight that can be had again */
    int32_t logo;                   /* not the title: the logos before it play (1 namco's, 2 the one after it), or 3
                                       Game Over's picture fades: the renderer runs namco's white and Game Over's ground
                                       on to the screen's sides (HudLogo), TitleScreen softens the second's edges */
    /* the title: the newest save, which Continue opens on (have_save) */
    int32_t play_seconds, year, month, day, hour, minute;
    int32_t thumb_w, thumb_h, thumb_offset;    /* thumb_w 0: no picture; else RGB bytes at thumb_offset of `thumb` */
    char where[96];                 /* its name, or "place, area" */
    char thumb[600];                /* the picture's file, UTF-8 */
} HudTitle;
typedef struct {
    HudHead h;
    int32_t scene;                  /* 1 a cutscene or a movie: it can be skipped */
} HudPause;

/* Text the game prints by itself, over its own pictures (the card game, the casino, the disc change): runs in the order
   printed */
#define HUD_RUNS 320
#define HUD_RUN_POOL 12288
typedef struct {
    int32_t x, y;                   /* 512 x 448 */
    int32_t w;                      /* how wide the game's font set the whole string, 0 not known */
    int32_t wrap, line;             /* lines break at this width, 0 they do not; how far they are apart */
    int32_t more;                   /* goes on where the run before it ended */
    uint32_t rgb;                   /* R | G << 8 | B << 16 */
    int32_t at;                     /* its text in the pool */
} HudRun;
typedef struct {
    HudHead h;
    int32_t n, used;
    HudRun run[HUD_RUNS];
    char pool[HUD_RUN_POOL];
} HudPrint;

/* ---- the A.G.W.S. Battle (ov12; hud_agws.c, port/gpu/ui/agws.cpp) --------------------------------------- */
enum { HUD_RG_TITLE = 1, HUD_RG_CONTROLS, HUD_RG_CHOOSE /* the A.G.W.S. */, HUD_RG_ARM /* its weapons */, HUD_RG_FIGHT };
/* The title's rows, as far as they are there */
enum { HUD_RG_ROW_FIGHT = 0, HUD_RG_ROW_HARD, HUD_RG_ROW_TWO, HUD_RG_ROW_CONTROLS, HUD_RG_ROW_LEAVE, HUD_RG_ROWS };
enum { HUD_RG_PAUSE_RESUME = 0, HUD_RG_PAUSE_SETTINGS, HUD_RG_PAUSE_LEAVE, HUD_RG_PAUSE_ROWS };
/* What is said over the fight (rg_announce.c's own order) */
enum { HUD_RG_SAY_NONE = 0, HUD_RG_SAY_ROUND1, HUD_RG_SAY_ROUND2, HUD_RG_SAY_ROUND3, HUD_RG_SAY_READY, HUD_RG_SAY_FIGHT, HUD_RG_SAY_WON,
       HUD_RG_SAY_LOST, HUD_RG_SAY_DRAW, HUD_RG_SAY_OVER, HUD_RG_SAY_TIME, HUD_RG_SAY_STAGE, HUD_RG_SAY_ALL, HUD_RG_SAY_WON_LOST,
       HUD_RG_SAY_LOST_WON };
enum { HUD_ARM_NONE = 0 /* bare hands */, HUD_ARM_GUN, HUD_ARM_BEAM, HUD_ARM_BLADE, HUD_ARM_SHIELD };
#define HUD_RG_FRAMES 6
#define HUD_RG_ARMS 48
typedef struct {
    int32_t have, id;               /* id: 17..32, the machine it is in the story */
    int32_t armor, speed, boost, turn;   /* points, km/h, km/h, degrees a second */
    int32_t fuel;                   /* what the booster holds, tenths of a second */
    int32_t weight;                 /* without weapons; the speeds above are for this, and fall as it grows */
    char name[24];
} HudRgFrame;
typedef struct {
    int32_t kind;                   /* HUD_ARM_* */
    int32_t clash;                  /* the slots whose weapon is in its way, bit n = slot n */
    int32_t damage, rounds;         /* tenths of a point; -1: does not apply */
    int32_t steady;                 /* the damage is that of a whole second: a beam, a flame */
    int32_t weight;
    char model[12], name[32];
} HudRgArm;
typedef struct {
    int32_t armor, armor_max;       /* tenths of a point */
    int32_t wins, won;              /* rounds; won: the last one, just now */
    char name[24];
} HudRgSide;
typedef struct {
    int32_t have;
    int32_t left, full;             /* per mille of the magazine, rounds it holds (-1: energy, shown in percent) */
    int32_t aimed, ready;           /* locked on the target; can fire now */
    char model[12];
} HudRgGun;
/* Whose side of the picture it is: the fight's own display, one for each player */
typedef struct {
    int32_t speed;                  /* km/h */
    int32_t fuel;                   /* the booster, per mille */
    HudRgGun gun[3];                /* left, right, both hands */
    int32_t seen, x, y;             /* the target's place in the picture, x16; seen: 0 behind something, 1 in sight */
    int32_t behind;                 /* it is behind the camera */
    int32_t nearness;               /* per mille: 1000 next to it, 0 far away ("near" is a macro on Windows) */
    int32_t dazed;                  /* the sights are disturbed */
} HudRgView;
typedef struct {
    HudHead h;
    int32_t screen;                 /* HUD_RG_* */
    int32_t sel;                    /* the row, the machine or the weapon chosen */
    int32_t fade;                   /* per mille, 1000: all there */
    int32_t rows;                   /* the title's, bit HUD_RG_ROW_* */
    int32_t player, players;        /* whose choice it is, 0 or 1; how many play */
    HudRgFrame frame[HUD_RG_FRAMES];
    int32_t mine;                   /* HUD_RG_ARM: the machine */
    int32_t slot;                   /* 0 left, 1 right, 2 both hands */
    int32_t ask;                    /* the weapons are chosen: start? */
    int32_t narm;
    HudRgArm arm[HUD_RG_ARMS];      /* what the slot can take */
    HudRgArm worn[3];
    int32_t two_sticks;             /* the PS2's controls */
    /* the fight */
    int32_t time;                   /* hundredths of a second */
    int32_t stage, hard;
    HudRgSide side[2];
    HudRgView view[2];
    int32_t say, say_at;            /* HUD_RG_SAY_*; counts what was said */
    int32_t table;                  /* the times and damages below: 1 this opponent's, 2 all of them */
    int32_t ntable, table_time[4], table_damage[4];
    int32_t paused, pause_sel;
} HudRg;

/* ---- the casino's poker (ov11 mini_g.c; hud_casino.c, port/gpu/ui/poker.cpp) --------------------------------------
   Its rules and pictures are the game's: this says what is on the table, xsg-gpu lays it out anew.  Places are in the
   game's 512 x 448. */
enum { HUD_PK_CARD_BACK = 53, HUD_PK_CARD_NONE = 54 };     /* card values beside 0..51 (13 a suit) and 52, the joker */
enum { HUD_PK_ASK_NONE = 0, HUD_PK_ASK_PLAY /* the stake, yes / no */, HUD_PK_ASK_MORE /* "Continue game?" */,
       HUD_PK_ASK_DOUBLE /* "Double or nothing?" */, HUD_PK_ASK_GUESS /* higher, lower, stop */, HUD_PK_ASK_NO_COINS };
enum { HUD_PK_PICTURES = 0x100 };   /* xsg_ui_image ids: the card of value v at + v, the table at + 64 */
typedef struct {
    HudHead h;
    int32_t seq;                    /* PokerMain's sequence (mini_g.c enum PokerSeq) */
    int32_t coins, pot, in_round;   /* in_round: the pot is the stake, then the winnings */
    int32_t bet;                    /* coins a round */
    int32_t card[5];
    int32_t draw[5];                /* 1: the card is replaced at the draw, 0: held */
    int32_t drop[5];                /* dealt: how far above its place it still is, game px */
    int32_t cur, on_draw;           /* the card the cursor is on; the cursor is on the Draw button instead */
    int32_t ask, ask_sel;           /* HUD_PK_ASK_*, the choice the cursor is on */
    int32_t rank;                   /* the hand that won, 1..9 (PokerRate's index), 0: none to show */
    int32_t rates[10];              /* PokerRate: the pot is multiplied by it */
    int32_t bonus;                  /* double up: how many guesses have been won (the pot doubles with each) */
    int32_t bonus_on, bonus_lost;
    char ask_text[64];
} HudPoker;

/* ---- the casino's menu, exchange and slot machine (ov11 mini_g.c xsgCasinoHud; hud_casino.c, port/gpu/ui/casino.cpp) --
   As HudPoker: the game runs every step and every chance, this says what is on the screen. */
enum { HUD_CA_NONE = 0, HUD_CA_MENU, HUD_CA_COINS, HUD_CA_PRIZES, HUD_CA_SLOT, HUD_CA_NINE, HUD_CA_VIEWER };
/* xsg_ui_image ids: the slot's nine pictures at + 0..8, the nine reels' two (X, O) at + 9, 10, its four banners (Time
   Bonus, New Reel, Nine Reel, Double Score) at + 16..19, the lobby at + 24, the exchange's two pictures at + 25 (coins)
   and + 26 (prizes), the data viewer's picture under the cursor at + 27 */
enum { HUD_CA_PICTURES = 0x180, HUD_CA_BANNERS = HUD_CA_PICTURES + 16, HUD_CA_LOBBY = HUD_CA_PICTURES + 24 };
#define HUD_CA_PRIZES_MAX 51
typedef struct {
    HudHead h;
    int32_t screen;                 /* HUD_CA_* */
    int32_t coins, money;
    int32_t cur;                    /* menu: 0 exchange, 1 slots, 2 poker, 3 leave; coins: an offer 0..3, 4 back; prizes: the row in view */
    int32_t open, sub;              /* menu: the chosen one's list is up, its cursor */
    int32_t slot_bet[4], poker_bet[4];  /* the four levels: coins a bet on a line, coins a round */
    int32_t offer_cost[4], offer_coins[4];
    int32_t n, top;                 /* prizes: how many, the first of the eight in view */
    int32_t cost[HUD_CA_PRIZES_MAX];
    char name[HUD_CA_PRIZES_MAX][40];
    char info[80];                  /* what the prize under the cursor is */
    /* the slot machine (mini_g.c slot_main) */
    int32_t level, unit;            /* unit: the coins of one bet */
    int32_t state;                  /* 0 betting, 1 the reels run, 2 paying out */
    int32_t line;                   /* the line the cursor is on: 0 the falling diagonal, 1..3 the rows, 4 the rising one */
    int32_t bet[5];                 /* bets on each line, 0..3 */
    int32_t total;                  /* coins the spin costs */
    int32_t reel[3];                /* 1 runs, 2 stopping, 0 stands */
    int32_t next;                   /* the reel the next press stops */
    int32_t reel_y[3];              /* how far into its picture each reel has turned, 0..63 game px */
    int32_t pic[3][6];              /* the pictures on each reel from above the window down, as SlRealDraw has them */
    int32_t payout;                 /* coins still to be paid out */
    int32_t line_pic[5][3], line_pay[5], line_joker[5];   /* the spin's lines: line_pay times the line's coins */
    int32_t line_win[5];            /* ... what each line won (0 where the coins could not cover it, linepay_check) */
    int32_t double_score, new_reel, bonus_left, bonus_time;
    int32_t event;                  /* a prize's show (SlEvent): 1 New Reel, 2 Double Score, 3 Nine Reel, 4 Time Bonus, 6, 7 the reels change */
    int32_t help;
    int32_t rates[6], double_rates[6];
    /* the nine reels (mini_g.c NineGameMain) */
    int32_t ng_mode;                /* 0 choosing Spin or Gets down, 1 the reels run, 2 paying out */
    int32_t ng_cur;                 /* the cursor: 0..8 a reel, 9 Spin, 10 Gets down */
    int32_t ng_time;                /* frames left of the 900 */
    int32_t ng_streak;              /* O's stopped on so far: the pay is doubled that often; -1 after an X */
    int32_t ng_pay;                 /* coins Gets down pays now */
    int32_t ng_state[9];            /* each reel: 0 turns, 1 stands, 2 stopping, 3 stopped by an X */
    int32_t ng_shift[9];            /* how far its middle picture stands off the window's middle, -23..24 game px */
    int32_t ng_pic[9][3];           /* the pictures in its window from the left (DrawNgPanel's q + 1, q, q - 1): 0 X, 1 O */
    /* the data viewer's list (VW_SamMode): the illustrations the player has, eight rows at a time */
    int32_t vw_n, vw_top, vw_cur;   /* how many, the first in view, the cursor's row in view */
    char vw_title[30][32];
    char vw_info[256];              /* what the one under the cursor is */
} HudCasino;

/* ---- the card game, Xenocard (ov10; src/ov10/xsg_card_hud.c, hud_xenocard.c, port/gpu/ui/xenocard.cpp) ----------------
   As HudCasino: the game plays every rule, this says what is on the table.  Side 0 is the player's (1P), 1 the
   opponent's.  A card is its id, -1 none. */
enum { HUD_XC_NONE = 0, HUD_XC_MATCH, HUD_XC_DECK, HUD_XC_SLOTS, HUD_XC_VIEW, HUD_XC_PACKS, HUD_XC_HELP, HUD_XC_TUTORIAL,
       HUD_XC_FOES, HUD_XC_TITLE };
enum { HUD_XC_CARDS = 150, HUD_XC_HAND = 24, HUD_XC_PILE = 40 };
/* xsg_ui_image ids: card i's picture (224 x 160) at + i, sent when HudShared.xeno_want asks */
enum { HUD_XC_PICTURES = 0x200 };
/* The mouse on the table (GPU_MOUSE_UI_XENOCARD): a cursor place is zone * 16 + index (cgp.c CGPCursor2Area); these past
   them: a side's junk pile, a card in it while looking through it (+ side * 64 + its place) */
enum { HUD_XC_JUNK = 200, HUD_XC_JUNK_CARD = 256 };
/* ... and in the deck builder: a row of the cards' list, of the deck, a deck row's "+", the type and attribute filters,
   the arrows that turn a page (+ 0 the list up, + 1 down, + 2 the deck up, + 3 down) */
enum { HUD_XC_LIST = 1000, HUD_XC_DECK_ROW = 1200, HUD_XC_DECK_ADD = 1300, HUD_XC_TYPE = 1400, HUD_XC_ATTR = 1410,
       HUD_XC_PAGE = 1420 };
/* ... and the match's menu: its rows (+ the row), an option's two words (+ option * 2 + 0 the first, 1 the second) */
enum { HUD_XC_MENU = 1430, HUD_XC_OPTION = 1440 };
/* ... and choosing a deck: a slot (+ the slot), a row of the slot's cards (+ the row) */
enum { HUD_XC_SLOT = 1450, HUD_XC_SLOT_ROW = 1460 };
/* ... the card viewer's rows (+ the row); a pack kind on the shelf (+ the kind), the pack itself, the arrows to the pack
   before and after (+ 0, 1), a card drawn (+ its place) */
enum { HUD_XC_VIEW_ROW = 1500, HUD_XC_PACK = 1700, HUD_XC_PACK_OPEN = 1720, HUD_XC_PACK_ARROW = 1722, HUD_XC_DRAWN = 1730 };
/* ... the help: a category (+ it), a topic of it (+ the topic) */
enum { HUD_XC_HELP_CAT = 1800, HUD_XC_HELP_TOPIC = 1810 };
/* ... the main menu (fase 1): its rows, an open submenu's rows */
enum { HUD_XC_TITLE_ROW = 1900, HUD_XC_TITLE_SUB = 1910 };
typedef struct {
    char name[28];                  /* UTF-8 */
    uint8_t rec[24];                /* its record (0x01000010 + id * 0x24) up to the name: + 0 its type (1 battle, 2 event,
                                       4 situation), + 2 its attribute bits, + 4 its four requirements, + 0x10 cost,
                                       + 0x12 HP, + 0x13 attack type, + 0x14 ATK, + 0x16 its kind's letter
                                       (card_fread.c CardDisp) */
} HudXcCard;
typedef struct {
    int32_t card;                   /* the card played there (its layer 0), -1 none */
    int32_t top;                    /* the last card stacked on it, a weapon say */
    int32_t life;                   /* layer 0's life */
    int32_t stack;                  /* how many cards lie on it */
    int32_t power, flags;           /* the stack's (CardLayerStack) */
    int32_t state, boost;           /* layer 0's */
} HudXcSlot;
typedef struct {
    int32_t hand[HUD_XC_HAND];      /* -1 where the player is not to see it: the opponent's, unless the table is turned */
    int32_t hand_n, deck_n, junk_n, lost_n;
    int32_t junk[HUD_XC_PILE];      /* the junk pile, oldest first */
    int32_t lost_top;               /* the lost pile's newest card */
    HudXcSlot battle[4];            /* the battlefield: 0, 1 the front row (next to the other side), 2, 3 behind */
    HudXcSlot standby[4];           /* CardPlaySide.disposal, the column at the player's left */
    int32_t situation[4], situation_turns[4];   /* CardPlaySide.operations, the column at the right */
} HudXcSide;
/* Building a deck (fase 7, card_deck_chk.c CardMakeDeckProc): the cards' list as the filters leave it, and the deck */
typedef struct {
    int32_t pane;                   /* ActiveCursol_0: the cursor is in 0 the cards' list, 1 the deck */
    int32_t type_filter, attr_filter;   /* the list's filters: indices into these */
    int32_t type_mask[4], attr_mask[7]; /* TypeMaskLst (card types: 1 battle, 2 event, 4 situation), AttriMaskLst (a battle
                                           card's attribute bits; the others pass any) */
    int32_t list_n, list_top, list_cursor, list_rows;
    int32_t list[HUD_XC_CARDS];     /* the list's cards, by id */
    int32_t owned[HUD_XC_CARDS];    /* copies owned of each card id; 0: the game names it "?????" and shows no more */
    int32_t deck_n, deck_top, deck_cursor, deck_rows;
    int32_t deck_total;             /* cards in the deck (40 to save it) */
    int32_t deck[HUD_XC_PILE], deck_copies[HUD_XC_PILE];   /* its rows: a card and how many of it */
    int32_t asking;                 /* ModeExit_4: "Exit deck building mode?" is asked */
    int32_t said;                   /* Message_6: 0, or why the last press did nothing (said in message) */
    char message[HUD_LINE];         /* CardErrorList[said] */
} HudXcEdit;
/* The match's menu (START: flowRequest 6, card_play_sound1.c NewCMPGameModeExit), in the game's words */
typedef struct {
    int32_t item;                   /* exitMenuItem: 0 help, 1 options, 2 end the phase, 3 leave the match */
    int32_t option;                 /* exitMenuSub: the option the cursor is on, -1 it is on the rows */
    int32_t second[4];              /* each option shows its second word now (the save's flag bits it toggles) */
    char row[4][24];
    char word[4][2][24];            /* each option's two words, "1P: Manual" / "1P: Auto" */
    char guide[256];                /* CardPlayTMessList[70 + item], or [75 + option] */
} HudXcMenu;
/* Choosing a deck to play with, or the slot to keep the deck built in (card_deck_chk.c CardLoadDeckProc,
   CardSaveDeckProc) */
enum { HUD_XC_SLOTS_N = 5 };
typedef struct {
    int32_t saving;                 /* the deck built goes into the slot chosen; else a slot's deck is loaded */
    int32_t step;                   /* command.step: 0 choosing, 1 the game asks whether that one is it */
    int32_t pane;                   /* ActiveCursol_2 (saving: _4): the cursor is in 0 the slots, 1 the slot's cards */
    int32_t slot;                   /* the slot under the cursor */
    int32_t asking;                 /* ModeExit_4: leaving is asked */
    int32_t deck[HUD_XC_SLOTS_N][HUD_XC_PILE];   /* each slot's cards, by id (the save's) */
    char name[HUD_XC_SLOTS_N][16];  /* DeckListStr: "Deck 1" */
    int32_t rows_n, rows_top, rows_cursor, rows_rows;
    int32_t row[HUD_XC_PILE], row_copies[HUD_XC_PILE];   /* the slot under the cursor's cards as the game lists them */
} HudXcSlots;
/* Looking at the cards (fase 3, card_view_proc.c CardViewProc): every card of the game, those not found yet face down */
typedef struct {
    int32_t n, top, cursor, rows;   /* the list (D_00A56F18) */
    int32_t list[HUD_XC_CARDS];     /* its cards, by id */
    int32_t owned[HUD_XC_CARDS];    /* copies owned of each card id */
    int32_t complete;               /* every card owned: the game shows its badge */
    int32_t asking;                 /* ModeExit_4: leaving is asked */
} HudXcView;
/* Opening card packs (fase 2, card_view_proc.c CardOpenProc) */
enum { HUD_XC_PACK_KINDS = 20 };
typedef struct {
    int32_t step;                   /* CardOpenProc's (faseStep): 4 none to open, 5 choosing one, 6 opening it, 7 drawing, 8, 9
                                       its cards, 10 keeping them, 11, 12 the copies sold, 13 the cards kept, 14 done */
    int32_t kind;                   /* D_00A578B0: the pack chosen, -1 none */
    int32_t packs[HUD_XC_PACK_KINDS];   /* D_00A57848: how many of each kind */
    char name[HUD_XC_PACK_KINDS][24];   /* CardConvertNameLst, as the screen writes them */
    int32_t opened;                 /* the kind of the pack opened last (the shelf's kind moves on once it is used up) */
    int32_t serial;                 /* counts the packs opened while this screen is up: each one's cards come anew */
    int32_t drawn_n;                /* the pack's cards as drawn */
    int32_t drawn[HUD_XC_PILE];
    int32_t fresh[HUD_XC_PILE];     /* ... 1: the first copy of a card not owned before */
    int32_t n;                      /* D_00A578BC: the cards in the game's list (from step 11 those kept) */
    int32_t cards[HUD_XC_PILE];     /* D_00A57860 */
    int32_t at;                     /* D_00A578C4: the card looked at */
    int32_t sold;                   /* D_00A578C0: copies sold (the collection holds three of a card) */
    int32_t asking;                 /* ModeExit_4: leaving is asked */
} HudXcPacks;
/* The help (helpState, card_disp.c CardHelpProc): its index, or a page in the game's words */
enum { HUD_XC_HELP_CATS = 7, HUD_XC_HELP_TOPICS = 14 };
typedef struct {
    int32_t state;                  /* 0x10 the index's categories, 0x20 its topics, else a page */
    int32_t category, topic, topics;    /* D_00A578C8.flagC, D_00A57B38.flagC, TitleMaxList[category] */
    char cats[HUD_XC_HELP_CATS][32];    /* CardBookMarkTxtLst */
    char topic_name[HUD_XC_HELP_TOPICS][48];   /* CardSkipTitleTxtLst from SkipStartList[category] */
    int32_t page;                   /* helpTopic: 0 .. 58 */
    int32_t page_cat;               /* PageStatusLst[page][0]: its category */
    int32_t page_at, page_n;        /* it is page_at of the page_n pages of that category, from 1 */
    int32_t history;                /* activeHelpPage: cancel goes back a page (0: it closes the help) */
    char title[64];                 /* CardTitleTxtLst[page] */
    char body[1100];                /* CardHelpTxtLst[page], its colour runs marked (0x7F '1' .. 0x7F '0') */
} HudXcHelp;
/* The tutorial (fase 12, card_tutorial.c): its pages are pictures; the game draws them */
typedef struct {
    int32_t page, pages;            /* tutopage, and how many there are (tutoxtx_tbl) */
} HudXcTutorial;
/* Choosing the match (fase 10 the tournament, 11 an exhibition; step 4): the opponents the game's plates name */
enum { HUD_XC_FOES_N = 5 };
typedef struct {
    int32_t n;                      /* 1 in an exhibition, the tournament's five rounds */
    int32_t at;                     /* D_00A57728: the round to play, those before it won */
    int32_t quitting;               /* ModeExit_4: the game asks whether to leave */
    char name[HUD_XC_FOES_N][32];   /* EnemyDeckListStr */
} HudXcFoes;
/* Xenocard's main menu (fase 1, card_play_sound1.c): where its cursor is; the rows are the game's words, fixed */
typedef struct {
    int32_t main;                   /* MenuNo_1: 0 Game, 1 Card, 2 Help, 3 Exit */
    int32_t sub;                    /* SubNo_2: the open submenu's row; -1 none open */
    int32_t bg, bg_n;               /* save->background, of how many (BGFileNameList) */
    char guide[320];                /* CardPlayTMessList[50 + main], [55 + main * 5 + sub]: what the cursor's row does */
} HudXcTitle;
typedef struct {
    HudHead h;
    int32_t screen;                 /* HUD_XC_* */
    int32_t fase, step;             /* CardGameWork.fase, faseStep: 6 sample decks, 9 2P, 10 tournament, 11 exhibition */
    int32_t phase;                  /* command.phase: 0..6 the player's draw, move, event, set, block, battle, adjust; 7..13
                                       the opponent's; else none */
    int32_t turn, flow;             /* command.turn, command.flowRequest (1 a question, 3..5 the match is over, 6 the menu) */
    int32_t turned;                 /* rotStageId: the table is turned for 2P */
    int32_t cursor_zone, cursor_index;  /* cgp.c CGPCursor2Area's zones: 0 the opponent's hand, 1..4 its rows, 5..8 ours, 9 our hand */
    int32_t cursor_area, cursor_slot;   /* ... as CGPCursor2Pos resolves them: area 0..9, the slot or hand index */
    int32_t cursor_card, cursor_stack;  /* the card there and the card on it; -1 a card the player is not to see */
    int32_t junk_step[2];           /* cursorMoveStep: the cursor on that side's junk pile, 1 on its top, 2 looking through it */
    int32_t junk_at[2];             /* ... the card looked at, from the oldest */
    int32_t strip_side;             /* a card of a hand to choose (card_fread.c CGCPHandDispSub2/3): whose hand, -1 none; the
                                       opponent's is then face up (its ids in side[1].hand) */
    int32_t strip_at;               /* ... the card chosen now, -1 none */
    int32_t error;                  /* errorMessKind: a message box is up */
    int32_t help;                   /* helpState */
    char mess[HUD_LINE];            /* the line at the top (CardPlayDispInfo) */
    int32_t read;                   /* the card whose text this is: the one xsg-gpu asks for (HudShared.xeno_read), else
                                       cursor_card */
    char text[320];
    HudXcSide side[2];
    /* The match is over (flow 3..5): 1 the player won, 2 lost, 3 the tournament's last round won; 4, 5 player 1, 2
       won a match of two (winner says so) */
    int32_t ended;
    int32_t wait;                   /* resultWait: frames before a button goes on to what follows */
    char winner[HUD_LINE];          /* CardPlayTMessList[20 or 21] */
    HudXcMenu menu;                 /* flow 6 */
    HudXcSlots slots;               /* HUD_XC_SLOTS */
    HudXcView view;                 /* HUD_XC_VIEW */
    HudXcPacks packs;               /* HUD_XC_PACKS */
    HudXcHelp manual;               /* HUD_XC_HELP */
    HudXcTutorial tutorial;         /* HUD_XC_TUTORIAL */
    HudXcFoes foes;                 /* HUD_XC_FOES */
    HudXcTitle title;               /* HUD_XC_TITLE */
    HudXcEdit edit;                 /* HUD_XC_DECK */
    HudXcCard card[HUD_XC_CARDS];
} HudXenocard;

/* ---- written by xsg-gpu ------------------------------------------------------------------------------- */
/* What the keys and the mouse do in the A.G.W.S. Battle (xsg_input.cpp); a gamepad does it with the pad's buttons */
enum { HUD_DO_TURN_LEFT = 1, HUD_DO_TURN_RIGHT = 2, HUD_DO_LEFT = 4, HUD_DO_RIGHT = 8, HUD_DO_BOTH = 16, HUD_DO_BOOST = 32, HUD_DO_JUMP = 64,
       HUD_DO_BRAKE = 128, HUD_DO_THROW = 256 };
typedef struct {
    volatile uint32_t doing;        /* HUD_DO_*, held now */
    volatile int32_t turned;        /* how far the mouse has moved to the right, sum, milliradians */
    volatile uint32_t pads;         /* gamepads connected */
    volatile uint32_t pad2;         /* the second player's: 1 there is one */
    volatile uint32_t buttons2;     /* ... its SCE_PAD mask */
    volatile uint32_t stick2[4];    /* ... rx, ry, lx, ly as in GpuPad */
    volatile int32_t look_x, look_y;/* the third-person camera's mouse: how far to the right and down, sums, milliradians */
    volatile int32_t look_wheel;    /* ... and the wheel's notches */
    volatile uint8_t doing_downs[12];   /* presses per HUD_DO_* bit (counters, xsg_taps.h) */
    volatile uint8_t downs2[16];    /* ... and per SCE_PAD bit of the second player's */
} HudBack;

/* ---- the buttons in a minigame's own pictures (hud_marks.c, port/gpu/ui/marks.cpp) ----
   Places are in the 4:3 picture, 1440 x 1080. */
enum { HUD_MARK_KEY = 1,            /* a button where the picture has one: its ground is covered */
       HUD_MARK_TEXT,               /* a sentence of the picture that names a button, written anew */
       HUD_MARK_PANEL,              /* a panel of the port's, with a title */
       HUD_MARK_LINE,               /* ... a line on it: the keys, a tab, what they do from x + h on */
       HUD_MARK_FOOT };             /* what a button does now: beside the picture, or along its lower edge */
enum { HUD_GROW_NONE, HUD_GROW_LEFT, HUD_GROW_RIGHT };
#define HUD_MARKS 20
typedef struct {
    int16_t x, y, w, h;
    uint8_t kind, grow, ground;     /* grow: a KEY may take room to that side; ground: how much a TEXT covers, 0..255; a KEY's grey, 0 dark green */
    uint8_t pad;
    uint32_t mask;                  /* a click on it presses these (SCE_PAD), 0: it is only told */
    uint32_t glyph;                 /* PM_GLYPH_* of a KEY */
    char text[140];
} HudMark;
typedef struct {
    HudHead h;
    int32_t n, light;               /* light: the picture's brightness, 0..1000 */
    int32_t players;                /* 2: a gamepad is the second player's (HudBack) */
    int32_t wide;                   /* the scene fills the window: the FOOT in the middle of its lower edge */
    HudMark m[HUD_MARKS];
} HudMarks;

/* The third-person camera (freecam.c), one for each picture of the game's while it is on.  For the pictures in between
   (freecam_look.h): the world is a picture behind, but it turns with the mouse as it is now.  Metres, radians; yaw and
   pitch as in freecam_look.h */
enum { HUD_LOOKS = 4, HUD_REACH_YAW = 13, HUD_REACH_PITCH = 5 };
typedef struct {
    uint32_t vblank;                /* xsg_frame when it was made */
    uint32_t jump;                  /* another number: it was set anew, nothing leads from the last one to this */
    float point[3];                 /* what it turns round, in her head */
    float size;                     /* hers, 1 is Shion's */
    float yaw, pitch;
    float dist;                     /* from the point */
    float room;                     /* how much higher it may go where it is (it looks over her head from near by) */
    float fov;                      /* from top to bottom */
    int32_t used[2];                /* the mouse's sums (HudBack look_x, look_y) that are in yaw and pitch */
    float per[2];                   /* yaw and pitch for one of them */
    float yaw_lo, yaw_hi;           /* it may turn from lo to hi, relative to yaw (the room is open beyond) */
    float pitch_lo, pitch_hi;       /* from .. to */
    float reach_yaw, reach_pitch;   /* the first cell of reach[][] */
    float step_yaw, step_pitch;
    float reach[HUD_REACH_YAW][HUD_REACH_PITCH];    /* how far from the point it gets there before a wall */
} HudLook;

typedef struct {
    volatile uint32_t fade;         /* the game's screen fade now: R G B, alpha << 24 (0x80 full); the UI fades with the picture */
    volatile uint32_t fade_frame;   /* the vblank it was written at (stale: no fade) */
    volatile uint32_t frame;        /* the game's vblank, written with every frame's text */
    HudText text;
    HudBattle battle;
    HudMessage message;
    HudResult result;
    HudRadar radar;
    HudTitle title;
    HudPause pause;
    HudPrint print;
    HudRg rg;
    HudBack back;
    HudMarks marks;
    volatile uint32_t look_frame;   /* the vblank at which the third-person camera wanted the mouse last (freecam.c) */
    volatile uint32_t look_n;       /* how many have been written to look[]: the last is look[(look_n - 1) % HUD_LOOKS] */
    HudLook look[HUD_LOOKS];
    HudPoker poker;
    volatile uint32_t casino_art;   /* xsg-gpu: send the pictures of HudPoker or HudCasino again (it has none of them, or let them go), a count */
    HudCasino casino;
    volatile uint32_t xeno_want[(HUD_XC_CARDS + 31) / 32];  /* xsg-gpu: the card pictures it wants (bit i: card i); a bit it
                                       clears is a picture it let go, which a set bit asks for again */
    volatile int32_t xeno_read;     /* xsg-gpu: the card whose text it wants (under the pointer), -1 none */
    HudXenocard xeno;
    volatile uint32_t fade_own;    /* as fade, of the game's own fades only (the screen's, the scripts'), not of the effects' screen
                                       masks: what xsg-gpu's softer flashes leave as they are ([display] flashes) */
} HudShared;

#endif
