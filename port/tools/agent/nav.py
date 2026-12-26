"""Field navigation for the agent (talks to agentd.py through autoplay.Ctl).

    actors(ctl)                -> live actors: index, number, x, y, z, enemy, type
    walk_to(ctl, x, z)         -> steer the player there (closed loop on the position)
    fight_nearest(ctl)         -> walk into the nearest enemy (a battle starts on contact)

The stick-to-world mapping depends on the camera, so walk_to learns it: two short probes
(stick up, stick right) give the world motion of each axis, and the inverse of that 2x2 map
turns the wanted world direction into a stick.  It re-probes when the motion stops matching
(the camera turned, or the player is stuck).
"""
import math
import os
import struct

ACTOR_SIZE = 0xA70     # game_radar.c RadarActor
ENEPC_SIZE = 0x38B0    # game_radar.c EnemyWork
ENEPC_FLAGS = 0x37E0


def _peek(ctl, addr, off, n):
    return bytes.fromhex(ctl(op="peek", addr=addr, off=off, n=n)["hex"])


def actors(ctl):
    """Actors the radar would draw (CheckActorExist): in use, not flagged 8, no parent."""
    raw = b""
    total = 64 * ACTOR_SIZE
    off = 0
    while off < total:
        n = min(65536, total - off)
        raw += _peek(ctl, "actor", off, n)
        off += n
    player = ctl(op="peek", addr="GameLoopState", off=4, n=4)["hex"]
    player_ptr = struct.unpack("<I", bytes.fromhex(player))[0]
    base = ctl(op="sym", name="actor")["addr"]
    enepc = _peek(ctl, "enepc", 0, 16 * ENEPC_SIZE) if 16 * ENEPC_SIZE <= 65536 else None
    out = []
    for i in range(64):
        a = raw[i * ACTOR_SIZE:(i + 1) * ACTOR_SIZE]
        flags = struct.unpack_from("<I", a, 0)[0]
        in_use = struct.unpack_from("<h", a, 0x86)[0]
        parent = struct.unpack_from("<I", a, 0x8FC)[0]
        if in_use <= 0 or flags & 8 or parent:
            continue
        x, y, z = struct.unpack_from("<3f", a, 0x10)
        num = a[0x80]
        enemy = False
        etype = None
        if num < 16:
            e = enepc[num * ENEPC_SIZE:(num + 1) * ENEPC_SIZE] if enepc else _peek(ctl, "enepc", num * ENEPC_SIZE, ENEPC_SIZE)
            enemy = bool(struct.unpack_from("<I", e, ENEPC_FLAGS)[0] & 1)
            etype = struct.unpack_from("<b", e, 0x48)[0]
        out.append({"i": i, "number": num, "x": x, "y": y, "z": z, "enemy": enemy, "type": etype,
                    "player": base + i * ACTOR_SIZE == player_ptr, "hidden": bool(flags & 0x80)})
    return out


def _pos(st):
    p = st.get("player")
    return (p[0], p[2]) if p else None


def _probe(ctl, lx, ly, n=6):
    a = _pos(ctl(op="state"))
    st = ctl(op="step", lx=lx, ly=ly, n=n)
    b = _pos(st)
    return (b[0] - a[0], b[1] - a[1]), st


def free_map(ctl):
    """The world's way of the stick up and right, without a step: by the camera's yaw (look_at_player.c GameCfPlayerMove:
    CfCameraDefine +0x34; the third-person camera's own, freecam.c cam: on +4, yaw +8).  None where the stick turns and
    drives (move_mode 2)."""
    if ctl(op="sym", name="xsg_freecam_info").get("addr"):
        on, yaw = struct.unpack("<if", _peek(ctl, "cam", 4, 8))
        if on:
            return (-math.sin(yaw), -math.cos(yaw)), (math.cos(yaw), -math.sin(yaw))
    if _peek(ctl, "GameLoopState", 0xC0, 1)[0] == 2:
        return None
    yaw, = struct.unpack("<f", _peek(ctl, "CfCameraDefine", 0x34, 4))
    return (-math.sin(yaw), -math.cos(yaw)), (math.cos(yaw), -math.sin(yaw))


def learn_map(ctl):
    """World motion per unit of stick for (up, right); None if the player cannot move.
    Each axis is probed both ways: against a wall one side does not move, the other gives
    the same axis negated."""
    if free := free_map(ctl):
        return free
    def axis(pos_stick, neg_stick):
        v, _ = _probe(ctl, *pos_stick)
        if math.hypot(*v) >= 1e-3:
            return v
        w, _ = _probe(ctl, *neg_stick)
        if math.hypot(*w) >= 1e-3:
            return (-w[0], -w[1])
        return None
    up = axis((128, 0), (128, 255))
    right = axis((255, 128), (0, 128))
    if up is None or right is None:
        return None
    return up, right


