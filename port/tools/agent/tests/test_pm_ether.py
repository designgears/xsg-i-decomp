"""The Ether page of the native menu (port/runtime/pcmenu/pm_ether.c): every op, tried, done and refused.

The room's own party is used; learned Ethers, slots, Wt, EP, HP and E.Pts are poked to known values and put
back at the end.  The rules: port/docs/spec/ether.md.
"""
import os
import re
import struct

ROOM = "menu"

PM = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "..", "runtime", "pcmenu")
OK, DENIED, BAD = 0, 1, 2
TRY = [0, 0, 0, 0, 1]   # arg3..arg7: arg7 = 1, only try

ROOT = {1: 27, 2: 17, 3: 1, 5: 72, 6: 37, 7: 49}    # each one's first Ether; all can be transferred
FIXED = {1: 33, 2: 23, 3: 16, 5: 73, 6: 43, 7: 57}  # each one's own, and never transferred
MEDICA, ANALYZE, MEDICA_ALL, ERDE_KAISER, PRAYER = 1, 2, 4, 16, 40


def ops():
    page = re.search(r"PM_PAGE_CORE = 0, (.*?)PM_PAGE_COUNT", open(os.path.join(PM, "pm.h")).read(), re.S).group(1)
    n = re.findall(r"PM_PAGE_\w+", page).index("PM_PAGE_ETHER") + 1
    src = open(os.path.join(PM, "pm_ether.h")).read()
    return {k: n * 100 + int(v) for k, v in re.findall(r"PM_ETHER_(\w+) = PM_OP\(PM_PAGE_ETHER, (\d+)\)", src)}


