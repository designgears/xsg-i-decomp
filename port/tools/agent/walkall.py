"""Does the player ever get stuck?  Goes from field scene to field scene (xsg_room_go, rooms.c), walks about in each
one at random, and looks for places from where no direction leads anywhere: "runs in place" (#3).

    walkall.py OUT.jsonl [cf2120 cf2120:3 ...]      default: every cfNNNN on the disc below cf9000
    --frames N (900)   how long to walk in each       --seed N       --slice I/N   every Nth scene, from the Ith
    --debug KEY=VALUE  a [debug] setting for the run

A crash leaves its log beside OUT.  One line of JSON per scene: where it started, how far it came, the places it stuck, the scenes its doors led to.
Doors are taken as they come: the walk goes on behind them, and that way every entrance gets its turn.
A scene whose script never gives the controls (flag 0x8000: many do so only at their point of the story) counts as
"no walking", not as stuck. """
import json
import math
import os
import random
import re
import shutil
import struct
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from wingame import RUNS, WinGame

DIRS = [(int(round(128 + 127 * math.sin(a * math.pi / 4))), int(round(128 - 127 * math.cos(a * math.pi / 4)))) for a in range(8)]
BUSY = 0x1000 | 0x8000                      # GameLoopState.flags: a talk; the scene's script has the controls


def flags(g): return g.u32("GameLoopState", 0x10)


def caught(g):
    """An enemy has her, or a ladder: enepc[].encount_lock."""
    return g.s16(g.addr("enepc") + g.u8(g.u32("GameLoopState", 4) + 0x80) * 0x38B0 + 0x3830) != 0


def free(g): return g.mode() == 2 and g.player_pos() and not flags(g) & BUSY and g.pm_screen() == 0 and not caught(g)


def go(g, scene, entrance=-1):
    quiet(g)
    num = int(scene[2:]) + (0x10000000 if scene[:2] == "ev" else 0)
    g.poke(g.addr("xsg_room_go_in"), struct.pack("<i", entrance))
    g.poke(g.addr("xsg_room_go"), struct.pack("<i", num))
    g.step(0, n=4)
    if not g.until(lambda g: g.scene == scene and free(g) and any(g.player_pos()), limit=1500, n=6) and not (g.scene == scene and free(g)):
        return False                        # (some scenes do start her at 0, 0, 0)
    g.step(0, n=60)                         # the scene's script may still be placing her
    return quiet(g) and g.scene == scene


def quiet(g):
    """Talks and events out of the way: Circle until she may walk again."""
    for _ in range(40):
        if free(g):
            return True
        if g.pm_screen():                   # somebody opened a shop
            g.ui("back")
            g.step(0, n=30)
            continue
        g.step("CIRCLE", n=3)
        g.step(0, n=12)
    return False


def alone(g):
    """The enemies off the map: no fights."""
    me, base = g.u32("GameLoopState", 4), g.addr("actor")
    for i in range(64):
        a = base + i * 0xA70
        if a != me and g.s16(a + 0x86) and g.u32(a) & 0x20000:      # enemy_system_init.c
            g.poke(a + 0x10, struct.pack("<f", 900.0))
            g.poke(a + 0x18, struct.pack("<f", 900.0))
    g.step(0, n=2)


def leads(g, d, n=10):
    a = g.player_pos()
    g.step(0, lx=d[0], ly=d[1], n=n)
    b = g.player_pos()
    return math.dist(a, b) if a and b else 9.0


def target(g):
    """Is a thing marked that Square destroys (MapUnit[].flags 0x40000)?"""
    at = g.addr("MapUnit")
    return any(g.u32(at + i * 0x300) & 0x40000 for i in range(64))


def stuck(g):
    """No direction leads away from here, and there is nothing to shoot out of the way: some doors lead to where a crate
    stands (it is back after every change of room, in the original as well), and Square frees her."""
    for _ in range(4):
        if any(leads(g, d) >= 0.05 for d in DIRS) or not free(g):
            return False
        if not target(g):
            return True
        g.step("SQUARE", n=4)
        g.step(0, n=100)
    return True


def floor(g):
    """What her floor query says (Undulate.c, actor + 0x4C8): "none", when she stands on no triangle"""
    q = g.peek(g.u32("GameLoopState", 4) + 0x4C8, 0x18)
    return "none" if not struct.unpack_from("<I", q)[0] else f"{struct.unpack_from('<f', q, 0x14)[0]:.2f}"


