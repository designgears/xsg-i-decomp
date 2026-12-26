"""Spending what the fights earn, as a player does in the menu between them: E.Pts on the Ethers the tree offers next
(each then set, in place of the one it grew from when the slots or the Wt are full), T.Pts on a level of every Tech
Attack and then on the stats.  A route that never did this met the Cathedral Ship's boss (cf9014) at level 14 with some
300 T.Pts and 150 E.Pts a member unspent, and lost it seven times in seven.

Only the menu's own commands (pcmenu: pm_ether.h, pm_tech.h, pm_chars.h), each of which checks what the PS2 page checked;
what the tree offers is read from the Ether page the menu publishes, the rest found by asking (a denial changes nothing;
an id the game does not have is never asked, as each leaves a "bad command" in the log).  For the front line
(fieldheal.party).

    grow.spend(g, log=print)        with the camp menu open
"""
import struct

import fieldheal

PM_OK = 0
PM_ETHER_SET, PM_ETHER_UNSET, PM_ETHER_EVOLVE = 202, 203, 204   # arg0 member, arg1 Ether (evolve: arg2 the child)
PM_TECH_UPGRADE, PM_TECH_LEVEL = 302, 0                        # arg0 member, arg1 tech, arg2 what
PM_CHARS_UPGRADE, PM_CHARS_PREVIEW_UPGRADE = 505, 506           # arg0 member, arg1 stat, arg2 steps
U_COST = 1                                                     # their val[]: T.Pts for the steps
TECH_SLOTS = 0x82                                               # orgData record: the six techs set, shorts
STATS = (0, 2, 3, 4, 5)                                        # pm_chars.h: HP, STR, VIT, EATK, EDEF
NAMES = {1: "chaos", 2: "KOS-MOS", 3: "Shion", 5: "Ziggy", 6: "MOMO", 7: "Jr."}
KIND_ORDER = {1: 0, 0: 1, 2: 2}                                # heal, attack, support

# pm_ether.h's page (xsg_pm_shared, after the core and the items pages): PmEther = tree_ready, wt_max, party_count,
# PmEtherChar party[9], PmEtherDef ether[80]
ETHERS, PARTY, SLOTS, NAME, DESC = 80, 9, 12, 48, 256
ENTRY = 11 * 4                                   # PmEtherEntry
CHAR = 10 * 4 + SLOTS * 4 + NAME + ETHERS * ENTRY  # PmEtherChar
DEF = 13 * 4 + NAME + DESC                       # PmEtherDef
PAGE = 12 + PARTY * CHAR + ETHERS * DEF


def ether_page(g):
    """The Ether page as the menu last published it: {member: (E.Pts, {Ether: (known, slot, next)})} and the Ethers'
    {id: (kind, parent, evolve_pts, name)}.  Found by its shape (wt_max 12, ether[n].id n) after the core page, as a
    Python reader cannot ask C for the items page's size."""
    base = g.u32("xsg_pm_shared")
    core = base + g.CMD + g.RING * (g.CMD_SIZE + g.REP_SIZE)
    blob = b""
    while len(blob) < 1 << 21:   # as far as the region goes (the items page before it: some hundred kB)
        try:
            blob += g.peek(core + len(blob), 1 << 16)
        except MemoryError:
            break
    for off in range(280, len(blob) - PAGE, 4):
        if struct.unpack_from("<i", blob, off + 4)[0] != 12 or not 1 <= struct.unpack_from("<i", blob, off + 8)[0] <= PARTY:
            continue
        d = off + 12 + PARTY * CHAR
        if all(struct.unpack_from("<i", blob, d + n * DEF)[0] in (0, n) for n in range(1, ETHERS)) and \
                struct.unpack_from("<i", blob, d + DEF)[0] == 1:
            break
    else:
        raise RuntimeError("the Ether page was not found in xsg_pm_shared")
    defs = {}
    for n in range(1, ETHERS):
        v = struct.unpack_from("<13i", blob, d + n * DEF)
        if v[0]:
            defs[n] = (v[2], v[3], v[11], blob[d + n * DEF + 52:d + n * DEF + 52 + NAME].split(b"\0")[0].decode())
    chars = {}
    for i in range(struct.unpack_from("<i", blob, off + 8)[0]):
        c = off + 12 + i * CHAR
        e0 = c + 10 * 4 + SLOTS * 4 + NAME
        chars[struct.unpack_from("<i", blob, c)[0]] = (
            struct.unpack_from("<i", blob, c + 28)[0],
            {n: struct.unpack_from("<3i", blob, e0 + n * ENTRY) for n in range(1, ETHERS)})
    return chars, defs


def ethers(g, p, log):
    """The Ethers the member's tree offers next while the E.Pts last (healing first, then attacks, the cheaper first),
    each set.  Returns their names."""
    bought = []
    for _ in range(20):
        chars, defs = ether_page(g)
        if p not in chars:
            break
        pts, mine = chars[p]
        offers = sorted((KIND_ORDER.get(defs[c][0], 3), defs[defs[c][1]][2], c) for c, (known, _, nxt) in mine.items()
                        if nxt and c in defs and defs[c][1] in defs and defs[defs[c][1]][2] <= pts)
        if not offers:
            break
        c = offers[0][2]
        e = defs[c][1]
        if g.pm(PM_ETHER_EVOLVE, p, e, c)[0] != PM_OK:
            break
        bought.append(defs[c][3])
        g.step(0, n=2)   # the page is published again on the next turn
        if g.pm(PM_ETHER_SET, p, c)[0] != PM_OK:
            # the slots or the Wt are full: the new one in place of the one it came from
            g.pm(PM_ETHER_UNSET, p, e)
            if g.pm(PM_ETHER_SET, p, c)[0] != PM_OK:
                g.pm(PM_ETHER_SET, p, e)
    if bought:
        log(f"  {NAMES.get(p, p)}: Ethers {bought}")
    return bought


def techs(g, p):
    """A level of each Tech Attack the member has set (the ones the fights use), while the T.Pts last."""
    org = g.peek(g.addr("orgData") + (p - 1) * fieldheal.RECORD + TECH_SLOTS, 12)
    return sum(g.pm(PM_TECH_UPGRADE, p, t, PM_TECH_LEVEL)[0] == PM_OK
               for t in sorted(set(struct.unpack("<6h", org))) if t > 0)


def stats(g, p):
    """The rest of the T.Pts on the stats, one step at a time, the cheapest step first."""
    n = 0
    for _ in range(200):
        costs = [(val[U_COST], s) for s in STATS for code, val, _ in [g.pm(PM_CHARS_PREVIEW_UPGRADE, p, s, 1)]
                 if code == PM_OK]
        if not costs or g.pm(PM_CHARS_UPGRADE, p, min(costs)[1], 1)[0] != PM_OK:
            break
        n += 1
    return n


def spend(g, log=print):
    for p in fieldheal.party(g):
        ethers(g, p, log)
        t, s = techs(g, p), stats(g, p)
        if t or s:
            log(f"  {NAMES.get(p, p)}: {t} Tech levels, {s} stat steps")
