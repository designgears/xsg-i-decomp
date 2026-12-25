/* The shop a room's scene opens (areamap.c, the Map's room card): made by .work/tools/guide/shops.py from the scene
   scripts' enterShop and SetShopNo calls.  Indices only.  Do not edit; change the tool and run it again.
   A scene's rows run from the latest point down: the first whose story flag `from` is set (0: always) is its shop now. */
static const struct { short scene, from; signed char shop; } shop_scenes[] = {
    {130, 0, 1}, {390, 0, 1}, {520, 0, 2}, {521, 389, 13}, {521, 372, 11}, {521, 326, 7}, {521, 0, 2}, {620, 0, 3},
    {621, 389, 14}, {621, 372, 12}, {621, 326, 8}, {621, 0, 3}, {670, 0, 2}, {1240, 389, 18}, {1240, 362, 17}, {1240, 346, 16},
    {1240, 301, 15}, {1240, 0, 4}, {1450, 0, 5}, {1880, 0, 6}, {1881, 0, 6}, {1882, 0, 6}, {1883, 0, 6}, {2050, 389, 13},
    {2050, 362, 11}, {2050, 346, 7}, {2050, 301, 9}, {2050, 0, 1}, {2051, 389, 13}, {2051, 362, 11}, {2051, 346, 7}, {2051, 301, 9},
    {2051, 0, 1}, {2120, 389, 14}, {2120, 362, 12}, {2120, 346, 10}, {2120, 301, 8}, {2120, 0, 1}, {2170, 0, 9},
};
