"""The automatic player (playthrough.py), and what it once found: about three minutes.

    python port/tools/agent/tests/test_playthrough.py       (XSG_WIN_DIR: the build)
"""
import argparse
import os
import struct
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
import playthrough as P
from allevents import number, to_field


def start(name, scene, skip):
    w = P.Watch(name)
    g = P.Game.start(name, game={"fps_limit": "uncapped", "movies": "0"}, display={"ui": "modern"},
                     debug={"jump": scene, "give_all": "1", "skip_events": "jump", "ui_size": "1280x720", "fast_until": "99999999"})
    g.hud = P.Hud(g)
    w.attach(g)
    g.enter_room(pad="")
    return g, w, P.Player(g, w, argparse.Namespace(seed=1, skip=skip, news=8))


def go(g, p, scene):
    assert to_field(g, p), f"no way back to the field from {g.scene}"
    g.poke(g.addr("xsg_room_go_in"), struct.pack("<i", -1))
    g.poke(g.addr("xsg_room_go"), struct.pack("<i", number(scene)))
    assert g.until(lambda g: g.scene == scene, limit=3000, n=4), f"never in {scene}"


def plays():
    """Four minutes in the Encephalon: it gets about, and nothing is wrong."""
    g, w, p = start("test_player", "cf0240", 1)
    with g:
        end = p.play(4)
        used = sum(n for k, n in p.count.items() if k.startswith("used "))
        assert end == "time" and (used or p.count["battles"]), (end, dict(p.count))
        assert not w.seen, dict(w.seen)


def marks():
    """The game's own font page (0xD1xx, 0xD2xx) in a text: quotes, not question marks (pm_common.c pm_text)."""
    g, w, p = start("test_marks", "cf9051", 1)
    with g:
        go(g, p, "cf0210")
        got = set()
        for _ in range(400):
            got |= {s for s in P.texts(g.hud.read()) if "Tutorial" in s}
            if any(s.endswith('"') for s in got):
                return
            g.step(0, n=4)
        raise AssertionError(got)


def lifts():
    """The Elsa's machine room is three floors with two lifts between them: down one, across, up the other (it once
    stood there for good, nav.Floor)."""
    g, w, p = start("test_lifts", "cf9051", 1)
    with g:
        go(g, p, "cf0621")
        first = len(p.scenes)
        for _ in range(20):
            p.play(0.5)
            floors = {at[1] for at in p.known if at[0] == "cf0621"}
            if len(floors) == 3 or "cf0571" in p.scenes[first:]:
                return
        raise AssertionError((floors, p.scenes))


def film():
    """ev3091's film unit takes over a crate's record (cf1210): its first update came before the script (unit6003.c)."""
    g, w, p = start("test_film", "cf9051", 1)
    with g:
        go(g, p, "ev3033")
        go(g, p, "ev3090")
        g.step(0, n=60)
        while g.scene == "ev3090":
            g.step("TRIANGLE", n=40)
            g.step(0, n=8)
        g.step(0, n=200)
        assert g.scene == "ev3091", g.scene


if __name__ == "__main__":
    for f in (marks, film, lifts, plays):
        f()
        print(f.__name__, "ok", flush=True)
