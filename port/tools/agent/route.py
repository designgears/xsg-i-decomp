"""The walkthrough as a script: each step is a small function, run in order.

    python3 route.py [FIRST_STEP]

Steps use the agent tools (autoplay, nav) and check what they expect (scene, map, flags);
a step that fails stops the run with a screenshot, so a failure is a place to look for a bug
in the port (or in the route).  Follows the GameFAQs walkthrough (Split_Infinity, #M001...).
"""
import os
import sys
import time

sys.path.insert(0, os.path.dirname(__file__))
import autoplay  # noqa: E402
import flags  # noqa: E402
import nav  # noqa: E402

SHOTS = "/srv/projects/xsg-i-decomp/.work/agent/shots"
c = None


def say(*a):
    print(time.strftime("%H:%M:%S"), *a, flush=True)


def state():
    return c(op="state")


def auto(frames=20000):
    return autoplay.run(c, max_frames=frames, quiet=True, idle_stop=60)


def expect(cond, what):
    if not cond:
        p = os.path.join(SHOTS, f"fail_{int(time.time())}.png")
        c(op="shot", path=p)
        raise SystemExit(f"FAILED: {what}; state {state()}; {p}")


def goto_trigger(k, scene_after=None, tries=6):
    st = state()
    here = (st["scene"], st["map"])
    for _ in range(tries):   # battles on the way: fight, then walk on
        t = nav.triggers(c)[k]
        nav.go_to(c, t["x"], t["z"], y=t["y"], tol=0.4,
                  stop=lambda s: s.get("mode") != 2 or (s["scene"], s["map"]) != here)
        s2 = auto(4000)
        if (s2["scene"], s2["map"]) != here:
            break
        if s2.get("mode") == 2 and not autoplay.windows(c):
            autoplay.unstick(c)
    if scene_after:
        expect(s2["scene"] == scene_after, f"trigger {k} should lead to {scene_after}")
    return s2


# ---- Mission 1: KOS-MOS simulator ----------------------------------------------------

def title():
    for _ in range(60):
        st = c(op="idle", n=30)
        if st["frame"] > 600:
            break
    c(op="press", buttons="START", hold=2, gap=120)
    c(op="press", buttons="CIRCLE", hold=2, gap=60)   # New Game
    st = auto(8000)
    expect(st["scene"] == "cf0210", "the tutorial room after the opening")


def tutorial():
    # talk to KOS-MOS: Switch to Real Combat (the 4th entry), fight, scene, briefing
    if not autoplay.windows(c):
        k = [a for a in nav.script_actors(c) if a["talk"]][0]   # KOS-MOS: the one actor with a talk handler
        nav.interact(c, k["x"], k["z"], y=k["y"])
    for _ in range(60):
        c(op="idle", n=8)
        w = autoplay.windows(c)
        if [x for x in w if x[3] == 1]:
            break
        if [x for x in w if x[3] in (0, 3, 4) and x[2] in (8, 0x11)]:
            c(op="press", buttons="CIRCLE", hold=2, gap=4)
    expect([x for x in autoplay.windows(c) if x[3] == 1], "KOS-MOS's menu")
    c(op="idle", n=10)
    c(op="press", buttons="DOWN", hold=2, gap=6)
    c(op="press", buttons="DOWN", hold=2, gap=6)
    c(op="press", buttons="DOWN", hold=2, gap=6)
    c(op="press", buttons="CIRCLE", hold=2, gap=20)
    st = auto(30000)
    expect(st["scene"] == "cf0230", "outside the ruins after the first battle")


def ruins():
    # "go N and thru the open garage door to enter the big building": trigger 1 (ST0230 entered 0)
    goto_trigger(1, "cf0240")


def building():
    # catwalk west, through the door (blown open if needed) to the outside path: trigger 3
    # (ST0240 entered 2 -> cf0250); the glass room (E door) is for later
    nav.BLOCKED.append((2.64, -9.12, 4.0))
    goto_trigger(3, "cf0250")


def outside():
    # cf0250: the path to the drone hangar; event 1901 at unit 4 -> Drone SPX (cf9002) -> cf0251
    # (played by hand so far; the save at cf0251's save point starts the next step)
    pass


LADDER_TOP = (4.25, 4.0, 0.85)    # cf0251: the ladder by the E stairs (y 4 <-> y 0)
LADDER_BOTTOM = (3.25, 0.0, 0.8)


def down_the_ladder():
    # "before going thru the door make use of the ladder nearby - climb down and exit thru S door"
    expect(state()["scene"] == "cf0251", "the hangar after Drone SPX")
    st = nav.climb(c, LADDER_TOP, LADDER_BOTTOM, down=True)
    expect(st["player"][1] < 0.3, "at the foot of the ladder")
    goto_trigger(3, "cf0241")


def vehicle():
    # "blow up the container nearby. Surprise!": map unit 11, hides drones (ST0241 broken(1))
    expect(state()["scene"] == "cf0241", "by the vehicle")
    st = nav.shoot(c, 11)
    st = auto(20000)
    expect(not [b for b in nav.breakables(c) if b["i"] == 11], "the container destroyed")
    goto_trigger(4, "cf0251")


def up_the_ladder():
    # "Return to the ladder, climb it and now take E door" (a Mj door: CIRCLE facing it)
    st = nav.climb(c, LADDER_TOP, LADDER_BOTTOM, down=False)
    expect(st["player"][1] > 3.7, "at the top of the ladder")
    goto_trigger(1, "cf0241")


