"""The native menu played through its own buttons and mouse (pcui.cpp PreviewPress), checked in the game's memory.

The other tests send commands past the UI; this one is about the UI: that a press reaches the right command, and
that it does one thing.  Where something asks first, or opens a list, the press before the last must change nothing.
The mouse goes by clicks: hovering changes nothing and chooses nothing, the first click on something that can be chosen
chooses it, a click on the chosen one is OK.
"""
import struct

from test_pm_chars import KOSMOS, SHION, ZIGGY, Mem, expect, restore, snapshot

ROOM = "menu"
PLC, REFRESH = 0xA8, 3
TP, ETP, SP = 0x0C, 0x10, 0x14              # plChaData: T.Pts, E.Pts, S.Pts
HP_NOW, SKILLS = 0x34, 0xA6                 # orgData
PARTY = 0x10078
PARTY_PAGE, ITEMS, ETHER, TECH, SKILL, EQUIP, AGWS, SAVES, SYSTEM = 0, 1, 2, 3, 4, 5, 6, 8, 9
PREVIEW, HEAL, MED_KIT = 102, 105, 1 << 16


def test(g):
    saved = snapshot(g)
    item_box = g.peek(g.addr("itmBox"), 144)
    more = g.peek(g.addr("SaveData") + PARTY + 0x3C, 0x14C)     # tech and skill levels
    m = Mem(g)
    try:
        for f in (points, raise_stat, improve_tech, learn_ether, learn_and_set_skill, equip, use_item, heal_party, swap,
                  hovering, mouse):
            f(g, m)
            print("   ", f.__name__, "ok", flush=True)
    finally:
        restore(g, saved)
        g.poke(g.addr("itmBox"), item_box)
        for i in range(0, len(more), 256):
            g.poke(g.addr("SaveData") + PARTY + 0x3C + i, more[i:i + 256])
        if g.pm_screen():
            refresh(g)


def pts(g, who, off): return g.s32("plChaData", (who - 1) * PLC + off)


def count(g, item): return g.u16("itmBox", 2 * (item - 1))


def refresh(g):
    """The snapshot the UI shows, after a poke."""
    assert g.pm(REFRESH)[0] == 0
    g.step(0, n=4)


def page(g, n):
    g.ui(f"page={n}")
    g.step(0, n=6)


def same(before, now, what):
    assert before == now, (what, before, now)


def game(g):
    """Everything the menu can change: the people, what they own, the party."""
    levels = [g.peek(g.addr("SaveData") + PARTY + 0x3C + i, 0xA6) for i in (0, 0xA6)]
    return snapshot(g), g.peek(g.addr("itmBox"), 144), g.peek(g.addr("moneyBox"), 8), levels


def hover(g, what, *at):
    was = game(g)
    for x, y in at:
        g.ui(f"mouse={x}/{y}")
    g.step(0, n=6)
    same(was, game(g), f"hovering {what} changed something")


def points(g, m):
    for off in (TP, ETP, SP):
        g.poke(g.addr("plChaData") + (SHION - 1) * PLC + off, struct.pack("<i", 5000))
    g.poke(g.addr("SaveData") + PARTY + 0x140 + SHION - 1, bytes([5]))      # skill level: every accessory's skill
    refresh(g)


def raise_stat(g, m):
    page(g, EQUIP)
    g.ui("alt2")                            # Equipment -> Raise stats, on HP
    was = m.org(SHION, 0), pts(g, SHION, TP)
    g.ui("ok", "up")                        # how many? two
    g.step(0, n=10)
    same(was, (m.org(SHION, 0), pts(g, SHION, TP)), "asking how many already spent")
    g.ui("ok")
    g.step(0, n=6)
    assert m.org(SHION, 0) == was[0] + 20 and pts(g, SHION, TP) < was[1], (was, m.org(SHION, 0), pts(g, SHION, TP))
    # and out of the question without buying
    was = m.org(SHION, 0), pts(g, SHION, TP)
    g.ui("ok", "back")
    g.step(0, n=6)
    same(was, (m.org(SHION, 0), pts(g, SHION, TP)), "cancelled, but bought")
    assert g.pm_screen() == 1, "Back in a question closed the menu"
    g.ui("alt2")


