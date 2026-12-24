"""Every ladder of the game, climbed once up and once down (#3: one of them stopped at an invisible ceiling).

    ladders.py OUT.jsonl [cf2450 ...]       default: every cfNNNN on the disc below cf9000
    --slice I/N   every Nth scene, from the Ith      --shots DIR   a picture at the top and at the foot of each
    --only 2,3    these ladders of the scenes named (a climb may start an event, and the rest of them have to wait)

A ladder is a strip of floor with an attribute of 0x100000 + its number << 16 (get_ladder.c), up which the script lets
her climb so far (Map_Command_Ladder: direction, height); where she can get on and off are strips of 0x200000 + the
way to look.  One line of JSON per ladder: from where to where she came each way, or what stopped her.
Scenes that share a map and the same ladders are climbed once.
"""
import json
import math
import os
import re
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import nav
import walkall as W
from winctl import Ctl, place
from wingame import WinGame

TABLE = 0x29FA0             # GameLoopState: direction s8[16], bottom exit u8[16], height f32[16]
STATE = 0x3830              # enepc[player]: 0 on foot, 4..6 on the ladder, 7 getting off, 8 left it for a scene
UP = {0: (128, 0), 1: (255, 128), 3: (0, 128)}          # the stick, by the ladder's direction (On_Ladder)
DOWN = {0: (128, 255), 1: (0, 128), 3: (255, 128)}
FACE = {0: math.pi, 1: math.pi / 2, 2: 0.0, 3: -math.pi / 2}


def table(g):
    b = g.peek(g.addr("GameLoopState") + TABLE, 0x60)
    d, e, h = struct.unpack_from("<16b", b), struct.unpack_from("<16B", b, 16), struct.unpack_from("<16f", b, 32)
    return {i: (d[i], e[i], round(h[i], 3)) for i in range(16) if h[i]}


def strips(mesh):
    """The ladders' triangles by number, and the places to get on and off."""
    on, off = {}, []
    for t in mesh:
        a = t[3] & 0xFFFFFFFF
        if 0x100000 <= a <= 0x1F0000 and not a & 0xFFFF:
            on.setdefault(a >> 16 & 15, []).append(t)
        elif 0x200000 <= a <= 0x230000 and not a & 0xFFFF:
            off.append((a >> 16 & 3, t))
    return on, off


def own_floor(g):
    """Some rooms have several floors, and the script says on which one she is (cf1490): the one with the ladders."""
    head = g.u32("CurrentColiHead")
    h = g.peek(head, 24)
    first = struct.unpack_from("<I", h, 4)[0]
    for k in range(h[1]):
        n, _, _, _, tris, table = struct.unpack("<HHIIII", g.peek(first + 20 * k, 20))
        if any(0x100000 <= g.u32(table + 8 * g.u16(tris + 0x18 * i)) <= 0x1F0000 for i in range(n) if table):
            g.poke(g.u32("GameLoopState", 4) + 0x4C8 + 0x18, struct.pack("<I", first + 20 * k))
            return


def middle(tris):
    p = [v for t in tris for v in t[:3]]
    lo, hi = [min(v[k] for v in p) for k in range(3)], [max(v[k] for v in p) for k in range(3)]
    return [(a + b) / 2 for a, b in zip(lo, hi)], lo, hi


def state(g):
    me = g.u32("GameLoopState", 4)
    return g.s16(g.addr("enepc") + g.u8(me + 0x80) * nav.ENEPC_SIZE + STATE)


def climb(g, stick, limit=1500):
    """Hold the stick until she is off the ladder or comes no further -> what became of it."""
    still, last = 0, None
    end = g.frame + limit
    while g.frame < end:
        g.step(0, lx=stick[0], ly=stick[1], n=6)
        if g.mode() != 2 or g.pm_screen():
            return f"mode {g.mode()}"
        s, p = state(g), g.player_pos()
        if s in (0, 7, 8):
            g.step(0, n=40)
            return "off" if s != 8 else "scene"
        still = still + 1 if last and abs(p[1] - last[1]) < 1e-3 else 0
        last = p
        if still > 12:
            return "stands still"
    return "takes for ever"


def near_ends(ladder, off):
    """The strips to get on and off beside a ladder, by height."""
    c, lo, hi = middle(ladder)
    ends = []
    for way, t in off:
        m, a, b = middle([t])
        if max(lo[0] - b[0], a[0] - hi[0], 0) < 1.3 and max(lo[2] - b[2], a[2] - hi[2], 0) < 1.3:
            ends.append((round(m[1], 2), way, m))
    return sorted(ends)


def again(g, scene):
    """The room anew: she may still hang on the last ladder, or have left by it."""
    if not W.go(g, scene) and (g.scene != scene or not g.player_pos()):
        return False
    W.alone(g)
    own_floor(g)
    return True