def walk_to(ctl, x, z, tol=0.6, max_steps=400, stop=None, speed=1.0, m=None, sprint=False):
    """Steer the player to (x, z).  Returns the last state; stop(state) ends early.
    m: a stick-to-world mapping learned before (learn_map; the probe costs frames); sprint:
    no shooting/door pressing when blocked (a chase)."""
    room = ctl(op="state").get("scene")
    m = m or learn_map(ctl)
    st = ctl(op="state")
    stall = 0
    best, since, rounds = 1e9, 0, 0   # the nearest she was, the steps since, the ways round tried
    for _ in range(max_steps):
        if stop and stop(st):
            return st
        if st.get("scene") != room:
            return st   # through a door: (x, z) was in the room before, and steering on for it leads out again
        if st.get("mode") != 2:
            return st   # a battle or event took over
        p = _pos(st)
        dx, dz = x - p[0], z - p[1]
        d = math.hypot(dx, dz)
        if d < tol:
            return st
        since += 1
        if d < best - 0.05:
            best, since = d, 0
        if since > 12:   # to and fro against something: a longer way to one side of it, then the other
            rounds += 1
            if rounds > 4:
                return st
            way = free_map(ctl) or m or learn_map(ctl)
            if way is None:
                return st
            (ux, uz), (rx, rz) = way
            sx, sz = (-dz, dx) if rounds & 1 else (dz, -dx)
            det = ux * rz - uz * rx
            a, b = (sx * rz - sz * rx) / det, (ux * sz - uz * sx) / det
            k = max(abs(a), abs(b))
            st = _probe(ctl, max(0, min(255, int(128 + 127 * b / k))), max(0, min(255, int(128 - 128 * a / k))), n=8 + 6 * rounds)[1]
            best, since = 1e9, 0
            continue
        m = free_map(ctl) or m
        if m is None:
            m = learn_map(ctl)
            if m is None:
                return st
        (ux, uz), (rx, rz) = m
        # solve a*up + b*right = (dx, dz)
        det = ux * rz - uz * rx
        if abs(det) < 1e-9:
            m = None
            continue
        a = (dx * rz - dz * rx) / det
        b = (ux * dz - uz * dx) / det
        k = max(abs(a), abs(b))
        a, b = a / k, b / k
        lx = int(128 + 127 * b * speed)   # speed < 1: a walk (quiet: enemies hear a run)
        ly = int(128 - 128 * a * speed)
        st2 = ctl(op="step", lx=max(0, min(255, lx)), ly=max(0, min(255, ly)), n=4)
        p2 = _pos(st2)
        moved = math.hypot(p2[0] - p[0], p2[1] - p[1])
        # moving away or not at all: the camera turned or something blocks: learn again
        new_d = math.hypot(x - p2[0], z - p2[1])
        if moved < 1e-3 or new_d > d + 1e-3:
            stall += 1
            if stall == 2 and moved < 1e-3 and not sprint:
                # blocked: facing the way it wants to go, shoot what is in front (SQUARE: the
                # Vaporizer destroys boxes, cans and doors that block paths)
                ctl(op="step", lx=max(0, min(255, lx)), ly=max(0, min(255, ly)), n=2)
                ctl(op="press", buttons="SQUARE", hold=2, gap=40)
                if ctl(op="state").get("mode") != 2:
                    return ctl(op="state")
                # a type-4 (Mj) door opens only with CIRCLE while near and facing it (CheckDoorSwitch)
                ctl(op="step", lx=max(0, min(255, lx)), ly=max(0, min(255, ly)), n=2)
                ctl(op="press", buttons="CIRCLE", hold=2, gap=30)
                if ctl(op="state").get("mode") != 2 or _windows_open(ctl):
                    return ctl(op="state")
            if stall % 3 == 0:
                # against something: a step up or down and one to a side by turns, which slides her round a corner
                k = stall // 3 % 4
                _probe(ctl, 128, 0 if k & 1 else 255)
                st2 = _probe(ctl, 255 if k & 2 else 0, 128)[1]
                m = None
        else:
            stall = 0
        if stall > 12:
            return st2
        st = st2
    return st


def _windows_open(ctl):
    import autoplay
    return bool(autoplay.windows(ctl))


def unit_flags(ctl, i):
    base = ctl(op="sym", name="MapUnit")["addr"]
    return struct.unpack("<I", bytes.fromhex(ctl(op="peek", addr=base + i * MAPUNIT_SIZE, n=4)["hex"]))[0]


def breakables(ctl):
    """Map units the Vaporizer can destroy (CheckBrokenMapUnit: 0x10000 set, 4 clear, id != -1)."""
    base = ctl(op="sym", name="MapUnit")["addr"]
    out = []
    for i in range(64):
        u = bytes.fromhex(ctl(op="peek", addr=base + i * MAPUNIT_SIZE, n=0xC0)["hex"])
        f = struct.unpack_from("<I", u, 0)[0]
        ident = struct.unpack_from("<h", u, 0xA4)[0]
        if ident == -1 or not f & 0x10000 or f & 4 or f & 0x80000000:   # 0x80000000: doors
            continue
        x, y, z = struct.unpack_from("<3f", u, 0x10)
        out.append({"i": i, "id": ident, "x": x, "y": y, "z": z})
    return out


def shoot(ctl, i, stop=None):
    """Walk within range of map unit i, turn until AimMapUnit marks it (0x40000), fire.
    Returns the state after the shot (a battle may start: containers can hide enemies)."""
    u = [b for b in breakables(ctl) if b["i"] == i]
    if not u:
        return ctl(op="state")
    u = u[0]
    for r in (2.2, 1.6, 1.1):
        st, _ = go_to(ctl, u["x"], u["z"], y=u["y"], tol=r, stop=stop)
        if st.get("mode") != 2:
            return st
        p = st["player"]
        walk_to(ctl, u["x"], u["z"], tol=r - 0.3, max_steps=6)   # the last steps face it
        ctl(op="idle", n=4)
        if unit_flags(ctl, i) & 0x40000:
            return ctl(op="press", buttons="SQUARE", hold=2, gap=60)
    return ctl(op="state")


