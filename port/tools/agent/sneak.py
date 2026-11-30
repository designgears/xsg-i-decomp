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


def sneak_to(ctl, x, z, y=None, tol=0.5, home=None):
    """Returns (state, reached, alerted enemy indices)."""
    home = home or posts(ctl)
    hit = []

    def stop(s):
        if s.get("mode") != 2:
            return True
        a = alerted(ctl, home)
        hit[:] = a
        return bool(a)
    st, ok = nav.go_to(ctl, x, z, y=y, tol=tol, stop=stop, speed=SPEED)
    return st, ok, hit
