"""The Items page of the native menu (port/runtime/pcmenu/pm_items.c), command by command.

test(g) leaves the game as it found it.  test_minigame(g) does not: the menu closes and a mini-game starts.
"""
import os
import re
import struct

ROOM = "menu"   # gives everyone, A.G.W.S. 17 and 24, and every item, but no key items

HERE = os.path.dirname(os.path.abspath(__file__))
PCMENU = os.path.join(HERE, "..", "..", "..", "runtime", "pcmenu")


def _ops():
    pages = re.search(r"enum \{ PM_PAGE_CORE = 0,(.*?)PM_PAGE_COUNT", open(os.path.join(PCMENU, "pm.h"), encoding="utf-8").read(), re.S)[1]
    page = [p.strip() for p in pages.split(",")].index("PM_PAGE_ITEMS") + 1
    src = open(os.path.join(PCMENU, "pm_items.h"), encoding="utf-8").read()
    return {m[1]: page * 100 + int(m[2]) for m in re.finditer(r"PM_ITEMS_(\w+) = PM_OP\(PM_PAGE_ITEMS, (\d+)\)", src)}


OP = _ops()
OK, DENIED, BAD = 0, 1, 2
ITEM, KEY = 1 << 16, 2 << 16
CHAOS, KOSMOS, SHION = 1, 2, 3
MED_KIT, MED_KIT_MAX, ETHER_PACK, REJUVENATOR, REVIVE, BIO_SPHERE, FRAME_REPAIR = 1, 4, 5, 9, 10, 36, 37
SCRAP_IRON, SKILL_UPGRADE, TECH_A, ETHER_A, SKILL_A = 39, 41, 42, 45, 48
SAVE_POINT, EVS_POINT = 0x20000000, 0x00400000
PARTY_DATA, SORTS = 0x10078, 0x10254    # in SaveData


class Mem:
    def __init__(self, g):
        self.g = g

    def put16(self, sym, off, v):
        self.g.poke(self.g.addr(sym) + off, struct.pack("<H", v))

    def put32(self, sym, off, v):
        self.g.poke(self.g.addr(sym) + off, struct.pack("<I", v & 0xffffffff))

    def count(self, item): return self.g.u16("itmBox", (item - 1) * 2)
    def set_count(self, item, n): self.put16("itmBox", (item - 1) * 2, n)
    def key(self, item, n): self.put16("evtBox", (item - 1) * 2, n)
    def hp(self, who): return self.g.s16("orgData", (who - 1) * 0x180 + 0x34)
    def ep(self, who): return self.g.s16("orgData", (who - 1) * 0x180 + 0x36)
    def set_hp(self, who, v): self.put16("orgData", (who - 1) * 0x180 + 0x34, v)
    def set_ep(self, who, v): self.put16("orgData", (who - 1) * 0x180 + 0x36, v)
    def points(self, who, off): return self.g.s32("plChaData", (who - 1) * 0xA8 + off)
    def set_points(self, who, off, v): self.put32("plChaData", (who - 1) * 0xA8 + off, v)
    def skill_level(self, who): return self.g.u8("SaveData", PARTY_DATA + 0x13F + who)
    def set_skill_level(self, who, v): self.g.poke(self.g.addr("SaveData") + PARTY_DATA + 0x13F + who, bytes([v]))

    def at(self, bits):
        f = self.g.u32("GameLoopState", 0x10) & ~(SAVE_POINT | EVS_POINT)
        self.put32("GameLoopState", 0x10, f | bits)


REGIONS = (("orgData", 0, 33 * 0x180), ("plChaData", 0, 0xA80), ("itmBox", 0, 0x1FE), ("evtBox", 0, 0x1FE),
           ("GameLoopState", 0x10, 4), ("SaveData", PARTY_DATA, 0x188), ("SaveData", SORTS, 8))


def snapshot(g, regions=REGIONS):
    out = []
    for sym, off, n in regions:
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
    return r


def test(g):
    saved = snapshot(g)
    try:
        for f in (check_heal, check_ep, check_preview, check_points, check_skill_level, check_agws, check_bio_sphere,
                  check_refused, check_key_items, check_sort):
            f(g, Mem(g))
            restore(g, saved)
    finally:
        restore(g, saved)