def climb(ctl, top, bottom, down=True):
    """Use a ladder whose top end is top=(x, y, z) and bottom end bottom=(x, y, z): walk to
    the start end, CIRCLE facing the ladder, hold the stick until the height reaches the other
    end, then push away from the ladder to step off."""
    a, b = (top, bottom) if down else (bottom, top)
    st, _ = go_to(ctl, a[0], a[2], y=a[1], tol=0.4)
    walk_to(ctl, b[0], b[2], tol=0.2, max_steps=8)   # face the ladder
    ctl(op="press", buttons="CIRCLE", hold=2, gap=40)
    ly = 255 if down else 0
    for _ in range(80):
        st = ctl(op="step", ly=ly, n=10)
        if abs(st["player"][1] - b[1]) < 0.35:
            break
    # step off: keep pushing, then try the four directions until the position changes
    p0 = st["player"]
    for lx, ly2 in ((128, ly), (255, 128), (0, 128), (128, 255 - ly)):
        for _ in range(6):
            st = ctl(op="step", lx=lx, ly=ly2, n=10)
        p = st["player"]
        if abs(p[1] - b[1]) < 0.2 and math.hypot(p[0] - p0[0], p[2] - p0[2]) > 0.5:
            return st
    return st


LADDER_TABLE = 0x29FA0   # GameLoopState: direction s8[16], bottom exit u8[16], height f32[16] (ladders.py)
LADDER_STATE = 0x3830    # enepc[player]: 0 on foot, 1..3 taking hold, 4..6 on the ladder, 7 stepping off, 8 left it for a scene
LADDER_ID = 0x384C       # enepc[player]: the ladder she holds
LADDER_UP = {0: (128, 0), 1: (255, 128), 3: (0, 128)}     # the stick on it, by its direction (get_ladder.c On_Ladder)
LADDER_DOWN = {0: (128, 255), 1: (0, 128), 3: (255, 128)}


def ladder_state(ctl, what=LADDER_STATE, fmt="<h"):
    me = _u32(ctl, ctl(op="sym", name="GameLoopState")["addr"] + 4)
    i = _peek(ctl, me, 0x80, 1)[0]
    size = struct.calcsize(fmt)
    return struct.unpack(fmt, _peek(ctl, ctl(op="sym", name="enepc")["addr"], i * ENEPC_SIZE + what, size))[0]


def _side_off(ctl, left):
    """At the top of a ladder on a wall in front of her (direction 0) she does not climb over: she steps off to the side
    where its top strip is (get_ladder.c On_Ladder, the stick left or right at the top)."""
    for _ in range(20):
        st = ctl(op="step", lx=0 if left else 255, ly=128, n=6)
        if st.get("mode") != 2 or ladder_state(ctl) in (0, 7, 8):
            break
    for _ in range(20):
        if ladder_state(ctl) in (0, 8):
            break
        st = ctl(op="step", n=6)
    return st


def ladder(ctl, n, down=True, m=None):
    """Climb the room's ladder n down or up, as a player does: the game takes hold of it by itself when she steps on its
    strip (attribute 0x100000 + n << 16; get_ladder.c Ready_Ladder), at the foot, or on a strip beside its top
    (0x200000 + the way to it); then the stick, held until she has stepped off at the other end.  Returns the last
    state, or None if she did not take hold.  m: the stick's ways (learn_map), where its probe would step onto another
    ladder."""
    mesh = floor_mesh(ctl)
    strip = [t for t in mesh if t[3] & 0xFFFFFFFF == 0x100000 + (n << 16)]
    if not strip:
        return None
    pts = [v for t in strip for v in t[:3]]
    lo = [min(v[k] for v in pts) for k in range(3)]
    hi = [max(v[k] for v in pts) for k in range(3)]
    mid = [(a + b) / 2 for a, b in zip(lo, hi)]
    way = struct.unpack("<b", _peek(ctl, ctl(op="sym", name="GameLoopState")["addr"], LADDER_TABLE + n, 1))[0]
    height = struct.unpack("<f", _peek(ctl, ctl(op="sym", name="GameLoopState")["addr"], LADDER_TABLE + 32 + 4 * n, 4))[0]
    if way not in LADDER_UP:
        return None
    tops = []   # the strips beside the top, within reach of the ladder
    for t in mesh:
        a = t[3] & 0xFFFFFFFF
        c = [sum(v[k] for v in t[:3]) / 3 for k in range(3)]
        if 0x200000 <= a <= 0x230000 and not a & 0xFFFF and abs(c[1] - (lo[1] + height)) < 1.0 \
                and max(lo[0] - c[0], c[0] - hi[0], lo[2] - c[2], c[2] - hi[2]) < 1.3:
            tops.append(c)
    if down:   # the nearest one
        if not tops:
            return None
        p = ctl(op="state")["player"]
        to = min(tops, key=lambda c: math.hypot(c[0] - p[0], c[2] - p[2]))
    else:
        to = [mid[0], lo[1], mid[2]]
    for _ in range(2):
        go_to(ctl, to[0], to[2], y=to[1], tol=0.2, stop=lambda s: ladder_state(ctl) != 0, m=m)
        for k in range(30):   # the last step onto it; down, every other one at the ladder: the strip by its top takes
            if ladder_state(ctl):   # hold as she pushes that way, and at its middle she stands still otherwise
                break
            tx, tz = (mid[0], mid[2]) if down and k % 2 else (to[0], to[2])
            walk_to(ctl, tx, tz, tol=0.05, max_steps=1, m=m)
        if not ladder_state(ctl):
            return None
        held = ladder_state(ctl, LADDER_ID, "<b")
        if held == n or not down or way != 0:
            break
        # the top of a neighbour's ladder on the way to this one's (a ledge between two): off it again, on her way
        for _ in range(10):
            if ladder_state(ctl) not in (1, 2, 3):
                break
            ctl(op="step", n=6)
        _side_off(ctl, to[0] < ctl(op="state")["player"][0])
    if ladder_state(ctl, LADDER_ID, "<b") != n:
        return None
    stick = (LADDER_DOWN if down else LADDER_UP)[way]
    still = 0
    for _ in range(150):
        y = ctl(op="state")["player"][1]
        st = ctl(op="step", lx=stick[0], ly=stick[1], n=6)
        if st.get("mode") != 2 or ladder_state(ctl) in (0, 8):
            break
        still = still + 1 if abs(st["player"][1] - y) < 0.01 else 0
        if not down and way == 0 and still > 8 and tops:   # at the top
            side = min(tops, key=lambda c: abs(c[0] - mid[0]))
            st = _side_off(ctl, side[0] < mid[0])
            break
    for _ in range(20):   # stepping off
        if ladder_state(ctl) in (0, 8):
            break
        st = ctl(op="step", n=6)
    st = ctl(op="state")
    if down and st.get("mode") == 2 and not ladder_state(ctl):
        # on, the stick still held, a step away from its foot: a walk over the strip (walk_to's first probe too) would
        # take hold of the ladder again
        for _ in range(3):
            st = ctl(op="step", lx=stick[0], ly=stick[1], n=6)
        if ladder_state(ctl):
            return None
    return st


