/*
 * The game's skies: which blocks of its models are one, and what is on them.  Their parts say so (sky_hull.cpp xsg_sky_mark: the
 * line's number, from 1, in EgPart.kind, eg_game.cpp), xsg-gpu draws them (port/gpu/sky.cpp).
 *
 * XSG_SKY(texture, block, kind, round, x, z, pole, detail, wide, tall)     both names as the model has them
 *   kind    STARS    bright dots on a dark ground: points of light in the same places
 *           CLOUDS   a painted sky: what lies between its texels is made of moving wisps
 *           DOME     the same for a picture so small that it only says where the sky is light and dark
 *           PICTURE  a painted view with a horizon and things on it; it holds still
 *           PLAIN    colours that run into one another
 *           KEPT     as in the original with either setting: enlarging it only brings out its single texels
 *           NIGHT    not the game's: a dark sky with stars, made in the picture whatever the texture (sky_night.cpp), with either setting
 *   round   1: a dome all around, drawn round the camera like something far away; x, z: where its middle is in the room
 *   pole    0, or how high up the picture ends (the cap of sky_hull.cpp, or the model's own coordinates are wrong from there on): its
 *           upper edge goes on, and runs into one colour towards the zenith
 *   detail  how much the wisps lighten and darken it; 0: there are none
 *   wide, tall   how far they shift its outlines, in texels
 *
 * Only what the story uses: the disc has more (MC_EVE36, MC_KAS09 ...).
 */
/* clang-format off */
XSG_SKY("sky1",            "pPlane2",        DOME,    1, -2.6f,  7.6f,   30.9f, 0.32f, 0,    0)       /* the street in the simulation (cf0230) */
XSG_SKY("sky1",            "pPlane149",      DOME,    1, -2.6f,  7.6f,   30.9f, 0.32f, 0,    0)
XSG_SKY("sora",            "pSphere1",       CLOUDS,  1, -23.0f, 0,      0,     0.13f, 1.0f, 1.6f)    /* the church, overcast (cf2410) */
XSG_SKY("kas_sky",         "sky_mask",       CLOUDS,  1, 0,      0,      0,     0.14f, 0.7f, 0.7f)    /* the city at night (cf2420, cf2430) */
XSG_SKY("kas_sky",         "jimen_mask",     CLOUDS,  1, 0,      0,      0,     0,     0,    0)
XSG_SKY("mckas31_sky02",   "bg",             CLOUDS,  1, 0,      -5.0f,  38.4f, 0.03f, 1.0f, 1.0f)    /* the square at sunset (cf2560) */
XSG_SKY("sky",             "sora",           CLOUDS,  0, 0,      0,      0,     0.04f, 1.0f, 1.0f)    /* the sea (ev2561) */
XSG_SKY("sky",             "polySurface204", PLAIN,   0, 0,      0,      0,     0,     0,    0)       /* the beach (ev3210) */
XSG_SKY("sky",             "polySurface523", PLAIN,   0, 0,      0,      0,     0,     0,    0)
XSG_SKY("sky",             "polySurface220", PLAIN,   0, 0,      0,      0,     0,     0,    0)
XSG_SKY("BG",              "enkei",          PICTURE, 0, 0,      0,      0,     0,     0,    0)       /* the skyline (ev3300, ev3140) */
XSG_SKY("BG2",             "enkei",          CLOUDS,  0, 0,      0,      0,     0.04f, 1.0f, 1.0f)
XSG_SKY("BG",              "enkei1",         PICTURE, 0, 0,      0,      0,     0,     0,    0)
XSG_SKY("bg3",             "BG",             PICTURE, 0, 0,      0,      0,     0,     0,    0)       /* the towers by the sea (ev2120) */
XSG_SKY("BG-roop",         "BG",             KEPT,    0, 0,      0,      0,     0,     0,    0)       /* the mountain in fog (ev1190, ev2450) */
XSG_SKY("star",            "star",           STARS,   1, 0,      0,      0,     0,     0,    0)       /* the Woglinde's cabins */
XSG_SKY("new_star",        "new_bg_star",    STARS,   0, 0,      0,      0,     0,     0,    0)
XSG_SKY("star02",          "back",           STARS,   1, -13.0f, -5.0f,  0,     0,     0,    0)
XSG_SKY("star03",          "polySurface259", STARS,   0, 0,      0,      0,     0,     0,    0)
XSG_SKY("16_space",        "space",          STARS,   1, 0,      0,      0,     0,     0,    0)       /* the bridge */
XSG_SKY("16_space",        "ido_space02",    STARS,   0, 0,      0,      0,     0,     0,    0)
XSG_SKY("ido_space",       "ido_space01",    STARS,   0, 0,      0,      0,     0,     0,    0)
XSG_SKY("star02",          "ster",           STARS,   1, 0,      -25.0f, 0,     0,     0,    0)       /* the Elsa */
XSG_SKY("star03",          "ido_space01",    STARS,   0, 0,      0,      0,     0,     0,    0)
XSG_SKY("star02",          "back2",          STARS,   1, 0,      -6.0f,  0,     0,     0,    0)
XSG_SKY("re_space",        "space",          STARS,   1, 0,      0,      0,     0,     0,    0)
XSG_SKY("e_star02",        "ster",           STARS,   1, 0,      -4.0f,  0,     0,     0,    0)       /* the Durandal */
XSG_SKY("uta_space",       "space",          STARS,   1, 0,      0,      0,     0,     0,    0)       /* the Song of Nephilim */
XSG_SKY("space1",          "pPlane17",       STARS,   0, 0,      0,      0,     0,     0,    0)
XSG_SKY("uchuu",           "uchuu1",         STARS,   1, 0,      0,      0,     0,     0,    0)
XSG_SKY("uchuu_128_128",   "utyuu",          STARS,   0, 0,      0,      0,     0,     0,    0)
XSG_SKY("BG",              "utyu",           STARS,   0, 0,      0,      0,     0,     0,    0)
XSG_SKY("BG2",             "utyu2",          STARS,   0, 0,      0,      0,     0,     0,    0)
XSG_SKY("back2",           "utyuu",          STARS,   1, 0,      0,      0,     0,     0,    0)
XSG_SKY("space",           "MC_KAS39",       STARS,   1, 0,      0,      0,     0,     0,    0)
XSG_SKY("mobj022_space",   "space",          STARS,   0, 0,      0,      0,     0,     0,    0)       /* space in cutscenes, a model of its own */
XSG_SKY("mobj023_space",   "space",          STARS,   0, 0,      0,      0,     0,     0,    0)
XSG_SKY("mobj133_space",   "mobj_133",       STARS,   0, 0,      0,      0,     0,     0,    0)
XSG_SKY("mobj134_space",   "mobj_134",       STARS,   0, 0,      0,      0,     0,     0,    0)
XSG_SKY("mobj144_star02",  "space",          STARS,   0, 0,      0,      0,     0,     0,    0)
XSG_SKY("mobj170_space",   "mobj_170",       STARS,   0, 0,      0,      0,     0,     0,    0)
XSG_SKY("mobj171_space",   "mobj_171",       STARS,   0, 0,      0,      0,     0,     0,    0)
XSG_SKY("mobj175_space01", "space1",         STARS,   0, 0,      0,      0,     0,     0,    0)
XSG_SKY("mobj175_space02", "space2",         STARS,   0, 0,      0,      0,     0,     0,    0)
XSG_SKY("",                "xsg_night",      NIGHT,   1, 0,      0,      0,     0,     0,    0)       /* Kukai's streets, third person (sky_night.cpp): any texture */
/* clang-format on */