def improve_tech(g, m):
    level = g.addr("SaveData") + PARTY + 0x3C + (SHION - 1) * 0x20
    page(g, TECH)
    was = g.peek(level, 1)[0], pts(g, SHION, TP)
    g.ui("right")                           # to the improvements, on Level
    same(was, (g.peek(level, 1)[0], pts(g, SHION, TP)), "moving there already bought")
    g.ui("ok")
    g.step(0, n=6)
    now = g.peek(level, 1)[0], pts(g, SHION, TP)
    assert now[0] == was[0] + 1 and now[1] < was[1], (was, now)


def learn_ether(g, m):
    page(g, ETHER)
    g.ui("alt2", "right")                   # the tree; from its root to the next one
    was = pts(g, SHION, ETP)
    g.ui("ok")                              # asks
    g.step(0, n=10)
    same(was, pts(g, SHION, ETP), "asking already spent")
    g.ui("ok")
    g.step(0, n=6)
    assert pts(g, SHION, ETP) < was, (was, pts(g, SHION, ETP))
    g.ui("alt2")


def learn_and_set_skill(g, m):
    page(g, SKILL)
    g.ui("alt2")                            # Learn new ones, on the first
    was = pts(g, SHION, SP)
    g.ui("ok")
    g.step(0, n=10)
    same(was, pts(g, SHION, SP), "asking already spent")
    g.ui("ok")
    g.step(0, n=6)
    assert pts(g, SHION, SP) < was, (was, pts(g, SHION, SP))
    for i in range(3):
        m.set_org(SHION, SKILLS + 2 * i, 0)
    refresh(g)
    g.ui("alt2")                            # Set skills
    g.step(0, n=4)
    g.ui("right", "ok")
    g.step(0, n=6)
    first = m.org(SHION, SKILLS)
    assert first > 0 and m.org(SHION, SKILLS + 2) == 0, (first, m.org(SHION, SKILLS + 2))
    g.ui("ok")                              # the same again takes it out
    g.step(0, n=6)
    assert m.org(SHION, SKILLS) == 0


def equip(g, m):
    page(g, EQUIP)
    g.ui("down")                            # Weapon -> Accessory 1 (Shion has no ammunition)
    was = [m.acc(SHION, i) for i in range(3)]
    g.ui("ok")                              # opens what fits
    g.step(0, n=10)
    same(was, [m.acc(SHION, i) for i in range(3)], "opening the list already changed it")
    g.ui("back")
    g.step(0, n=6)
    same(was, [m.acc(SHION, i) for i in range(3)], "back out of the list")
    assert g.pm_screen() == 1, "Back in the list closed the menu"
    g.ui("ok", "down", "ok")                # the first piece under "Take it off"
    g.step(0, n=6)
    now = [m.acc(SHION, i) for i in range(3)]
    assert now[0] != was[0] and now[0] and now[1:] == was[1:], (was, now)


def use_item(g, m):
    m.set_org(SHION, HP_NOW, 10)
    refresh(g)
    page(g, ITEMS)
    was = count(g, 1), m.org(SHION, HP_NOW)
    g.ui("ok")                              # Med Kit: on whom?
    g.step(0, n=10)
    same(was, (count(g, 1), m.org(SHION, HP_NOW)), "choosing the item already used it")
    g.ui("ok")
    g.step(0, n=6)
    now = count(g, 1), m.org(SHION, HP_NOW)
    assert now[0] == was[0] - 1 and now[1] > was[1], (was, now)
    g.ui("back")