def walk(g, scene, frames, rng):
    alone(g)
    home = g.player_pos()
    out = {"scene": scene, "map": g.map, "home": [round(v, 4) for v in home], "came": 0.0, "stuck": [], "doors": []}
    if stuck(g):
        out["stuck"].append({"at": [struct.pack("<f", v).hex() for v in home], "pos": out["home"], "first": True, "floor": floor(g)})
    end, d, here = g.frame + frames, rng.choice(DIRS), scene
    while g.frame < end and len(out["stuck"]) < 4:
        if g.mode() == 5:
            out["lost"] = f"a fight in {g.scene}"
            break
        if not free(g) and not quiet(g):
            out["lost"] = f"mode {g.mode()} flags {flags(g):#x} screen {g.pm_screen()} in {g.scene}"
            break
        if g.scene != here:
            here = g.scene
            out["doors"].append(here)
            g.step(0, n=30)
            if len(out["doors"]) > 3 or not quiet(g):
                break
            alone(g)
            if stuck(g):
                p = g.player_pos()
                out["stuck"].append({"at": [struct.pack("<f", v).hex() for v in p], "pos": [round(v, 4) for v in p], "in": here, "from": out["doors"][-2:-1] or scene, "floor": floor(g)})
                break
            continue
        far = leads(g, d, rng.randint(8, 30))
        p = g.player_pos()
        if not p:
            continue
        if here == scene:
            out["came"] = round(max(out["came"], math.dist(p, home)), 2)
        if far < 0.05 and free(g) and g.scene == here:
            if stuck(g):
                p = g.player_pos()
                out["stuck"].append({"at": [struct.pack("<f", v).hex() for v in p], "pos": [round(v, 4) for v in p], "in": here, "floor": floor(g)})
                if here != scene:
                    break
                g.poke(g.u32("GameLoopState", 4) + 0x10, struct.pack("<3f", *home))
                g.step(0, n=4)
        if far < 0.4 or rng.random() < 0.3:
            d = rng.choice(DIRS)
    return out


def main():
    arg = sys.argv[1:]
    opt = {k: arg.pop(arg.index(k) + 1) for k in ("--frames", "--seed", "--slice", "--debug") if k in arg}
    arg = [a for a in arg if not a.startswith("--")]
    out, scenes = arg[0], arg[1:]
    frames, seed = int(opt.get("--frames", 900)), opt.get("--seed", "1")
    done = set()
    if os.path.exists(out):
        done = {json.loads(l)["asked"] for l in open(out)}
    while True:
        try:
            left = run(out, scenes, done, frames, seed, opt.get("--slice"), dict([opt["--debug"].split("=")]) if "--debug" in opt else {})
        except (EOFError, RuntimeError, OSError, MemoryError) as e:     # a crash or a hang: on with the next one
            print("again:", type(e).__name__, str(e)[:200].replace("\n", " "), flush=True)
            log = os.path.join(RUNS, name_of(out), "xsg.log")
            if "in a fight" not in str(e) and os.path.exists(log):      # the next start writes over it
                shutil.copy(log, f"{out}.{time.strftime('%H%M%S')}.log")
            left = 1
        if not left:
            return


def name_of(out): return "walk_" + re.sub(r"\W", "_", os.path.basename(out))


def run(out, scenes, done, frames, seed, part, debug):
    with WinGame.start(name_of(out), display={"ui": "modern"}, renderer={"native": "0"}, game={"fps_limit": "uncapped"},
                       debug={"jump": "cf9051", "skip_events": "1", "give_all": "1", "fast_until": "99999999", "scene_list": "1", "timeout": "36000", **debug}) as g:
        g.enter_room(pad="")
        g.until(free, limit=3000)
        if not scenes:
            have = re.findall(r"\[room\] exists (cf\d+)", open(g.log, encoding="utf-8", errors="replace").read())
            scenes += [s for s in have if int(s[2:]) < 9000]
            if part:
                i, n = map(int, part.split("/"))
                scenes[:] = scenes[i::n]
        for asked in scenes:
            if asked in done:
                continue
            done.add(asked)                 # also when it takes the game down
            scene, _, entrance = asked.partition(":")
            t = time.time()
            rec = {"asked": asked, "failed": "the game went down"}
            try:
                ok = go(g, scene, int(entrance) if entrance else -1)
                for e in range(6):          # nobody placed her there: 0, 0, 0 and no floor.  Another entrance
                    if entrance or not ok or any(g.player_pos()) or floor(g) != "none":
                        break
                    asked = f"{scene}:{e}"
                    ok = go(g, scene, e)
                if ok:
                    rec = {"asked": asked, **walk(g, scene, frames, random.Random(seed + asked))}
                else:
                    rec = {"asked": asked, "failed": f"no walking: mode {g.mode()} flags {flags(g):#x} screen {g.pm_screen()} in {g.scene}"}
                    quiet(g)
            finally:
                rec["s"] = round(time.time() - t, 1)
                with open(out, "a") as f:
                    f.write(json.dumps(rec) + "\n")
                print(json.dumps(rec), flush=True)
            if g.mode() == 5:
                raise RuntimeError("in a fight")        # the quickest way out: a new game
    return 0


if __name__ == "__main__":
    main()