def check_heal(g, m):
    m.set_hp(SHION, 5)
    most = expect(g.pm(OP["PREVIEW"], ITEM | MED_KIT_MAX, SHION), OK, "preview Med Kit MAX")[1][4]
    assert most > 5 and m.hp(SHION) == 5
    n, others = m.count(MED_KIT), [m.hp(i) for i in (CHAOS, KOSMOS)]
    _, v, _ = expect(g.pm(OP["USE"], ITEM | MED_KIT, SHION), OK, "Med Kit")
    assert m.hp(SHION) == min(55, most), (m.hp(SHION), most)
    assert m.count(MED_KIT) == n - 1
    assert v[:6] == [1, n - 1, 1, SHION, m.hp(SHION), m.ep(SHION)], v
    assert [m.hp(i) for i in (CHAOS, KOSMOS)] == others

    m.set_hp(SHION, most)
    n = m.count(MED_KIT)
    expect(g.pm(OP["USE"], ITEM | MED_KIT, SHION), DENIED, "Med Kit at full HP")
    assert m.count(MED_KIT) == n and m.hp(SHION) == most
    # judged by HP alone, as in the PS2 game
    m.set_ep(SHION, 0)
    expect(g.pm(OP["USE"], ITEM | REJUVENATOR, SHION), DENIED, "Rejuvenator at full HP")
    m.set_hp(SHION, 5)
    expect(g.pm(OP["USE"], ITEM | REJUVENATOR, SHION), OK, "Rejuvenator")
    assert m.hp(SHION) == most and m.ep(SHION) > 0


def check_ep(g, m):
    m.set_ep(SHION, 1)
    expect(g.pm(OP["USE"], ITEM | ETHER_PACK, SHION), OK, "Ether Pack")
    assert m.ep(SHION) > 1
    m.set_ep(SHION, 0)
    m.set_hp(SHION, 5)
    expect(g.pm(OP["USE"], ITEM | REJUVENATOR, SHION), OK, "Rejuvenator, to fill the EP")
    expect(g.pm(OP["USE"], ITEM | ETHER_PACK, SHION), DENIED, "Ether Pack at full EP")


def check_preview(g, m):
    m.set_hp(SHION, 5)
    m.set_ep(SHION, 1)
    m.set_points(SHION, 0x0C, 100)
    m.set_skill_level(SHION, 1)
    m.at(SAVE_POINT)
    g.pm(OP["PREVIEW"], ITEM | BIO_SPHERE, 0)   # caps everyone's HP and EP once
    before = snapshot(g)
    for item in (MED_KIT, ETHER_PACK, REJUVENATOR, TECH_A, SKILL_UPGRADE, BIO_SPHERE):
        _, v, _ = expect(g.pm(OP["PREVIEW"], ITEM | item, SHION), OK, f"preview {item}")
        assert v[1] == m.count(item) - 1 and v[2] == 1, (item, v)
        assert snapshot(g) == before, f"the preview of item {item} changed something"
    v = g.pm(OP["PREVIEW"], ITEM | MED_KIT, SHION)[1]
    expect(g.pm(OP["USE"], ITEM | MED_KIT, SHION), OK, "Med Kit")
    assert v[4] == m.hp(SHION) and v[5] == m.ep(SHION), "the preview and the use differ"
    m.set_count(MED_KIT, 0)
    expect(g.pm(OP["PREVIEW"], ITEM | MED_KIT, SHION), DENIED, "preview of an item not owned")


def check_points(g, m):
    for item, off in ((TECH_A, 0x0C), (ETHER_A, 0x10), (SKILL_A, 0x14)):
        m.set_points(SHION, off, 9995)
        n = m.count(item)
        _, v, _ = expect(g.pm(OP["USE"], ITEM | item, SHION), OK, f"item {item}")
        assert m.points(SHION, off) == 9999 and v[21:23] == [9995, 9999], v
        assert m.count(item) == n - 1
        expect(g.pm(OP["USE"], ITEM | item, SHION), DENIED, f"item {item} at 9999 points")
        assert m.count(item) == n - 1


def check_skill_level(g, m):
    m.set_skill_level(SHION, 4)
    _, v, _ = expect(g.pm(OP["USE"], ITEM | SKILL_UPGRADE, SHION), OK, "Skill Upgrade")
    assert m.skill_level(SHION) == 5 and v[2] == 1 and v[21:23] == [4, 5], v
    n = m.count(SKILL_UPGRADE)
    _, v, _ = expect(g.pm(OP["USE"], ITEM | SKILL_UPGRADE, SHION), OK, "Skill Upgrade at level 5: wasted, as in the PS2 game")
    assert m.skill_level(SHION) == 5 and v[2] == 0 and m.count(SKILL_UPGRADE) == n - 1, v


