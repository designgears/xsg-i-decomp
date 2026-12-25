/* Gear that only one shop sells and nothing else gives (no box, drill or casino prize, drop or script's gift), and when
   that shop can be bought from: for the Log's shop lines (pm_log.c).  Made by .work/tools/guide/shop_only.py from the
   game's tables, the scene scripts and pm_shop_where.h / pm_progress_table.h.  Indices only.  Do not edit; change the tool
   and run it again.
   shop_phases: first, the story's point from which it can be reached; until, the point from which it can no longer be;
   area: where (pm_progress_table.h's areas; -1 none).  shop_only: the shop, PM_CAT_WEAPON or PM_CAT_ACC, the id. */
static const struct { signed char shop, area[2]; short first, until; } shop_phases[] = {
    {1, {0, -1}, 20, 103}, {2, {2, -1}, 115, 392}, {3, {2, -1}, 115, 392}, {4, {4, -1}, 158, 170}, {12, {2, 8}, 362, 383},
    {13, {2, 8}, 389, 392}, {14, {2, 8}, 389, 392}, {18, {4, -1}, 389, 392},
};
static const struct { signed char shop, cat; short id; } shop_only[] = {
    {1, 5, 1}, {2, 5, 2}, {2, 5, 11}, {2, 5, 46}, {3, 3, 82}, {3, 3, 83}, {4, 3, 2}, {4, 3, 25},
    {4, 3, 43}, {4, 5, 4}, {4, 5, 12}, {4, 5, 21}, {12, 3, 90}, {13, 3, 49}, {14, 3, 86}, {14, 3, 96},
    {18, 3, 74}, {18, 3, 79}, {18, 3, 92}, {18, 3, 94}, {18, 3, 99}, {18, 3, 100}, {18, 3, 104}, {18, 3, 110},
};
