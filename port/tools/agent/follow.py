"""A play plan's menu work (play_plan.py), done as a player does it in the camp menu (or at a shop, whose page takes the
party page's commands too): the points spent in the plan's order (SPEND), the pieces of a step put on (STEPS' equip),
the skills its accessories teach set.  Only the menu's own commands (pcmenu: pm_tech.h, pm_ether.h, pm_skills.h,
pm_chars.h); each checks what the PS2 page checked, so what the plan asks and the game does not allow is left out with
a line.  What is left of the points then goes grow.spend's way.

    follow.spend(g, play_plan.spend(point), log=say)      the camp menu open
    follow.equip(g, step["equip"], log=say)
"""
import fieldheal
import grow
import pages

PM_OK = 0
PM_TECH_UPGRADE = 302                                   # arg0 member, arg1 tech, arg2 what
TECH_STEP = {"level": 0, "speed": 1, "wait": 2}         # pm_tech.h PM_TECH_LEVEL / SPEED / WAIT
PM_ETHER_SET, PM_ETHER_EVOLVE, PM_ETHER_TRANSFER = 202, 204, 205
PM_SKILLS_EXTRACT, PM_SKILLS_SET = 401, 402
PM_CHARS_EQUIP, PM_CHARS_PREVIEW_EQUIP = 502, 504
SLOT_WEAPON, ACC_SLOTS = 0, (2, 3, 4)                   # pm_chars.h PM_CHARS_SLOT_*
STATS = 10                                              # PM_CHARS_STATS: val[0..9] before, [10..19] after
V_OFF = 2 * STATS                                       # PM_CHARS_V_OFF: what would come off
SHOWN = [(0, "HP"), (2, "STR"), (3, "VIT"), (4, "EATK"), (5, "EDEF"), (6, "DEX"), (7, "EVA"), (8, "AGL")]
WEAPON = 3                                              # pm.h PM_CAT_WEAPON


# what a plan's tech step asks for, by the upgrade's `now` (pm_tech.h PmTechUp): SPEED HI, one step less wait, a level
# above the first (grow.techs raises the levels further)
TECH_GOAL = {"speed": 1, "wait": 1, "level": 2}
UP_MAX, UP_POINTS = 1, 2                                # pm_tech.h PM_TECH_UP_MAX / POINTS


def techs(g, p, wants, log):
    """wants: [(tech, "speed" / "wait" / "level")], in order, each up to TECH_GOAL.  Returns (bought, saving): saving
    when one is short of T.Pts, which are then kept for it (the order is the plan's)."""
    done = []
    for t, what in wants:
        for _ in range(TECH_GOAL[what]):
            row = next((r for r in pages.tech(g).get(p, {}).get("techs", []) if r["id"] == t), None)
            if row is None:
                break   # not known (yet): the next one
            now, _, cost, state = row["up"][TECH_STEP[what]]
            if now >= TECH_GOAL[what] or state == UP_MAX:
                break
            if state == UP_POINTS:
                log(f"  {grow.NAMES.get(p, p)}: T.Pts kept for tech {t} {what} ({cost})")
                return done, True
            code, _, msg = g.pm(PM_TECH_UPGRADE, p, t, TECH_STEP[what])
            if code != PM_OK:
                log(f"  {grow.NAMES.get(p, p)}: tech {t} {what}: {msg}")
                break
            done.append((t, what))
            g.step(0, n=2)   # the page is published again on the next turn
    return done, False


def ethers(g, p, wants, log):
    """wants: Ether ids to learn and set (grown from the one before it in the tree), or ("from", member, id): taught by
    that member (half the price)."""
    got = []
    for e in wants:
        chars, defs = grow.ether_page(g)
        if isinstance(e, tuple):
            _, teacher, e = e
            if p in chars and chars[p][1].get(e, (0,))[0]:
                continue
            code, _, msg = g.pm(PM_ETHER_TRANSFER, teacher, e, p)
        elif p not in chars or e not in defs:
            continue
        elif chars[p][1].get(e, (0,))[0]:
            code, msg = PM_OK, ""
        elif not chars[p][1].get(e, (0, 0, 0))[2]:
            continue   # its parent not learned yet (MOMO's Star Wind before Refine): a later turn's, not a bad command
        else:
            code, _, msg = g.pm(PM_ETHER_EVOLVE, p, defs[e][1], e)
        if code != PM_OK:
            log(f"  {grow.NAMES.get(p, p)}: Ether {e}: {msg}")
            continue
        g.step(0, n=2)   # the page is published again on the next turn
        g.pm(PM_ETHER_SET, p, e)   # denied when set already, or the slots or the Wt are full: it stays learned
        got.append(e)
    return got


