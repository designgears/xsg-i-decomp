"""The A.G.W.S. page of the native menu (port/runtime/pcmenu/pm_agws.c): every op, previewed, done and refused.

Which units are owned, their equipment, the pilots and the stock are poked to known values and put back at the
end.  The rules: port/docs/spec/agws.md.  The numbers in the comments are batdat.bin's.
"""
import os
import re
import struct

ROOM = "menu"

PM = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "..", "runtime", "pcmenu")
OK, DENIED, BAD = 0, 1, 2
R_ARM, L_ARM, R_SHOULDER, L_SHOULDER, R_ALT = 1, 2, 3, 4, 5
HP, POW, ARM, EARM, AGL, WAGL, EP = range(7)
AFTER, LOAD, CAP = 10, 20, 21
STOCK = 5

VX1, VX2, VX9, VX4, AG2, AG5 = 17, 18, 19, 22, 24, 27       # AG5: capacity 2; VX9: a story machine
SWORD, HANDGUN, LG100, LAUNCHER, CB85 = 72, 75, 84, 91, 96  # LG100: load 2, both arms
LAUNCHER_R = 112                                            # LAUNCHER's id while it is on the right arm


def ops():
    page = re.search(r"PM_PAGE_CORE = 0, (.*?)PM_PAGE_COUNT", open(os.path.join(PM, "pm.h")).read(), re.S).group(1)
    n = re.findall(r"PM_PAGE_\w+", page).index("PM_PAGE_AGWS") + 1
    src = open(os.path.join(PM, "pm_agws.h")).read()
    return {k: n * 100 + int(v) for k, v in re.findall(r"PM_AGWS_(\w+) = PM_OP\(PM_PAGE_AGWS, (\d+)\)", src)}


class Agws:
    """The game's records."""
    def __init__(self, g):
        self.g = g
        self.party = g.addr("SaveData") + 0x10078

    def org(self, i): return self.g.addr("orgData") + (i - 1) * 0x180
    def weapon(self, i, s): return self.g.s16(self.org(i) + 0x5E + 2 * s)
    def mount(self, i, s): return self.g.u8(self.org(i) + 0x5A + s)
    def ammo(self, i, s): return self.g.s16(self.org(i) + 0x6A + 2 * s)
    def acc(self, i, s): return self.g.s16(self.org(i) + 0x64 + 2 * s)
    def hp(self, i): return self.g.s16(self.org(i) + 0x34)
    def set_hp(self, i, v): self.g.poke(self.org(i) + 0x34, struct.pack("<h", v))
    def pilots(self, c): return self.g.s16(self.org(c) + 0x54)

    def box(self, name, i): return self.g.u16(name, 2 * (i - 1))
    def set_box(self, name, i, v): self.g.poke(self.g.addr(name) + 2 * (i - 1), struct.pack("<H", v))

    def strip(self, i):
        """No weapons, ammo or accessories."""
        self.g.poke(self.org(i) + 0x5A, bytes(0x70 - 0x5A))

    def own(self, *ids): self.g.poke(self.party + 0x2A, struct.pack("<H", sum(1 << (i - 17) for i in ids)))

    def image(self):
        g = self.g
        return [(a, g.peek(a, n)) for a, n in (
            (self.org(1), 32 * 0x180), (self.party, 0x188),
            (g.addr("wpnBox"), 510), (g.addr("bltBox"), 510), (g.addr("accBox"), 510))]

    def changed(self, image):
        """Where, for a message: (block, offset, was, is)."""
        return [(k, i, x, y) for k, ((_, b), (_, n)) in enumerate(zip(image, self.image()))
                for i, (x, y) in enumerate(zip(b, n)) if x != y][:12]

    def restore(self, image):
        for a, b in image:
            self.g.poke(a, b)


def test(g):
    a, op = Agws(g), ops()
    todo = ["EQUIP_WEAPON", "LOAD_AMMO", "EQUIP_ACC", "UNEQUIP_WEAPON", "UNEQUIP_ACC", "SET_PILOT"]
    assert sorted(op) == sorted(todo + ["PREVIEW_" + t for t in todo]), op
    start = a.image()
    try:
        run(g, a, op)
    finally:
        a.restore(start)


