"""The Progress page's figures (port/runtime/pcmenu/pm_progress.c) against a second count: from the save image in memory and
the disc, with only the table of indices in common.  Finds are set and cleared one by one, and every figure has to follow.
"""
import os
import re
import struct
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
from disc import Disc
from wingame import ISO, ROOT

ROOM = "menu"
REFRESH = 3
FLAG = 0x79EC7
KINDS = ("story", "finds", "segments", "drill", "casino", "cards", "gnosis", "keywords", "ether", "tech", "agws")
FOUND, OPEN, SIM, LATER, LOST = range(5)
DRILL = (541, 542, 543, 544, 545, 551, 552, 553, 554, 555)
KIND, AREA, SEGMENT, FIND = struct.Struct("<5i"), struct.Struct("<48s8i"), struct.Struct("<6i"), struct.Struct("<7i48s")
HEAD, PARTS = 7, 2 * 8 * 8                    # the figures by character


def table():
    t = open(os.path.join(ROOT, "port", "runtime", "pcmenu", "pm_progress_table.h"), encoding="utf-8").read()

    def part(name):
        return re.search(r"\b" + name + r"\[[^\]]*\](?:\[\d\])? = \{(.*?)\n\};", t, re.S)[1]
    names = re.search(r"enum \{ (.*?), AREAS", t)[1].split(", ")
    spells = [(names.index(a), int(sim), [tuple(map(int, x)) for x in re.findall(r"\{(\d+), (\d+)\}", runs + "}")])
              for a, sim, runs in re.findall(r"\{(A_\w+), (\d+), \{(.*?)\}\},", part("spells"))]
    finds = [(int(a), int(b), [int(x) for x in c.split(",")]) for a, b, c in re.findall(r"\{(\d+), (\d+), \{([\d, ]+)\}\}", part("finds"))]
    segments = [int(b) for b in re.findall(r"\}, (\d+)\}", part("segments"))]
    return spells, finds, segments, [int(x) for x in re.findall(r"\d+", part("story"))]


def snapshot(g):
    """The PmProgress in the shared block, found by its areas' names."""
    assert g.pm(REFRESH)[0] == 0
    base = g.u32("xsg_pm_shared")
    if not hasattr(g, "progress_at"):
        names = [n.encode() for n in ("Woglinde", "KOS-MOS Simulator", "Elsa")]
        for at in range(0, 0x200000, 0xC000):
            b = g.peek(base + at, 0x10000)
            i = b.find(names[0] + b"\0")
            while i >= 0 and not all(b[i + k * AREA.size:].startswith(n + b"\0") for k, n in enumerate(names)):
                i = b.find(names[0] + b"\0", i + 1)
            if i >= 0:
                g.progress_at = base + at + i - 4 * HEAD - KIND.size * len(KINDS)
                break
    size = 4 * HEAD + KIND.size * len(KINDS) + AREA.size * 12 + SEGMENT.size * 18 + PARTS + FIND.size * 280
    b = b"".join(g.peek(g.progress_at + i, min(0x8000, size - i)) for i in range(0, size, 0x8000))
    p = dict(zip(("ready", "permille", "mails", "unread", "waiting", "until", "finds"), struct.unpack_from("<7i", b)))
    at = 4 * HEAD
    p["kind"] = {k: KIND.unpack_from(b, at + KIND.size * i) for i, k in enumerate(KINDS)}      # seen, found, total, open, lost
    at += KIND.size * len(KINDS)
    text = lambda s: s.split(b"\0")[0].decode()
    p["area"] = [(text(x[0]), *x[1:]) for x in (AREA.unpack_from(b, at + AREA.size * i) for i in range(12))]
    at += AREA.size * 12
    p["segment"] = [SEGMENT.unpack_from(b, at + SEGMENT.size * i) for i in range(18)]
    at += SEGMENT.size * 18 + PARTS
    p["find"] = [(*x[:7], text(x[7])) for x in (FIND.unpack_from(b, at + FIND.size * i) for i in range(p["finds"]))]
    return p


def image(g):
    a = g.addr("SaveData")
    return b"".join(g.peek(a + i, min(0x8000, 0x163B0 - i)) for i in range(0, 0x163B0, 0x8000))


def flag(d, bit): return d[0x74 + (bit >> 3)] >> (bit & 7) & 1


