"""The U.M.N. page of the native menu (port/runtime/pcmenu/pm_umn.c): every op, done and refused.

The save's mail box, plug-ins, story flags and money are poked to known values and put back at the end.
Mail numbers, costs and rewards are the disc's; the rules: port/docs/spec/umn.md.
"""
import os
import re
import struct

ROOM = "menu"

PM = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "..", "runtime", "pcmenu")
OK, DENIED, BAD = 0, 1, 2

FLAGS, FRIENDS = 0x74, 0x10078 + 0x26              # SaveData: the story's bits; {out_friend_mask, friend_mask}
BOX, DISCOUNT, PLUGINS, DATA = 0x1025C, 0x102DC, 0x102E2, 0x10304
RECEIVED, READ, TALKED, MINE, SAVED = 1, 2, 4, 8, 0x80
DATABASE, SIMULATOR = 2, 8                          # plug-in bits; bit 0 is mail
EVS_POINT = 0x400000                                # GameLoopState.flags
SHION, KOSMOS = 3, 2
MED_KIT_S = 2


def ops():
    page = re.search(r"PM_PAGE_CORE = 0, (.*?)PM_PAGE_COUNT", open(os.path.join(PM, "pm.h")).read(), re.S).group(1)
    n = re.findall(r"PM_PAGE_\w+", page).index("PM_PAGE_UMN") + 1
    src = open(os.path.join(PM, "pm_umn.h")).read()
    return {k: n * 100 + int(v) for k, v in re.findall(r"PM_UMN_(\w+) = PM_OP\(PM_PAGE_UMN, (\d+)\)", src)}


OP = ops()


