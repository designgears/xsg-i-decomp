"""The native menu's Skills commands (port/runtime/pcmenu/pm_skills.c), against the game's memory."""
import os
import re
import struct

ROOM = "menu"
PCMENU = os.path.join(os.path.dirname(__file__), "..", "..", "..", "runtime", "pcmenu")
OK, DENIED, BAD = 0, 1, 2
PARTY = 0x10078             # SaveData + this: the party state
STOLEN = 0x74 + (0x3F9 >> 3)    # SaveData + this, bit 1: the story flag "equipment taken"


def ops():
    pages = re.search(r"enum \{ (PM_PAGE_CORE = 0,.*?)\};", open(os.path.join(PCMENU, "pm.h"), encoding="utf-8").read(), re.S)[1]
    pages = re.findall(r"PM_PAGE_\w+", pages)
    src = open(os.path.join(PCMENU, "pm_skills.h"), encoding="utf-8").read()
    return {n: pages.index(p) * 100 + int(i) for n, p, i in re.findall(r"(PM_SKILLS_\w+) = PM_OP\((\w+), (\d+)\)", src)}


def test(g):
    op = ops()
    chars, org = g.addr("plChaData") + 2 * 0xA8, g.addr("orgData") + 2 * 0x180   # Shion, id 3
    party, box = g.addr("SaveData") + PARTY, g.addr("accBox")
    flag = g.addr("SaveData") + STOLEN
    regions = [(chars, 0xA8), (org, 0x180), (party, 0x188), (box, 0x100), (flag, 1)]
    before = [g.peek(a, n) for a, n in regions]

    def state():
        return [g.peek(a, n) for a, n in regions]

    def refused(want, *cmd):
        s = state()
        code, _, msg = g.pm(*cmd)
        assert code == want, (cmd, code, msg)
        assert msg, cmd
        assert state() == s, (cmd, "changed memory")

    def points(n):
        g.poke(chars + 0x14, struct.pack("<i", n))

    def level(lv, nxt):
        g.poke(party + 0x140 + 2, bytes([lv]))
        g.poke(party + 0x148 + 2 * 8, struct.pack("<q", nxt))

    def own(acc, n):
        g.poke(box + (acc - 1) * 2, struct.pack("<H", n))

    def learned(skill):
        return g.u8(chars, 0x38 + (skill - 1) // 8) >> (skill - 1) % 8 & 1

    def slots():
        return list(struct.unpack("<3h", g.peek(org + 0xA6, 6)))

    EXTRACT, SET, REMOVE = op["PM_SKILLS_EXTRACT"], op["PM_SKILLS_SET"], op["PM_SKILLS_REMOVE"]
    try:
        table = g.u32("SkillDataBuf")
        assert table, "pm_skills_open() has not run"
        need = lambda acc: (g.u8(table, acc - 1), g.u16(table, 0x7E + acc * 2))    # level, S.Pts
        g.poke(chars + 0x38, bytes(16))         # nothing extracted, nothing set
        g.poke(org + 0xA6, bytes(6))
        for acc in (76, 77, 85, 95):
            own(acc, 1)

        # Power Brace (76): skill 8, PATK Guard, level 1.  The accessory is kept; the points count to the next level.
        lv, cost = need(76)
        assert lv == 1 and cost > 0
        level(1, 200)
        points(cost - 1)
        refused(DENIED, EXTRACT, 3, 76)
        points(cost + 5)
        code, val, msg = g.pm(EXTRACT, 3, 76)
        assert code == OK, msg
        assert list(val[:4]) == [5, 1, 0, 8], val
        assert learned(8) and g.u16(box, 75 * 2) == 1 and g.s32(chars, 0x14) == 5
        assert struct.unpack("<q", g.peek(party + 0x148 + 16, 8))[0] == 200 - cost
        refused(DENIED, EXTRACT, 3, 76)         # known now

        # Red Ring (85): skill 26, level 2
        points(9999)
        assert need(85)[0] == 2
        refused(DENIED, EXTRACT, 3, 85)

        # Guard Pendant (77): skill 9; reaches level 2, and what is over counts to level 3
        cost = need(77)[1]
        level(1, cost - 10)
        code, val, msg = g.pm(EXTRACT, 3, 77)
        assert code == OK, msg
        assert list(val[:4]) == [9999 - cost, 2, 1, 9], val
        assert g.u8(party, 0x142) == 2
        assert struct.unpack("<q", g.peek(party + 0x148 + 16, 8))[0] == g.u16(table, 0x17E + 2 * 2) - 10
        assert g.pm(EXTRACT, 3, 85)[0] == OK and learned(26)

        # none owned, no skill in it, equipment stolen
        level(5, 0)
        own(95, 0)
        refused(DENIED, EXTRACT, 3, 95)
        own(95, 1)
        own(1, 1)
        refused(DENIED, EXTRACT, 3, 1)
        f = g.peek(flag, 1)[0]
        g.poke(flag, bytes([f | 2]))
        refused(DENIED, EXTRACT, 3, 95)
        g.poke(flag, bytes([f & ~2]))
        code, val, msg = g.pm(EXTRACT, 3, 95)   # Yamato Belt: skill 36, HPMAX+15
        assert code == OK and val[1] == 5, (val, msg)

        # setting: the first empty slot, a named slot, changing places, holes
        refused(DENIED, SET, 3, 10, -1)         # not extracted
        code, val, msg = g.pm(SET, 3, 8, -1)
        assert code == OK and val[0] == 0 and slots() == [8, 0, 0], (val, msg, slots())
        refused(DENIED, SET, 3, 8, -1)
        assert g.pm(SET, 3, 9, 2)[0] == OK and slots() == [8, 0, 9]
        assert g.pm(SET, 3, 8, 2)[0] == OK and slots() == [9, 0, 8]
        hp = g.pm(SET, 3, 36, -1)[1]
        assert slots() == [9, 36, 8]
        refused(DENIED, SET, 3, 26, -1)         # all three in use
        assert g.pm(SET, 3, 26, 0)[0] == OK and slots() == [26, 36, 8]

        # HPMAX+15 comes out: the maximum drops, and HP with it
        g.poke(org + 0x34, struct.pack("<h", hp[2]))
        code, val, msg = g.pm(REMOVE, 3, 1)
        assert code == OK and slots() == [26, 0, 8], (msg, slots())
        assert val[2] < hp[2] and val[1] == val[2] == g.s16(org, 0x34), (val, hp)
        refused(DENIED, REMOVE, 3, 1)

        # what does not exist
        refused(BAD, REMOVE, 3, 3)
        refused(BAD, SET, 3, 8, 3)
        refused(BAD, SET, 3, 68, -1)
        refused(BAD, EXTRACT, 3, 129)
        refused(BAD, EXTRACT, 4, 76)

        # someone who is not with the party
        line = [g.u16(party, 0x30 + i * 4) for i in range(3)]
        who = next(c for c in (6, 7, 5, 2, 1) if c not in line)
        g.poke(party + 0x28, struct.pack("<H", g.u16(party, 0x28) & ~(1 << (who - 1))))
        refused(DENIED, EXTRACT, who, 76)
    finally:
        for (a, _), b in zip(regions, before):
            g.poke(a, b)