AGENT = os.path.join(os.path.dirname(os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))), ".work", "agent")   # this checkout's
WEDGE_LOG = os.path.join(AGENT, "wedges.log")


def unwedge(ctl):
    """The player runs in place, no direction moves her (seen by Shion's door in cf0040 and
    on a sofa corner there; suspected collision precision): log it, move her 0.3 towards the
    centre of the largest floor triangle near her, and return True if she can walk again."""
    import autoplay
    import time
    if autoplay.can_move(ctl):
        return True
    st = ctl(op="state")
    p = st["player"]
    mesh = floor_mesh(ctl)
    near = [t for t in mesh if not t[3] & 7 and min(math.hypot(v[0] - p[0], v[2] - p[2]) for v in t[:3]) < 1.5]
    if not near:   # no floor round her to move her onto: not wedged in it (an enemy that starts no fight stands in the way)
        return False
    area = lambda t: abs((t[1][0] - t[0][0]) * (t[2][2] - t[0][2]) - (t[2][0] - t[0][0]) * (t[1][2] - t[0][2]))
    t = max(near, key=area)
    cx = sum(v[0] for v in t[:3]) / 3
    cz = sum(v[2] for v in t[:3]) / 3
    pp = _u32(ctl, ctl(op="sym", name="GameLoopState")["addr"] + 4)
    # inside an object's collision box (a sofa, a door) every move is refused: step out of it,
    # further each time, towards the middles of the big floor triangles around
    cands = sorted([t for t in mesh if not t[3] & 7], key=lambda t: -area(t))[:12]
    for r in (0.3, 0.8, 1.5, 2.5, 4.0):
        for t in cands:
            cx = sum(v[0] for v in t[:3]) / 3
            cz = sum(v[2] for v in t[:3]) / 3
            d = math.hypot(cx - p[0], cz - p[2])
            if d < 1e-3 or d > 12:
                continue
            nx, nz = p[0] + (cx - p[0]) * min(1, r / d), p[2] + (cz - p[2]) * min(1, r / d)
            ctl(op="poke", addr=pp + 0x10, hex=struct.pack("<3f", nx, p[1], nz).hex())
            ctl(op="step", n=2)
            if autoplay.can_move(ctl):
                os.makedirs(AGENT, exist_ok=True)
                with open(WEDGE_LOG, "a") as f:
                    f.write(f"{time.strftime('%F %T')} {st['scene']} {st['map']} frame {st['frame']} at {p!r} -> {nx:.3f},{nz:.3f} (r {r})\n")
                return True
    return False


def face(ctl, x, z):
    """Turn the player towards (x, z) without moving: the facing angle (actor +0x54, the one
    CheckDoorSwitch compares with atan2(dx, dz))."""
    pp = _u32(ctl, ctl(op="sym", name="GameLoopState")["addr"] + 4)
    p = ctl(op="state")["player"]
    a = math.atan2(x - p[0], z - p[2])
    # rotation_y (+0x54) eases towards aim_angle (+0x9E4) every frame (look_at_player.c): both
    ctl(op="poke", addr=pp + 0x54, hex=struct.pack("<f", a).hex())
    ctl(op="poke", addr=pp + 0x9E4, hex=struct.pack("<f", a).hex())
    ctl(op="step", n=2)


def use_at(ctl, x, z, y=None, dirs=((0, -1), (1, 0), (0, 1), (-1, 0))):
    """Stand on (x, z), face each world direction in turn (a step towards it: the stick's
    world direction depends on the camera) and press CIRCLE until a text window opens.
    Returns the direction that worked, or None."""
    go_to(ctl, x, z, y=y, tol=0.3)
    for dx, dz in dirs:
        walk_to(ctl, x, z, tol=0.08, max_steps=40)
        walk_to(ctl, x + dx, z + dz, tol=0.1, max_steps=2)
        st = ctl(op="press", buttons="CIRCLE", hold=2, gap=30)
        if _windows_open(ctl) or st.get("mode") != 2:
            return dx, dz
    return None