class Mem:
    def __init__(self, g):
        self.g, self.save = g, g.addr("SaveData")

    def image(self):
        g = self.g
        return [(a, g.peek(a, n)) for a, n in ((self.save + FLAGS, 64), (self.save + FRIENDS, 4), (self.save + BOX, 168),
                                               (self.save + DATA, 256), (g.addr("moneyBox"), 8), (g.addr("itmBox"), 0x90),
                                               (g.addr("wpnBox"), 0xE4), (g.addr("plChaData") + (KOSMOS - 1) * 0xA8, 0xA8),
                                               (g.addr("GameLoopState") + 0x10, 4))]

    def restore(self, image):
        for a, b in image:
            self.g.poke(a, b)

    def scenario(self, n):
        """What MenuScenarioNoGet() answers: the highest story bit set."""
        b = bytearray(64)
        if n:
            b[n // 8] |= 1 << n % 8
        self.g.poke(self.save + FLAGS, bytes(b))

    def story(self, bit, on=True):
        a = self.save + FLAGS + bit // 8
        v = self.g.u8(a)
        self.g.poke(a, bytes([v | 1 << bit % 8 if on else v & ~(1 << bit % 8)]))

    def box(self, *ids):
        """These mails, received and unread, oldest first."""
        self.g.poke(self.save + BOX, bytes(ids) + b"\xff" * (128 - len(ids)))
        d = bytearray(256)
        for i in ids:
            d[i * 2] = RECEIVED
        self.g.poke(self.save + DATA, bytes(d))

    def ids(self):
        b = self.g.peek(self.save + BOX, 128)
        return list(b[:b.index(0xFF)])

    def data(self, i): return tuple(self.g.peek(self.save + DATA + i * 2, 2))
    def discount(self): return list(self.g.peek(self.save + DISCOUNT, 5))
    def plugins(self): return self.g.u16(self.save + PLUGINS)
    def set_plugins(self, v): self.g.poke(self.save + PLUGINS, struct.pack("<H", v))
    def money(self): return self.g.u32("moneyBox")
    def set_money(self, v): self.g.poke(self.g.addr("moneyBox"), struct.pack("<q", v))
    def items(self, i): return self.g.u16("itmBox", 2 * (i - 1))
    def set_items(self, i, n): self.g.poke(self.g.addr("itmBox") + 2 * (i - 1), struct.pack("<H", n))
    def kosmos(self): return self.g.peek(self.g.addr("plChaData") + (KOSMOS - 1) * 0xA8, 0xA8)

    def evs(self, on):
        a = self.g.addr("GameLoopState") + 0x10
        v = self.g.u32(a)
        self.g.poke(a, struct.pack("<I", v | EVS_POINT if on else v & ~EVS_POINT))


def run(g, want, op, *args):
    code, vals, msg = g.pm(OP[op], *args)
    vals = list(vals)
    assert code == want, (op, args, code, vals, msg)
    if want != OK:
        assert msg and not any(vals), (op, args, vals, msg)
    return vals


def refused(g, m, want, op, *args):
    was = m.image()
    run(g, want, op, *args)
    assert m.image() == was, f"{op}{args} changed the game"


def leave(g):
    v = run(g, OK, "BACK")
    assert v[:2] == [0, -1], v


def check_read_reply(g, m):
    m.scenario(20)
    m.box(1, 2, 3)
    refused(g, m, DENIED, "PEEK", 2)                # not read yet
    refused(g, m, BAD, "PEEK", 77)
    assert run(g, OK, "READ", 2)[:3] == [1, 0, 0] and m.data(2) == (RECEIVED | READ, 0)
    assert run(g, OK, "READ", 2)[0] == 0, "the second time is not the first"
    refused(g, m, BAD, "READ", 77)                  # not in the box
    refused(g, m, BAD, "READ", 200)
    refused(g, m, BAD, "REPLY", 1, 0)               # not the open one
    refused(g, m, BAD, "REPLY", 2, 2)               # it has two answers
    money = m.money()
    m.box(1, 2)
    v = run(g, OK, "REPLY", 2, 1)                   # "Hey!"
    assert v[0] == 4 and m.ids() == [1, 2, 4] and m.data(4) == (RECEIVED | MINE, 0)
    assert m.data(2)[0] & 0x30 == 0x20 and m.money() == money
    refused(g, m, DENIED, "REPLY", 2, 0)
    refused(g, m, DENIED, "PEEK", 2)                # a mail is open
    leave(g)
    run(g, OK, "READ", 1)
    refused(g, m, BAD, "REPLY", 1, 0)
    leave(g)
    refused(g, m, OK, "PEEK", 1)                    # it has been read: its text again, and nothing changes


def check_investment(g, m):
    m.box(12)                                       # 500 G, before scenario 29
    m.scenario(28)
    m.set_money(499)
    run(g, OK, "READ", 12)
    refused(g, m, DENIED, "REPLY", 12, 0)
    m.set_money(500)
    m.scenario(29)
    refused(g, m, DENIED, "REPLY", 12, 0)           # too late
    m.scenario(28)
    v = run(g, OK, "REPLY", 12, 2)
    assert v[:2] == [15, 0] and m.money() == 0 and m.ids() == [12, 15] and m.data(12)[0] & 0x30 == 0x30
    leave(g)


def check_dividend(g, m):
    m.box(18, 39)                                   # 5 Med Kit S, not saved by itself; 6000 G, saved by itself
    was, n = m.discount(), 10
    m.set_items(MED_KIT_S, n)
    v = run(g, OK, "READ", 18)
    now = m.discount()
    assert v[0] == 1 and v[6] == 1 and now[0] == was[0] + 1 and now[1:] == was[1:]
    assert m.data(18) == (RECEIVED | READ, 4) and m.items(MED_KIT_S) == n
    run(g, OK, "READ", 18)
    assert m.discount() == now, "the discount grows once"
    assert run(g, OK, "SAVE_FILE", 18)[:3] == [2, 1 << 16 | MED_KIT_S, 5]
    assert m.items(MED_KIT_S) == n + 5 and m.data(18)[1] == SAVED | 4
    refused(g, m, DENIED, "SAVE_FILE", 18)
    refused(g, m, BAD, "SAVE_FILE", 12)
    leave(g)

    m.box(18)                                       # unread, and one short of the most
    m.set_items(MED_KIT_S, 98)
    v = run(g, OK, "SAVE_FILE", 18)
    assert v[2] == 1 and m.items(MED_KIT_S) == 99, (v, m.items(MED_KIT_S))
    assert m.data(18) == (RECEIVED, SAVED | 4), m.data(18)

    m.box(39, 1)
    m.set_money(1000)                               # the room starts with the most there can be
    money = m.money()
    assert run(g, OK, "READ", 39)[:2] == [1, 1] and m.money() == money + 6000 and m.data(39)[1] & SAVED
    refused(g, m, DENIED, "SAVE_FILE", 39)
    leave(g)
    refused(g, m, DENIED, "SAVE_FILE", 1)           # nothing attached


def check_tech(g, m):
    m.box(70)
    v = run(g, OK, "READ", 70)
    assert v[2:5] == [2, 57, 58], v
    for i in (57, 58):
        assert struct.pack("<H", i) in m.kosmos(), f"KOS-MOS has not learned {i}"
    leave(g)


def check_talk(g, m):
    m.scenario(300)
    m.box(1, 6, 29)
    run(g, OK, "READ", 29)
    refused(g, m, DENIED, "READ", 1)                # she has something to say first
    assert run(g, OK, "BACK")[:2] == [1, 30] and m.ids() == [1, 6, 29, 30]
    assert m.data(29)[0] & TALKED and m.data(30) == (RECEIVED, 0)
    run(g, OK, "TALK_END")
    leave(g)

    run(g, OK, "READ", 30)                          # has to be answered
    refused(g, m, DENIED, "BACK")
    refused(g, m, DENIED, "READ", 1)
    assert run(g, OK, "REPLY", 30, 0)[0] == 31
    leave(g)

    m.scenario(20)
    run(g, OK, "READ", 6)
    refused(g, m, DENIED, "REPLY", 6, 0)            # after the talk
    assert run(g, OK, "BACK")[:2] == [1, -1]
    assert run(g, OK, "REPLY", 6, 0)[0] == 7
    leave(g)


def check_database(g, m):
    word, bit = 9004, 10                            # "A.G.W.S.", and the story bit that finds it
    m.box(9)
    m.scenario(20)
    m.set_plugins(1)
    refused(g, m, DENIED, "KEYWORD", word)          # no plug-in
    assert run(g, OK, "READ", 9)[:2] == [1, 1] and m.plugins() == 1 | DATABASE
    refused(g, m, DENIED, "KEYWORD", word)          # not found yet
    m.story(bit)
    refused(g, m, DENIED, "KEYWORD", word)          # the talk about mail 9
    assert run(g, OK, "BACK")[0] == 1
    run(g, OK, "KEYWORD", word)
    refused(g, m, BAD, "KEYWORD", 8999)
    leave(g)


def check_lock(g, m):
    m.box(1)
    for n in (1, 144, 152):
        m.scenario(n)
        refused(g, m, DENIED, "READ", 1)
    m.scenario(153)
    run(g, OK, "READ", 1)
    leave(g)
    out, friends = g.u16(m.save + FRIENDS), g.u16(m.save + FRIENDS + 2)
    bit = 1 << SHION - 1
    assert friends & bit and not out & bit, "Shion is not in the party of this room"
    g.poke(m.save + FRIENDS, struct.pack("<H", out | bit))
    refused(g, m, DENIED, "READ", 1)
    g.poke(m.save + FRIENDS, struct.pack("<H", out))


def check_areas(g, m):
    m.scenario(115)
    m.evs(True)
    m.set_plugins(1 | DATABASE)
    refused(g, m, DENIED, "SIMULATE", 0)
    m.set_plugins(1 | SIMULATOR)
    refused(g, m, BAD, "SIMULATE", 3)               # three are open
    refused(g, m, BAD, "SIMULATE", 7)
    m.evs(False)
    refused(g, m, DENIED, "SIMULATE", 0)
    assert g.u32("UmnSimulationNo") == 0


def test(g):
    m = Mem(g)
    assert sorted(OP) == sorted(["READ", "BACK", "REPLY", "SAVE_FILE", "KEYWORD", "SIMULATE", "TALK_END", "PEEK"]), OP
    was = m.image()
    try:
        for check in (check_read_reply, check_investment, check_dividend, check_tech, check_talk, check_database,
                      check_lock, check_areas):
            m.restore(was)
            m.scenario(20)                          # the room's own state (1) has the U.M.N. locked by the story
            check(g, m)
    finally:
        m.restore(was)


def test_area(g):
    """Run it last and on its own: the core loop has to close the menu, and the game goes to the area."""
    m = Mem(g)
    m.scenario(115)
    m.set_plugins(1 | SIMULATOR)
    m.evs(True)
    assert run(g, OK, "SIMULATE", 2)[0] == 0x10333
