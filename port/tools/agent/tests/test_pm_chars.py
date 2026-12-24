"""The Characters page of the native menu (port/runtime/pcmenu/pm_chars.c), command by command.

Every check starts from the same made-up party (setup) and test(g) leaves the game as it found it.
"""
import os
import re
import struct

ROOM = "menu"   # gives everyone and every weapon, ammo and accessory

HERE = os.path.dirname(os.path.abspath(__file__))
PCMENU = os.path.join(HERE, "..", "..", "..", "runtime", "pcmenu")


def _ops():
    pages = re.search(r"enum \{ PM_PAGE_CORE = 0,(.*?)PM_PAGE_COUNT", open(os.path.join(PCMENU, "pm.h"), encoding="utf-8").read(), re.S)[1]
    page = [p.strip() for p in pages.split(",")].index("PM_PAGE_CHARS") + 1
    src = open(os.path.join(PCMENU, "pm_chars.h"), encoding="utf-8").read()
    return {m[1]: page * 100 + int(m[2]) for m in re.finditer(r"PM_CHARS_(\w+) = PM_OP\(PM_PAGE_CHARS, (\d+)\)", src)}


OP = _ops()
OK, DENIED, BAD = 0, 1, 2
WPN, AMMO, ACC = 3 << 16, 4 << 16, 5 << 16
CHAOS, KOSMOS, SHION, ZIGGY, MOMO, JR = 1, 2, 3, 5, 6, 7
EVERYONE = (CHAOS, KOSMOS, SHION, ZIGGY, MOMO, JR)
MODEL = {}                              # member id -> model id: the game's own cidChgTbl, read in test()
S_WEAPON, S_AMMO, S_ACC1, S_ACC2, S_ACC3 = range(5)
HP, EP, STR, VIT, EATK, EDEF, DEX, EVA, AGL, WEIGHT = range(10)
AFTER, V_OFF, V_AMMO, V_AMMO_OFF = 10, 20, 21, 22   # PM_CHARS_V_*
STAT_OFF = {HP: 0, EP: 2, STR: 4, VIT: 6, EATK: 8, EDEF: 0xA}
ORG, PLC = 0x180, 0xA8
PARTY, FLAGS = 0x10078, 0x74            # in SaveData
F_STOLEN = 0x3F9

REGIONS = (("orgData", 0, 12 * ORG), ("plChaData", 0, 12 * PLC), ("wpnBox", 0, 0x1FE), ("bltBox", 0, 0x1FE),
           ("accBox", -2, 0x200), ("SaveData", PARTY, 0x3C), ("SaveData", FLAGS, 0x80))


def snapshot(g):
    out = []
    for sym, off, n in REGIONS:
        data = b""
        while len(data) < n:
            data += g.peek(g.addr(sym) + off + len(data), min(256, n - len(data)))
        out.append((sym, off, data))
    return out


def restore(g, saved):
    for sym, off, data in saved:
        for i in range(0, len(data), 256):
            g.poke(g.addr(sym) + off + i, data[i:i + 256])


def expect(r, code, what):
    assert r[0] == code, f"{what}: code {r[0]}, wanted {code}: {r[2]!r}"
    if code == DENIED:
        assert r[2], f"{what}: denied without a reason"
    return r[1]


class Mem:
    def __init__(self, g):
        self.g = g

    def put16(self, sym, off, v):
        self.g.poke(self.g.addr(sym) + off, struct.pack("<H", v & 0xffff))

    def org(self, who, off): return self.g.s16("orgData", (who - 1) * ORG + off)
    def set_org(self, who, off, v): self.put16("orgData", (who - 1) * ORG + off, v)
    def weapon(self, who, i): return self.org(who, 0x5E + 2 * i)
    def acc(self, who, i): return self.org(who, 0x64 + 2 * i)
    def ammo(self, who, i): return self.org(who, 0x6A + 2 * i)
    def wear(self, who, *acc):
        for i in range(3):
            self.set_org(who, 0x64 + 2 * i, acc[i] if i < len(acc) else 0)

    def arm(self, who, i, weapon, ammo):
        self.set_org(who, 0x5E + 2 * i, weapon)
        self.set_org(who, 0x6A + 2 * i, ammo)

    def tp(self, who): return self.g.s32("plChaData", (who - 1) * PLC + 0xC)
    def set_tp(self, who, v): self.g.poke(self.g.addr("plChaData") + (who - 1) * PLC + 0xC, struct.pack("<i", v))
    def count(self, box, i): return self.g.u16(box, (i - 1) * 2)
    def set_count(self, box, i, n): self.put16(box, (i - 1) * 2, n)
    def slots(self): return [(self.g.u16("SaveData", PARTY + 0x30 + 4 * i), self.g.u8("SaveData", PARTY + 0x32 + 4 * i)) for i in range(3)]
    def leader(self): return self.g.u16("SaveData", PARTY + 0x2C)
    def mask(self, off, *who): self.put16("SaveData", PARTY + off, sum(1 << (i - 1) for i in who))
    def lock(self, *who): self.mask(0x24, *who)
    def away(self, *who): self.mask(0x26, *who)

    def flag(self, n, on=1):
        a = self.g.addr("SaveData") + FLAGS + n // 8
        b = self.g.peek(a, 1)[0]
        self.g.poke(a, bytes([b | 1 << n % 8 if on else b & ~(1 << n % 8)]))

    def scenario(self, n):
        """MenuScenarioNoGet: the highest flag set, for the numbers used here"""
        self.g.poke(self.g.addr("SaveData") + FLAGS, bytes(63))
        self.flag(n)


