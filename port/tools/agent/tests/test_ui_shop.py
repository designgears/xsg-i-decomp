"""The shop played through its own buttons (page_shop.cpp), checked in the game's memory: what test_pm_shop.py, which
sends the commands itself, does not see.  Rooms: shop17 (repairs), shop7 (buying for somebody).
"""
import struct

REFRESH = 3                                 # PM_CORE_REFRESH
SHION, ORG = 3, 0x180
FHP, WPN, AMMO, ACC = 0x34, 0x58, 0x5A, 0x64
PARTY, FLAGS, STOLEN = 0x10078, 0x74, 0x3F9


def refresh(g):
    assert g.pm(REFRESH)[0] == 0
    g.step(0, n=4)


def money(g): return struct.unpack("<q", g.peek(g.addr("moneyBox"), 8))[0]


def set_money(g, n): g.poke(g.addr("moneyBox"), struct.pack("<q", n))


def fhp(g, unit): return g.s16(g.addr("orgData") + (unit - 1) * ORG + FHP)


def boxes(g): return {n: g.peek(g.addr(n), 0x1FE) for n in ("wpnBox", "bltBox", "accBox")}


def changed(a, b):
    """What a purchase or an exchange did to the bag: {(box, id): difference}"""
    out = {}
    for n in a:
        x, y = struct.unpack("<255H", a[n]), struct.unpack("<255H", b[n])
        out.update({(n, i + 1): q - p for i, (p, q) in enumerate(zip(x, y)) if p != q})
    return out


def repair_all(g, shot=None):
    """Two damaged machines, one press: both are whole and both are paid."""
    mask = struct.unpack("<H", g.peek(g.addr("SaveData") + PARTY + 0x2A, 2))[0]
    units = [17 + i for i in range(15) if mask >> i & 1]
    assert len(units) >= 2, units
    for u in units[:2]:
        g.poke(g.addr("orgData") + (u - 1) * ORG + FHP, struct.pack("<h", 7))
    set_money(g, 1000)
    refresh(g)
    g.ui("next", "next")                    # Buy, Sell, Tune
    g.step(0, n=6)
    g.ui("nextsub", "nextsub")              # Frames, Generators, Repairs
    g.step(0, n=6)
    if shot:
        g.shot(shot + "repairs.png")
    g.ui("alt")
    g.step(0, n=10)
    assert money(g) == 1000 and fhp(g, units[0]) == 7, "it paid without asking"
    if shot:
        g.shot(shot + "repair_ask.png")
    g.ui("ok")
    g.step(0, n=20)
    if shot:
        g.shot(shot + "repaired.png")
    assert all(fhp(g, u) > 7 for u in units[:2]), [fhp(g, u) for u in units]
    assert money(g) == 800, money(g)
    g.ui("prev", "prev")
    g.step(0, n=6)


def wear(g, kind, shot=None):
    """Buys the first thing of a kind (how often `nextsub`) and puts it on, in one go."""
    set_money(g, 900000)
    refresh(g)
    g.ui(*["nextsub"] * kind)
    g.step(0, n=6)
    org = g.peek(g.addr("orgData"), ORG * 32)
    bag, cash = boxes(g), money(g)
    g.ui("alt")                             # over to who can use it
    g.step(0, n=10)
    if shot:
        g.shot(shot + f"wear{kind}.png")
    g.ui("ok")
    g.step(0, n=10)
    assert money(g) == cash and boxes(g) == bag, "it bought without asking"
    if shot:
        g.shot(shot + f"wear{kind}_ask.png")
    g.ui("ok")
    g.step(0, n=20)
    if shot:
        g.shot(shot + f"wear{kind}_done.png")
    now = g.peek(g.addr("orgData"), ORG * 32)
    who = sorted({i // ORG + 1 for i in range(len(org)) if org[i] != now[i]})
    diff = changed(bag, boxes(g))
    g.ui("back")
    g.step(0, n=6)
    g.ui(*["prevsub"] * kind)
    g.step(0, n=6)
    return who, diff, cash - money(g)


def buy_and_equip(g, kind, shot=None):
    """Nothing of it in the bag: one press asks, the second buys one and puts it on; the old one goes into the bag."""
    box, first = {1: ("wpnBox", 20), 2: ("accBox", 40), 3: ("bltBox", 60)}[kind]
    thing = struct.unpack("<H", g.peek(g.addr("ShopData") + first * 2, 2))[0]
    g.poke(g.addr(box) + (thing - 1) * 2, bytes(2))
    who, diff, paid = wear(g, kind, shot)
    assert len(who) == 1 and paid > 0, (who, diff, paid)
    assert (box, thing) not in diff, ("the new one is still in the bag", diff)
    assert all(n == box and d == 1 for (n, _), d in diff.items()) and len(diff) <= 1, diff


def test(g, shot=None):
    regions = [(g.addr("orgData"), ORG * 32), (g.addr("moneyBox"), 8)] + [(g.addr(n), 0x1FE) for n in ("wpnBox", "bltBox", "accBox")]
    before = [(a, g.peek(a, n)) for a, n in regions]
    try:
        stock = struct.unpack("<184H", g.peek(g.addr("ShopData"), 0x170))
        if stock[140]:                      # frames: there is a tuning counter
            repair_all(g, shot)
            print("    repair_all ok", flush=True)
        for kind in (1, 2, 3):
            if stock[kind * 20] and not any(stock[80:140]):
                buy_and_equip(g, kind, shot)
                print("    buy_and_equip", kind, "ok", flush=True)
    finally:
        for a, b in before:
            g.poke(a, b)
        refresh(g)
