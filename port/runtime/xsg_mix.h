/*
 * The randomizer: a new game can mix what containers hold, what shops sell, what enemies drop and can have stolen, and
 * which enemies an ordinary fight brings
 * (port/docs/spec/randomizer.md has the rules and why they keep the game finishable).
 *
 * Nothing on the disc changes.  The mix is made from the seed while the game runs, in the tables the game has just read:
 * the item boxes and the battle data when a game starts or is loaded (game.c Game), a shop's stock when it opens.  The PC
 * save's header keeps seed and options (pm_save.h PmSaveFile.mix); a save without them is an ordinary game, and so is
 * a game with none of the options on: then nothing here touches anything.
 *
 * xsg_mix_rules.c is the mix itself, plain integer arithmetic over the tables it is given and no part of the game, so
 * that one seed gives the same game on every system (and .work/tools/randomizer/mixcheck.c can run it without the game).
 */
#ifndef XSG_MIX_H
#define XSG_MIX_H

#include <stdint.h>

enum { XSG_MIX_BOXES = 1, XSG_MIX_SHOPS = 2, XSG_MIX_DROPS = 4, XSG_MIX_FIGHTS = 8, XSG_MIX_ALL = 15 };

#define XSG_MIX_BOX_ROWS 601     /* karakama\itembox.dat: 0x12C8 bytes, 8 a row */
#define XSG_MIX_SHOP_U16 184     /* a shop's record in shopdata.bin: 9 rows of 20 ids, 4 A.G.W.S. */
#define XSG_MIX_SHOPS_N 20

/* ---- the mix (xsg_mix_rules.c) ----------------------------------------------------------------- */

/* rows: ItemBoxTbl, 8 bytes a row (kind, id, count, weight, money as a little-endian int32) */
void xsg_mix_boxes(unsigned char *rows, int n, uint32_t seed);
/* gain: dataGainGet's rows, 20 bytes each; the three things (+0x0D..0x0F the kind, +0x10..0x12 the id) change places */
void xsg_mix_gain(unsigned char *gain, int n, uint32_t seed);
/* stock: shop `shop`'s record (1..20) as ShopData holds it; file: all of shopdata.bin, the records as on the disc */
void xsg_mix_shop(uint16_t *stock, int shop, const uint16_t *file, uint32_t seed);
/* An ordinary fight with group `set` of battle file `think` (yamamoto\think\thinkNNN.bin): the group fought instead, as
   think << 8 | set, or -1 when the fight stays (xsg_mix_fights.h, made by .work/tools/randomizer/fights.py) */
int xsg_mix_fight(int think, int set, uint32_t seed);

/* A seed as the player sees it, "3F2A-91C0" (the UI writes it the same way: page_random.cpp) */
void xsg_mix_seed_text(uint32_t seed, char out[10]);

/* ---- the game in progress (xsg_mix.c) ---------------------------------------------------------- */

void xsg_mix_title(void);                       /* title.c Title: the next game is a new one or a loaded one */
int xsg_mix_test(void);                         /* pm_newgame.c: 1 a test's new game (debug.mix, a test room), without the screen */
void xsg_mix_game(int loaded);                  /* game.c Game, once the tables are read: mix them for this game */
void xsg_mix_shop_open(uint16_t *stock, int shop, const void *file);   /* pm_shop.c, after the record is copied */
void xsg_mix_fight_contact(int ordinary);       /* set_motion.c Check_Encount: 1 an enemy on the map, no battle event */
void xsg_mix_fight_in(int again);               /* game.c, just before the fight; again: a lost one fought again */
void xsg_mix_fight_out(void);                   /* game.c, just after it: the room's battle file again */
int xsg_mix_on(uint32_t *seed);                 /* this game's options (XSG_MIX_*), 0 an ordinary game */
/* The PC save's header (16 bytes): written with every save, read back at a load */
void xsg_mix_store(unsigned char *b, int size);
void xsg_mix_restore(const unsigned char *b, int size);
int xsg_mix_of(const unsigned char *b, int size, uint32_t *seed);   /* a save's options, for the list */

#endif