def skills(g, p, wants, log):
    """wants: skill ids, each extracted from an accessory in the bag that holds it (the cheapest; a worn one cannot
    be used) and set in an empty slot."""
    got = []
    for sk in wants:
        page = pages.skills(g)
        me = page["chars"].get(p)
        if not me:
            break
        if sk not in me["known"]:
            src = sorted((s["cost"], s["acc"]) for s in page["sources"] if s["skill"] == sk and s["count"] > 0)
            code, msg = 1, "no accessory in the bag holds it"
            for _, acc in src:
                code, _, msg = g.pm(PM_SKILLS_EXTRACT, p, acc)
                if code == PM_OK:
                    break
            if code != PM_OK:
                log(f"  {grow.NAMES.get(p, p)}: skill {page['names'].get(sk, sk)}: {msg}")
                continue
            g.step(0, n=2)
        if sk not in me["set"]:
            g.pm(PM_SKILLS_SET, p, sk, -1)
        got.append(sk)
    return got


def spend(g, plan, log=print):
    """plan: play_plan.spend(point), {member: {"tech": [...], "ether": [...], "skill": [...]}}: for each member of the
    party in that order; then what is left as grow.spend spends it (Ethers the tree offers, Tech levels, stats), but
    the T.Pts of a member saving for a tech step of the plan."""
    for p in fieldheal.party(g):
        want = plan.get(p, {})
        t, saving = techs(g, p, want.get("tech", []), log)
        e = ethers(g, p, want.get("ether", []), log)
        s = skills(g, p, want.get("skill", []), log)
        if t or e or s:
            log(f"  {grow.NAMES.get(p, p)}: techs {t}, Ethers {e}, skills {s}")
        grow.ethers(g, p, log)
        if not saving:
            n, m = grow.techs(g, p), grow.stats(g, p)
            if n or m:
                log(f"  {grow.NAMES.get(p, p)}: {n} Tech levels, {m} stat steps")


def equip(g, plan, log=print):
    """plan: {member: [packed ids]}: each put on.  A weapon in its slot; an accessory where PREVIEW_EQUIP allows it,
    an empty slot first, else one whose piece is not in the member's list, and of those the one that leaves the totals
    highest (clothing and headgear go only where the old one is, so that is the one offered; a pendant can go in any
    slot, and in the first it took Stylish Armor's VIT 18 off where the third's piece cost nothing, 2026-12-25)."""
    for p, items in plan.items():
        for item in items:
            slots = (SLOT_WEAPON,) if item >> 16 == WEAPON else ACC_SLOTS
            free = []
            for slot in slots:
                code, v, _ = g.pm(PM_CHARS_PREVIEW_EQUIP, p, slot, item)
                if code == PM_OK:
                    lost = sum(v[k] - v[STATS + k] for k, _ in SHOWN)
                    free.append((v[V_OFF] != 0, v[V_OFF] in items, lost, slot, v[V_OFF]))
            if not free:
                log(f"  {grow.NAMES.get(p, p)}: {item:#x} does not go on (not owned, or not theirs)")
                continue
            _, keep, _, slot, off = min(free)
            if keep and off != item:
                log(f"  {grow.NAMES.get(p, p)}: {item:#x} would take off {off:#x}, also on the list")
                continue
            code, v, msg = g.pm(PM_CHARS_EQUIP, p, slot, item)
            if code:
                log(f"  {grow.NAMES.get(p, p)}: {item:#x} in slot {slot}: {msg}")
                continue
            log(f"  {grow.NAMES.get(p, p)}: {item:#x} in slot {slot}, " + ", ".join(
                f"{n} {v[k]}->{v[STATS + k]}" for k, n in SHOWN if v[k] != v[STATS + k]))