def heal_party(g, m):
    ids = [who for who in range(1, 8) if who != 4]
    most = {who: g.pm(PREVIEW, MED_KIT, who)[1] for who in ids}      # caps the records; only to have them settled
    assert most
    for who in ids:
        m.set_org(who, HP_NOW, 20)
    refresh(g)
    page(g, PARTY_PAGE)
    was = count(g, 1), count(g, 2), [m.org(who, HP_NOW) for who in ids]
    g.ui("alt2")                            # plans, and asks
    g.step(0, n=12)
    same(was, (count(g, 1), count(g, 2), [m.org(who, HP_NOW) for who in ids]), "planning already healed")
    g.ui("ok")
    g.step(0, n=8)
    now = [m.org(who, HP_NOW) for who in ids]
    assert all(b > a for a, b in zip(was[2], now)), (was, now)
    items = [count(g, i) for i in (1, 2, 3, 4)]
    assert sum(items) < 4 * 99, items
    code, _, msg = g.pm(HEAL, 1)            # nothing left to do
    assert code == 1 and "Nobody" in msg, (code, msg)


def swap(g, m):
    line = m.slots()
    page(g, PARTY_PAGE)
    g.ui("left", "left", "left", "up", "up")        # wherever it was: the battle line, on its first card
    assert line[1][0] == KOSMOS, line
    hover(g, "the cards", (960, 400), (640, 900), (1580, 840), (960, 400))
    g.ui("click")                                    # chooses the second card
    g.step(0, n=6)
    same(line, m.slots(), "choosing somebody already moved him")
    g.ui("click")                                    # picks her up
    g.step(0, n=6)
    same(line, m.slots(), "picking somebody up already moved him")
    hover(g, "the cards, somebody in hand", (353, 400), (1580, 930), (640, 900))
    g.ui("click")                                    # puts her down on the second of the reserve
    g.step(0, n=8)
    now = m.slots()
    assert now[1] == (ZIGGY, line[1][1]) and now[0] == line[0], (line, now)


def hovering(g, m):
    """All over the pages with the mouse, and OK still goes to what was chosen, not to what the mouse is on."""
    for n in (PARTY_PAGE, ITEMS, ETHER, TECH, SKILL, EQUIP, AGWS, SAVES, SYSTEM):
        page(g, n)
        hover(g, f"page {n}", *((x, y) for y in (67, 146, 300, 500, 700, 900, 1030) for x in (160, 450, 1000, 1600)))
    m.set_org(SHION, HP_NOW, 10)
    refresh(g)
    page(g, ITEMS)
    was = count(g, 1), count(g, 2), m.org(SHION, HP_NOW)
    g.ui("mouse=400/281", "ok")                      # over Med Kit S; the Med Kit above it is chosen
    g.step(0, n=8)
    g.ui("mouse=1560/470", "ok")                     # over KOS-MOS; Shion is chosen
    g.step(0, n=8)
    now = count(g, 1), count(g, 2), m.org(SHION, HP_NOW)
    assert now[0] == was[0] - 1 and now[1] == was[1] and now[2] > was[2], (was, now)
    g.ui("back")


def mouse(g, m):
    m.set_org(SHION, HP_NOW, 10)
    refresh(g)
    page(g, PARTY_PAGE)
    g.ui("mouse=213/67", "click")                    # the Items tab: at once
    g.step(0, n=8)
    was = count(g, 2), m.org(SHION, HP_NOW)
    g.ui("mouse=400/281", "click")                   # Med Kit S: chosen
    g.step(0, n=8)
    same(was, (count(g, 2), m.org(SHION, HP_NOW)), "clicking the item already used it")
    g.ui("mouse=1100/470", "click")                  # Shion: what it would do for her
    g.step(0, n=8)
    same(was, (count(g, 2), m.org(SHION, HP_NOW)), "one click on somebody already used it on her")
    g.ui("click")
    g.step(0, n=8)
    now = count(g, 2), m.org(SHION, HP_NOW)
    assert now[0] == was[0] - 1 and now[1] > was[1], (was, now)
    g.ui("back", "back")
    assert g.until(lambda g: g.pm_screen() == 0, limit=200), "Back did not close the menu"
