"""The native menu's shop commands (port/runtime/pcmenu/pm_shop.c), against the game's memory.

Runs in shop 3 (A.G.W.S. weapons, accessories, a frame and a generator; the room gives the party the VX-10000 and
the AG-02).  Buying an A.G.W.S. is tested only when the open shop sells one: 15..18.
"""
import os
import re
import struct

ROOM = "shop3"
PCMENU = os.path.join(os.path.dirname(__file__), "..", "..", "..", "runtime", "pcmenu")
OK, DENIED, BAD = 0, 1, 2
WEAPON, AMMO, ACC, AGWS, FRAME, ENGINE = 3, 4, 5, 7, 11, 12
CAN, FITS, SLOT, OLD, COUNT, NOW, WITH = 0, 1, 2, 3, 4, 5, 14
MONEY_MAX = 999999999


def ops():
    pages = re.search(r"enum \{ (PM_PAGE_CORE = 0,.*?)\};", open(os.path.join(PCMENU, "pm.h"), encoding="utf-8").read(), re.S)[1]
    pages = re.findall(r"PM_PAGE_\w+", pages)
    src = open(os.path.join(PCMENU, "pm_shop.h"), encoding="utf-8").read()
    return {n: pages.index(p) * 100 + int(i) for n, p, i in re.findall(r"(PM_SHOP_\w+) = PM_OP\((\w+), (\d+)\)", src)}


def pack(cat, i):
    return cat << 16 | i


