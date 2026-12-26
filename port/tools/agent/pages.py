"""The native menu's Tech and Skills pages as the camp menu last published them (pcmenu/pm_tech.h, pm_skills.h), for
setting a party up as a guide says: which techs a member knows and where they may go, which skills the accessories in
the bag hold and at what price.  Found by their shape in xsg_pm_shared (a Python reader cannot ask C for the pages'
sizes), as grow.py finds the Ether page.

    import pages
    t = pages.tech(g)      # {party id: {"points", "techs": [row], "slots": [slot]}}
    s = pages.skills(g)    # {"chars": {id: {...}}, "sources": [...], "names": {skill id: name}}
"""
import struct

NAME, DESC = 48, 256
ROSTER, CHARS = 10, 8
MEMBER = 3 * 4 + NAME
TECH_ROW = 4 + NAME + DESC + 6 * 4 + 3 * 16 + 5 * 4
TECH_CHAR = 8 + 8 * TECH_ROW + 6 * 5 * 4
SKILLS_MAX, SOURCES = 67, 128
SKILL_CHAR = (4 + 3 + SKILLS_MAX + 1) * 4
SOURCE = (6 + CHARS) * 4 + NAME
TEXT = NAME + DESC


def _blob(g):
    base = g.u32("xsg_pm_shared")
    core = base + g.CMD + g.RING * (g.CMD_SIZE + g.REP_SIZE)
    blob = b""
    while len(blob) < 1 << 21:
        try:
            blob += g.peek(core + len(blob), 1 << 16)
        except MemoryError:
            break
    return blob


def _s(blob, a, n=NAME):
    return blob[a:a + n].split(b"\0")[0].decode(errors="replace")


PARTY = {1: "chaos", 2: "KOS-MOS", 3: "Shion", 4: "Jr.", 5: "Ziggy", 6: "MOMO", 7: "Jr."}


def _members(blob, a, n):
    """The page's roster at a, if it is one: party ids with their names, three or more who can be chosen."""
    out = []
    for i in range(n):
        m = a + i * MEMBER
        pid, ok, active = struct.unpack_from("<3i", blob, m)
        if not 1 <= pid <= 12 or ok not in (0, 1) or active not in (0, 1):
            return None
        name = _s(blob, m + 12)
        if pid in PARTY and name != PARTY[pid] and not (pid in (4, 7) and name.startswith("Jr")):
            return None
        out.append((pid, ok, active, name))
    return out if sum(ok for _, ok, _, _ in out) >= 3 else None


def tech(g, blob=None):
    blob = blob or _blob(g)
    for off in range(0, len(blob) - 8 - ROSTER * MEMBER - CHARS * TECH_CHAR, 4):
        ready, n = struct.unpack_from("<2i", blob, off)
        if ready not in (0, 1) or not 1 <= n <= ROSTER:
            continue
        mem = _members(blob, off + 8, n)
        if not mem:
            continue
        ch = off + 8 + ROSTER * MEMBER
        good = all(1 <= struct.unpack_from("<i", blob, ch + p * TECH_CHAR + 4)[0] <= 8 and
                   45 <= struct.unpack_from("<i", blob, ch + p * TECH_CHAR + 8)[0] <= 98
                   for p, ok, _, _ in mem if ok and p < CHARS)
        if good:
            break
    else:
        raise RuntimeError("the Tech page was not found in xsg_pm_shared")
    out = {}
    for p, ok, active, name in mem:
        if not ok or p >= CHARS:
            continue
        c = ch + p * TECH_CHAR
        points, count = struct.unpack_from("<2i", blob, c)
        rows = []
        for i in range(count):
            r = c + 8 + i * TECH_ROW
            v = struct.unpack_from("<6i", blob, r + 4 + NAME + DESC)
            up = [struct.unpack_from("<4i", blob, r + 4 + NAME + DESC + 24 + 16 * k) for k in range(3)]
            st, fit = struct.unpack_from("<2i", blob, r + 4 + NAME + DESC + 24 + 48)
            rows.append({"id": struct.unpack_from("<i", blob, r)[0], "name": _s(blob, r + 4), "all": v[0],
                         "range": v[1], "attr": v[2], "power": v[3], "level": up[0][0], "speed": up[1][0],
                         "speed_cost": up[1][2], "up": up, "set": st, "fit": fit})
        slots = [struct.unpack_from("<5i", blob, c + 8 + 8 * TECH_ROW + k * 20) for k in range(6)]
        out[p] = {"name": name, "active": active, "points": points, "techs": rows,
                  "slots": [{"tech": s[0], "hi": s[1], "far": s[2]} for s in slots]}
    return out


def skills(g, blob=None):
    blob = blob or _blob(g)
    for off in range(0, len(blob) - 12 - ROSTER * MEMBER - CHARS * SKILL_CHAR - 4 - SOURCES * SOURCE, 4):
        ready, stolen, n = struct.unpack_from("<3i", blob, off)
        if ready not in (0, 1) or stolen not in (0, 1) or not 1 <= n <= ROSTER:
            continue
        mem = _members(blob, off + 12, n)
        if not mem:
            continue
        ch = off + 12 + ROSTER * MEMBER
        src = ch + CHARS * SKILL_CHAR
        k = struct.unpack_from("<i", blob, src)[0]
        lv_ok = all(1 <= struct.unpack_from("<i", blob, ch + p * SKILL_CHAR)[0] <= 5 for p, ok, _, _ in mem
                    if ok and p < CHARS)
        if 0 <= k <= SOURCES and lv_ok:
            break
    else:
        raise RuntimeError("the Skills page was not found in xsg_pm_shared")
    chars = {}
    for p, ok, active, name in mem:
        if not ok or p >= CHARS:
            continue
        c = ch + p * SKILL_CHAR
        v = struct.unpack_from(f"<7i{SKILLS_MAX + 1}i", blob, c)
        chars[p] = {"name": name, "level": v[0], "points": v[3], "set": list(v[4:7]),
                    "known": [i for i in range(1, SKILLS_MAX + 1) if v[7 + i]]}
    sources = []
    for i in range(k):
        a = src + 4 + i * SOURCE
        v = struct.unpack_from(f"<6i{CHARS}i", blob, a)
        sources.append({"acc": v[0], "count": v[1], "skill": v[3], "level": v[4], "cost": v[5],
                        "state": list(v[6:]), "name": _s(blob, a + (6 + CHARS) * 4)})
    texts = src + 4 + SOURCES * SOURCE
    names = {i: _s(blob, texts + i * TEXT) for i in range(1, SKILLS_MAX + 1)}
    return {"chars": chars, "sources": sources, "names": {i: n for i, n in names.items() if n}}
