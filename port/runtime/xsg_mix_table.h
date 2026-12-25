/* The randomizer's places (xsg_mix_rules.c; port/docs/spec/randomizer.md).  Indices only, made by
 * .work/tools/randomizer/gen_table.py from the scene scripts.  What a box holds is ItemBoxTbl's at run time. */

/* ItemBoxTbl's rows a scene script puts into a room (247): without the drill's (501..555) and the 18 behind the
   Segment Addresses, whose prizes the Segment File names */
static const short xsg_mix_box_list[] = {
    1, 2, 3, 4, 5, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22,
    23, 24, 25, 26, 30, 31, 32, 36, 37, 38, 40, 43, 44, 45, 46, 47, 49, 50, 51, 52,
    53, 54, 55, 57, 58, 59, 60, 62, 68, 69, 70, 71, 72, 73, 74, 75, 76, 77, 78, 79,
    80, 81, 82, 83, 84, 85, 86, 87, 92, 93, 94, 95, 96, 97, 98, 99, 100, 101, 102, 103,
    104, 105, 106, 107, 108, 109, 110, 111, 112, 113, 114, 115, 118, 126, 127, 128, 129, 130, 131, 132,
    133, 134, 135, 136, 137, 138, 139, 140, 141, 142, 152, 153, 154, 155, 156, 158, 159, 160, 161, 162,
    164, 165, 166, 167, 168, 169, 170, 171, 172, 173, 174, 175, 176, 177, 178, 179, 180, 181, 182, 183,
    189, 190, 191, 192, 193, 194, 195, 196, 197, 207, 208, 209, 210, 211, 212, 213, 214, 215, 217, 228,
    237, 239, 240, 241, 242, 243, 244, 248, 252, 253, 254, 255, 258, 259, 264, 265, 266, 267, 268, 276,
    277, 278, 279, 280, 281, 282, 283, 284, 286, 287, 292, 296, 298, 299, 300, 301, 303, 312, 313, 314,
    315, 316, 317, 318, 319, 335, 338, 340, 343, 346, 348, 351, 352, 353, 362, 366, 371, 372, 373, 374,
    375, 376, 378, 380, 381, 382, 383, 384, 396, 398, 404, 406, 408, 412, 414, 418, 419, 420, 421, 422,
    423, 425, 426, 433, 434, 457, 464,
};
/* Of those, the ones in rooms that close for good (progress.md): they swap only among themselves, so what can be missed is
   the same things as in the original game */
static const short xsg_mix_box_lost[] = {
    1, 92, 93, 94, 95, 96, 97, 98, 99, 100, 101, 102, 103, 104, 105, 106, 107, 108, 109, 110,
    111, 112, 113, 114, 115, 237, 241, 242, 255, 266, 267, 396, 464,
};

/* Shops by the stretch of the story that opens them (shop.md): 0 from the start, 1 the Elsa (115), 2 the dock (158), 3 from
   301, 4 from 346, 5 from 362, 6 from 389.  -1: no script opens it (2, 5, 6, 19), or it only buys (20): left as it is. */
static const signed char xsg_mix_shop_level[21] = {-1, 0, -1, 1, 2, -1, -1, 4, 3, 3, 4, 5, 5, 6, 6, 3, 4, 5, 6, -1, -1};