def scan_use(ctl, x, z, radius=3.0, step=0.8, y=None, avoid=()):
    """Try use_at on the floor points within radius of (x, z) (nearest first) until a text
    window opens; returns (point, direction) or None.  For things to examine whose position
    the map units do not give (a desk, a terminal)."""
    mesh = floor_mesh(ctl)
    pts = []
    n = int(radius / step)
    for i in range(-n, n + 1):
        for j in range(-n, n + 1):
            px, pz = x + i * step, z + j * step
            if math.hypot(px - x, pz - z) > radius:
                continue
            if any(math.hypot(px - ax, pz - az) < 1.6 for ax, az in avoid):
                continue
            if any(_inside((px, pz), t) and not (t[3] & 7) and (y is None or abs(t[0][1] - y) < 1.0) for t in mesh):
                pts.append((px, pz))
    pts.sort(key=lambda p: math.hypot(p[0] - x, p[1] - z))
    for px, pz in pts:
        d = use_at(ctl, px, pz, y=y)
        if d:
            return (px, pz), d
    return None


def fight_nearest(ctl):
    st = ctl(op="state")
    p = _pos(st)
    es = [a for a in actors(ctl) if a["enemy"] and not a["player"]]
    if not es:
        return None
    e = min(es, key=lambda a: math.hypot(a["x"] - p[0], a["z"] - p[1]))
    return walk_to(ctl, e["x"], e["z"], tol=0.3, stop=lambda s: s.get("mode") == 5)


def _u32(ctl, addr):
    return struct.unpack("<I", bytes.fromhex(ctl(op="peek", addr=addr, n=4)["hex"]))[0]


