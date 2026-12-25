/*
 * [game] difficulty: the numbers a fight is decided by, scaled where the game computes them (src/ov01/calc.c).
 *
 * Damage, both ways: calcHitDmg, after the game has found the hit and its damage, and after the scripted fights in
 * which the party cannot hurt the enemy have had their say.  Heals are not scaled.  The enemies keep their HP, so
 * what a boss's script does at half its HP happens at half its HP: the scripts read it as a share (cmd.c cmdHpPerGet).
 * Rewards: calcResult, before they are shared out and shown.  The Boost gauge: calcBp, the party's only.
 *
 * "original" multiplies by nothing: every number is the game's own.  A change applies from the next hit on.
 */
#include <string.h>

#include "xsg_settings.h"

enum { DEALT, TAKEN, REWARDS, BOOST, KINDS };

static const struct {
    const char *name;
    short pct[KINDS];           /* damage the party deals, damage it takes, experience / points / money, Boost gauge */
} levels[] = {
    {"story", {200, 40, 150, 200}},
    {"easy", {140, 70, 125, 150}},
    {"original", {100, 100, 100, 100}},
    {"hard", {80, 140, 100, 75}},
    {"expert", {60, 180, 100, 50}},
};

static int pct(int kind)
{
    static unsigned gen = ~0u;
    static int level = 2;

    if (gen != xsg_cfg_gen) {
        const char *s = xsg_cfg("game.difficulty");
        gen = xsg_cfg_gen;
        level = 2;
        for (int i = 0; s && i < (int)(sizeof levels / sizeof levels[0]); i++)
            if (!strcmp(s, levels[i].name))
                level = i;
    }
    return levels[level].pct[kind];
}

static int scale(int v, int kind)
{
    const int p = pct(kind);
    return p == 100 ? v : (int)((long long)v * p / 100);
}

/* calcHitDmg: hit is the kind of hit (calcHit), its low byte 1 / 3 HP / EP damage, 7..10 a drain; the others heal,
   revive or change a state.  9999 is the most the game shows. */
int xsg_hit_scaled(int dmg, int hit, int from_enemy, int to_enemy)
{
    int kind, v;

    switch (hit & 0xff) {
    case 1: case 3: case 7: case 8: case 9: case 10: break;
    default: return dmg;
    }
    kind = to_enemy ? DEALT : TAKEN;
    if (from_enemy == to_enemy || dmg <= 0 || pct(kind) == 100)
        return dmg;
    v = scale(dmg, kind);
    return v < 1 ? 1 : v > 9999 ? 9999 : v;
}

/* calcBp: the party's gauge; 50 is a whole Boost, and it adds no more than one at a time */
int xsg_boost_scaled(int delta)
{
    int v;

    if (delta <= 0 || pct(BOOST) == 100)
        return delta;
    v = scale(delta, BOOST);
    return v < 1 ? 1 : v > 50 ? 50 : v;
}

/* calcResult: the enemies' experience, T.Pts, E.Pts, S.Pts and money (CalcMonsGain, its first five) */
void xsg_rewards_scaled(int *gain)
{
    for (int i = 0; i < 5; i++)
        gain[i] = scale(gain[i], REWARDS);
}