def mission_key():
    # cf0241 upper floor, the glass room: blow up the closet (unit 12: broken(3), flag 1004),
    # take the MISSION KEY SI from the desk (KickEvent 3 -> KeyGet, flag 1001), then the
    # switch by the E door (KickEvent 2, flag 1003)
    nav.shoot(c, 12)
    auto(3000)
    expect(flags.get(c, 1004), "the closet blown up (flag 1004)")
    if not flags.get(c, 1001):
        nav.use_at(c, 0.25, -7.15, y=4.0)   # the desk is to the -z side
        auto(3000)
    expect(flags.get(c, 1001), "the Mission Key (flag 1001)")
    nav.use_at(c, 2.08, -9.15, y=4.0, dirs=((1, 0), (0, -1), (0, 1), (-1, 0)))
    auto(3000)
    expect(flags.get(c, 1003), "the door switch (flag 1003)")


SAVE_POINT_ID = 28678   # the yellow floating block: a map unit with this id (cf0251, cf0050...)


def save_point():
    import struct
    base = c(op="sym", name="MapUnit")["addr"]
    for i in range(64):
        u = bytes.fromhex(c(op="peek", addr=base + i * nav.MAPUNIT_SIZE, n=0x20)["hex"])
        if struct.unpack_from("<h", bytes.fromhex(c(op="peek", addr=base + i * nav.MAPUNIT_SIZE + 0xA4, n=2)["hex"]), 0)[0] == SAVE_POINT_ID:
            x, y, z = struct.unpack_from("<3f", u, 0x10)
            return x, y, z
    raise SystemExit("no save point in this room")


MEMCARD = "/srv/projects/xsg-i-decomp/.work/agent/mc"


def _card_mtime():
    m = 0
    for root, _, files in os.walk(MEMCARD):
        for f in files:
            m = max(m, os.path.getmtime(os.path.join(root, f)))
    return m


def save_game():
    """Save at the room's save point: memory card slot 1, the first file (overwritten).
    Done when the card's files change on disk (the save menu is no text window)."""
    import math
    x, y, z = save_point()
    before = _card_mtime()
    mesh = nav.floor_mesh(c)
    spots = []
    for r in (0.9, 1.3, 1.8):
        for k in range(12):
            a = k * math.pi / 6
            px, pz = x + r * math.cos(a), z + r * math.sin(a)
            if any(nav._inside((px, pz), t) and not (t[3] & 7) and abs(t[0][1] - y) < 1.0 for t in mesh):
                spots.append((px, pz))
    for px, pz in spots:
        st, ok = nav.go_to(c, px, pz, y=y, tol=0.25)
        if not ok:
            continue
        nav.walk_to(c, x, z, tol=0.1, max_steps=2)   # face it
        c(op="press", buttons="CIRCLE", hold=2, gap=40)
        if autoplay.windows(c):   # "Would you like to rest?": rest (Yes), then try again here
            for _ in range(6):
                c(op="press", buttons="CIRCLE", hold=2, gap=40)
            c(op="idle", n=60)
            nav.walk_to(c, x, z, tol=0.1, max_steps=2)
            c(op="press", buttons="CIRCLE", hold=2, gap=40)
            if autoplay.windows(c):
                continue
        c(op="idle", n=40)
        c(op="press", buttons="CIRCLE", hold=2, gap=90)    # MEMORY CARD slot 1
        c(op="press", buttons="CIRCLE", hold=2, gap=90)    # file No. 01
        c(op="press", buttons="UP", hold=2, gap=20)        # "Is this okay?" defaults to No
        c(op="press", buttons="CIRCLE", hold=2, gap=400)
        saved = _card_mtime() > before
        p = os.path.join(SHOTS, f"save_{int(time.time())}.png")
        c(op="shot", path=p)
        for _ in range(6):
            c(op="press", buttons="CIRCLE", hold=2, gap=40)
        for _ in range(4):
            c(op="press", buttons="CROSS", hold=2, gap=40)
        autoplay.unstick(c)
        if saved:
            say("  saved", p)
            return
    raise SystemExit("could not save")


def save_before_boss():
    # back through the E door (cf0241 trigger 2 -> cf0251), save, and return
    goto_trigger(2, "cf0251")
    save_game()
    goto_trigger(1, "cf0241")


def boss_door():
    # "head for the door you couldn't unlock before ... examine the red button to the right of
    # the door" (KickEvent 0: the Mission Key opens it, flag 1002) -> ev1031 -> Drone GX (cf9003)
    for _ in range(6):   # the drones on the way: fight, then walk on
        st, ok = nav.go_to(c, 10.4, -5.2, y=0.0, tol=0.3, stop=lambda s: s.get("mode") != 2)
        if ok:
            break
        auto(20000)
    for x, z in ((10.6, -5.4), (10.4, -5.2), (10.2, -5.0)):
        if nav.use_at(c, x, z, y=0.0, dirs=((0, -1), (1, 0))):
            break
    auto(6000)
    expect(flags.get(c, 1002), "the boss door open (flag 1002)")
    for _ in range(4):   # into the arena (cf0260); the fight starts halfway in (ev1031)
        if state()["scene"] != "cf0260":
            goto_trigger(1)
            continue
        st, _ = nav.go_to(c, 0.0, -1.0, y=0.0, tol=0.5, stop=lambda s: s.get("mode") != 2)
        if st["mode"] != 2:
            break
    st = auto(120000)
    expect(st["mode"] == 2, "Drone GX beaten (mode 0: game over)")


STEPS = [title, tutorial, ruins, building, outside, down_the_ladder, vehicle, up_the_ladder, mission_key,
         save_before_boss, boss_door]


def main():
    global c
    c = autoplay.Ctl()
    first = sys.argv[1] if len(sys.argv) > 1 else STEPS[0].__name__
    names = [f.__name__ for f in STEPS]
    for f in STEPS[names.index(first):]:
        say("step", f.__name__)
        f()
        say("  ok", state())


if __name__ == "__main__":
    main()
