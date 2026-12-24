"""Quiet walking past field enemies (stick below the run threshold: no noise, look_at_player.c),
stopping as soon as an enemy leaves its post (it heard or saw the player)."""
import math
import os
import sys

sys.path.insert(0, os.path.dirname(__file__))
import nav  # noqa: E402

SPEED = 0.65   # x128 = 83 < RUN_THRESHOLD_I 96


def posts(ctl):
    return {a["i"]: (a["x"], a["z"]) for a in nav.actors(ctl) if a["enemy"]}


def alerted(ctl, home, moved=0.6):
    now = posts(ctl)
    return [i for i, p in now.items() if i in home and math.hypot(p[0] - home[i][0], p[1] - home[i][1]) > moved]


def sneak_to(ctl, x, z, y=None, tol=0.5, home=None, speed=None):
    """Walk quietly; stop at the first sign of trouble: an enemy that appears, moves or changes
    state, a text window (an event), a battle.  Returns (state, reached, [enemy indices])."""
    import autoplay
    base = {e["i"]: e for e in senses(ctl)}
    hit = []

    def stop(s):
        if s.get("mode") != 2:
            return True
        now = {e["i"]: e for e in senses(ctl)}
        p = s.get("player") or (0, 0, 0)
        # only enemies that could matter: within their sight (or hearing) range, plus a margin
        # (patrols across the room change state all the time)
        near = lambda e: math.hypot(e["x"] - p[0], e["z"] - p[2]) < max(e["sight"], e["hear"], 3.0) + 4.0
        a = [i for i, e in now.items() if near(e) and (i not in base or e["state"] != base[i]["state"]
             or math.hypot(e["x"] - base[i]["x"], e["z"] - base[i]["z"]) > 0.3)]
        hit[:] = a
        return bool(a) or bool(autoplay.windows(ctl))
    st, ok = nav.go_to(ctl, x, z, y=y, tol=tol, stop=stop, speed=speed or SPEED)
    return st, ok, hit


def senses(ctl):
    """Every enemy actor, hidden ones too: position, facing, vision cone and hearing
    (enemy_1.c EnemyActorEI: angle +0x54, params +0xC0: sight_angle +0x10, sight_distance
    +0x14, hearing_distance +0x68; flags & 8: not active).  Reads only the needed fields."""
    import struct
    global _enemy_slots
    if _enemy_slots is None or ctl(op="state")["frame"] - _enemy_slots[0] > 600:
        # which actors are enemies: the full scan, now and then (rooms change, enemies appear)
        found = []
        for i in range(64):
            a = bytes.fromhex(ctl(op="peek", addr="actor", off=i * nav.ACTOR_SIZE + 0x80, n=8)["hex"])
            if struct.unpack_from("<h", a, 6)[0] <= 0 or a[0] >= 16:
                continue
            f = bytes.fromhex(ctl(op="peek", addr="enepc", off=a[0] * nav.ENEPC_SIZE + nav.ENEPC_FLAGS, n=4)["hex"])
            if struct.unpack("<I", f)[0] & 1:
                found.append((i, a[0]))
        _enemy_slots = (ctl(op="state")["frame"], found)
    out = []
    for i, num in _enemy_slots[1]:
        a = bytes.fromhex(ctl(op="peek", addr="actor", off=i * nav.ACTOR_SIZE, n=0x130)["hex"])
        if struct.unpack_from("<h", a, 0x86)[0] <= 0:
            continue
        flags = struct.unpack_from("<I", a, 0)[0]
        x, y, z = struct.unpack_from("<3f", a, 0x10)
        st = bytes.fromhex(ctl(op="peek", addr="enepc", off=num * nav.ENEPC_SIZE + 0x48, n=1)["hex"])
        out.append({"i": i, "x": x, "y": y, "z": z, "active": not flags & 8,
                    "angle": struct.unpack_from("<f", a, 0x54)[0],
                    "fov": struct.unpack_from("<f", a, 0xD0)[0],
                    "sight": struct.unpack_from("<f", a, 0xD4)[0],
                    "hear": struct.unpack_from("<f", a, 0x128)[0],
                    "state": struct.unpack("<b", st)[0]})
    return out


_enemy_slots = None

def locators(ctl):
    """Event locators of the room (Undulate.c UnduDataGetHeader(519 = group 7)): KickEvent n
    comes from the pair (2n, 2n+1).  [(n, first[4], second[4])]"""
    import struct
    u32 = lambda a: struct.unpack("<I", bytes.fromhex(ctl(op="peek", addr=a, n=4)["hex"]))[0]
    h = u32(ctl(op="sym", name="CurrentColiHead")["addr"])
    if not h:                               # between two rooms
        return []
    hd = bytes.fromhex(ctl(op="peek", addr=h, n=20)["hex"])
    if hd[0] != 0x82 or hd[3] <= 7:
        return []
    groups = struct.unpack_from("<I", hd, 12)[0]
    _first, cnt, hp = struct.unpack("<HHI", bytes.fromhex(ctl(op="peek", addr=groups + 7 * 8, n=8)["hex"]))
    raw = bytes.fromhex(ctl(op="peek", addr=hp, n=cnt * 16)["hex"]) if cnt else b""
    out = []
    for i in range(0, cnt - 1, 2):
        out.append((i // 2, struct.unpack_from("<4f", raw, i * 16), struct.unpack_from("<4f", raw, (i + 1) * 16)))
    return out
