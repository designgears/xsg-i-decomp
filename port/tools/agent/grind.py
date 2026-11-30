"""Fight the field enemies of two adjacent rooms until the party reaches a level.

    python3 grind.py LEVEL TRIGGER_HERE TRIGGER_BACK [--min-hp 0.35]

Fights the nearest enemy (walk into it, autoplay the battle); with none left in the room,
takes TRIGGER_HERE to the next room, fights there, and comes back through TRIGGER_BACK (the
enemies of a room are placed again when it is entered).  Stops when every member has the
level, or when someone's HP is below --min-hp (heal first: the battles do not).
"""
import argparse
import os
import sys
import time

sys.path.insert(0, os.path.dirname(__file__))
import autoplay  # noqa: E402
import nav  # noqa: E402
import party  # noqa: E402


def say(*a):
    print(time.strftime("%H:%M:%S"), *a, flush=True)


def enemies(c):
    return [a for a in nav.actors(c) if a["enemy"] and not a["player"]]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("level", type=int)
    ap.add_argument("here", type=int)
    ap.add_argument("back", type=int, help="0: the trigger nearest the entry point")
    ap.add_argument("--min-hp", type=float, default=0.35)
    ap.add_argument("--max-battles", type=int, default=40)
    a = ap.parse_args()
    c = autoplay.Ctl()
    home = c(op="state")["scene"]
    battles = 0
    entry = c(op="state")["player"]
    while battles < a.max_battles:
        s = party.stats(c)
        say("party", {n: (v["lv"], v["hp"], v["max_hp"]) for n, v in s.items()})
        if all(v["lv"] >= a.level for v in s.values()):
            say("level reached")
            return
        if party.lowest(c) < a.min_hp:
            say("HP low: heal first")
            return
        es = enemies(c)
        if es:
            st = nav.fight_nearest(c)
            if st and st.get("mode") == 5:
                battles += 1
                st = autoplay.run(c, max_frames=20000, idle_stop=30, quiet=True)
                say("battle", battles, "won" if st.get("mode") == 2 else st)
                if st.get("mode") != 2:
                    return
            else:
                # could not reach it (another floor, behind a wall): try the other room
                es = []
        if not es:
            st = c(op="state")
            if st["scene"] == home:
                k = a.here
            elif a.back:
                k = a.back
            else:   # the way back: the trigger nearest to where the room was entered
                k = min(nav.triggers(c).items(),
                        key=lambda kv: (kv[1]["x"] - entry[0]) ** 2 + (kv[1]["z"] - entry[2]) ** 2)[0]
            t = nav.triggers(c)[k]
            scene = st["scene"]
            nav.go_to(c, t["x"], t["z"], y=t["y"], tol=0.4,
                      stop=lambda s: s.get("mode") != 2 or s["scene"] != scene)
            st = autoplay.run(c, max_frames=4000, idle_stop=30, quiet=True)
            entry = st["player"]
            say("room", st["scene"], "via trigger", k)
    say("battle limit")


if __name__ == "__main__":
    main()
