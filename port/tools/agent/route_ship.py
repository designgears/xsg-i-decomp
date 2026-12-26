"""The end of the Cathedral Ship to the Durandal, in legs as route.py plays them: the Gargoyle in cf1510 (cf9014, the Log's
point 175) and the story after it, to ev3000 (point 197, where route_middle.py's m_start begins).

    python3 route_ship.py                    the legs, and what each one checks at its end
    python3 route_ship.py LEG [LEG ...]      play these legs, each from the save the leg before it left
    python3 route_ship.py --from LEG         that leg and the ones after it, until one fails

route.py's machinery with route_hunt.py's steps and the auto battle on; the saves are <route dir>/ship_<leg>.xsgsave.  The
first one, ship_start, is not played: a copy of route_hunt's hunt_lift save (cf1510, at the Gargoyle's door).
"""
import filecmp
import os
import shutil
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import route  # noqa: E402
import route_hunt  # noqa: E402
from route import expect, say  # noqa: E402
from wingame import ROOT  # noqa: E402

LIFT_SAVE = os.path.join(ROOT, ".work", "route", "hunt_lift.xsgsave")


def the_gargoyle():
    """cf1510's door (route_hunt.through_the_door's way in): ev2540 (175), cf9014's fight, then the scenes with no field
    between them, ev2560 to ev2640 (176 to 196), whose end is the story's save screen ("The story continues after
    this."): end_leg saves there, and that save starts ev3000 (197) when loaded."""
    route_hunt.kosmos_for_shion()
    route_hunt.refill()
    route.goto_trigger(1)
    for _ in range(8):
        if route.c.g.pm_screen() == 3:
            break
        st = route.auto(60000)
        expect(st["scene"].startswith(("ev", "cf9014")) or route.c.g.pm_screen() == 3,
               "the scenes after the door, with no field between them")
    expect(route.c.g.pm_screen() == 3, "the story's save screen after ev2640")
    say("  at the part's end", route.state(), "point", route.point())


LEGS = [
    ("ship_start", [], {}),
    # helped: cheat.one_hit.  The auto battle loses cf9014 to a party at the route's levels more often than not (the
    # Gargoyle with two Oudogogue that heal it); a player trains or takes it again
    ("ship_boss", [the_gargoyle], {"from": "hunt_lift", "flags": {175: 1, 196: 1}, "auto_battle": True, "cheats": ["one_hit"]}),
]


def main():
    os.makedirs(route.SHOTS, exist_ok=True)
    route.LEGS[:] = LEGS
    route.SLOW.clear()
    route.RETRIES = 2
    start = os.path.join(route.ROUTE, "ship_start.xsgsave")
    # hunt_lift's save, from this route dir if it has one (route_all puts it there: ship_boss's "from"), else .work/route's
    lift = os.path.join(route.ROUTE, "hunt_lift.xsgsave")
    lift = lift if os.path.exists(lift) else LIFT_SAVE
    if not os.path.exists(start) or not filecmp.cmp(start, lift, shallow=False):
        shutil.copy(lift, start)
    names = [n for n, _, _ in LEGS]
    args = sys.argv[1:]
    if not args:
        for n, steps, want in LEGS:
            print(f"{n:16} {' '.join(f.__name__ for f in steps):60} {want}")
        return
    todo = names[names.index(args[1]):] if args[0] == "--from" else args
    if "ship_start" in todo:
        raise SystemExit("ship_start is hunt_lift's save, not a leg to play")
    if len(todo) == 1:
        route_hunt.leg_shots = os.path.join(route.SHOTS, todo[0])
        os.makedirs(route_hunt.leg_shots, exist_ok=True)
        route.play_leg(names.index(todo[0]))
        return
    for n in todo:   # a process each: each leg has its own 120 s
        if subprocess.run([sys.executable, os.path.abspath(__file__), n]).returncode:
            raise SystemExit(f"the leg {n} failed")


if __name__ == "__main__":
    main()