def count(d, disc):
    """What has to be shown, from the save image"""
    spells, finds, segments, story = table()
    point = next((f for a, b in ((500, 500), (400, 399), (399, 300), (197, 100), (56, 1)) for f in range(a, b - 1, -1) if flag(d, f)), 1)
    got = {f for f, *_ in finds if flag(d, FLAG + f)}
    cards = struct.unpack_from("<H", disc.read("carddata/card.dat"))[0]
    want = {
        "story": (sum(f <= point for f in story), len(story)),
        "finds": (len(got - set(segments)), len(finds) - len(segments)),
        "segments": (sum(flag(d, 3241 + i) for i in range(18)), 18),
        "drill": (sum(flag(d, FLAG + f) for f in DRILL), len(DRILL)),
        "casino": (sum(d[0x15190 + i] != 0 for i in range(2, 51) if not 36 <= i <= 38), 46),
        "cards": (sum(d[0x15094 + i // 4] >> i % 4 * 2 & 3 != 0 for i in range(cards)), cards),
        "agws": (sum(struct.unpack_from("<H", d, 0x100A2)[0] >> i - 17 & 1 for i in (17, 18, 22, 24, 26, 27)), 6),
    }
    state = {}
    for f, s, _ in finds:
        area, sim, runs = spells[s]
        if f in got: state[f] = FOUND
        elif any(a <= point < b for a, b in runs): state[f] = OPEN
        elif sim: state[f] = SIM if point >= sim and d[0x102E2] & 8 else LATER
        else: state[f] = LOST if point >= runs[-1][1] else LATER
    if not flag(d, 3227) and point >= 103 and state[35] != FOUND:
        state[35] = LOST                            # its room is in the simulator, the decoder for its door is not
    return point, want, state, [spells[s][0] for _, s, _ in finds]


def compare(g, disc, what):
    p, d = snapshot(g), image(g)
    point, want, state, areas = count(d, disc)
    assert p["ready"] == 1, what
    for k, v in want.items():
        assert p["kind"][k][1:3] == v, (what, k, p["kind"][k], v)
    scene = g.u32("GameLoopState", 0x18) & 0xFFFF
    _, finds, _, _ = table()
    order = sorted(range(len(finds)), key=lambda i: (areas[i], i))
    for row, i in zip(p["find"], order):
        near = scene in finds[i][2] or (scene % 10 == 9 and state[finds[i][0]] in (SIM, LATER))
        assert row[0] == areas[i] and (row[1] == state[finds[i][0]] or near and state[finds[i][0]] != FOUND and row[1] == OPEN), \
            (what, finds[i], row, state[finds[i][0]])
    for a, x in enumerate(p["area"]):
        rows = [r for r in p["find"] if r[0] == a]
        assert x[3:5] == (sum(r[1] == FOUND for r in rows), len(rows)) and x[7] == sum(r[1] == LOST for r in rows), (what, x)
    shares = [k[1] * 100000 // k[2] for k in p["kind"].values() if k[2]]
    full = all(k[1] == k[2] for k in p["kind"].values())
    assert p["permille"] == (sum(shares) // len(shares) // 100 if full else min(999, sum(shares) // len(shares) // 100)), (what, p["permille"])
    return p


def set_flag(g, bit, on):
    a = g.addr("SaveData") + 0x74 + (bit >> 3)
    b = g.peek(a, 1)[0]
    g.poke(a, bytes([b | 1 << (bit & 7) if on else b & ~(1 << (bit & 7))]))


def test(g):
    disc = Disc(ISO)
    before = compare(g, disc, "as it is")
    spells, finds, segments, story = table()
    some = [f for f in finds[::53] if not flag(image(g), FLAG + f[0])]
    assert len(some) >= 5
    keep = g.peek(g.addr("SaveData") + 0x74, 0x40), g.peek(g.addr("SaveData") + 0x74 + 0xF3D8, 0x60)
    try:
        for n, (f, _, _) in enumerate(some, 1):     # one at a time: the figure goes up by one, in its own area
            set_flag(g, FLAG + f, True)
            p = snapshot(g)
            assert sum(a[3] for a in p["area"]) == sum(a[3] for a in before["area"]) + n, (f, n)
        compare(g, disc, "five found")
        for point in (1, 141, 391):
            for k in range(0, 64, 8):
                g.poke(g.addr("SaveData") + 0x74 + k, bytes(8))
            set_flag(g, point, True)
            compare(g, disc, f"point {point}")
    finally:
        g.poke(g.addr("SaveData") + 0x74, keep[0])
        g.poke(g.addr("SaveData") + 0x74 + 0xF3D8, keep[1])
    after = compare(g, disc, "put back")
    assert after == before
    return before


if __name__ == "__main__":
    from wingame import WinGame
    with WinGame.room(ROOM, name="pm_progress") as g:
        g.enter_room(pad="+600:TRIANGLE")
        assert g.until(lambda g: g.pm_screen() == 1, limit=900)
        p = test(g)
        for k, v in p["kind"].items():
            print(f"{k:9s} {v[1]} / {v[2]}")
        print("ok")
