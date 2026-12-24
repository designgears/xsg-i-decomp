"""The native menu's Tech Attacks commands (port/runtime/pcmenu/pm_tech.c), against the game's memory."""
import os
import re
import struct

ROOM = "menu"
PCMENU = os.path.join(os.path.dirname(__file__), "..", "..", "..", "runtime", "pcmenu")
OK, DENIED, BAD = 0, 1, 2
PARTY = 0x10078             # SaveData + this: the party state
LEVEL, SPEED, WAIT = 0, 1, 2


def ops():
    pages = re.search(r"enum \{ (PM_PAGE_CORE = 0,.*?)\};", open(os.path.join(PCMENU, "pm.h"), encoding="utf-8").read(), re.S)[1]
    pages = re.findall(r"PM_PAGE_\w+", pages)
    src = open(os.path.join(PCMENU, "pm_tech.h"), encoding="utf-8").read()
    return {n: pages.index(p) * 100 + int(i) for n, p, i in re.findall(r"(PM_TECH_\w+) = PM_OP\((\w+), (\d+)\)", src)}


def test(g):
    op = ops()
    chars, org = g.addr("plChaData") + 2 * 0xA8, g.addr("orgData") + 2 * 0x180   # Shion, id 3: techs 60..67
    party = g.addr("SaveData") + PARTY
    save = party + 0x3C + 2 * 0x20              # level[8], speed[8] (1 HI, 2 LW), wait[8], limit[8]
    regions = [(chars, 0xA8), (org, 0x180), (party, 0x188)]
    before = [g.peek(a, n) for a, n in regions]

    def state():
        return [g.peek(a, n) for a, n in regions]

    def restore():
        for (a, _), b in zip(regions, before):
            g.poke(a, b)

    def refused(want, *cmd):
        s = state()
        code, _, msg = g.pm(*cmd)
        assert code == want, (cmd, code, msg)
        assert msg, cmd
        assert state() == s, (cmd, "changed memory")

    def points(n):
        g.poke(chars + 0x0C, struct.pack("<i", n))

    SET, UP = op["PM_TECH_SET"], op["PM_TECH_UPGRADE"]
    try:
        for k in range(8):                      # she knows them all
            g.poke(chars + 0x48 + k * 12, struct.pack("<h", 60 + k))
        g.poke(save, bytes([1] * 8 + [2] * 8 + [2] * 8))
        costs = g.u32("MenuTecDataBuf")
        assert costs, "pm_tech_open() has not run"
        table = g.peek(costs + 2 * 0x40, 0x40)

        # T.Level, tech 60 (index 0): cost = base + increment * (level + 1); three points of power a level
        cost = struct.unpack_from("<H", table, 0x10)[0] + table[8] * 2
        points(cost - 1)
        refused(DENIED, UP, 3, 60, LEVEL)
        points(cost + 7)
        code, val, msg = g.pm(UP, 3, 60, LEVEL)
        assert code == OK, msg
        assert list(val[:3]) == [2, 7, cost], val
        assert g.u8(save) == 2 and g.s16(chars, 0x4C) == 3 and g.s32(chars, 0x0C) == 7
        points(9999)
        g.poke(save, g.peek(save + 24, 1))      # at its limit
        refused(DENIED, UP, 3, 60, LEVEL)

        # SPEED: LW may not go in a HI slot; after the upgrade it may.  Tech 60 is Near, slot 0 HI/Near.
        refused(DENIED, SET, 3, 0, 60)
        cost = struct.unpack_from("<H", table, 0x20)[0]
        code, val, msg = g.pm(UP, 3, 60, SPEED)
        assert code == OK, msg
        assert list(val[:3]) == [1, 9999 - cost, cost], val
        assert g.u8(save + 8) == 1 and g.s32(chars, 0x0C) == 9999 - cost
        refused(DENIED, UP, 3, 60, SPEED)
        old = g.s16(org, 0x82)
        code, val, msg = g.pm(SET, 3, 0, 60)
        assert code == OK and val[0] == old, (val, msg)
        assert g.s16(org, 0x82) == 60
        assert g.pm(SET, 3, 0, 60)[0] == OK     # the same again

        # WAIT: one step down
        g.poke(save + 16, b"\x01")
        cost = struct.unpack_from("<H", table, 0x30)[0]
        points(cost)
        code, val, msg = g.pm(UP, 3, 60, WAIT)
        assert code == OK, msg
        assert list(val[:3]) == [0, 0, cost], val
        assert g.u8(save + 16) == 0 and g.s16(chars, 0x4E) == 0 and g.s32(chars, 0x0C) == 0
        refused(DENIED, UP, 3, 60, WAIT)

        # LW slots 2, 3, 5 are Near, 4 Far; 61 (Spell Ray) is Far.  One tech may be in several slots.
        for slot in (2, 3, 5):
            assert g.pm(SET, 3, slot, 62)[0] == OK
            assert g.s16(org, 0x82 + slot * 2) == 62
            refused(DENIED, SET, 3, slot, 61)
        refused(DENIED, SET, 3, 4, 62)
        assert g.pm(SET, 3, 4, 61)[0] == OK and g.s16(org, 0x82 + 8) == 61

        # not learned
        g.poke(chars + 0x48 + 7 * 12, b"\0\0")
        refused(DENIED, SET, 3, 4, 67)
        refused(DENIED, UP, 3, 67, LEVEL)

        # what does not exist
        refused(BAD, SET, 3, 6, 60)
        refused(BAD, SET, 3, 2, 45)             # chaos's
        refused(BAD, SET, 4, 2, 68)
        refused(BAD, UP, 3, 60, 3)
        refused(BAD, UP, 0, 60, LEVEL)

        # someone who is not with the party
        line = [g.u16(party, 0x30 + i * 4) for i in range(3)]
        who = next(c for c in (6, 7, 5, 2, 1) if c not in line)
        g.poke(party + 0x28, struct.pack("<H", g.u16(party, 0x28) & ~(1 << (who - 1))))
        refused(DENIED, UP, who, {1: 45, 2: 53, 5: 76, 6: 83, 7: 91}[who], LEVEL)
    finally:
        restore()