def _player_parts(ctl, direct, count):
    """Which of the direct floor headers the player walks on: only the one her actor's data_header
    names (Chr.setID, chr.c; get.c Get_Height), or the first when none is set (UnduCheck).  Rooms
    whose script switches parts (cf2790's ring: part 1 has the ring at the top, part 2 at the
    bottom) would otherwise plan over floors that are not there for her."""
    actor = _u32(ctl, ctl(op="sym", name="GameLoopState")["addr"] + 4)
    header = _u32(ctl, actor + 0x4E0) if actor else 0
    if not header:
        return [0] if count else []
    if direct <= header < direct + 20 * count and (header - direct) % 20 == 0:
        return [(header - direct) // 20]
    return list(range(count))


def triggers(ctl):
    """Walk-in triggers of the current map: {trigger: {"x", "z", "y", "tris"}}.

    The player's floor is CurrentColiHead's direct headers (Undulate.c UnduCheck with no
    header); a triangle's attribute (its wall-attribute table entry) carries a script trigger in
    bits 0x1f00 unless bits 0xe000 are set (game.c checkAttr -> SCRIPT_execEntered(n - 1))."""
    head = _u32(ctl, ctl(op="sym", name="CurrentColiHead")["addr"])
    if not head:
        return {}
    h = bytes.fromhex(ctl(op="peek", addr=head, n=24)["hex"])
    if h[0] & 0x7F != 2:
        return {}
    count = h[1]
    direct = struct.unpack_from("<I", h, 4)[0]
    found = {}
    for k in _player_parts(ctl, direct, count):
        dh = bytes.fromhex(ctl(op="peek", addr=direct + 20 * k, n=20)["hex"])
        n, _ident, vd, nd, sl, table = struct.unpack("<HHIIII", dh)
        if not n:
            continue
        tris = b""
        off = 0
        while off < n * 0x18:
            m = min(65536, n * 0x18 - off)
            tris += bytes.fromhex(ctl(op="peek", addr=sl + off, n=m)["hex"])
            off += m
        idx = [struct.unpack_from("<H", tris, i * 0x18)[0] for i in range(n)]
        attrs = {}
        if table:
            top = max(idx) + 1
            raw = bytes.fromhex(ctl(op="peek", addr=table, n=8 * top)["hex"])
            attrs = {i: struct.unpack_from("<Q", raw, 8 * i)[0] for i in range(top)}
        need = []
        for i in range(n):
            a = attrs.get(idx[i], idx[i]) if table else idx[i]
            if a & 0xE000 or not (a & 0x1F00):
                continue
            need.append((i, (a & 0x1F00) >> 8))
        for i, trig in need:
            vo = struct.unpack_from("<3H", tris, i * 0x18 + 8)
            pts = [struct.unpack("<3f", bytes.fromhex(ctl(op="peek", addr=vd + o, n=12)["hex"])) for o in vo]
            cx = sum(p[0] for p in pts) / 3
            cy = sum(p[1] for p in pts) / 3
            cz = sum(p[2] for p in pts) / 3
            f = found.setdefault(trig, {"x": 0.0, "y": 0.0, "z": 0.0, "tris": 0})
            f["x"] += cx
            f["y"] += cy
            f["z"] += cz
            f["tris"] += 1
    for f in found.values():
        f["x"] /= f["tris"]
        f["y"] /= f["tris"]
        f["z"] /= f["tris"]
    return found


def floor_mesh(ctl):
    """The player's floor (her part of CurrentColiHead's direct headers): [(a, b, c, attr)] with a/b/c = (x, y, z)."""
    head = _u32(ctl, ctl(op="sym", name="CurrentColiHead")["addr"])
    if not head:
        return []
    h = bytes.fromhex(ctl(op="peek", addr=head, n=24)["hex"])
    if h[0] & 0x7F != 2:
        return []
    out = []
    direct = struct.unpack_from("<I", h, 4)[0]
    for k in _player_parts(ctl, direct, h[1]):
        n, _ident, vd, nd, sl, table = struct.unpack("<HHIIII", bytes.fromhex(ctl(op="peek", addr=direct + 20 * k, n=20)["hex"]))
        if not n:
            continue
        tris = b""
        off = 0
        while off < n * 0x18:
            m = min(65536, n * 0x18 - off)
            tris += bytes.fromhex(ctl(op="peek", addr=sl + off, n=m)["hex"])
            off += m
        vo = [struct.unpack_from("<3H", tris, i * 0x18 + 8) for i in range(n)]
        top = max(max(v) for v in vo) + 12
        verts = b""
        off = 0
        while off < top:
            m = min(65536, top - off)
            verts += bytes.fromhex(ctl(op="peek", addr=vd + off, n=m)["hex"])
            off += m
        idx = [struct.unpack_from("<H", tris, i * 0x18)[0] for i in range(n)]
        attrs = {}
        if table:
            t2 = max(idx) + 1
            raw = bytes.fromhex(ctl(op="peek", addr=table, n=8 * t2)["hex"])
            attrs = {i: struct.unpack_from("<Q", raw, 8 * i)[0] for i in range(t2)}
        for i in range(n):
            pts = tuple(struct.unpack_from("<3f", verts, o) for o in vo[i])
            out.append((pts[0], pts[1], pts[2], attrs.get(idx[i], idx[i]) if table else idx[i]))
    return out


def _inside(p, t):
    (ax, _, az), (bx, _, bz), (cx, _, cz) = t[0], t[1], t[2]
    px, pz = p
    d1 = (px - bx) * (az - bz) - (ax - bx) * (pz - bz)
    d2 = (px - cx) * (bz - cz) - (bx - cx) * (pz - cz)
    d3 = (px - ax) * (cz - az) - (cx - ax) * (pz - az)
    neg = d1 < 0 or d2 < 0 or d3 < 0
    pos = d1 > 0 or d2 > 0 or d3 > 0
    return not (neg and pos)


BLOCKED = []   # (x, z, y): places the player could not pass (locked doors...); triangles near them are skipped
BLOCKED_FILE = os.path.join(AGENT, "blocked.json")   # per map, kept across runs
_blocked_map = None


def _blocked_load(map_name):
    import json
    try:
        return [tuple(b) for b in json.load(open(BLOCKED_FILE)).get(map_name, [])]
    except (OSError, ValueError):
        return []


def _blocked_save(map_name, blocked):
    import json
    try:
        d = json.load(open(BLOCKED_FILE))
    except (OSError, ValueError):
        d = {}
    d[map_name] = [list(b) for b in blocked]
    os.makedirs(AGENT, exist_ok=True)
    json.dump(d, open(BLOCKED_FILE, "w"))


def lift_heights(ctl):
    """How high the lifts stand, by the number in their triangles' attribute (GameLoopState.attributeHeights, Undulate.c)."""
    return struct.unpack("<32f", _peek(ctl, "GameLoopState", 0x5C, 128))


def with_lifts(mesh, heights):
    """The floor with its lifts where they are now: a triangle of attribute 0x4n00 is as high as lift n."""
    out = []
    for t in mesh:
        if t[3] & 0xE000 == 0x4000:
            y = heights[t[3] >> 8 & 31]
            t = tuple((v[0], y, v[2]) for v in t[:3]) + (t[3],)
        out.append(t)
    return out


def _to_edge(p, a, b):
    """From a point to the line between two corners, seen from above"""
    dx, dz = b[0] - a[0], b[2] - a[2]
    n = dx * dx + dz * dz
    k = max(0.0, min(1.0, ((p[0] - a[0]) * dx + (p[1] - a[2]) * dz) / n)) if n else 0.0
    return math.hypot(p[0] - a[0] - k * dx, p[1] - a[2] - k * dz)


def _gap(p, t):
    """From a point to a triangle, seen from above"""
    return 0.0 if _inside(p, t) else min(_to_edge(p, t[0], t[1]), _to_edge(p, t[1], t[2]), _to_edge(p, t[2], t[0]))


class Floor:
    """A floor mesh to walk on: which triangles hang together (part), and the way over them.
    Corners as near as WELD are the same one: a lift's platform ends 0.02 beside the floor it stops at."""
    WELD, STEP = 0.05, 0.3

    def __init__(self, mesh):
        self.walk = walk = [t for t in mesh if not (t[3] & 7)]      # bits 0..2: wall modes (CheckWallAttr)
        cells, edges = {}, {}

        def corner(v):
            cx, cz = math.floor(v[0] / self.WELD), math.floor(v[2] / self.WELD)
            for i in (cx, cx - 1, cx + 1):
                for j in (cz, cz - 1, cz + 1):
                    for c in cells.get((i, j), ()):
                        if math.hypot(c[0] - v[0], c[2] - v[2]) < self.WELD and abs(c[1] - v[1]) < self.STEP:
                            return c
            cells.setdefault((cx, cz), []).append(v)
            return v
        for i, t in enumerate(walk):
            ks = [corner(v) for v in t[:3]]
            for a, b in ((0, 1), (1, 2), (2, 0)):
                if ks[a] != ks[b]:
                    edges.setdefault(frozenset((ks[a], ks[b])), []).append(i)
        self.next = [[] for _ in walk]
        for e, ts in edges.items():
            if len(ts) > 1:
                p, q = e
                mid = ((p[0] + q[0]) / 2, (p[2] + q[2]) / 2)
                for i in ts:
                    self.next[i] += [(j, mid) for j in ts if i != j]
        # a platform may also end along the middle of a longer edge (cf1710)
        rim = [(tuple(e), ts[0], walk[ts[0]][3] & 0xE000 == 0x4000) for e, ts in edges.items() if len(ts) == 1]
        for e, i, _ in (r for r in rim if r[2]):
            for f, j, lift in rim:
                if lift or abs(e[0][1] - f[0][1]) > self.STEP:
                    continue
                for a, b in ((e, f), (f, e)):
                    m = ((a[0][0] + a[1][0]) / 2, (a[0][2] + a[1][2]) / 2)
                    if _to_edge(m, *b) < 2 * self.WELD:
                        self.next[i].append((j, m))
                        self.next[j].append((i, m))
                        break
        self.mid = [(sum(v[0] for v in t[:3]) / 3, sum(v[2] for v in t[:3]) / 3, sum(v[1] for v in t[:3]) / 3) for t in walk]
        self.box = [(min(v[0] for v in t[:3]), max(v[0] for v in t[:3]), min(v[2] for v in t[:3]), max(v[2] for v in t[:3])) for t in walk]
        self.part = [-1] * len(walk)
        self.parts = []                     # the triangles of each
        for i in range(len(walk)):
            if self.part[i] < 0:
                self.part[i], todo = len(self.parts), [i]
                for k in todo:
                    for j, _ in self.next[k]:
                        if self.part[j] < 0:
                            self.part[j] = len(self.parts)
                            todo.append(j)
                self.parts.append(todo)

    def near(self, x, z, y=None, among=None, reach=1e9):
        """The triangle nearest to a point (of those under it, the one nearest in height) -> (how far, its index)"""
        best = None
        for i in range(len(self.walk)) if among is None else among:
            a, b, c, d = self.box[i]
            if max(a - x, x - b, c - z, z - d) > (reach if best is None else min(reach, best[0][0] + 1e-6)):
                continue
            k = (round(_gap((x, z), self.walk[i]), 3), abs(self.mid[i][2] - y) if y is not None else 0)
            if k[0] <= reach and (best is None or k < best[0]):
                best = k, i
        return best and (best[0][0], best[1])

    def name(self, part):
        """A name of a part that stays when a lift comes or goes: where its largest triangle is"""
        def size(i):
            a, b, c = self.walk[i][:3]
            return abs((b[0] - a[0]) * (c[2] - a[2]) - (c[0] - a[0]) * (b[2] - a[2])) * (self.walk[i][3] & 0xE000 != 0x4000)
        m = self.mid[max(self.parts[part], key=lambda i: (size(i), -i))]
        return tuple(round(v, 1) for v in m)

    def path(self, start, goal, y=None, blocked=()):
        """A* over the triangles; waypoints (x, z): the middles of the edges, then the goal.  None: no way."""
        import heapq
        shut = {i for i, m in enumerate(self.mid) for bx, bz, by in blocked if math.hypot(m[0] - bx, m[1] - bz) < 1.0 and abs(m[2] - by) < 1.5}
        free = [i for i in range(len(self.walk)) if i not in shut] if shut else None
        s = self.near(start[0], start[1], start[2] if len(start) > 2 else None, free)
        if not s:
            return None
        s = s[1]
        g = self.near(goal[0], goal[1], y, free)
        # what stands beside the floor (somebody behind a counter): the nearest of the floor she is on
        mine = self.near(goal[0], goal[1], y, [i for i in self.parts[self.part[s]] if i not in shut])
        if g and self.part[g[1]] != self.part[s] and mine and mine[0] < 2.0 and (y is None or abs(self.mid[mine[1]][2] - y) < 2.0):
            g = mine
        if not g or self.part[g[1]] != self.part[s]:
            return None
        g = g[1]
        out = lambda i: 0 if self.walk[i][3] & 0xE000 else self.walk[i][3] & 0x1F00         # the way out it is (triggers)
        cen, dist, prev, pq = self.mid, {s: 0.0}, {}, [(0.0, s)]
        while pq:
            _, i = heapq.heappop(pq)
            if i == g:
                break
            for j, mid in self.next[i]:
                if j in shut:
                    continue
                nd = dist[i] + math.hypot(cen[j][0] - cen[i][0], cen[j][1] - cen[i][1])
                if out(j) and out(j) != out(g):
                    nd += 50                        # rather not over a way out that is not wanted
                if nd < dist.get(j, 1e18):
                    dist[j] = nd
                    prev[j] = (i, mid)
                    heapq.heappush(pq, (nd + math.hypot(cen[j][0] - cen[g][0], cen[j][1] - cen[g][1]), j))
        if g not in dist:
            return None
        pts = [tuple(goal[:2])]
        while g != s:
            g, mid = prev[g]
            pts.append(mid)
        return pts[::-1]


_floor = None, None


def floor_of(mesh):
    global _floor
    if _floor[0] is not mesh:
        _floor = mesh, Floor(mesh)
    return _floor[1]


def find_path(mesh, start, goal, y_hint=None):
    """The way over the floor's triangles, past what is BLOCKED; waypoints (x, z)."""
    return floor_of(mesh).path(start, goal, y_hint, BLOCKED)


def go_to(ctl, x, z, y=None, tol=0.4, stop=None, mesh=None, replans=8, speed=1.0, m=None):
    """Path-find over the floor and walk the waypoints; when a waypoint is not reached, plan
    again from where the player is.  Returns (state, reached)."""
    global BLOCKED
    mesh = mesh or with_lifts(floor_mesh(ctl), lift_heights(ctl))
    st = ctl(op="state")
    map_name = st.get("map")
    global _blocked_map
    if map_name != _blocked_map:   # another room: its own list (the old one was saved as it grew)
        _blocked_map = map_name
        BLOCKED[:] = []   # not kept across runs: what blocked (NPCs, debris, a closed door) moves
    for _ in range(replans + 1):
        p = st["player"]
        if math.hypot(p[0] - x, p[2] - z) < tol:
            return st, True
        path = find_path(mesh, (p[0], p[2], p[1]), (x, z), y)
        if not path:
            st = walk_to(ctl, x, z, tol=tol, stop=stop, m=m)
            p = st["player"]
            if math.hypot(p[0] - x, p[2] - z) < tol or not BLOCKED or (stop and stop(st)) or st.get("mode") != 2 or st.get("map") != map_name:
                return st, math.hypot(p[0] - x, p[2] - z) < tol
            # straight at it met a wall, and what was marked shut can shut her in (a fight leaves her by a corner, a dead
            # end's mouth; pass2: cf0241's crates, cf1440's dead-end tip): planned again over the floor alone
            BLOCKED[:] = []
            st = ctl(op="state")
            continue
        ok = True
        for k, (wx, wz) in enumerate(path):
            last = k == len(path) - 1
            wt = tol if last else 0.8
            st = walk_to(ctl, wx, wz, tol=wt, stop=stop, max_steps=60 if speed >= 1 else int(60 / speed), speed=speed, m=m)
            if (stop and stop(st)) or st.get("mode") != 2 or st.get("map") != map_name:
                return st, False
            p = st["player"]
            if math.hypot(p[0] - wx, p[2] - wz) > wt + 0.4 and _windows_open(ctl):
                return st, False   # an event talks: not a wall
            if math.hypot(p[0] - wx, p[2] - wz) > wt + 0.4:
                # could not get there: block the spot between here and the waypoint, then re-plan
                bx, bz = p[0] + (wx - p[0]) * min(1.0, 0.8 / max(1e-6, math.hypot(wx - p[0], wz - p[2]))), \
                         p[2] + (wz - p[2]) * min(1.0, 0.8 / max(1e-6, math.hypot(wx - p[0], wz - p[2])))
                BLOCKED.append((bx, bz, p[1]))
                ok = False
                break
        if ok:
            p = st["player"]
            return st, math.hypot(p[0] - x, p[2] - z) < tol + 0.4
    return st, False


MAPUNIT_SIZE = 0x300


def units(ctl):
    """Usable map units (switches, item boxes, save points...): game.c checkItemBox's filter."""
    base = ctl(op="sym", name="MapUnit")["addr"]
    raw = b""
    total = 64 * MAPUNIT_SIZE
    off = 0
    while off < total:
        m = min(65536, total - off)
        raw += bytes.fromhex(ctl(op="peek", addr=base + off, n=m)["hex"])
        off += m
    out = []
    for i in range(64):
        u = raw[i * MAPUNIT_SIZE:(i + 1) * MAPUNIT_SIZE]
        flags = struct.unpack_from("<I", u, 0)[0]
        ident = struct.unpack_from("<h", u, 0xA4)[0]
        if ident == -1 or not (flags & 0x08000000) or u[0xA2] != 0:
            continue
        x, y, z = struct.unpack_from("<3f", u, 0x10)
        ex, _, ez = struct.unpack_from("<3f", u, 0xB0)
        out.append({"i": i, "id": ident, "x": x, "y": y, "z": z, "reach": max(ex, ez)})
    return out


def interact(ctl, x, z, y=None, reach=1.0, stop=None, m=None):
    """Walk next to (x, z), face it by pushing towards it, press CIRCLE.  m: the stick's ways (learn_map), known
    before: probed beside furniture they come out wrong."""
    st, ok = go_to(ctl, x, z, y=y, tol=max(0.6, reach), stop=stop, m=m)
    if st.get("mode") != 2:
        return st
    st = walk_to(ctl, x, z, tol=0.9, max_steps=40, stop=stop, m=m)
    if st.get("mode") != 2:
        return st
    face(ctl, x, z)   # (the way there may end beside it, still looking along that way)
    return ctl(op="press", buttons="CIRCLE", hold=2, gap=20)


def script_actors(ctl):
    """Actors the field's CIRCLE (checkTalk) or contact (checkTouch) would trigger (game.c):
    talk: a talk handler (+0x9f4) and script flag 0x10000 (+0x124); touch: active (+0x9f8)
    and script flag 0x20000.  Within ~1.1 of the player, facing it (talk), |dy| <= 2."""
    raw = b""
    total = 64 * ACTOR_SIZE
    off = 0
    while off < total:
        n = min(65536, total - off)
        raw += _peek(ctl, "actor", off, n)
        off += n
    pptr = struct.unpack("<I", bytes.fromhex(ctl(op="peek", addr="GameLoopState", off=4, n=4)["hex"]))[0]
    base = ctl(op="sym", name="actor")["addr"]
    me = raw[(pptr - base):(pptr - base) + ACTOR_SIZE] if base <= pptr < base + total else None
    my_group = me[0x80] if me else None
    out = []
    for i in range(64):
        a = raw[i * ACTOR_SIZE:(i + 1) * ACTOR_SIZE]
        if struct.unpack_from("<h", a, 0x86)[0] == 0 or a[0x80] == my_group:
            continue
        sf = struct.unpack_from("<I", a, 0x124)[0]
        talk = bool(sf & 0x10000) and struct.unpack_from("<I", a, 0x9F4)[0] != 0
        touch = bool(sf & 0x20000) and struct.unpack_from("<i", a, 0x9F8)[0] != 0
        if not (talk or touch):
            continue
        x, y, z = struct.unpack_from("<3f", a, 0x10)
        out.append({"i": i, "group": a[0x80], "x": x, "y": y, "z": z, "talk": talk, "touch": touch})
    return out


def follow(ctl, x, z, y=None, tol=0.2):
    """Walk the planner's waypoints one by one at a tight tolerance (rooms where go_to's
    corner cutting snags on furniture: the D3 side rooms)."""
    mesh = floor_mesh(ctl)
    p = ctl(op="state")["player"]
    path = find_path(mesh, (p[0], p[2], p[1]), (x, z), y) or [(x, z)]
    m = learn_map(ctl)
    st = None
    for wx, wz in path:
        st = walk_to(ctl, wx, wz, tol=tol, max_steps=40, m=m)
        if st.get("mode") != 2:
            break
    return st
