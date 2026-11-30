"""Play on its own: autoplay (text, menus, cutscenes, battles), then explore the room.

    python3 play.py [--hours H]

In the field it picks the nearest target not yet done, in this order:
  1. walk-in triggers (walk-mesh attributes, game.c checkAttr) never stood on
  2. talk actors (CIRCLE, checkTalk) and touch actors (contact, checkTouch) not yet tried
  3. usable map units (item boxes, checkItemBox)
  4. triggers known to lead to another scene, least recently used first (to move on)
A target counts as done only when the player really got there; a target that cannot be
reached is retried up to three times.  Which trigger led to which scene is remembered.
"""
import argparse
import json
import math
import os
import sys
import time

sys.path.insert(0, os.path.dirname(__file__))
import autoplay  # noqa: E402
import nav  # noqa: E402

STATE = "/srv/projects/xsg-i-decomp/.work/agent/progress.json"
SHOTS = "/srv/projects/xsg-i-decomp/.work/agent/shots"


def load():
    try:
        p = json.load(open(STATE))
    except (OSError, ValueError):
        p = {}
    for k in ("done", "fails", "edges", "used"):
        p.setdefault(k, {})
    p.setdefault("log", [])
    return p


def save(p):
    json.dump(p, open(STATE, "w"), indent=1)


def say(*a):
    print(time.strftime("%H:%M:%S"), *a, flush=True)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--hours", type=float, default=1.0)
    a = ap.parse_args()
    ctl = autoplay.Ctl()
    prog = load()
    end = time.time() + a.hours * 3600
    while time.time() < end:
        st = autoplay.run(ctl, max_frames=30000, quiet=True)
        if st.get("mode") != 2:
            continue
        room = st["scene"] + "/" + st["map"]
        done = prog["done"].setdefault(room, [])
        fails = prog["fails"].setdefault(room, {})
        edges = prog["edges"].setdefault(room, {})
        p = st["player"]
        dist = lambda t: math.hypot(t["x"] - p[0], t["z"] - p[2])

        cands = []
        for k, v in nav.triggers(ctl).items():
            name = f"trig{k}"
            if name not in done and fails.get(name, 0) < 3:
                cands.append((0, dist(v), name, "trigger", v))
        for s in nav.script_actors(ctl):
            name = f"actor{s['group']}"
            if name not in done and fails.get(name, 0) < 3:
                cands.append((1, dist(s), name, "talk" if s["talk"] else "touch", s))
        for u in nav.units(ctl):
            name = f"unit{u['i']}"
            if name not in done and fails.get(name, 0) < 3:
                cands.append((2, dist(u), name, "unit", u))
        for x in nav.actors(ctl):
            if not x["enemy"] and not x["player"]:
                name = f"npc{x['number']}"
                if name not in done and fails.get(name, 0) < 3:
                    cands.append((2, dist(x), name, "talk", x))
        if not cands:
            # move on: a trigger known to change the scene, least recently used
            trig = nav.triggers(ctl)
            outs = [(prog["used"].get(room + "/" + k, 0), k) for k in edges if k[4:].isdigit() and int(k[4:]) in trig]
            if outs:
                _, name = min(outs)
                v = trig[int(name[4:])]
                cands.append((3, 0, name, "trigger", v))
        if not cands:
            ctl(op="shot", path=os.path.join(SHOTS, "stuck.png"))
            say("STUCK", room, json.dumps(st), "done", done, "fails", fails, "edges", edges)
            break
        cands.sort(key=lambda c: (c[0], c[1]))
        _, _, name, kind, t = cands[0]
        say(room, "->", kind, name, (round(t["x"], 1), round(t.get("y", 0), 1), round(t["z"], 1)))
        here = lambda s: s.get("mode") == 2 and s["scene"] == st["scene"] and s["map"] == st["map"]
        if kind == "trigger":
            s2, ok = nav.go_to(ctl, t["x"], t["z"], y=t.get("y"), tol=0.4, stop=lambda s: not here(s))
        elif kind == "touch":
            s2, ok = nav.go_to(ctl, t["x"], t["z"], y=t.get("y"), tol=0.3, stop=lambda s: not here(s))
        else:
            s2 = nav.interact(ctl, t["x"], t["z"], y=t.get("y"), reach=1.0, stop=lambda s: not here(s))
            ok = True
        moved = not here(s2) and s2.get("mode") == 2 and (s2["scene"], s2["map"]) != (st["scene"], st["map"])
        if moved:
            edges[name] = s2["scene"] + "/" + s2["map"]
        prog["used"][room + "/" + name] = time.time()
        if ok or not here(s2):
            if name not in done:
                done.append(name)
        else:
            fails[name] = fails.get(name, 0) + 1
            say("   not reached", name, "at", [round(v, 1) for v in s2["player"]])
        prog["log"].append([s2["frame"], room, name, kind, ok])
        save(prog)


if __name__ == "__main__":
    main()