def run(g, a, op):
    a.own(VX1, VX2, VX9, AG2, AG5)
    for i in (VX1, VX2, AG2, AG5):
        a.strip(i)
        a.set_hp(i, 100)        # the room's 9999 is over any maximum: whatever calculates the stats caps it
    for c in range(1, 13):
        g.poke(a.org(c) + 0x54, bytes(2))
    for box, first, last in (("wpnBox", 70, 114), ("bltBox", 64, 178), ("accBox", 129, 180)):
        for i in range(first, last + 1):
            a.set_box(box, i, STOCK)

    def do(name, *args):
        """Previewed first: the same answer, and nothing changed by it."""
        before = a.image()
        p = g.pm(op["PREVIEW_" + name], *args)
        assert a.image() == before, ("the preview changed the game", name, args, a.changed(before))
        c = g.pm(op[name], *args)
        assert p[0] == c[0] and list(p[1])[:22] == list(c[1])[:22] and p[2] == c[2], ("preview", name, args, p, c)
        if c[0] != OK:
            assert a.image() == before, ("a refused command changed the game", name, args)
        return c

    def yes(name, *args):
        code, v, msg = do(name, *args)
        assert code == OK, (name, args, code, msg)
        return v

    def no(words, name, *args):
        code, v, msg = do(name, *args)
        assert code == DENIED and words in msg, (name, args, code, msg)
        assert list(v)[:10] == list(v)[10:20] or name == "SET_PILOT", v
        return msg

    def bad(name, *args):
        code, _, msg = do(name, *args)
        assert code == BAD, (name, args, code, msg)

    # ---- weapons
    no("no weapon", "UNEQUIP_WEAPON", VX1, 0)
    v = yes("EQUIP_WEAPON", VX1, 0, R_ARM, HANDGUN)         # it hits with its ammo's 12
    assert (a.weapon(VX1, 0), a.mount(VX1, 0), a.ammo(VX1, 0)) == (HANDGUN, 0x20, 69)
    assert a.box("wpnBox", HANDGUN) == STOCK - 1 and a.box("bltBox", 69) == STOCK
    assert v[AFTER + POW] - v[POW] == 12 and (v[LOAD], v[CAP]) == (1, 3), v

    no("Another weapon", "EQUIP_WEAPON", VX1, 1, R_ARM, SWORD)
    no("cannot use", "EQUIP_WEAPON", VX1, 1, L_ARM, 78)                 # WCT02AG4: the AG-04's
    no("does not mount", "EQUIP_WEAPON", VX1, 1, L_ARM, CB85)           # right shoulder only
    no("does not mount", "EQUIP_WEAPON", VX2, 0, R_ARM, 95)             # BL24AG: its bits have the arm, its list not
    no("together", "EQUIP_WEAPON", VX1, 1, R_SHOULDER, 95)              # ... and it blocks the right arm
    a.set_box("wpnBox", SWORD, 0)
    no("in stock", "EQUIP_WEAPON", VX1, 1, L_ARM, SWORD)
    a.set_box("wpnBox", SWORD, STOCK)

    yes("EQUIP_WEAPON", VX1, 1, L_ARM, SWORD)
    assert (a.weapon(VX1, 1), a.mount(VX1, 1)) == (SWORD, 0x18)
    yes("UNEQUIP_WEAPON", VX1, 0)
    assert (a.weapon(VX1, 0), a.mount(VX1, 0), a.ammo(VX1, 0)) == (0, 0, 0)
    assert a.box("wpnBox", HANDGUN) == STOCK and a.box("bltBox", 69) == STOCK      # standard ammo is not returned
    no("both arms", "EQUIP_WEAPON", VX1, 0, R_ARM, LG100)               # the left arm is used
    yes("UNEQUIP_WEAPON", VX1, 1)
    assert yes("EQUIP_WEAPON", VX1, 0, R_ARM, LG100)[LOAD] == 2
    no("both arms", "EQUIP_WEAPON", VX1, 1, L_ARM, SWORD)

    # the launcher has a second id on the right arm; replacing gives the old weapon back
    yes("EQUIP_WEAPON", VX1, 0, R_ARM, LAUNCHER)
    assert (a.weapon(VX1, 0), a.mount(VX1, 0), a.ammo(VX1, 0)) == (LAUNCHER_R, 0x21, 119)
    assert a.box("wpnBox", LG100) == STOCK and a.box("wpnBox", LAUNCHER) == STOCK - 1
    no("right arm", "LOAD_AMMO", VX1, 0, 119)
    a.set_box("bltBox", 119, 0)
    yes("UNEQUIP_WEAPON", VX1, 0)
    assert a.box("wpnBox", LAUNCHER) == STOCK and a.box("wpnBox", LAUNCHER_R) == STOCK
    assert a.box("bltBox", 119) == 1                                    # one standard ammo always stays in stock

    # load
    yes("EQUIP_WEAPON", AG2, 0, R_ARM, SWORD)
    yes("EQUIP_WEAPON", AG2, 1, L_ARM, SWORD)
    no("too heavy", "EQUIP_WEAPON", AG2, 2, R_ALT, 105)                 # AIRD-AG2: 2, and 2 of 3 are used
    yes("EQUIP_WEAPON", AG5, 0, R_ARM, 70)
    assert yes("EQUIP_WEAPON", AG5, 1, L_ARM, 70)[CAP] == 2
    no("too heavy", "EQUIP_WEAPON", AG5, 2, R_ALT, 100)                 # BMP-AG5: 1

    # ---- ammo
    no("no weapon", "LOAD_AMMO", VX1, 2, 99)
    no("cannot be changed", "LOAD_AMMO", AG2, 0, 99)
    yes("EQUIP_WEAPON", VX1, 2, R_SHOULDER, CB85)
    assert a.ammo(VX1, 2) == 99
    no("does not fit", "LOAD_AMMO", VX1, 2, 69)
    v = yes("LOAD_AMMO", VX1, 2, 100)                                   # attack 3 -> 0
    assert v[AFTER + POW] - v[POW] == -3
    assert (a.ammo(VX1, 2), a.box("bltBox", 99), a.box("bltBox", 100)) == (100, STOCK, STOCK - 1)
    yes("LOAD_AMMO", VX1, 2, 101)
    assert (a.box("bltBox", 100), a.box("bltBox", 101)) == (STOCK, STOCK - 1)
    yes("LOAD_AMMO", VX1, 2, 99)
    assert (a.box("bltBox", 99), a.box("bltBox", 101)) == (STOCK, STOCK)
    yes("LOAD_AMMO", VX1, 2, 102)
    yes("UNEQUIP_WEAPON", VX1, 2)
    assert (a.box("bltBox", 102), a.box("wpnBox", CB85)) == (STOCK, STOCK)
    yes("EQUIP_WEAPON", VX1, 2, R_SHOULDER, CB85)
    a.set_box("bltBox", 103, 0)
    no("in stock", "LOAD_AMMO", VX1, 2, 103)

    # ---- accessories
    no("no accessory", "UNEQUIP_ACC", VX1, 0)
    v = yes("EQUIP_ACC", VX1, 0, 145)                                   # Auxiliary Armor A: armor 2
    assert v[AFTER + ARM] - v[ARM] == 2 and a.acc(VX1, 0) == 145 and a.box("accBox", 145) == STOCK - 1
    no("another slot", "EQUIP_ACC", VX1, 1, 145)
    v = yes("EQUIP_ACC", VX1, 0, 155)                                   # EF Circuit A: ether armor 2
    assert (v[AFTER + ARM] - v[ARM], v[AFTER + EARM] - v[EARM]) == (-2, 2)
    assert (a.box("accBox", 145), a.box("accBox", 155)) == (STOCK, STOCK - 1)
    yes("UNEQUIP_ACC", VX1, 0)
    assert a.acc(VX1, 0) == 0 and a.box("accBox", 155) == STOCK
    a.set_box("accBox", 145, 0)
    no("in stock", "EQUIP_ACC", VX1, 0, 145)

    # ---- pilots
    friends = g.u16(a.party + 0x28) & ~g.u16(a.party + 0x26)
    here = [c for c in (1, 3, 6, 7) if friends >> (c - 1) & 1]
    assert len(here) >= 2, ("the room's party", bin(friends))
    p, q = here[:2]
    no("no pilot", "SET_PILOT", VX1, 0)
    no("does not pilot", "SET_PILOT", VX1, 2)
    no("does not pilot", "SET_PILOT", VX1, 5)
    v = yes("SET_PILOT", VX1, p)
    assert a.pilots(p) == VX1 and v[EP] == 0 and v[AFTER + EP] > 0, v
    no("already pilots", "SET_PILOT", VX1, p)
    code, v, msg = do("SET_PILOT", VX2, p)
    assert code == DENIED and "already pilots" in msg
    yes("SET_PILOT", VX1, q)                                            # p steps down
    assert (a.pilots(p), a.pilots(q)) == (0, VX1)
    v = yes("SET_PILOT", VX1, 0)
    assert a.pilots(q) == 0 and v[AFTER + EP] == 0

    # ---- current HP above the maximum: a preview keeps it (do() checks), a change cuts it
    a.set_hp(VX1, 9999)
    v = yes("EQUIP_WEAPON", VX1, 0, R_ARM, SWORD)
    assert a.hp(VX1) == v[AFTER + HP] < 9999

    # ---- not to be changed, not owned, nonsense
    no("cannot be changed", "UNEQUIP_WEAPON", VX9, 0)
    no("cannot be changed", "SET_PILOT", VX9, p)
    no("not own", "UNEQUIP_WEAPON", VX4, 0)
    bad("UNEQUIP_WEAPON", 16, 0)
    bad("UNEQUIP_WEAPON", VX1, 3)
    bad("EQUIP_WEAPON", VX1, 0, 6, SWORD)
    bad("EQUIP_WEAPON", VX1, 0, R_ARM, 69)
    bad("LOAD_AMMO", VX1, 0, 63)
    bad("EQUIP_ACC", VX1, 0, 128)
    bad("SET_PILOT", VX1, 4)