def try_one(g, i, how, tris, off, shots, name):
    way, exits, height = how
    c, lo, hi = middle(tris)
    out = {"ladder": i, "way": way, "height": height, "bottom_exit": exits, "at": [round(v, 2) for v in c], "y": [round(lo[1], 2), round(hi[1], 2)]}
    ends = near_ends(tris, off)
    out["ends"] = [e[0] for e in ends]
    if way not in UP:
        return {**out, "failed": "direction 2"}

    def on(x, y, z):
        place(g, x, y, z, FACE[way])
        g.step(0, n=6)
        if not state(g):
            return False
        g.until(lambda g: state(g) not in (1, 3), limit=300)
        g.step(0, n=30)
        return state(g) in (4, 5, 6)

    def out_of():
        """Off, wherever that is, for the next try"""
        p = g.u32("GameLoopState", 4)
        g.poke(g.addr("enepc") + g.u8(p + 0x80) * nav.ENEPC_SIZE + STATE, struct.pack("<h", 0))
        g.step(0, n=2)

    # up: she steps on at the foot, on the strip itself or from the place beside it
    foot = [(c[0], lo[1], c[2])] * 2 + [tuple(sum(v[k] for v in t[:3]) / 3 for k in range(3)) for t in tris] + [tuple(e[2]) for e in ends[:2]]
    out["up"] = "does not get on"
    for f in foot:
        if on(*f):
            a = g.player_pos()
            r = climb(g, UP[way])
            out["highest"] = round(g.player_pos()[1], 2) if g.player_pos() else None
            if r == "stands still":         # at the top she steps off to the side, where there is one
                p = g.player_pos()
                for h, _, m in ends[::-1]:
                    if h <= p[1] < h + 1:
                        s = (m[0] > p[0]) * 255 if way == 0 else (m[2] > p[2]) * 255
                        r = "to the side: " + climb(g, (s, 128) if way == 0 else (128, s), 300)
                        break
            b = g.player_pos()
            out["up"] = r
            out["up_from"], out["up_to"] = [round(v, 2) for v in a], [round(v, 2) for v in b] if b else None
            out["scene_after"] = g.scene
            if shots:
                g.shot(f"{shots}/{name}_{i}_top.png")
            break
        out_of()
    if not again(g, name):
        return out
    # down again: from the highest place to get on, else from the strip's top
    top = [tuple(e[2]) for e in ends[::-1][:2]] + [(c[0], hi[1], c[2])]
    out["down"] = "does not get on"
    for f in top:
        if on(*f):
            a = g.player_pos()
            r = climb(g, DOWN[way])
            b = g.player_pos()
            out["down"] = r
            out["down_from"], out["down_to"] = [round(v, 2) for v in a], [round(v, 2) for v in b] if b else None
            if shots:
                g.shot(f"{shots}/{name}_{i}_foot.png")
            break
        out_of()
    return out


def main():
    arg = sys.argv[1:]
    opt = {k: arg.pop(arg.index(k) + 1) for k in ("--slice", "--shots", "--native", "--only") if k in arg}
    arg = [a for a in arg if not a.startswith("--")]
    out, scenes = arg[0], arg[1:]
    done, seen = set(), set()
    if os.path.exists(out):
        for l in open(out):
            r = json.loads(l)
            done.add(r["scene"])
            seen.add(r.get("key"))
    while run(out, scenes, done, seen, opt):
        pass


def run(out, scenes, done, seen, opt):
    name = "ladders_" + re.sub(r"\W", "_", os.path.basename(out))
    try:
        with WinGame.start(name, renderer={"native": opt.get("--native", "0")}, game={"fps_limit": "uncapped", "autosave": "0"},
                           debug={"jump": "cf9051", "skip_events": "1", "give_all": "1", "fast_until": "99999999", "scene_list": "1",
                                  "timeout": "36000"}) as g:
            g.enter_room(pad="")
            g.until(W.free, limit=3000)
            c = Ctl(g)
            if not scenes:
                have = re.findall(r"\[room\] exists (cf\d+)", open(g.log, encoding="utf-8", errors="replace").read())
                scenes += [s for s in have if int(s[2:]) < 9000]
                if "--slice" in opt:
                    i, n = map(int, opt["--slice"].split("/"))
                    scenes[:] = scenes[i::n]
            for scene in scenes:
                if scene in done:
                    continue
                done.add(scene)
                rec = {"scene": scene}
                try:
                    walks = W.go(g, scene)
                    if not walks and (g.scene != scene or not g.player_pos()):
                        rec["failed"] = f"not there: mode {g.mode()} in {g.scene}"
                    else:
                        if not walks:
                            rec["busy"] = f"mode {g.mode()} flags {W.flags(g):#x}"
                        W.alone(g)
                        rec["map"] = g.map
                        t = table(g)
                        on, off = strips(nav.floor_mesh(c))
                        rec["key"] = f"{g.map} {sorted(t.items())}"
                        rec["strips"] = sorted(on)
                        rec["table"] = t
                        if rec["key"] not in seen:
                            seen.add(rec["key"])
                            rec["ladders"] = []
                            for i in sorted(on):
                                if i not in t or "--only" in opt and str(i) not in opt["--only"].split(","):
                                    continue
                                if not again(g, scene):
                                    break
                                rec["ladders"].append(try_one(g, i, t[i], on[i], off, opt.get("--shots"), scene))
                finally:
                    with open(out, "a") as f:
                        f.write(json.dumps(rec) + "\n")
                    if rec.get("ladders") or rec.get("failed"):
                        print(json.dumps(rec), flush=True)
                if g.mode() == 5:
                    raise RuntimeError("in a fight")
        return False
    except (EOFError, RuntimeError, OSError, MemoryError) as e:     # a crash or a hang: on with the next one
        print("again:", type(e).__name__, str(e)[:200].replace("\n", " "), flush=True)
        return True


if __name__ == "__main__":
    main()