class Ether:
    """The game's records, by party id."""
    def __init__(self, g):
        self.g = g
        self.bat = g.addr("batDatBuf")

    def org(self, c): return self.g.addr("orgData") + (c - 1) * 0x180
    def pla(self, c): return self.g.addr("plChaData") + (c - 1) * 0xA8

    def eth(self, i):
        return struct.unpack("<6h", self.g.peek(self.bat + self.g.u32(self.bat + 0x20) + 12 * (i - 1), 12))

    def wt_of(self, i): return self.eth(i)[2]
    def price(self, i): return self.eth(i)[4]

    def slots(self, c): return list(struct.unpack("<12h", self.g.peek(self.org(c) + 0x8E, 24)))
    def wt(self, c): return self.g.u8(self.org(c) + 0x17)
    def hp(self, c): return self.g.s16(self.org(c) + 0x34)
    def ep(self, c): return self.g.s16(self.org(c) + 0x36)
    def pts(self, c): return self.g.u32(self.pla(c) + 0x10)
    def knows(self, c, i): return self.g.u8(self.pla(c) + 0x28 + (i - 1) // 8) >> (i - 1) % 8 & 1

    def clear_slots(self, c):
        self.g.poke(self.org(c) + 0x8E, bytes(24))
        self.g.poke(self.org(c) + 0x17, bytes(1))

    def set_hp(self, c, v): self.g.poke(self.org(c) + 0x34, struct.pack("<h", v))
    def set_ep(self, c, v): self.g.poke(self.org(c) + 0x36, struct.pack("<h", v))
    def set_pts(self, c, v): self.g.poke(self.pla(c) + 0x10, struct.pack("<i", v))

    def learn(self, c, i, on=True):
        a = self.pla(c) + 0x28 + (i - 1) // 8
        b, bit = self.g.u8(a), 1 << (i - 1) % 8
        self.g.poke(a, bytes([b | bit if on else b & ~bit]))

    def image(self):
        return self.g.peek(self.org(1), 16 * 0x180), self.g.peek(self.pla(1), 16 * 0xA8)

    def restore(self, image):
        self.g.poke(self.org(1), image[0])
        self.g.poke(self.pla(1), image[1])


def party(g):
    """(front line, everybody) with an Ether page: menu_ether.c:3039-3052, without the guests."""
    p = g.addr("SaveData") + 0x10078
    front = [c for c in (g.u16(p + 0x30 + 4 * i) for i in range(3)) if 1 <= c <= 7]
    friends = g.u16(p + 0x28) & ~g.u16(p + 0x26)
    return front, front + [c for c in range(1, 8) if c != 4 and friends >> (c - 1) & 1 and c not in front]


def test(g):
    e, op = Ether(g), ops()
    assert sorted(op) == ["CAST", "EVOLVE", "SET", "TRANSFER", "UNSET"], op
    front, everybody = party(g)
    assert front, "nobody in the front line"
    a = front[0]
    b = everybody[1] if len(everybody) > 1 else None
    before = e.image()

    def both(name, *args):
        """The op, tried first: the same answer, and nothing changed by the try."""
        args = list(args) + [0] * (3 - len(args))
        was = e.image()
        t = g.pm(op[name], *args, *TRY)
        assert e.image() == was, f"{name}{args} changed the game while only trying"
        r = g.pm(op[name], *args)
        assert t[0] == r[0] and list(t[1]) == list(r[1]) and t[2] == r[2], (name, args, t, r)
        return r[0], list(r[1]), r[2]

    def done(name, *args):
        code, vals, msg = both(name, *args)
        assert code == OK, (name, args, code, msg)
        return vals

    def refused(want, name, *args):
        was = e.image()
        code, vals, msg = both(name, *args)
        assert code == want and msg and not any(vals), (name, args, code, vals, msg)
        assert e.image() == was, f"{name}{args} was refused but changed the game"

    def denied(name, *args): refused(DENIED, name, *args)
    def bad(name, *args): refused(BAD, name, *args)

    try:
        # full HP and EP for everybody: too much is cut to the maximum by any cast, tried or not
        for c in everybody:
            e.clear_slots(c)
            e.set_hp(c, 9999)
            e.set_ep(c, 99)
        for i in (MEDICA, ANALYZE, MEDICA_ALL, ERDE_KAISER):
            e.learn(a, i)
        g.pm(op["CAST"], a, MEDICA, a, *TRY)
        maxhp = {c: e.hp(c) for c in everybody}
        maxep = e.ep(a)
        assert all(0 < v < 9999 for v in maxhp.values()) and 10 <= maxep <= 99, (maxhp, maxep)

        # ---- set, unset ----
        e.learn(a, PRAYER, False)
        denied("SET", a, PRAYER)                             # not learned
        v = done("SET", a, MEDICA)
        assert v[:3] == [0, e.wt_of(MEDICA), 1], v
        assert e.slots(a) == [MEDICA] + [0] * 11 and e.wt(a) == e.wt_of(MEDICA)
        denied("SET", a, MEDICA)                             # set already
        denied("SET", a, ERDE_KAISER)                        # 12 Wt on its own: over the maximum
        assert done("SET", a, ANALYZE)[2] == 2
        assert done("SET", a, MEDICA_ALL)[2] == 3
        assert e.slots(a) == [MEDICA, ANALYZE, MEDICA_ALL] + [0] * 9
        v = done("UNSET", a, ANALYZE)
        assert v[0] - v[1] == e.wt_of(ANALYZE) and v[1] == e.wt(a), v
        assert e.slots(a) == [MEDICA, MEDICA_ALL] + [0] * 10   # the one after it moved up
        assert e.wt(a) == e.wt_of(MEDICA) + e.wt_of(MEDICA_ALL)
        denied("UNSET", a, ANALYZE)
        bad("SET", a, 60)                                    # a placeholder
        bad("SET", 4, MEDICA)                                # nobody has this party id

        # ---- cast ----
        denied("CAST", a, MEDICA, a)                         # nobody is hurt
        denied("CAST", a, MEDICA_ALL)
        e.set_hp(a, 1)
        denied("CAST", a, ANALYZE, a)                        # only during battle
        if b:
            denied("CAST", a, MEDICA, b)                     # a is hurt, but b is not
        v = done("CAST", a, MEDICA, a)
        assert v[0] > 0 and v[1] == maxep and v[2] == maxep - v[0] == e.ep(a), (v, e.ep(a))
        assert v[3:6] == [1, a, 1] and v[6] == e.hp(a) > 1, (v, e.hp(a))
        for c in everybody:
            e.set_hp(c, 1)
        e.set_ep(a, maxep)
        v = done("CAST", a, MEDICA_ALL)
        assert v[2] == e.ep(a) < maxep and 1 <= v[3] <= 6, v
        healed = {v[4 + 3 * k]: v[5 + 3 * k:7 + 3 * k] for k in range(v[3])}
        assert a in healed and (b is None or b in healed), healed
        for c in set(healed) & set(everybody):
            assert healed[c][0] == 1 < healed[c][1] == e.hp(c), (c, healed[c], e.hp(c))
        e.set_hp(a, 1)
        e.set_ep(a, 0)
        denied("CAST", a, MEDICA, a)                         # not enough EP
        e.set_ep(a, maxep)
        done("UNSET", a, MEDICA)
        denied("CAST", a, MEDICA, a)                         # not set

        # ---- evolve ----
        root = ROOT[a]
        tree = g.u32("MenuEtherDataBuf")                     # etree.bin: four bytes per Ether, its children first
        kids = [k for k in g.peek(tree + 4 * (root - 1), 3) if k]
        assert len(kids) == 2, kids
        e.learn(a, root)
        for k in kids:
            e.learn(a, k, False)
        price = e.price(root)                                # the parent's, whatever the child's is
        e.set_pts(a, price - 1)
        denied("EVOLVE", a, root, kids[0])                   # one E.Pt short
        e.set_pts(a, price + 7)
        assert done("EVOLVE", a, root, kids[0])[:3] == [price, price + 7, 7]
        assert e.pts(a) == 7 and e.knows(a, kids[0]) and e.knows(a, root) and not e.knows(a, kids[1])
        e.set_pts(a, 9999)
        denied("EVOLVE", a, root, kids[0])                   # known
        bad("EVOLVE", a, root, root)                         # not a child
        other = MEDICA if a != 3 else ROOT[2]
        e.learn(a, other)
        denied("EVOLVE", a, other, g.u8(tree + 4 * (other - 1)))    # somebody else's Ether

        # ---- transfer ----
        denied("TRANSFER", a, other, a)                      # somebody else's Ether
        denied("TRANSFER", a, root, a)                       # to themselves (or there is nobody else)
        e.learn(a, FIXED[a])
        denied("TRANSFER", a, FIXED[a], everybody[-1])       # never transferred
        if b:
            e.learn(b, root, False)
            half = price // 2
            e.set_pts(a, half - 1)
            denied("TRANSFER", a, root, b)
            e.set_pts(a, half)                               # exactly enough
            assert done("TRANSFER", a, root, b)[:3] == [half, half, 0]
            assert e.knows(b, root) and e.knows(a, root) and e.pts(a) == 0
            e.set_pts(a, 9999)
            denied("TRANSFER", a, root, b)                   # knows it now
    finally:
        e.restore(before)
        g.pm(op["UNSET"], a, MEDICA, 0, *TRY)                # any command: the snapshot is published again