def setup(m):
    m.scenario(110)
    m.flag(F_STOLEN, 0)
    m.mask(0x28, *EVERYONE)
    m.lock()
    m.away()
    for i, (who, pos) in enumerate(((SHION, 1), (KOSMOS, 2), (CHAOS, 5))):
        m.put16("SaveData", PARTY + 0x30 + 4 * i, who)
        m.g.poke(m.g.addr("SaveData") + PARTY + 0x32 + 4 * i, bytes([pos]))
    m.put16("SaveData", PARTY + 0x2C, MODEL[SHION])
    for who in EVERYONE:
        m.wear(who)
        for i in range(3):
            m.set_org(who, 0xA6 + 2 * i, 0)     # set skills
        for off, v in ((0, 500), (2, 40), (4, 10), (6, 10), (8, 10), (0xA, 10), (0x34, 100), (0x36, 10)):
            m.set_org(who, off, v)
        m.g.poke(m.g.addr("orgData") + (who - 1) * ORG + 0xC, bytes([10, 10, 8]))
        m.set_tp(who, 5000)
    m.arm(CHAOS, 0, 1, 0)
    m.arm(KOSMOS, 1, 18, 16)
    m.arm(SHION, 0, 69, 1)
    m.arm(JR, 0, 46, 46)
    m.arm(JR, 1, 46, 46)
    for box, n in (("wpnBox", 114), ("bltBox", 178), ("accBox", 180)):
        m.g.poke(m.g.addr(box), struct.pack("<H", 5) * (n // 2))
        m.g.poke(m.g.addr(box) + n // 2 * 2, struct.pack("<H", 5) * (n - n // 2))


def test(g):
    saved = snapshot(g)
    MODEL.update({who: g.s16("cidChgTbl", 2 * who) for who in EVERYONE})
    assert len(set(MODEL.values())) == len(EVERYONE) and MODEL[SHION] == 1, MODEL
    m = Mem(g)
    try:
        for f in (check_weapon, check_dual_weapon, check_ammo, check_shion, check_accessories, check_hp_cut,
                  check_who, check_upgrade, check_upgrade_cap, check_leader, check_move, check_swap, check_bad):
            setup(m)
            f(g, m)
    finally:
        restore(g, saved)


def same_as_preview(g, who, slot, item, what):
    """Preview changes nothing and foretells the real thing; returns val[] of the real one"""
    before = snapshot(g)
    v = expect(g.pm(OP["PREVIEW_EQUIP"], who, slot, item), OK, "preview " + what)
    assert snapshot(g) == before, f"preview {what} changed something"
    r = g.pm(OP["EQUIP"], who, slot, item) if item else g.pm(OP["UNEQUIP"], who, slot)
    assert expect(r, OK, what)[:23] == v[:23], f"{what}: {r[1]} instead of {v}"
    return v


def refused(g, op, *args):
    before = snapshot(g)
    v = expect(g.pm(OP[op], *args), DENIED, f"{op} {args}")
    assert snapshot(g) == before, f"{op} {args} was denied and changed something"
    return v


def check_weapon(g, m):
    v = same_as_preview(g, CHAOS, S_WEAPON, WPN | 2, "Navy Gloves")
    assert m.weapon(CHAOS, 0) == 2
    assert (m.count("wpnBox", 2), m.count("wpnBox", 1)) == (4, 6)
    assert v[STR] == 13 and v[AFTER + STR] == 15, v     # 10 + 3, 10 + 5
    assert v[V_OFF] == WPN | 1 and v[V_AMMO] == 0

    v = refused(g, "EQUIP", CHAOS, S_WEAPON, WPN | 24)  # MOMO's
    assert v[:10] == v[10:20]
    m.set_count("wpnBox", 3, 0)
    refused(g, "EQUIP", CHAOS, S_WEAPON, WPN | 3)
    refused(g, "PREVIEW_EQUIP", CHAOS, S_WEAPON, WPN | 3)
    refused(g, "UNEQUIP", CHAOS, S_WEAPON)
    refused(g, "PREVIEW_EQUIP", CHAOS, S_WEAPON, 0)
    m.flag(F_STOLEN)
    refused(g, "EQUIP", CHAOS, S_WEAPON, WPN | 2)


def check_dual_weapon(g, m):
    """Jr.'s second gun follows; standard ammo comes and goes for free, but one of it is kept"""
    m.arm(JR, 0, 46, 48)                                # RK280, not the standard RK200
    v = same_as_preview(g, JR, S_WEAPON, WPN | 47, "MAKAROV")
    assert [m.weapon(JR, i) for i in (0, 1)] == [47, 47]
    assert [m.ammo(JR, i) for i in (0, 1)] == [47, 46]  # the second gun's ammo stays, as on the PS2
    assert (m.count("bltBox", 48), m.count("bltBox", 47)) == (6, 5)
    assert v[V_AMMO] == AMMO | 47 and v[V_AMMO_OFF] == AMMO | 48

    expect(g.pm(OP["EQUIP"], JR, S_WEAPON, WPN | 46), OK, "ROOK505")
    assert m.count("bltBox", 47) == 5                   # standard, and there are some
    m.set_count("bltBox", 46, 0)
    expect(g.pm(OP["EQUIP"], JR, S_WEAPON, WPN | 47), OK, "MAKAROV")
    assert m.count("bltBox", 46) == 1                   # standard, and there were none


def check_ammo(g, m):
    v = same_as_preview(g, KOSMOS, S_AMMO, AMMO | 21, "KGS14V")
    assert m.ammo(KOSMOS, 1) == 21
    assert (m.count("bltBox", 21), m.count("bltBox", 16)) == (4, 5)
    assert v[AFTER + STR] - v[STR] == 18 - 12 and v[V_OFF] == AMMO | 16
    expect(g.pm(OP["EQUIP"], KOSMOS, S_AMMO, AMMO | 16), OK, "KGS10V")
    assert (m.count("bltBox", 21), m.count("bltBox", 16)) == (5, 5)

    expect(g.pm(OP["EQUIP"], JR, S_AMMO, AMMO | 48), OK, "RK280")
    assert [m.ammo(JR, i) for i in (0, 1)] == [48, 48]

    refused(g, "EQUIP", KOSMOS, S_AMMO, AMMO | 19)      # another weapon's
    m.set_count("bltBox", 18, 0)
    refused(g, "EQUIP", KOSMOS, S_AMMO, AMMO | 18)
    refused(g, "EQUIP", CHAOS, S_AMMO, AMMO | 16)       # gloves
    m.arm(KOSMOS, 1, 22, 178)                           # F.SCYTHE: no ammo row
    refused(g, "EQUIP", KOSMOS, S_AMMO, AMMO | 16)


def check_shion(g, m):
    refused(g, "EQUIP", SHION, S_WEAPON, WPN | 69)
    shock_blade = (SHION - 1) * PLC + 0x48 + 2 * 12     # PlCharacter.special[62 - 60].id
    m.put16("plChaData", shock_blade, 0)
    assert "Shock Blade" in g.pm(OP["EQUIP"], SHION, S_AMMO, AMMO | 2)[2]
    refused(g, "EQUIP", SHION, S_AMMO, AMMO | 2)
    m.put16("plChaData", shock_blade, 62)
    same_as_preview(g, SHION, S_AMMO, AMMO | 2, "BXS002V")
    assert m.ammo(SHION, 0) == 2 and m.count("bltBox", 2) == 4


def check_accessories(g, m):
    v = same_as_preview(g, SHION, S_ACC1, ACC | 1, "Uniform")
    assert v[AFTER + VIT] - v[VIT] == 3 and m.acc(SHION, 0) == 1 and m.count("accBox", 1) == 4
    refused(g, "EQUIP", SHION, S_ACC2, ACC | 2)         # a second piece of clothing
    v = same_as_preview(g, SHION, S_ACC1, ACC | 2, "Metal Wear over the Uniform")
    assert v[V_OFF] == ACC | 1 and (m.count("accBox", 1), m.count("accBox", 2)) == (5, 4)
    expect(g.pm(OP["EQUIP"], SHION, S_ACC2, ACC | 86), OK, "Green Ring")
    refused(g, "EQUIP", SHION, S_ACC3, ACC | 86)        # the same one twice
    expect(g.pm(OP["EQUIP"], SHION, S_ACC2, ACC | 86), OK, "Green Ring again")
    assert m.count("accBox", 86) == 4
    refused(g, "EQUIP", SHION, S_ACC3, ACC | 10)        # KOS-MOS's armor
    m.set_count("accBox", 87, 0)
    refused(g, "EQUIP", SHION, S_ACC3, ACC | 87)

    v = same_as_preview(g, SHION, S_ACC2, 0, "Green Ring off")
    assert m.acc(SHION, 1) == 0 and m.count("accBox", 86) == 5 and v[AFTER + VIT] - v[VIT] == -2
    refused(g, "UNEQUIP", SHION, S_ACC2)                # empty (the PS2 counted up accBox[-1] here)
    m.flag(F_STOLEN)
    refused(g, "EQUIP", SHION, S_ACC2, ACC | 86)
    expect(g.pm(OP["UNEQUIP"], SHION, S_ACC1), OK, "taking off while the equipment is stolen")


def check_hp_cut(g, m):
    m.wear(SHION, 95)                                   # Yamato Belt, HPMAX+15
    m.set_org(SHION, 0x34, 575)
    v = expect(g.pm(OP["PREVIEW_EQUIP"], SHION, S_ACC1, 0), OK, "preview")
    assert (v[HP], v[AFTER + HP]) == (575, 500) and m.org(SHION, 0x34) == 575
    expect(g.pm(OP["UNEQUIP"], SHION, S_ACC1), OK, "Yamato Belt off")
    assert m.org(SHION, 0x34) == 500


def check_who(g, m):
    m.away(MOMO)
    for op, args in (("EQUIP", (S_ACC1, ACC | 86)), ("PREVIEW_EQUIP", (S_ACC1, ACC | 86)), ("UNEQUIP", (S_ACC1,)),
                     ("UPGRADE", (STR, 1)), ("PREVIEW_UPGRADE", (STR, 1)), ("LEADER", ())):
        assert "away" in g.pm(OP[op], MOMO, *args)[2], op
        refused(g, op, MOMO, *args)
    m.away()
    m.lock(MOMO)                                        # locked in or out of battle: her equipment is free
    expect(g.pm(OP["EQUIP"], MOMO, S_ACC1, ACC | 86), OK, "a locked member's equipment")


def cost(stat, own):
    """paraup.bin, the same for everyone; MenuParaNextPointGet"""
    base, rate = {HP: (20, 200), EP: (20, 200), STR: (10, 200), VIT: (8, 140)}[stat]
    return base + rate * (own // 10 if stat == HP else own) // 99


def check_upgrade(g, m):
    m.set_org(CHAOS, STAT_OFF[STR], 50)
    want = sum(cost(STR, 10 + i) for i in range(3))
    before = snapshot(g)
    p = expect(g.pm(OP["PREVIEW_UPGRADE"], SHION, STR, 3), OK, "preview STR")
    assert snapshot(g) == before
    v = expect(g.pm(OP["UPGRADE"], SHION, STR, 3), OK, "STR")
    assert v[:12] == p[:12], (v, p)
    assert m.org(SHION, STAT_OFF[STR]) == 13 and m.tp(SHION) == 5000 - want
    assert v[:6] == [3, want, 5000, 5000 - want, 10, 13], v
    assert v[7] - v[6] == 3 and v[8] == 50 and v[11] == cost(STR, 13), v

    m.set_tp(SHION, cost(STR, 13) - 1)
    refused(g, "UPGRADE", SHION, STR, 1)
    m.set_tp(SHION, cost(STR, 13))
    refused(g, "UPGRADE", SHION, STR, 2)
    expect(g.pm(OP["UPGRADE"], SHION, STR, 1), OK, "the last T.Pts")
    assert m.tp(SHION) == 0


def check_upgrade_cap(g, m):
    """Nobody can pass the best of those who have joined, even if he is away; HP is rounded down to tens"""
    refused(g, "UPGRADE", SHION, VIT, 1)                # all have 10
    m.set_org(MOMO, STAT_OFF[VIT], 11)
    m.away(MOMO)
    refused(g, "UPGRADE", SHION, VIT, 2)
    expect(g.pm(OP["UPGRADE"], SHION, VIT, 1), OK, "VIT")
    refused(g, "UPGRADE", SHION, VIT, 1)

    m.set_org(CHAOS, STAT_OFF[HP], 1253)
    m.set_org(SHION, STAT_OFF[HP], 1234)
    tp, hp = m.tp(SHION), m.org(SHION, 0x34)
    v = refused(g, "UPGRADE", SHION, HP, 3)
    assert v[8] == 1250 and v[10] == 2, v
    v = expect(g.pm(OP["UPGRADE"], SHION, HP, 2), OK, "HP")
    assert m.org(SHION, STAT_OFF[HP]) == 1250 and v[11] == -1
    assert tp - m.tp(SHION) == cost(HP, 1234) + cost(HP, 1244)
    assert m.org(SHION, 0x34) == hp                     # only the maximum grows
    refused(g, "UPGRADE", CHAOS, HP, 1)                 # 1253 is over his own cap


def check_leader(g, m):
    refused(g, "LEADER", SHION)                         # already
    refused(g, "LEADER", JR)                            # in reserve
    expect(g.pm(OP["LEADER"], CHAOS), OK, "leader")
    assert m.leader() == MODEL[CHAOS]
    m.put16("SaveData", PARTY + 0x2C, 11)               # Shion in a costume: she can be chosen, and changes back
    expect(g.pm(OP["LEADER"], SHION), OK, "out of the costume")
    assert m.leader() == MODEL[SHION]
    m.scenario(10)                                      # only Shion at this point
    refused(g, "LEADER", CHAOS)


def check_move(g, m):
    v = expect(g.pm(OP["MOVE"], SHION, 6), OK, "to an empty place")
    assert m.slots() == [(SHION, 6), (KOSMOS, 2), (CHAOS, 5)] and v[0] == 0
    v = expect(g.pm(OP["MOVE"], SHION, 5), OK, "to chaos's place")
    assert m.slots() == [(SHION, 5), (KOSMOS, 2), (CHAOS, 6)] and v[0] == CHAOS
    refused(g, "MOVE", SHION, 5)
    refused(g, "MOVE", JR, 1)
    m.put16("SaveData", PARTY + 0x30, 17)               # Shion in her A.G.W.S.
    refused(g, "MOVE", SHION, 1)
    m.put16("SaveData", PARTY + 0x30, 19)               # a guest
    refused(g, "MOVE", 12, 1)
    refused(g, "SWAP", 12, JR)
    m.put16("SaveData", PARTY + 0x30, SHION)
    m.scenario(0x90)                                    # Battle Formation greyed out
    refused(g, "MOVE", SHION, 1)
    refused(g, "SWAP", SHION, JR)


def check_swap(g, m):
    expect(g.pm(OP["SWAP"], CHAOS, JR), OK, "chaos out")
    assert m.slots() == [(SHION, 1), (KOSMOS, 2), (JR, 5)] and m.leader() == MODEL[SHION]
    expect(g.pm(OP["SWAP"], SHION, ZIGGY), OK, "the leader out")
    assert m.slots() == [(ZIGGY, 1), (KOSMOS, 2), (JR, 5)] and m.leader() == MODEL[ZIGGY], (m.slots(), m.leader())
    refused(g, "SWAP", ZIGGY, KOSMOS)                   # in the line already
    refused(g, "SWAP", SHION, MOMO)                     # not in it
    m.away(MOMO)
    refused(g, "SWAP", ZIGGY, MOMO)
    m.lock(ZIGGY)
    refused(g, "SWAP", ZIGGY, SHION)
    m.lock()
    m.away(CHAOS, SHION, MOMO)                          # nobody left
    refused(g, "SWAP", ZIGGY, SHION)


def check_bad(g, m):
    before = snapshot(g)
    for op, *args in (("LEADER", 4), ("EQUIP", 4, 0, WPN | 1), ("EQUIP", SHION, 5, ACC | 1), ("EQUIP", SHION, S_ACC1, 0),
                      ("EQUIP", SHION, S_ACC1, WPN | 1), ("EQUIP", SHION, S_ACC1, ACC | 129), ("UPGRADE", SHION, AGL, 1),
                      ("UPGRADE", SHION, STR, 0), ("MOVE", SHION, 7), ("SWAP", SHION, 4)):
        expect(g.pm(OP[op], *args), BAD, f"{op} {args}")
    assert snapshot(g) == before
