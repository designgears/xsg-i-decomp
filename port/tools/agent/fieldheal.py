"""Healing outside a fight, as a player does in the menu: first the Ethers that heal (Medica...), while there is EP, then
Med Kits for the rest (the items page's Heal).  Through the menu's commands (pcmenu/pm_ether.h, pm_items.h), so only
while the menu is open (autoplay.heal_after_fight opens it).

Which of the Ethers set heal is found by trying: PM_ETHER_CAST with arg7 = 1 answers as the cast would, with each
target's HP before and after, and changes nothing.  An Ether that is only for fights says so.
"""
import struct

PM_ETHER_CAST, PM_ITEMS_HEAL = 201, 105
PM_ITEMS_USE, PM_ITEMS_PREVIEW = 101, 102     # pcmenu/pm_items.h: arg0 (1 << 16) | item id, arg1 the member
ETHER_PACKS = (6, 5)            # Ether Pack S, Ether Pack (item ids): the smaller first
PARTY_RECORD = 0x10078          # main/party.c PartyDataGet: SaveData + 0x10078
RECORD = 0x180                  # ov01 orgData[id - 1] (dataUnitOrgGet): max HP at +0, HP at +0x34
SLOTS = 0x8E                    # ... the Ethers set, 12 ids (pm_ether.c org_ether)
ENOUGH = 0.9                    # as the items page's Heal: whoever has 90 % is left alone
NOT_USABLE = ("has not learned", "has to be set first", "only available during battle", "cannot be chosen")


def _try(g, chr, ether, target, real=False):
    args = [chr, ether, target, 0, 0, 0, 0, 0 if real else 1]
    return g.pm(PM_ETHER_CAST, *args)


def hp(g, pid):
    b = g.peek(g.addr("orgData") + (pid - 1) * RECORD, 0x38)
    return struct.unpack_from("<h", b, 0x34)[0], struct.unpack_from("<h", b, 0)[0]


def party(g):
    """The front line's party ids, as pm_ether.c party_get reads them (the party record at SaveData + 0x10078, its three
    places at +0x30, 4 bytes each; MenuMaryIdChange's ids).  Trying a cast on everybody would leave a "bad command" in
    the game's log for each who is not there."""
    slots = g.peek(g.addr("SaveData") + PARTY_RECORD + 0x30, 12)
    ids = [struct.unpack_from("<H", slots, 4 * i)[0] for i in range(3)]
    return [{20: 11, 19: 12}.get(i, i if i < 17 else 3) for i in ids if i]


def casts(g, members):
    """(caster, ether) for every Ether a member has set (the record's 12 places at +0x8e; pm_ether.c slot_of: only
    those cast) and may cast outside a fight."""
    out = []
    for p in members:
        slots = struct.unpack("<12h", g.peek(g.addr("orgData") + (p - 1) * RECORD + SLOTS, 24))
        for e in slots:
            if e <= 0:
                continue
            code, _, msg = _try(g, p, e, p)
            if code == 2 or any(s in msg for s in NOT_USABLE):
                continue
            out.append((p, e))
    return out


def ethers(g, log=print):
    """Cast what heals on whoever is under ENOUGH, the most hurt first, while somebody has the EP.  Returns the casts."""
    members = party(g)
    found = casts(g, members)
    hurt = lambda: sorted((p for p in members if (lambda h: h[1] > 0 and 0 < h[0] < ENOUGH * h[1])(hp(g, p))),
                          key=lambda p: hp(g, p)[0] / hp(g, p)[1])
    done = 0
    for _ in range(30):
        targets = hurt()
        if not targets:
            break
        best = None
        for p, e in found:
            code, v, _ = _try(g, p, e, targets[0])
            if code != 0:
                continue
            gain = sum(v[6 + i * 3] - v[5 + i * 3] for i in range(min(v[3], 6)))
            if gain > 0 and (best is None or gain / max(1, v[0]) > best[0]):
                best = (gain / max(1, v[0]), p, e)
        if best is None:
            break
        code, v, msg = _try(g, best[1], best[2], targets[0], real=True)
        if code != 0:
            break
        done += 1
    if done:
        log(f"Ether casts: {done}")
    return done


def items(g):
    """The items page's Heal: (code, message)."""
    code, _, msg = g.pm(PM_ITEMS_HEAL, 1)
    if code == 0:
        code, _, msg = g.pm(PM_ITEMS_HEAL, 0)
    return code, msg


def ep(g, log=print, share=0.5):
    """An Ether Pack for each member of the party under share of their EP (half after a fight; all of it before a
    boss), the smallest that fills it (else the one that gives the most), as long as the bag has them: the healing
    Ethers above spend the EP the next fight wants for Medica, and outside a save point nothing else gives it back.
    Returns the packs used."""
    used = 0
    for p in party(g):
        for _ in range(4):
            b = g.peek(g.addr("orgData") + (p - 1) * RECORD, 0x38)
            mep, now = struct.unpack_from("<h", b, 2)[0], struct.unpack_from("<h", b, 0x36)[0]
            if now >= mep * share:
                break
            ok = [(i, v[5]) for i in ETHER_PACKS for code, v, _ in [g.pm(PM_ITEMS_PREVIEW, 1 << 16 | i, p)] if code == 0]
            if not ok:
                break
            fills = [i for i, after in ok if after >= mep]
            if g.pm(PM_ITEMS_USE, 1 << 16 | (fills[0] if fills else max(ok, key=lambda t: t[1])[0]), p)[0]:
                break
            used += 1
    if used:
        log(f"Ether Packs: {used}")
    return used