def test(g):
    op = ops()
    BUY, SELL, TUNE, REPAIR, PREVIEW = (op["PM_SHOP_" + n] for n in ("BUY", "SELL", "TUNE", "REPAIR", "PREVIEW"))
    box = {1: g.addr("itmBox"), WEAPON: g.addr("wpnBox"), AMMO: g.addr("bltBox"), ACC: g.addr("accBox")}
    money_at, org, save = g.addr("moneyBox"), g.addr("orgData"), g.addr("SaveData")
    party = save + 0x10078
    regions = [(a, 0x1FE) for a in box.values()] + [(money_at, 8), (org, 0x180 * 32), (party, 0x188), (save + 0x102DC, 5)]
    before = [g.peek(a, n) for a, n in regions]

    def state():
        return [g.peek(a, n) for a, n in regions]

    def refused(want, *cmd):
        s = state()
        code, _, msg = g.pm(*cmd)
        assert code == want, (cmd, code, msg)
        assert msg, cmd
        assert state() == s, (cmd, "changed memory")

    def set_money(n):
        g.poke(money_at, struct.pack("<q", n))

    def money():
        return struct.unpack("<q", g.peek(money_at, 8))[0]

    def own(cat, i, n=None):
        a = box[cat] + (i - 1) * 2
        if n is not None:
            g.poke(a, struct.pack("<H", n))
        return g.u16(a)

    def unit(i):
        return org + (i - 1) * 0x180

    stock = struct.unpack("<184H", g.peek(g.addr("ShopData"), 0x170))     # as shopdata.bin has it
    char_wpn, char_acc, agws_wpn, frames, engines, agws = (
        [i for i in stock[a:b] if i] for a, b in ((20, 40), (40, 60), (80, 100), (140, 160), (160, 180), (180, 184)))

    try:
        # ---- buy
        assert agws_wpn or char_wpn, "this test needs a shop with weapons"
        wpn = (agws_wpn or char_wpn)[0]
        thing = pack(WEAPON, wpn)
        own(WEAPON, wpn, 3)
        set_money(1000000)
        code, val, msg = g.pm(BUY, thing, 1)
        assert code == OK, msg
        price = val[1]
        assert price > 0 and money() == val[0] == 1000000 - price
        assert own(WEAPON, wpn) == val[2] == 4
        code, val, msg = g.pm(BUY, thing, 5)                # several in one command
        assert code == OK, msg
        assert val[1] == price * 5 and money() == 1000000 - price * 6 and own(WEAPON, wpn) == 9
        set_money(price * 2)
        code, val, msg = g.pm(BUY, thing, 2)                # to the last G
        assert code == OK and money() == 0, msg
        set_money(price * 3 - 1)
        refused(DENIED, BUY, thing, 3)
        set_money(1000000)
        own(WEAPON, wpn, 98)
        refused(DENIED, BUY, thing, 2)
        own(WEAPON, wpn, 99)
        refused(DENIED, BUY, thing, 1)
        refused(BAD, BUY, thing, 0)
        refused(BAD, BUY, thing, 100)
        refused(BAD, BUY, pack(WEAPON, 69), 1)              # the M.W.S.: no shop has it

        # ---- sell
        own(WEAPON, wpn, 5)
        set_money(100)
        code, val, msg = g.pm(SELL, thing, 2)
        assert code == OK, msg
        assert val[1] > 0 and val[1] % 2 == 0 and money() == val[0] == 100 + val[1] and own(WEAPON, wpn) == val[2] == 3
        each = val[1] // 2
        assert each >= price // 2, "half of the undiscounted price"
        refused(DENIED, SELL, thing, 4)
        set_money(MONEY_MAX - 1)                            # the rest is lost, as on the PS2
        code, val, msg = g.pm(SELL, thing, 3)
        assert code == OK and money() == MONEY_MAX and val[1] == 1 and own(WEAPON, wpn) == 0, msg
        refused(DENIED, SELL, thing, 1)
        own(AMMO, 48, 2)                                    # RK280: the shops sell it and never take it
        refused(DENIED, SELL, pack(AMMO, 48), 1)
        own(1, 1, 2)
        refused(BAD, SELL, pack(1, 1), 0)

        # ---- preview: nothing changes
        def preview(*cmd):
            s = state()
            code, val, msg = g.pm(PREVIEW, *cmd)
            assert code == OK, (cmd, msg)
            assert state() == s, (cmd, "changed memory")
            return val

        g.poke(unit(3) + 0x64, bytes(6))                    # Shion without accessories
        v = preview(pack(ACC, 2), 3, 0)                     # Metal Wear: VIT +8
        assert v[CAN] == v[FITS] == 1 and v[SLOT] == v[OLD] == 0 and v[COUNT] == 9, v
        assert v[WITH + 3] == v[NOW + 3] + 8, v
        g.poke(unit(3) + 0x64, struct.pack("<3h", 1, 3, 4)) # all three slots taken: the best is where the stats gain most
        gains = [sum(v[WITH:WITH + 9]) - sum(v[NOW:NOW + 9]) if v[FITS] else -9999
                 for v in (preview(pack(ACC, 2), 3, s) for s in range(3))]
        v = preview(pack(ACC, 2), 3, -1)
        assert v[FITS] == (max(gains) > -9999) and (not v[FITS] or gains[v[SLOT]] == max(gains)), (gains, v)
        # Guard Pendant (77) and Spirit Pendant (78) carry a skill each; Metal Wear (2) none
        g.poke(unit(3) + 0x64, struct.pack("<3h", 78, 0, 0))
        assert g.pm(PREVIEW, pack(ACC, 2), 3, 1)[2] == "\n"
        gains, loses = g.pm(PREVIEW, pack(ACC, 77), 3, 0)[2].split("\n")
        assert gains and loses and gains != loses, (gains, loses)
        assert g.pm(PREVIEW, pack(ACC, 77), 3, 1)[2] == gains + "\n"
        g.poke(unit(3) + 0x64, struct.pack("<3h", 78, 2, 78))   # not over a skill while there is another slot
        assert preview(pack(ACC, 77), 3, -1)[SLOT] == 1
        v = preview(pack(ACC, 145), 3, 0)                   # an A.G.W.S. part
        assert v[CAN] == v[FITS] == 0 and v[NOW:NOW + 9] == v[WITH:WITH + 9], v
        v = preview(pack(ACC, 145), 17, -1)
        assert v[CAN] == 1 and v[COUNT] == 6, v
        if v[FITS]:
            assert v[WITH + 2] >= v[NOW + 2], v
        v = preview(pack(WEAPON, 72), 17, -1)               # SWD21AG
        assert v[CAN] == 1, v
        v = preview(pack(WEAPON, 2), 3, -1)                 # Navy Gloves are chaos'
        assert v[CAN] == 0, v
        g.poke(unit(17) + 0x58, struct.pack("<h", 1))       # the frame it starts with
        v = preview(pack(FRAME, 2), 0, 0)
        assert v[CAN] == v[FITS] == 1 and v[OLD] == pack(FRAME, 1), v
        assert v[WITH] == v[NOW] + 380 and v[WITH + 2] == v[NOW + 2] + 14, v
        # full FHP and a smaller frame: calcTotalParaMenu lowers them to the new maximum, a preview must not
        g.poke(unit(17) + 0x58, struct.pack("<h", 2))
        g.poke(unit(17) + 0x34, struct.pack("<h", v[WITH]))
        v = preview(pack(FRAME, 1), 0, 0)
        assert v[WITH] == v[NOW] - 380 and g.s16(unit(17) + 0x34) == v[NOW], v
        refused(BAD, PREVIEW, pack(1, 1), 3, 0)
        refused(BAD, PREVIEW, thing, 4, 0)
        refused(BAD, PREVIEW, thing, 17, 3)

        # ---- tuning
        if frames:
            for ids, cat, at in ((frames, FRAME, 0x58), (engines, ENGINE, 0x56)):
                for i in ids:
                    set_money(1000000)
                    code, val, msg = g.pm(TUNE, pack(cat, i))
                    assert code == OK, msg
                    assert val[1] > 0 and money() == val[0] == 1000000 - val[1], val
                    assert g.s16(unit(val[3]) + at) == i, val
                    set_money(val[1] - 1)
                    refused(DENIED, TUNE, pack(cat, i))
            refused(BAD, TUNE, pack(FRAME, 40))

            g.poke(unit(17) + 0x34, struct.pack("<h", 1))
            set_money(99)
            refused(DENIED, REPAIR, 17)
            set_money(150)
            code, val, msg = g.pm(REPAIR, 17)
            assert code == OK, msg
            assert money() == val[0] == 50 and g.s16(unit(17) + 0x34) == val[1] > 1, val
            set_money(1000)
            refused(DENIED, REPAIR, 17)                     # full now
            refused(DENIED, REPAIR, 32)                     # not owned
            refused(BAD, REPAIR, 3)
        else:
            refused(DENIED, TUNE, pack(FRAME, 2))
            refused(DENIED, REPAIR, 17)

        # ---- an A.G.W.S. joins the party and leaves the shop
        for i in agws:
            mask = struct.unpack("<H", g.peek(party + 0x2A, 2))[0]
            set_money(0)
            refused(DENIED, BUY, pack(AGWS, i), 1)
            set_money(1000000)
            refused(BAD, BUY, pack(AGWS, i), 2)
            code, val, msg = g.pm(BUY, pack(AGWS, i), 1)
            assert code == OK, msg
            assert money() == 1000000 - val[1], val
            now = struct.unpack("<H", g.peek(party + 0x2A, 2))[0]
            assert now == mask | 1 << (i - 17), (hex(mask), hex(now))
            refused(BAD, BUY, pack(AGWS, i), 1)

        assert g.pm(op["PM_SHOP_BUY"] - 1)[0] == BAD        # no such op
    finally:
        for (a, _), b in zip(regions, before):
            g.poke(a, b)