def check_agws(g, m):
    agws = next((i for i in range(17, 33) if g.pm(OP["PREVIEW"], ITEM | FRAME_REPAIR, i)[0] != BAD), 0)
    assert agws, "no A.G.W.S. to repair"
    m.set_hp(agws, 1)
    n = m.count(FRAME_REPAIR)
    expect(g.pm(OP["USE"], ITEM | FRAME_REPAIR, agws), OK, "Frame Repair")
    assert m.hp(agws) > 1 and m.count(FRAME_REPAIR) == n - 1
    for _ in range(6):
        if g.pm(OP["USE"], ITEM | FRAME_REPAIR, agws)[0] != OK:
            break
    expect(g.pm(OP["USE"], ITEM | FRAME_REPAIR, agws), DENIED, "Frame Repair at full HP")
    expect(g.pm(OP["USE"], ITEM | FRAME_REPAIR, SHION), BAD, "Frame Repair on a character")


def check_bio_sphere(g, m):
    m.set_hp(SHION, 5)
    m.set_ep(SHION, 0)
    m.at(0)
    n = m.count(BIO_SPHERE)
    expect(g.pm(OP["USE"], ITEM | BIO_SPHERE), DENIED, "Bio Sphere away from a save point")
    assert m.count(BIO_SPHERE) == n and m.hp(SHION) == 5
    m.at(SAVE_POINT)
    _, v, _ = expect(g.pm(OP["USE"], ITEM | BIO_SPHERE), OK, "Bio Sphere")
    assert v[0] > 1 and m.count(BIO_SPHERE) == n - 1 and m.hp(SHION) > 5 and m.ep(SHION) > 0
    expect(g.pm(OP["USE"], ITEM | BIO_SPHERE), DENIED, "Bio Sphere with everyone well")
    m.set_ep(SHION, 0)                          # EP alone is enough
    m.at(EVS_POINT)
    expect(g.pm(OP["USE"], ITEM | BIO_SPHERE), OK, "Bio Sphere at an E.V.S. point")


def check_refused(g, m):
    m.set_hp(SHION, 5)
    for item in (REVIVE, SCRAP_IRON):
        n = m.count(item)
        expect(g.pm(OP["USE"], ITEM | item, SHION), DENIED, f"item {item}: not for the menu")
        assert m.count(item) == n
    expect(g.pm(OP["USE"], ITEM | MED_KIT, 4), BAD, "Med Kit on nobody")
    expect(g.pm(OP["USE"], KEY | 11, SHION), BAD, "a key item as a consumable")
    m.set_count(MED_KIT, 0)
    expect(g.pm(OP["USE"], ITEM | MED_KIT, SHION), DENIED, "the last one is gone")
    assert m.count(MED_KIT) == 0 and m.hp(SHION) == 5


def check_key_items(g, m):
    m.key(11, 0)
    expect(g.pm(OP["USE_KEY"], KEY | 11), DENIED, "Segment File not owned")
    m.key(11, 1)
    _, v, _ = expect(g.pm(OP["USE_KEY"], KEY | 11), OK, "Segment File")
    assert v[0] == 1 and g.u16("evtBox", 20) == 1
    m.key(2, 1)
    expect(g.pm(OP["USE_KEY"], KEY | 2), DENIED, "Master Key")
    m.key(12, 1)
    m.at(SAVE_POINT)
    expect(g.pm(OP["USE_KEY"], KEY | 12), DENIED, "Battle Passport away from an E.V.S. point")
    assert g.s32("mini_game_no") == 0


def check_sort(g, m):
    expect(g.pm(OP["SET_SORT"], 5, 2), OK, "sort")
    assert g.u8("SaveData", SORTS + 5) == 4
    expect(g.pm(OP["SET_SORT"], 5, 3), BAD, "sort: no such order")
    expect(g.pm(OP["SET_SORT"], 8, 0), BAD, "sort: no such tab")
    assert g.u8("SaveData", SORTS + 5) == 4


def test_minigame(g):
    """Run it last and on its own: the core loop has to close the menu and MainMenu starts the game."""
    m = Mem(g)
    m.key(13, 1)
    m.at(EVS_POINT)
    _, v, _ = expect(g.pm(OP["USE_KEY"], KEY | 13), OK, "Card Passport")
    assert v[:2] == [2, 13]
