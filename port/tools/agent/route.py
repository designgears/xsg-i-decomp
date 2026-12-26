"""The walkthrough as a script, in legs: each step is a small function, a leg a few of them played in one run of the game.

    python3 route.py                    the legs, and what each one checks at its end
    python3 route.py LEG [LEG ...]      play these legs, each from the save the leg before it left
    python3 route.py --from LEG         that leg and the ones after it, until one fails

Every leg is a headless run of its own (wingame.py: the new engine, the modern interface).  It loads
.work/route/<the leg before>.xsgsave (the first leg starts a New Game at the title), plays its steps with the pad, checks
what each step expects (scene, map, flags) and at the end the leg's scene, flags and the Log's goal, that the game still
runs, that the picture is not black and that its log has no errors; then it saves .work/route/<leg>.xsgsave for the next
leg (save_anywhere, as a player can).  It ends within the 120 s a test may take (.work/test_seconds.txt): the game runs
unthrottled and the story scripts' pauses are skipped, except in steps where their timing matters (SLOW).
A step that fails stops the run with a picture: a place to look for a bug in the port (or in the route).
Some legs are helped where pad play cannot do it in time: a cheat for the run (a leg's "cheats": the setting
cheat.<name>, and its save is then marked as made with cheats) or a placement next to the line a story event waits at;
the leg's comment says so, and port/docs/TODO.md lists them under "The story, played".
.work/route/ (or XSG_ROUTE_DIR): the saves, route.log (what every leg did and saw), shots/ (<leg>.png at each end, fail_*.png).
Follows the GameFAQs walkthrough (Split_Infinity, #M001...).
"""
import math
import os
import re
import shutil
import struct
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import autoplay  # noqa: E402
import flags  # noqa: E402
import nav  # noqa: E402
from wingame import ROOT  # noqa: E402

ROUTE = os.environ.get("XSG_ROUTE_DIR") or os.path.join(ROOT, ".work", "route")   # another: a run that leaves .work/route alone
SHOTS = os.path.join(ROUTE, "shots")
SAVE, LOAD, NEWGAME = 3, 4, 8          # PmShared screens (pm_shared.h)
c = None


def say(*a):
    line = " ".join([time.strftime("%H:%M:%S")] + [str(x) for x in a])
    print(line, flush=True)
    with open(os.path.join(ROUTE, "route.log"), "a", encoding="utf-8") as f:
        f.write(line + "\n")


def state():
    return c(op="state")


RETRIES = 0   # fights lost that a route takes again (the defeat screen's first row, Try again), as a player would


def auto(frames=20000, shots=None):
    st = autoplay.run(c, max_frames=frames, shots=shots, quiet=True, idle_stop=60)   # (no pictures unless asked: each costs a moment)
    for _ in range(RETRIES):
        if not st.get("fight_lost"):
            break
        say("  fight lost: Try again")
        c.g.step(0, n=90)   # the defeat screen's rows come up
        c(op="press", buttons="CIRCLE", hold=3, gap=20)
        st = autoplay.run(c, max_frames=frames, shots=shots, quiet=True, idle_stop=60)
    expect(not st.get("fight_lost"), "no fight lost (the defeat screen is up)")
    return st


def expect(cond, what):
    if not cond:
        p = os.path.join(SHOTS, f"fail_{int(time.time())}.png")
        c(op="shot", path=p)
        raise SystemExit(f"FAILED: {what}; state {state()}; {p}")


def close_screens():
    """A native screen the story opened on the way (the mail reader, when a mail arrives): back out of it as a player
    would, with the interface's Back (the native screens take the UI's buttons, not the pad's).  True if one was open."""
    g = c.g
    if not g.pm_screen():
        return False
    say("  screen", g.pm_screen(), "open: back")
    for _ in range(8):   # a mail with a talk: Back starts the talk, Back again skips it, a third closes the reader
        g.ui("back")
        g.step(0, n=60)
        if not g.pm_screen():
            break
    expect(not g.pm_screen(), "the screen closed with Back")
    return True


def goto_trigger(k, scene_after=None, tries=6):
    st = state()
    here = (st["scene"], st["map"])
    walks = 0
    for _ in range(tries + 10):   # battles on the way: fight, then walk on; a walk a fight ended is not a failed try
        t = nav.triggers(c)[k]
        nav.go_to(c, t["x"], t["z"], y=t["y"], tol=0.4,
                  stop=lambda s: s.get("mode") != 2 or (s["scene"], s["map"]) != here)
        s2 = auto(4000)
        fought = s2.get("mode") == 5
        while s2.get("mode") == 5:   # a battle on the way: to its end
            s2 = auto(40000)
        expect(not s2.get("fight_lost"), "the battle on the way won (the defeat screen is up)")
        if fought:   # what stood in the way was often the enemy, gone now: the spots nav marked blocked are open again
            nav.BLOCKED[:] = []
        walks += not fought
        if walks > tries:
            break
        expect(s2.get("mode") != 0, "the battle on the way won (mode 0: game over)")
        if (s2["scene"], s2["map"]) != here:
            break
        if s2.get("mode") == 2:
            if close_screens():
                continue
            if not autoplay.unstick(c):   # a mail screen (its text counts as a window) holds the controls
                nav.unwedge(c)            # or she is wedged in the collision (logged)
    if scene_after:
        expect(s2["scene"] == scene_after, f"trigger {k} should lead to {scene_after}")
    return s2


# ---- Mission 1: KOS-MOS simulator ----------------------------------------------------

def boot(g):
    """The logos, then the title (with saves START goes on to them)."""
    from hudview import Hud
    g.hud = Hud(g)
    for v, b in ((300, "START"), (900, "START")):
        g.run_to(v)
        g.step(b, n=4)
    expect(g.until(lambda g: "title" in g.hud.read() or g.pm_screen(), limit=3000, n=10), "the title")
    g.step(0, n=60)


def onto(g, entry):
    """The title's entry (0 New Game, 1 Continue) chosen."""
    for _ in range(6):
        t = g.hud.read().get("title")
        if not t or t["sel"] == entry:
            return
        g.press("DOWN" if t["sel"] < entry else "UP", 2, 10)


def title():
    g = c.g
    boot(g)
    onto(g, 0)
    g.press("CIRCLE", 3, 60)          # New Game
    expect(g.until(lambda g: g.pm_screen() == NEWGAME, limit=600), "the New Game screen")
    g.step(0, n=60)
    g.ui("ok")                        # its Start has the focus: a plain new game (the native screens take the UI's buttons)
    expect(g.until(lambda g: g.pm_screen() == 0, limit=600), "the New Game screen left")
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
    # cf0250: the path to the drone hangar; crossing KickEvent 0 (the line x -5.75..-4.25 at z -0.25, up at y 4) jumps to
    # ev1901 (ST0250 KickEvent, flag 1020): Drone SPX (cf9002), then cf0251
    nav.go_to(c, -5.0, -1.2, y=4.0, tol=0.4, stop=lambda s: s.get("mode") != 2 or s["scene"] != "cf0250")
    agws_tutorial()
    st = auto(40000)
    expect(st.get("mode") != 0, "Drone SPX beaten (mode 0: game over)")
    expect(state()["scene"] == "cf0251", "the hangar after Drone SPX")


def agws_tutorial():
    """Drone SPX teaches the A.G.W.S.: it waits for Shion to board one (her Menu, the 4th entry) and turns no page of its
    own (battle pages, no text windows: CIRCLE turns them).  Then the A.G.W.S. and KOS-MOS attack until it falls."""
    import battle
    last, since, seen = None, 0, False
    for _ in range(3000):
        st = state()
        seen = seen or st["mode"] == 5
        if seen and st["mode"] != 5:
            return
        if not seen or [x for x in autoplay.windows(c) if x[3] in (0, 3, 4) and x[2] in (8, 0x11)]:
            c(op="press", buttons="CIRCLE", hold=1, gap=4)
            continue
        try:
            ms = battle.members(c)
            me = battle.acting(c, ms)
        except Exception:      # playerData not set up yet (the battle's opening)
            me = None
        unit = battle._u32(c, "pManUnit")
        if not me or (unit == last and st["frame"] - since < 400):   # a turn under way: act again only if it stays
            c(op="idle", n=10)
            continue
        last, since = unit, st["frame"]
        c(op="idle", n=30)
        for _ in range(4):
            c(op="press", buttons="CIRCLE", hold=2, gap=20)     # the tutorial's pages
        if me["chara"] == battle.SHION:                         # on foot: Menu, Board the A.G.W.S.
            c(op="press", buttons="CROSS", hold=2, gap=30)
            for b in ("DOWN", "DOWN", "DOWN", "CIRCLE"):
                c(op="press", buttons=b, hold=2, gap=12)
            for _ in range(4):
                c(op="press", buttons="CIRCLE", hold=2, gap=20)
        else:                                                   # the A.G.W.S. or KOS-MOS: near and far attacks
            for b in ("SQUARE", "TRIANGLE"):
                c(op="press", buttons=b, hold=2, gap=40)
    expect(False, "Drone SPX beaten")


LADDER_TOP = (4.25, 4.0, 0.85)    # cf0251: the ladder by the E stairs (y 4 <-> y 0)
LADDER_BOTTOM = (3.25, 0.0, 0.8)


def down_the_ladder():
    # "before going thru the door make use of the ladder nearby - climb down and exit thru S door"
    expect(state()["scene"] == "cf0251", "the hangar after Drone SPX")
    if state()["player"][1] > 5:   # by the save point: down the E stairs first (a waypoint missed at their head
        for wx, wz in ((3.3, -5.4), (5.0, -4.4), (5.0, -0.8), (4.6, 0.3)):   # blocks the planner's way down)
            nav.walk_to(c, wx, wz, tol=0.5, max_steps=60)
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


# where pressing CIRCLE at the save point worked (furniture blocks the usual ring of spots)
SAVE_SPOTS = {"MC_VOK05": [(0.0, 1.0)], "MC_VOK05B": [(0.0, 1.0)], "MC_VOK09B": [(-1.86, 0.58)],
              "MC_VOK09": [(-1.86, 0.58)]}


def save_game():
    """Save at the room's save point, as a player does: CIRCLE at it, rest, then the save screen, a new save."""
    import math
    g = c.g
    x, y, z = save_point()
    mesh = nav.floor_mesh(c)
    spots = []
    for r in (0.6, 0.9, 1.3, 1.8):
        for k in range(12):
            a = k * math.pi / 6
            px, pz = x + r * math.cos(a), z + r * math.sin(a)
            if any(nav._inside((px, pz), t) and not (t[3] & 7) and abs(t[0][1] - y) < 1.0 for t in mesh):
                spots.append((px, pz))
    known = SAVE_SPOTS.get(state()["map"], [])
    spots = known + spots
    for px, pz in spots:
        npcs = [(a["x"], a["z"]) for a in nav.script_actors(c) if abs(a["x"]) < 90]
        if any(math.hypot(px - ax, pz - az) < 1.2 or
               math.hypot((px + x) / 2 - ax, (pz + z) / 2 - az) < 0.8 for ax, az in npcs):
            continue   # someone stands there (or between): CIRCLE would talk to them
        st = nav.follow(c, px, pz, y=y, tol=0.2)   # furniture: tight waypoints
        p = st["player"] if st else state()["player"]
        if math.hypot(p[0] - px, p[2] - pz) > 0.4:
            continue
        nav.walk_to(c, x, z, tol=0.1, max_steps=2)   # face it
        c(op="press", buttons="CIRCLE", hold=2, gap=40)
        if autoplay.windows(c):
            # "Would you like to rest?" has a Yes/No menu; anything else is someone talking
            rest = False
            for _ in range(30):
                w = autoplay.windows(c)
                if not w:
                    break
                if any(q[3] == 1 for q in w):
                    rest = True
                c(op="press", buttons="CIRCLE", hold=2, gap=30)
            if not rest:
                continue
            c(op="idle", n=60)
            nav.walk_to(c, x, z, tol=0.1, max_steps=2)
            c(op="press", buttons="CIRCLE", hold=2, gap=40)
            if autoplay.windows(c):
                continue
        if not g.until(lambda g: g.pm_screen() == SAVE, limit=300):
            continue
        g.step(0, n=30)
        code, _, msg = g.pm(901, 0, text=f"route {state()['scene']}")    # PM_SAVE_WRITE, a new save
        for _ in range(6):
            if not g.pm_screen():
                break
            g.ui("back")
            g.step(0, n=20)
        autoplay.unstick(c)
        expect(code == 0, f"the save point's save ({msg})")
        say("  saved at the save point")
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


# ---- Mission 2: explore Woglinde (from Shion's room with the Maintenance Data) -----------

def lab():
    # "Back to work": out of the lab by its E door (trigger 1, ST0010 entered(0) -> cf0020); its KickEvent 0 just inside
    # it (the line x 11.67) plays ev1074 first (flag 12).  Talking to the team is not needed.
    goto_trigger(1)
    expect(flags.get(c, 12), "ev1074 on the way out (flag 12)")
    if scene_is("cf0010"):
        goto_trigger(1)
    expect(scene_is("cf0020"), "the corridor outside the lab")


def corridor():
    # "Through the ship": cf0020's far door (trigger 2, ST0020 entered(1)) plays ev1071 first (flag 13), then leads on
    # to cf0030.  On the way, KickEvent 2 brings a mail (flag 7056) and KickEvent 1 shows the map.
    goto_trigger(2)
    expect(flags.get(c, 13), "ev1071 at the corridor's end (flag 13)")
    if scene_is("cf0020"):
        goto_trigger(2)
    expect(scene_is("cf0030"), "the next corridor (cf0030)")


def to_the_hall():
    # cf0030: its KickEvent 0 (the line x -19, z 16.0..17.0, a step into the room from the door) plays ev1080 (flag 15);
    # its E door (trigger 2, entered(1)) leads to the hall cf0040.
    nav.go_to(c, -17.5, 16.5, y=0.0, tol=0.5, stop=lambda s: s.get("mode") != 2)
    auto(8000)
    expect(flags.get(c, 15), "ev1080 just inside cf0030 (flag 15)")
    goto_trigger(2, "cf0040")


def door(x, z, tx, tz):
    """A door that opens with CIRCLE (an Mj pair): stand at (x, z), turn to it by pushing towards (tx, tz), CIRCLE."""
    nav.go_to(c, x, z, tol=0.3)
    nav.walk_to(c, tx, tz, tol=0.1, max_steps=2)
    c(op="press", buttons="CIRCLE", hold=2, gap=40)


def lieutenant():
    # the hall cf0040: KickEvent 0 (the line z 84, just S of its N door) plays ev1110, the lieutenant (flags 18, 19)
    nav.go_to(c, 9.0, 82.5, y=-1.0, tol=0.5, stop=lambda s: s.get("mode") != 2)
    auto(8000)
    expect(flags.get(c, 19), "ev1110, the lieutenant (flag 19)")


def fetch_data():
    # "I have to go back to my room to get the data": the infirmary's door (the hall's KickEvent 2) stays shut until
    # Shion has the battle data (key item 10/8) from the terminal in her room (cf0050 npc20, Talk_npc1_1).
    door(13.2, -15.0, 15.0, -15.0)    # her door, the hall's trigger 2
    goto_trigger(2, "cf0050")
    # its desk (npc20 at (-1.94, -3.1)) from in front of the chair: CIRCLE facing it; the scene puts Shion at
    # (-1.33, -2.54) and hands over the data (no text window, only the item's)
    door(-1.3, -2.2, -1.94, -3.1)
    auto(8000)
    p = state()["player"]
    expect(abs(p[0] + 1.33) < 0.3 and abs(p[2] + 2.54) < 0.3, "the data taken at Shion's desk")
    for wx, wz in ((-0.3, -2.2), (-0.5, 0.0)):   # round the chair: the planner's line to the door (-4.21, 0) runs
        nav.walk_to(c, wx, wz, tol=0.3, max_steps=40)   # between it and the desk, where she wedges
    goto_trigger(1, "cf0040")   # on the way (KickEvent 1, x -1) a mail arrives now that she has the data


def scene_is(sc):
    return state()["scene"] == sc


def talk_until(cond, actors, why):
    for a in actors:
        if cond():
            return
        nav.interact(c, a["x"], a["z"], y=a["y"])
        auto(8000)
    expect(cond(), why)


def infirmary():
    # cf0050 -> cf0040 -> W door (trigger 3): ev1130, the Realian infirmary (flag 20)
    if scene_is("cf0050"):
        goto_trigger(1, "cf0040")
    door(-14.6, 19.0, -18.35, 19.0)   # the hall's W door (its leaves at x -16.8..-17.6); entered(2) plays ev1130 (flag 20) first
    goto_trigger(3)
    expect(flags.get(c, 20), "ev1130 at the infirmary's door (flag 20)")
    if scene_is("cf0040"):
        goto_trigger(3)
    expect(scene_is("cf0060"), "the infirmary")


def realians():
    # the six Realians (ST0060 npc5, 6, 7, 8, 10, 11 = the script actors 5 to 10 in that order): the first talk with
    # each counts rea_talk up, the sixth sets flag 21.  A talk that opened no window is tried again from another side.
    for a in [a for a in nav.script_actors(c) if 5 <= a["i"] <= 10]:
        for side in ((0, 0), (0.7, 0), (-0.7, 0), (0, 0.7), (0, -0.7)):
            if side != (0, 0):
                nav.go_to(c, a["x"] + side[0], a["z"] + side[1], tol=0.3)
            nav.interact(c, a["x"], a["z"], y=a["y"])
            talked = bool(autoplay.windows(c)) or state().get("mode") != 2
            auto(8000)
            if talked or flags.get(c, 21):
                break
    # then the room's lines (KickEvent 2 to 5: z -4.64, -10.67, 1.8 and x 0) play ev1140 (flag 21) when next crossed
    for wx, wz in ((1.5, -3.5), (-1.5, -6.0), (1.5, -3.5)):
        if flags.get(c, 21):
            break
        nav.go_to(c, wx, wz, tol=0.4, stop=lambda s: s.get("mode") != 2)
        auto(8000)
    expect(flags.get(c, 21), "all six Realians talked to (flag 21)")


def drill():
    import drill as dr
    if scene_is("cf0060"):
        goto_trigger(1)   # N: on the way out (KickEvent 0, z -12.13) ev1141 (flag 22) first
        expect(flags.get(c, 22), "ev1141 on the way out of the infirmary (flag 22)")
    if not scene_is("cf0140"):
        goto_trigger(1, "cf0140")   # N: D2
    nav.interact(c, -4.8, -9.7, y=0.0)   # Holgar: [Maybe I should give it a try], [I got it already] (defaults)
    for _ in range(80):
        if not autoplay.windows(c):
            break
        c(op="press", buttons="CIRCLE", hold=2, gap=20)
    c(op="idle", n=90)
    dr.run(c)
    auto(4000)
    expect(not dr.debris(c) or all(f & 4 for _, f, _ in dr.debris(c)), "the debris drilled away")


def to_d5():
    goto_trigger(1, "cf0070")   # D3
    # save_d3(): an NPC wanders over D3's save point; the Command Center (Mission 3) instead
    goto_trigger(1, "cf0100")   # D4
    goto_trigger(3, "cf0120")   # D5


def bridge():
    # the lift behind the orange doors (a Mj pair at (-14, 16)): CIRCLE facing it, step in, Yes
    nav.go_to(c, -14.0, 17.2, y=0.0, tol=0.3)
    nav.walk_to(c, -14.0, 16.0, tol=0.1, max_steps=2)
    c(op="press", buttons="CIRCLE", hold=2, gap=60)
    nav.go_to(c, -14.0, 14.6, y=0.0, tol=0.3, stop=lambda s: s.get("mode") != 2)
    auto(4000)
    for _ in range(10):
        if scene_is("cf0110"):
            break
        c(op="idle", n=120)
    expect(scene_is("cf0110"), "on the bridge")
    nav.interact(c, -0.5, 7.9, y=0.0)   # the captain
    auto(8000)
    expect(flags.get(c, 23), "the captain's talk (flag 23)")
    # down again: onto the lift platform, CIRCLE at its prompt, Yes
    nav.go_to(c, 0.0, 15.2, y=0.0, tol=0.3)
    for _ in range(30):
        c(op="step", ly=255, n=6)
        if autoplay.windows(c):
            break
    c(op="press", buttons="CIRCLE", hold=2, gap=30)
    auto(3000)
    for _ in range(10):
        if scene_is("cf0120"):
            break
        c(op="idle", n=120)
    expect(scene_is("cf0120"), "back in D5")
    for _ in range(4):   # out of the lift cab: its doors (z 16) open with CIRCLE facing them
        nav.walk_to(c, -14.0, 15.2, tol=0.2, max_steps=20)
        nav.walk_to(c, -14.0, 17.0, tol=0.1, max_steps=2)
        c(op="press", buttons="CIRCLE", hold=2, gap=40)
        nav.walk_to(c, -14.0, 18.5, tol=0.3, max_steps=40)
        if state()["player"][2] > 17.0:
            break
    expect(state()["player"][2] > 17.0, "out of the lift")


def package():
    goto_trigger(1, "cf0100")
    goto_trigger(1, "cf0130")   # the AGWS hangar
    # npc6 (-6.59, 15.34): the MWS package once flag 23 is set (Talk_npc6_2, flags 7009/7012)
    for _ in range(3):
        nav.BLOCKED[:] = [(-6.29, 12.07, 0.0)]   # a worker who stands in the way
        nav.go_to(c, -6.58, 14.6, y=0.0, tol=0.15)   # in front of npc6 (to its -z)
        nav.face(c, -6.59, 15.34)
        c(op="press", buttons="CIRCLE", hold=2, gap=30)
        auto(4000)
        if flags.get(c, 7009):
            break
    expect(flags.get(c, 7009), "the MWS package (flag 7009)")


def back_out():
    """Leave a side room through the trigger nearest to where it was entered (the only one)."""
    tr = nav.triggers(c)
    p = state()["player"]
    k = min(tr, key=lambda k: (tr[k]["x"] - p[0]) ** 2 + (tr[k]["z"] - p[2]) ** 2)
    goto_trigger(k)


def save_d3():
    # D3's west doors: one is the save room ("Enter the first door to find a save point")
    for k in (3, 2):
        goto_trigger(k)
        try:
            save_point()
        except SystemExit:
            back_out()
            continue
        save_game()
        back_out()
        return
    raise SystemExit("no save room in D3")


def catnap():
    if scene_is("cf0130"):
        goto_trigger(1, "cf0100")
    if scene_is("cf0100"):
        goto_trigger(3, "cf0120")
    if scene_is("cf0120"):
        goto_trigger(4, "cf0040")    # the D5-D1 door, now open
    # D1 from its N door to Shion's: past the lounge's pillar and sofas by hand (the planner's
    # line clips the sofa's collision box)
    p = state()["player"]
    if p[2] < -36:
        for wx, wz in ((5.0, -43.0), (5.0, -37.0), (8.5, -35.0), (11.6, -33.0)):
            nav.walk_to(c, wx, wz, tol=0.5, max_steps=80)
    for wx, wz in ((10.6, -28.0), (12.2, -20.0)):
        nav.walk_to(c, wx, wz, tol=0.5, max_steps=80)
        nav.unwedge(c)
    nav.go_to(c, 13.2, -15.0, y=0.0, tol=0.3)   # Shion's door (Mj: CIRCLE facing it)
    nav.walk_to(c, 15.0, -15.0, tol=0.1, max_steps=2)
    c(op="press", buttons="CIRCLE", hold=2, gap=40)
    if scene_is("cf0040"):
        goto_trigger(2)          # Shion's room: ev1180 ... the Gnosis attack (Mission 3)
    auto(60000)
    expect(state()["scene"].startswith("cf03") or state()["scene"].startswith("cf04"), "Mission 3")


def mission3_start():
    # "engage the battle with first enemy you see. Do whatever and Shion auto-moves to D5"
    nav.fight_nearest(c)
    st = autoplay.run(c, max_frames=30000, idle_stop=200, quiet=True)
    expect(not st.get("fight_lost"), "no fight lost (the defeat screen is up)")
    for _ in range(6):
        st = autoplay.run(c, max_frames=3000, idle_stop=200, quiet=True)
        if st["player"][0] != 100.0:
            break
    expect(state()["scene"] == "cf0411", "D5 under attack")


def hide_from_gnosis():
    # "walk E toward two partition switches - the right one of two Gnosis will spot Shion and
    # chase after her ... hide in this room": crossing x -8 (KickEvent 10) sets the chaser
    # (enemy2) on her; the alcove N of the corridor at x 14 (KickEvent 17, z 17.75 between
    # x 13.25 and 14.75) closes the partition behind her (escape)
    import sneak
    nav.walk_to(c, -12.0, 24.5, tol=0.4, max_steps=80, speed=0.6)
    auto(2000)
    for wx, wz in ((-6.0, 21.0), (8.0, 21.0), (14.0, 20.8), (14.0, 17.0), (14.0, 14.5)):
        st = nav.walk_to(c, wx, wz, tol=0.4, max_steps=150, stop=lambda s: s.get("mode") != 2)
        expect(st["mode"] == 2, "not caught on the way to the alcove")
        if autoplay.windows(c):
            auto(2000)
    for _ in range(30):   # the chaser goes back to its post
        c(op="idle", n=60)
        e = [e for e in sneak.senses(c) if e["i"] == 9]
        if e and e[0]["state"] == 1 and e[0]["x"] < -8:
            break
    sneak.sneak_to(c, 14.0, 20.8, y=0.0)
    sneak.sneak_to(c, 21.5, 19.0, y=0.0)
    nav.walk_to(c, 21.8, 22.8, tol=0.9, max_steps=40, speed=0.6)   # the survivor
    nav.walk_to(c, 21.8, 22.8, tol=0.1, max_steps=2, speed=0.6)
    c(op="press", buttons="CIRCLE", hold=2, gap=30)
    auto(6000)


def past_the_bozo():
    # "Now go N until Shion comments on surviving. How to get past that bozo in the way? ...
    # operate the switch": crossing z 14 is the comment (KickEvent 11); crossing z 6 (12) sends
    # the bozo (Gnosis at (21, -2)) walking N.  The switch is a button (KickEvent 6, the line
    # x 25.2, z 0.6..1.4) pressed from inside the side room facing W (the script then puts
    # Shion at (26.0, 0.9), turned 270): box 21 at (24, 1) blocks it from the corridor.
    # Run into the room past the bozo's E side before it comes up, press, it goes away.
    import sneak
    nav.walk_to(c, 22.9, 13.6, tol=0.3, max_steps=80, speed=0.6)
    auto(3000)
    nav.walk_to(c, 23.0, 8.5, tol=0.4, max_steps=80, speed=0.6)
    for wx, wz in ((23.6, 5.5), (26.5, 3.2), (26.2, 1.2)):
        st = nav.walk_to(c, wx, wz, tol=0.3, max_steps=60, stop=lambda s: s.get("mode") != 2)
        expect(st["mode"] == 2, "not caught by the bozo")
    for _ in range(3):
        nav.walk_to(c, 25.9, 1.0, tol=0.15, max_steps=10, speed=0.5)
        nav.face(c, 25.0, 1.0)
        c(op="press", buttons="CIRCLE", hold=2, gap=20)
        p = state()["player"]
        if abs(p[0] - 26.018) < 0.05 and abs(p[2] - 0.907) < 0.05:   # the script took her
            break
    expect(abs(state()["player"][0] - 26.018) < 0.05, "the whistle switch")
    auto(6000)
    c(op="idle", n=200)   # the bozo leaves
    e = [e for e in sneak.senses(c) if e["i"] == 10]
    say("  bozo", e and (round(e[0]["x"], 1), round(e[0]["z"], 1), e[0]["state"]))


def command_center():
    # "Path further N is free. You'll come to the door leading to Command Center. Use the save
    # point": out of the side room the way she came (its threshold corner traps the planner)
    for wx, wz in ((26.3, 3.4), (23.6, 5.5), (21.5, 4.0), (21.0, -5.0), (21.0, -16.5), (15.0, -17.5)):
        st = nav.walk_to(c, wx, wz, tol=0.4, max_steps=120, speed=0.65, stop=lambda s: s.get("mode") != 2)
        expect(st["mode"] == 2, "no battle on the way N")
        if autoplay.windows(c):
            auto(3000)
    nav.walk_to(c, 14.0, -18.8, tol=0.25, max_steps=40, speed=0.65)
    nav.face(c, 14.0, -20.12)   # the Command Center door (Mj)
    c(op="press", buttons="CIRCLE", hold=2, gap=40)
    nav.walk_to(c, 14.0, -22.0, tol=0.4, max_steps=60, speed=0.65)
    auto(3000)
    save_game()


def lure_the_gnosis():
    # "go back outside past dying civilian. Uh oh, another Gnosis - *quickly* backtrack to
    # previous room! Gnosis will give up and free the path": crossing z -19.85 in the corridor N
    # (KickEvent 3) turns the junction Gnosis's search on; entering the Command Center while it
    # is on (KickEvent 2, z -20.73 inside) plays it walking off E for good.  Not through the
    # corridor E of the door (KickEvent 1 turns the search off again).
    import sneak
    if state()["player"][2] < -20.2:   # inside: out through the door
        nav.walk_to(c, 14.0, -21.3, tol=0.25, max_steps=40)
        nav.face(c, 14.0, -19.0)
        c(op="press", buttons="CIRCLE", hold=2, gap=30)
        nav.walk_to(c, 14.0, -17.8, tol=0.3, max_steps=40)
    for wx, wz in ((8.0, -17.6), (3.5, -19.0)):
        st, ok, hit = sneak.sneak_to(c, wx, wz, y=0.0, tol=0.4)
        expect(st["mode"] == 2 and not hit, "quietly to the corridor N")
    m = nav.learn_map(c)   # the corridor's camera: learned now, no probing in the sprint
    nav.walk_to(c, 4.3, -20.6, tol=0.3, max_steps=30, m=m)     # search on
    for wx, wz in ((8.0, -17.9), (13.2, -18.4), (14.0, -19.0)):
        st = nav.walk_to(c, wx, wz, tol=0.35 if wz != -19.0 else 0.25, max_steps=80, m=m, sprint=True,
                         stop=lambda s: s.get("mode") != 2)
        expect(st["mode"] == 2, "not caught on the way back")
    nav.face(c, 14.0, -20.12)
    c(op="press", buttons="CIRCLE", hold=2, gap=4)              # the door
    c(op="idle", n=10)
    st = nav.walk_to(c, 14.0, -22.3, tol=0.35, max_steps=60, m=m, sprint=True,
                     stop=lambda s: s.get("mode") != 2 or bool(autoplay.windows(c)))
    expect(st["mode"] == 2, "into the Command Center ahead of it")
    auto(8000)
    c(op="idle", n=120)
    auto(6000)   # the walk-off cutscene ends with a line of Shion's
    near = [e for e in sneak.senses(c) if abs(e["z"] + 27) < 2 and abs(e["x"]) < 2]
    expect(not near, "the junction Gnosis gone")
    # the line again (KickEvent 2 with g4serch 2: "Looks like I managed to get past them"): flag 3009 opens D5's door to
    # D4, flag 40 and ev1320.  g4serch is the script's own, gone with a save: this has to follow in the same run.
    for wz in (-20.3, -22.3, -20.3):
        if flags.get(c, 3009):
            break
        nav.walk_to(c, 14.0, wz, tol=0.25, max_steps=40, stop=lambda s: s.get("mode") != 2 or bool(autoplay.windows(c)))
        auto(8000)
    expect(flags.get(c, 3009) and flags.get(c, 40), "past the Gnosis: D4 open (flags 3009, 40)")


def d4_crane():
    # "Shion now has access to D4. Darn - debris and Gnosis. Climb the ladder and push the
    # button": D5 W (trigger 1) into D4 (cf0381); the E ladder up to the catwalk (x 4.3,
    # z -30.6), the console at (-5, -32) (KickEvent 0: Yes; a long script sleep, then the crane
    # takes the Gnosis, flag 3004)
    import sneak
    if state()["scene"].startswith("cf041"):
        for wx, wz in ((8.0, -17.6), (4.0, -20.0), (4.0, -26.5), (0.0, -27.5), (-10.0, -27.5)):
            sneak.sneak_to(c, wx, wz, y=0.0, tol=0.5)
            if autoplay.windows(c):
                auto(3000)
        door(-15.6, -27.0, -19.19, -27.0)   # D5's W door to D4 (CIRCLE facing it)
        goto_trigger(1, "cf0381")
    nav.go_to(c, 6.0, -29.5, y=0.0, tol=0.3)
    nav.climb(c, (3.99, 2.0, -30.6), (4.64, 0.0, -30.6), down=False)
    nav.walk_to(c, -5.0, -31.4, tol=0.2, max_steps=80, speed=0.6)
    nav.face(c, -5.0, -32.6)
    c(op="press", buttons="CIRCLE", hold=2, gap=30)
    for _ in range(10):
        auto(3000)
        if flags.get(c, 3004):
            break
        c(op="idle", n=300)
    expect(flags.get(c, 3004), "the crane (flag 3004)")
    auto(3000)


def vaporizer():
    # "make haste to AGWS hangar! Talk to the person on the right to receive VAPORIZER PLUG-IN
    # SI, as well as being offered a chance to shop. Shell out all cash for Med Kits!"
    # The hangar door (cf0381 trigger 1, the S wall at x -35) past two Gnosis circling at
    # (-35, -22) (sight 1.5, hearing 3): along the S wall.  doorA is a Mj door (unit 9 at
    # (-34.3, -31.5)): CIRCLE facing its unit point.
    import struct
    if state()["player"][1] > 1.0:   # still on the crane's catwalk: down its ladder first
        nav.climb(c, (3.99, 2.0, -30.6), (4.64, 0.0, -30.6), down=True)
    # the survivor in D4 (ST0381 npc2 at (-20.5, -13.5), TalkNPC2) tells of the hangar: flag 3001 = 1, without which the
    # man in the hangar only says "You're still wandering around here?!"
    for side in ((0.9, -0.9), (0.9, 0.0), (0.0, -0.9)):
        if flags.get(c, 3001, 2):
            break
        door(-20.5 + side[0], -13.5 + side[1], -20.5, -13.5)
        auto(4000)
    expect(flags.get(c, 3001, 2) == 1, "the D4 survivor's word of the hangar (flag 3001 = 1)")
    m = nav.learn_map(c)
    # N of the green crate at (-29.9, -22.8): its S side traps the player at (-26.4, -28)
    for wx, wz in ((-14.0, -24.0), (-23.0, -24.5), (-24.0, -23.9), (-27.4, -23.9), (-29.7, -24.4),
                   (-30.5, -25.4), (-32.0, -28.0), (-34.4, -30.4)):
        st = nav.walk_to(c, wx, wz, tol=0.3, max_steps=200, speed=0.6, m=m, stop=lambda s: s.get("mode") != 2)
        expect(st["mode"] == 2, "past the hangar-door Gnosis")
    nav.face(c, -34.3, -31.5)
    c(op="press", buttons="CIRCLE", hold=3, gap=20)
    nav.walk_to(c, -35.0, -34.5, tol=0.3, max_steps=60, speed=0.6, m=m, sprint=True,
                stop=lambda s: s["scene"] != "cf0381")
    auto(4000)
    expect(scene_is("cf0390"), "in the AGWS hangar")
    # the man by the desk (npc1, the E one): the plug-in, then his shop.  Talked to from his W side, turned to him (from
    # where interact stops she faces the desk)
    import math
    man = min(nav.script_actors(c), key=lambda a: math.hypot(a["x"] - 7.5, a["z"] - 12.3))
    for side in ((-0.9, 0.0), (0.0, -0.9), (0.0, 0.9)):
        door(man["x"] + side[0], man["z"] + side[1], man["x"], man["z"])
        if autoplay.windows(c):
            break
    for _ in range(80):
        if not autoplay.windows(c):
            break
        c(op="press", buttons="CIRCLE", hold=2, gap=12)
    expect(flags.get(c, 3001, 2) == 2, "the Vaporizer Plug-in")
    if not autoplay.can_move(c):   # the shop: Buy, Med Kit x30
        for _ in range(3):
            c(op="press", buttons="UP", hold=2, gap=10)
        c(op="press", buttons="CIRCLE", hold=2, gap=30)
        c(op="press", buttons="CIRCLE", hold=2, gap=30)
        for _ in range(29):
            c(op="press", buttons="UP", hold=1, gap=4)
        c(op="press", buttons="CIRCLE", hold=2, gap=40)
        c(op="press", buttons="CIRCLE", hold=2, gap=40)
        for i in range(12):
            if autoplay.can_move(c):
                break
            c(op="press", buttons="CIRCLE" if i == 0 else "CROSS", hold=2, gap=30)
    for b in nav.breakables(c):   # "go to N part of hangar and destroy stuff"
        nav.shoot(c, b["i"])
        auto(6000)
    goto_trigger(1, "cf0381")


def fences():
    # "stand behind the electrified fences to lure both Gnosis in touching them": walking over
    # KickEvent 9 (x -36, z -26.6) and 10 (x -32, z -23.4) sends each into its fence
    import sneak
    m = nav.learn_map(c)
    if state()["player"][0] > -30:   # from the E: N of the green crate (see vaporizer)
        for wx, wz in ((-23.0, -24.5), (-24.0, -23.9), (-27.4, -23.9), (-29.7, -24.4), (-30.5, -25.4),
                       (-32.0, -28.0), (-34.4, -30.4)):
            nav.walk_to(c, wx, wz, tol=0.35, max_steps=100, speed=0.6, m=m, sprint=True)
            nav.unwedge(c)   # the corner at (-33.6, -27.7) holds the player (wedges.log)
        m = nav.learn_map(c)
    for wx, wz in ((-35.0, -28.0), (-36.6, -26.6), (-35.4, -26.6), (-34.0, -26.0), (-31.4, -24.4), (-32.4, -23.0)):
        st = nav.walk_to(c, wx, wz, tol=0.25, max_steps=60, speed=0.6, m=m, sprint=True,
                         stop=lambda s: s.get("mode") != 2)
        expect(st["mode"] == 2, "not caught by the fence Gnosis")
    c(op="idle", n=200)
    left = [e for e in sneak.senses(c) if e["x"] < -30 and -30 < e["z"] < -18]
    expect(not left, "both fence Gnosis gone")


def to_the_soldier():
    # "Back to the soldier we go... Darn!": he is dead (the scene where the chasers come out
    # is on the upper level, KickEvent 1: the line x -17..-11 at z 1, y 2)
    nav.BLOCKED[:] = []
    st, ok = nav.go_to(c, -14.0, -3.0, y=0.0, tol=0.5, speed=0.6)
    expect(ok, "at the foot of the ramp N of the pillar")


def tag():
    # "As you go S, two Gnosis will emerge from the side walls and give chase ... they will
    # soon give up.  Shion now receives DECODER 7".  From ST0381's script:
    #  - KickEvent 1 (the line at z 1 on the ramp, flag 3061) lets the two out above;
    #  - KickEvent 11/12 are kicked by the chasers themselves (event type 4/5), crossing the
    #    lines x -21 / x -6 at the S row: each switches its own search off (flags 3065/3066);
    #  - KickEvent 7 (Shion crossing z 13 up the ramp, flag 3064) switches both off;
    #  - KickEvent 13 (z 15 up there): the crewman with the decoder.
    # Chase speed 0.117 a frame (Shion ~0.15); out of sight they stand still; more than 20 away
    # (setES_mGiveUp = chase distance) they give up.  Verified: the half lap down the block's
    # W side, then E along the S row, shown on the E side so they follow E across x -6; then
    # up the E corridor and the ramp (they stall at the S row).
    import math
    import sneak
    m = nav.learn_map(c)
    for _ in range(200):
        st = nav.walk_to(c, -14.0, 3.0, tol=0.4, max_steps=1, speed=0.6, m=m)
        if autoplay.windows(c) or st["mode"] != 2 or st["player"][2] > 1.2:
            break
    auto(6000)

    def leg(pts, stopf=None):
        for wx, wz in pts:
            st = nav.walk_to(c, wx, wz, tol=0.8, max_steps=120, m=m, sprint=True,
                             stop=lambda s: s.get("mode") != 2 or bool(stopf and stopf()))
            expect(st["mode"] == 2, "not caught in the game of tag")
            if stopf and stopf():
                return

    chasers = lambda: [e for e in sneak.senses(c) if e["i"] in (3, 4)]
    leg([(-14.0, -12.0), (-19.2, -14.6), (-19.2, -26.2), (-14.0, -26.2), (-8.8, -26.2)])
    moving = lambda: any(e["x"] > -17.8 or e["z"] < -23.5 for e in chasers())
    leg([(-8.8, -21.5)], stopf=moving)
    for _ in range(30):
        if moving():
            break
        c(op="idle", n=2)
    leg([(-4.0, -26.3), (2.0, -26.4), (8.0, -26.0), (12.0, -24.5)])
    for _ in range(20):
        if all(e["state"] not in (5, 6) for e in chasers()):
            break
        c(op="idle", n=30)
    say("  chasers", [(e["i"], round(e["x"], 1), e["state"]) for e in chasers()], "search off",
        flags.get(c, 3065), flags.get(c, 3066))
    alert = lambda: any(e["state"] in (5, 6) for e in chasers())
    for wx, wz in ((0.0, -26.3), (-3.5, -24.5), (-7.0, -21.0), (-8.8, -17.5), (-12.0, -15.5),
                   (-14.0, -12.0), (-14.0, -3.0), (-14.0, 8.0), (-14.0, 13.5), (-14.0, 15.5)):
        st = nav.walk_to(c, wx, wz, tol=0.5, max_steps=200, m=m, speed=0.6,
                         stop=lambda s: s.get("mode") != 2 or alert() or bool(autoplay.windows(c)))
        expect(st["mode"] == 2 and not alert(), "past the stalled chasers")
        if autoplay.windows(c):
            break
    auto(20000)
    p = state()["player"]
    a = min((a for a in nav.script_actors(c) if abs(a["x"]) < 90),
            key=lambda a: math.hypot(a["x"] - p[0], a["z"] - p[2]))   # the crewman
    nav.interact(c, a["x"], a["z"], y=a["y"])
    auto(20000)


def tag_helped():
    """tag() with cheat.no_encounters on: the chasers' touch starts no fight, so straight up the ramp past them (KickEvent 7
    at z 13 switches their search off) to the crewman with the decoder (KickEvent 13 at z 15)."""
    import math
    m = nav.learn_map(c)
    for _ in range(200):   # the line at z 1 on the ramp lets the chasers out (flag 3061)
        st = nav.walk_to(c, -14.0, 3.0, tol=0.4, max_steps=1, speed=0.6, m=m)
        if autoplay.windows(c) or st["mode"] != 2 or st["player"][2] > 1.2:
            break
    auto(6000)
    for wz in (8.0, 13.5, 15.5):
        st = nav.walk_to(c, -14.0, wz, tol=0.5, max_steps=200, m=m, stop=lambda s: s.get("mode") != 2 or bool(autoplay.windows(c)))
        expect(st["mode"] == 2, "no fight up the ramp (cheat.no_encounters)")
        if autoplay.windows(c):
            break
    auto(20000)
    p = state()["player"]
    a = min((a for a in nav.script_actors(c) if abs(a["x"]) < 90),
            key=lambda a: math.hypot(a["x"] - p[0], a["z"] - p[2]))   # the crewman
    nav.interact(c, a["x"], a["z"], y=a["y"])
    auto(20000)


def d4_exit():
    # D4's N door up top (trigger 4, ST0381 entered(3)): ev1330 (flag 41), on towards the ship's far side
    goto_trigger(4)
    expect(flags.get(c, 41), "ev1330 at D4's N door (flag 41)")
    auto(20000)


def virgil():
    # D3's (cf0351) trigger 4 while flag 36 is unset: ev1280 (flags 36 and 3018; until 3018 Virgil sends Shion back
    # at the line to the south), ev1310, the fight that follows, and the events after it, which set the flags up to 49
    # and leave her in cf0324
    goto_trigger(4)
    expect(flags.get(c, 36) and flags.get(c, 3018), "ev1280 (flags 36 and 3018)")


def way_off():
    # cf0324's trigger 4 (ST0324 entered(3)): ev1390 (flag 50), the way off the ship
    goto_trigger(4)
    expect(flags.get(c, 50), "ev1390 (flag 50)")
    auto(40000)


# ---- The Elsa ----------------------------------------------------------------------

def elsa_start():
    # the Woglinde's end save goes on with the next part, the Elsa: its events (ev1410 to ev1440, the Elsa picks up
    # Shion's pod), the eye-catch (ev1990), then the story's save screen again
    auto(40000)
    expect(c.g.until(lambda g: g.pm_screen() == 3, limit=1500), "the part's end: the story's save screen")


# ---- The Pleroma: Ziggy and MOMO ------------------------------------------------------

def pleroma_start():
    # the Elsa's end save goes on with Ziggy's part: its events, until the field
    auto(40000)
    say("  at", state(), "point", point())


def into_facility():
    # cf0810's kick 0 (the line at x 4, z -16..-14, on the way to trigger 1): ev2021 (flag 104)
    nav.go_to(c, 6.0, -15.0, tol=0.4, stop=lambda s: s.get("mode") != 2)
    auto(4000)
    say("  at", state(), "point", point())
    expect(flags.get(c, 104), "ev2021 (flag 104)")


def to_the_cells():
    # cf0820's trigger 2 to cf0830, its trigger 2 to the cell block, cf0840.  Into cf0820's hall by the middle of the
    # corridor's end: along its south wall (z -5, where the path runs after a fight there) she sticks fast at the arch, x -1.1
    for _ in range(8):
        st, there = nav.go_to(c, -3.0, -3.4, y=0.0, tol=0.4, stop=lambda s: s.get("mode") != 2)
        if there:
            break
        st = auto(4000)
        while st.get("mode") == 5:
            st = auto(40000)
        expect(not st.get("fight_lost"), "the battle on the way won (the defeat screen is up)")
    expect(there, "at the end of cf0820's corridor")
    goto_trigger(2, "cf0830")
    goto_trigger(2, "cf0840")


def first_cell():
    # cf0840's kick 1 (the line at x 1.25, z -6..-4, on the walkway at y 5): ev2040 (flag 105).  The way down to the
    # walkway is the room's ladder 0, whose foot an A.G.W.S. guards (kick 8, the line before it: "I wonder if I could
    # distract him?"); the crane's switch (kick 0, at x -15.5 on the upper floor: "Press it?" Yes) turns the crane
    # and draws it off.  The way to the switch crosses kick 8: Ziggy's words, then on
    for _ in range(4):
        st, there = nav.go_to(c, -15.0, -5.0, y=9.0, tol=0.3, stop=lambda s: s.get("mode") != 2 or bool(autoplay.windows(c)))
        if there:
            break
        auto(3000)
    expect(there, "at the crane's switch")
    nav.face(c, -16.0, -5.0)
    c(op="press", buttons="CIRCLE", hold=2, gap=30)
    auto(6000)
    say("  after the crane", state())
    st = nav.ladder(c, 0, down=True)
    expect(st and abs(st["player"][1] - 5.0) < 0.5, "down the ladder to the walkway")
    nav.go_to(c, 2.5, -5.0, y=5.0, tol=0.4, stop=lambda s: s.get("mode") != 2)
    auto(4000)
    say("  at", state(), "point", point(), {f: flags.get(c, f) for f in (105, 106, 107)})
    expect(flags.get(c, 105), "ev2040 (flag 105)")


def master_key():
    # "The soldiers always seem to come from the Monitoring Room up ahead. The Master Key is probably in there" (ST0840):
    # cf0840's trigger 2 leads to it (cf0850), the key is its one box (unit 42, at (12.8, 0, -4.8)); then back by its
    # trigger 1.  The crate the crane held in cf0840 is not it
    goto_trigger(2, "cf0850")
    box = lambda: [u for u in nav.units(c) if u["i"] == 42]
    for _ in range(4):
        if not box():
            break
        u = box()[0]
        nav.interact(c, u["x"], u["z"], y=u["y"], stop=lambda s: s.get("mode") != 2)
        auto(4000)
    expect(not box(), "the Monitoring Room's box opened (the master key)")
    goto_trigger(1, "cf0840")


def momo_cell():
    # MOMO's cell, the third (kick 5, its door at x 11.8 to 13.4, z -6, on the walkway at y 5): with the master key
    # (ST0840 momo = checkItem(10, 2)) and flag 106 the door opens, ev2042: MOMO joins (flag 107)
    for _ in range(4):
        st, there = nav.go_to(c, 12.6, -5.3, y=5.0, tol=0.3, stop=lambda s: s.get("mode") != 2)
        if there:
            break
        st = auto(40000)
    expect(nav.use_at(c, 12.6, -5.3, y=5.0, dirs=((0, -1),)), "the cell door answers")
    auto(6000)
    say("  door used", state())
    nav.go_to(c, 12.6, -7.5, y=5.0, tol=0.3, stop=lambda s: s.get("mode") != 2)
    auto(20000)
    expect(flags.get(c, 107), "ev2042, MOMO joins (flag 107)")



def monitoring_room():
    # with MOMO: cf0840's trigger 2 to the Monitoring Room, cf0851; over its kick 7 (the line at z -5.3, x 5.1 to 9.6,
    # in front of the terminal): ev2043 (flag 108)
    goto_trigger(2, "cf0851")
    for _ in range(4):
        st, there = nav.go_to(c, 7.3, -4.0, tol=0.4, stop=lambda s: s.get("mode") != 2)
        if st and st.get("mode") != 2 or flags.get(c, 108):
            break
        auto(40000)
    nav.go_to(c, 7.3, -6.5, tol=0.4, stop=lambda s: s.get("mode") != 2)
    auto(40000)
    say("  at", state(), "point", point())
    expect(flags.get(c, 108), "ev2043 (flag 108)")


def down_from_monitoring():
    # the door to cf0851's ladder (x -3.5) is locked ("It won't open") until the terminal right of the screens (at
    # x 10, z -3.5, facing -z) is operated, Yes; then the ladder (x -10, z 8.3, from the floor down to y -5): at its foot
    # HashigoBottom, ev2050 (flag 109)
    expect(nav.use_at(c, 10.0, -3.5, y=0.0, dirs=((0, -1),)), "the terminal (Operate terminal?)")
    for _ in range(10):   # the question, then Yes (the first choice)
        if not autoplay.windows(c):
            break
        c(op="press", buttons="CIRCLE", hold=2, gap=30)
    st = nav.ladder(c, 0, down=True)
    say("  off the ladder", st)
    auto(40000)
    say("  at", state(), "point", point())
    expect(flags.get(c, 109), "ev2050 (flag 109)")

def to_the_ledge():
    # cf0860 from the ladder's foot (x 52.5, z -2.5; the ladder's strip is on the -z side, so a path that way climbs it
    # again).  ev2060 (flag 110) starts at the top of ladder 1, at the room's west end (x -52.7, z -9.2; HashigoTop 1);
    # its kicks only bring out enemies.  The way (.work/shots/log/floor_ladder_down.png): down the diagonal corridor to
    # the junction (x 22, z -20), west to the railing at x -2.25 (the stick held left: the camera turns at the junction,
    # and both the planner and walk_to then steer into the corner by its railing at x 22.5, z -20.5 and stay), through
    # the trench below (y -3) by its ladders, up ladder 5 at its west end (x -19), and on to ladder 1.
    # walk_to's own probe pushes the stick up first, onto the strip: the stick's ways here (right +x, down +z) given
    nav.walk_to(c, 46.0, -1.5, tol=0.5, stop=lambda s: s.get("mode") != 2, m=CF0860_STICK)
    auto(40000)
    for x, z in ((36.0, -4.0), (24.0, -18.0)):
        walk_on(x, z, tries=4)
    for _ in range(6):
        last = None
        for _ in range(120):
            st = c(op="step", lx=0, ly=128, n=6)
            if st.get("mode") != 2 or st["player"] == last:
                break
            last = st["player"]
        if st.get("mode") == 2:
            break
        auto(40000)
    say("  at the railing", state())
    # the trench is two pits with a ledge between them (y 0, x -6.6 to -7.9): down ladder 2 into the first, up 3 onto
    # the ledge, down 4 into the second, along its south side (a step on a ladder's foot climbs it)
    for n, down, what in ((2, True, "down ladder 2 into the first pit"), (3, False, "up ladder 3 onto the ledge")):
        if n == 3:      # below ladder 3 by the pit's south side: the way along its north wall crosses ladder 2's foot
            nav.walk_to(c, -5.8, -20.6, tol=0.3)
        # off ladder 3 she is a hair from its top strip, and walk_to's probe of the stick would step back onto it: to
        # the ledge's middle first by the stick's known ways
        st = climb(n, down)
        say("  ", what, st and st["player"])
        expect(st, what)
    # the ledge's enemies come at the first step on it (no save while they are near): fought before the leg's save
    nav.walk_to(c, -7.3, -23.17, tol=0.2, m=CF0860_STICK)
    auto(40000)


def lower_passages():
    # on the ledge she is a step from ladder 3's top strip, and walk_to's probe of the stick would step back onto it:
    # the stick's known ways
    st = climb(4, True, m=CF0860_STICK)
    say("   down ladder 4 into the second pit", st and st["player"])
    expect(st, "down ladder 4 into the second pit")
    # the second pit is a maze of walls (.work/shots/log/floor_ledge_trench.png): south along its east side, west along
    # its south side, north up its west side to ladder 5's foot
    for x, z in ((-10.0, -20.6), (-12.0, -19.5), (-15.5, -19.0), (-17.1, -19.5), (-17.1, -21.1), (-18.4, -21.3)):
        walk_on(x, z, tries=3, tol=0.3, line=True)
    expect(climb(5, False), "up ladder 5 out of the trench")
    # the corridor south-west to the room's west end, round the west side of its ring (floor_ledge_west.png): the
    # planner stops at its north-east corner
    for x, z in ((-25.5, -18.3), (-27.3, -16.3), (-27.3, -14.0), (-28.8, -12.0), (-30.5, -10.3), (-32.0, -8.5),
                 (-34.5, -8.0)):
        walk_on(x, z, tries=3, tol=0.4, line=True)
    walk_on(-50.5, -9.2, tries=6)
    st = nav.ladder(c, 1, down=False)
    say("  up ladder 1", st)
    auto(40000)
    say("  at", state(), "point", point())
    expect(flags.get(c, 110), "ev2060 (flag 110)")


def way_out():
    # ev2060 leaves her in cf0811's dock, whose floor has only the east door (trigger 2, ST0811 entered 1) to cf0870;
    # its trigger 1 to cf0820, whose trigger 1 (ST0820 entered 0, the way back to cf0810) with flag 110 starts ev2070
    # (flag 111), the scenes that take the party to the Elsa.  (A trigger n runs the script's entered(n - 1).)
    goto_trigger(2, "cf0870")
    goto_trigger(1, "cf0820")
    goto_trigger(1)
    for _ in range(8):
        st = auto(40000)
        say("  at", st, "point", point())
        if st.get("mode") == 2 and point() >= 115:
            break
    expect(flags.get(c, 111), "ev2070 (flag 111)")


def elsa_crew():
    # point 115 in cf0610: its trigger 1 (ST0610 entered 0) to cf0520, whose kick 3 (the lift at x -13, z -0.5; ST0520
    # KickEvent 3) asks to ride it: yes starts ev2110 (flag 122) while S2013 is not set
    goto_trigger(1, "cf0520")
    walk_on(-13.2, 1.5, tries=3, tol=0.4)
    nav.walk_to(c, -13.2, -2.0, tol=0.3, stop=lambda s: s.get("mode") != 2)
    for _ in range(6):
        st = auto(40000)
        say("  at", st, "point", point())
        if st.get("mode") == 2:
            break
    expect(flags.get(c, 122), "ev2110 (flag 122)")
    # ev2110 leaves her in cf0540's lift, which asks again on loading a save made there: on to cf0580 (trigger 3)
    goto_trigger(3, "cf0580")


def play_out(flag, what):
    """The scenes after an event: to the field again; the flag it sets checked."""
    for _ in range(6):
        st = auto(40000)
        close_screens()
        if st.get("mode") == 2 and autoplay.can_move(c):
            break
    say("  at", state(), "point", point())
    expect(flags.get(c, flag), f"{what} (flag {flag})")


def elsa_cabin():
    # from cf0580 its trigger 3 to cf0620, whose trigger 1 (ST0620 entered 0) with flag 122 and not 123 starts ev2131
    # (flag 123; the party healed); it ends in the hangar cf0570
    goto_trigger(3, "cf0620")
    cross_cf0620(6.0)
    goto_trigger(1)
    play_out(123, "ev2131")


def cross_cf0620(x):
    """From cf0620's landing at x (6 east, -6 west; y 2.5) to the other one.  The floor between is at y -1; each side
    has a platform lift (x 5.2..6.9 and -6.8..-5.1, z -12.2..-13.6) whose middle line (ST0620 KickEvent 3 east, 0
    west) asks to ride it, yes takes it to the other level.  With the stick's ways known: walk_to's probe of them
    would step back over the question line."""
    ride_lift(x)
    # off the lift's narrow foot north to the cross corridor (z -10.5..-12, .work/shots/log/floor_cf0620_lifts.png)
    walk_on(x, -11.3, tries=3, tol=0.3, m=ELSA_STICK)
    walk_on(-x, -11.3, tries=3, tol=0.3, m=ELSA_STICK)
    ride_lift(-x)
    walk_on(-x, -15.0, tries=3, tol=0.4, m=ELSA_STICK)


def ride_lift(x):
    """One of cf0620's platform lifts: onto its middle, yes to the question, until it stops."""
    y = state()["player"][1]
    # past the line at z -12.88 from the side she comes from, until the question is up
    z = -12.6 if state()["player"][2] < -12.88 else -13.2
    nav.walk_to(c, x, z, tol=0.15, stop=lambda s: s.get("mode") != 2 or autoplay.windows(c), m=ELSA_STICK)
    auto(2000)
    for _ in range(20):
        c.g.step(0, n=10)
        if abs(state()["player"][1] - y) > 3:
            break
    say("  lift", state())
    expect(abs(state()["player"][1] - y) > 3, f"the lift at x {x}")


def elsa_bridge():
    # ev2131 leaves her in the hangar cf0570: its trigger 1 to cf0620's west landing, over to the east one, then
    # cf0620 trigger 2 -> cf0580 trigger 2 -> cf0540, whose lift (kick 2, the line z 0 at x -12..-14.8; ST0540
    # KickEvent 2) asks to go up: yes is cf0520, whose trigger 1 (ST0520 entered 0) with flag 123 and not 124 starts
    # ev2140 (flag 124)
    goto_trigger(1, "cf0620")
    cross_cf0620(-6.0)
    goto_trigger(2, "cf0580")
    goto_trigger(2, "cf0540")
    elsa_lift(-1.5, 1.5)
    expect(state()["scene"] == "cf0520", "cf0540's lift up to cf0520")
    goto_trigger(1)
    play_out(124, "ev2140")


def elsa_catapult():
    # ev2140 leaves her on the bridge cf0510: its trigger 1 to cf0520, down its lift (kick 3 at x -13, z -0.5; yes is
    # cf0540 once flag 122 is set), cf0540 trigger 3 -> cf0580 trigger 1 -> cf0550 trigger 1 -> the catapult deck
    # cf0560, whose kick 0 (ST0560 KickEvent 0: the button) with flag 124 and not 125 starts ev2141 (flag 125)
    goto_trigger(1, "cf0520")
    elsa_lift(1.5, -2.0)
    expect(state()["scene"] == "cf0540", "cf0520's lift down to cf0540")
    goto_trigger(3, "cf0580")
    # she comes in at the east door's edge (x 4), where the stick probe's step to +x takes her out again
    walk_on(1.0, 1.0, tries=3, tol=0.5, m=ELSA_STICK)
    goto_trigger(1, "cf0550")
    goto_trigger(1, "cf0560")
    cross_line(0)
    play_out(125, "ev2141")


def elsa_report():
    # back from the catapult deck: cf0560 trigger 1 -> cf0550 trigger 4 -> cf0580 trigger 2 -> cf0540, up its lift to
    # cf0520, whose trigger 1 (ST0520 entered 0) with flag 125 and not 126 starts ev2150 (flag 126)
    goto_trigger(1, "cf0550")
    goto_trigger(4, "cf0580")
    goto_trigger(2, "cf0540")
    elsa_lift(-1.5, 1.5)
    expect(state()["scene"] == "cf0520", "cf0540's lift up to cf0520")
    goto_trigger(1)
    play_out(126, "ev2150")


MED_KIT, REVIVE = 1 << 16 | 1, 1 << 16 | 10     # PM_PACK(items, n)


def shop_open():
    """At the room's shop (its map unit with 0x40000000): CIRCLE until the native shop is up."""
    base = c(op="sym", name="MapUnit")["addr"]
    for i in range(64):
        u = bytes.fromhex(c(op="peek", addr=base + i * nav.MAPUNIT_SIZE, n=0xA8)["hex"])
        if struct.unpack_from("<I", u)[0] & 0x40000000 and struct.unpack_from("<h", u, 0xA4)[0] != -1:
            x, _, z = struct.unpack_from("<3f", u, 0x10)
            break
    else:
        expect(False, "a shop in the room")
    g = c.g
    for _ in range(4):
        walk_on(x, z, tries=3, tol=0.9, m=ELSA_STICK)
        nav.walk_to(c, x, z, tol=0.1, max_steps=2, m=ELSA_STICK)    # facing it
        c(op="press", buttons="CIRCLE", hold=2, gap=40)
        if g.until(lambda g: g.pm_screen() == 2, limit=300):
            break
    expect(g.pm_screen() == 2, "the shop open")


def shop_buy(item, count):
    """The room's shop: its Buy (PM_SHOP_BUY, 801) of count, or as many fewer as the money pays for, then out again.
    Returns how many are owned."""
    shop_open()
    g = c.g
    owned = 0
    for n in (count, count // 2, count // 4):
        code, val, msg = g.pm(801, item, n)
        say("  buy", n, "->", code, val[:3], msg)
        if code == 0:
            owned = val[2]
            break
    for _ in range(6):
        if not g.pm_screen():
            break
        g.ui("back", gap=30)
    auto(2000)
    return owned


def elsa_shop():
    # the damaged Elsa (point 141): cf0516 trigger 1 -> cf0670, whose shop sells Med Kits (the party has none left) and
    # Revives, for cf0740's fight, whose first blow takes out Shion
    goto_trigger(1, "cf0670")
    expect(shop_buy(MED_KIT, 20) >= 10, "Med Kits bought")
    expect(shop_buy(REVIVE, 10) >= 5, "Revives bought")


def elsa_ladder():
    # cf0670's lift (KickEvent 4, its question answered Yes) down to cf0680.  Its trigger 1 (ST0680 entered 0, until flag
    # 3024) plays cf0681: the Gnosis come in, the bulkheads in the corridor x 6 shut (flag 3021), back to cf0680.  The way
    # on is then the ladder in its NE corner (x 13, z -25.7) down to cf0690 (ST0680 HashigoBottom), towards its trigger 4;
    # on the way a kick line (ST0690, until flag 3023) plays cf0701, Ziggy and MOMO, and leaves her in cf0700
    cross_line(4, m=ELSA_STICK)
    expect(state()["scene"] == "cf0680", "cf0670's lift down to cf0680")
    goto_trigger(1)
    auto(4000)
    expect(state()["scene"] == "cf0680" and flags.get(c, 3021), "the Gnosis in, the bulkheads shut (flag 3021)")
    nav.ladder(c, 0, down=True, m=ELSA_STICK)
    auto(4000)
    expect(state()["scene"] == "cf0690", "cf0680's ladder down to cf0690")
    goto_trigger(4)
    expect(state()["scene"] in ("cf0700", "cf0720"), "cf0690's trigger 4, or cf0701 on the way")


def elsa_deck():
    # from cf0700 (after cf0701) its trigger 1 back to cf0690, whose trigger 4 (ST0690 entered 3) leads to cf0720; on the
    # way another kick line (until flag 3022) plays cf0691
    if state()["scene"] == "cf0700":
        goto_trigger(1, "cf0690")
    for _ in range(3):
        if state()["scene"] == "cf0720":
            break
        goto_trigger(4)
    expect(state()["scene"] == "cf0720", "cf0690's trigger 4 to cf0720")


def elsa_hold():
    # cf0720 trigger 3 -> cf0730 (its Gnosis on the way), trigger 3 -> cf0740
    goto_trigger(3, "cf0730")
    goto_trigger(3, "cf0740")


def elsa_train(seconds=55):
    """Levels before cf0740's boss, as a player gets them: the Gnosis of cf0730 (placed again each time it is
    entered), fought by the auto battle and healed after, back and forth between cf0740 and cf0730.  The door back
    from cf0740 is the trigger nearest where she came in (the leg before saved there)."""
    import party
    import sneak
    t0 = time.time()
    p = state()["player"]
    tr = nav.triggers(c)
    back = min(tr, key=lambda k: math.hypot(tr[k]["x"] - p[0], tr[k]["z"] - p[2]))
    while time.time() - t0 < seconds:
        goto_trigger(back, "cf0730")
        for _ in range(4):
            p = state()["player"]
            es = [e for e in sneak.senses(c) if e["active"] and e["state"] != 0 and abs(e["y"] - p[1]) < 1.0]
            if not es:
                break
            e = min(es, key=lambda e: math.hypot(e["x"] - p[0], e["z"] - p[2]))
            if nav.walk_to(c, e["x"], e["z"], tol=0.3, max_steps=200, stop=lambda s: s.get("mode") != 2).get("mode") != 5:
                break
            auto(40000)
        say("  levels", {n: v["lv"] for n, v in party.stats(c).items()}, f"{time.time() - t0:.0f} s")
        goto_trigger(3, "cf0740")


def party_swap(out, into):
    """Member `out` of the battle line for `into`, who waits in reserve, through the camp menu (PM_CHARS_SWAP, 508), as a
    player picks the party before a boss (member ids: 1 chaos, 2 KOS-MOS, 3 Shion, 5 Ziggy, 6 MOMO, 7 Jr.)"""
    g = c.g
    for _ in range(3):
        g.press("TRIANGLE", 3, 20)
        if g.until(lambda g: g.pm_screen() == 1, limit=120):
            break
    expect(g.pm_screen() == 1, "the menu open")
    g.step(0, n=20)
    code, _, msg = g.pm(508, out, into)
    say("  party:", out, "out,", into, "in ->", code, msg)
    close_screens()
    expect(code == 0, f"member {into} in for {out} ({msg})")


def elsa_gnosis():
    # in cf0740 the Gnosis in the middle (ST0740 enemy1, at 0, -1.75) starts the fight when touched; its end (ST0740 EOB)
    # sets 142 and plays ev2290.  The party a player takes to it (1,800 HP, an opening blow at all three, a single one
    # of about 400): chaos (12, waiting in reserve) for Shion (11, 388 HP, that blow fells her from full); pass2 won 4
    # fights in 20 with Shion, 3 in 3 with chaos
    party_swap(3, 1)
    walk_on(0.0, -1.0, tries=3, tol=0.5, m=ELSA_STICK)
    play_out(142, "cf0740's fight and ev2290")


def elsa_tour():
    # after ev2290 SCE02030 (flag 143) leaves her in cf0530 with MOMO and Ziggy; the tour ends in Shion's cabin cf0600:
    # cf0530 trigger 1 (with 143) to cf0520, its trigger 5 (ST0520 entered 4) to cf0600, where the guide (ST0600
    # NPC_NORMAL ANNAI) asks whether she is sleepy: yes, the first answer, sets 144 and plays ev2310.  Trigger 1 is
    # behind the revolving door, which turns on CIRCLE in front of its glass (KickEvent 100 0; walking into it does not)
    walk_on(-0.6, -5.0)
    door(-0.6, -5.9, -0.6, -10.0)
    goto_trigger(1, "cf0520")
    goto_trigger(5, "cf0600")
    play_out(144, "the tour's end in Shion's cabin (ev2310)")
    # the scenes go on by themselves: ev2320 .. ev2370 (flags 145 .. 150; SCE02033A's fight in cf9013, fought by the auto
    # battle) and SCE02037 (151), which leaves Jr. in the U-TIC battleship, cf1780
    play_out(151, "the scenes to the U-TIC battleship (ev2370)")


def ship_rooms(*steps):
    """Through the battleship's rooms by their triggers ((trigger, the room it leads to), ...); in each, its triggers and
    kick lines are logged (the legs after are written from them)"""
    import sneak
    for k, sc in steps:
        goto_trigger(k, sc)
        say("  triggers", {n: (round(t["x"], 1), round(t["z"], 1)) for n, t in nav.triggers(c).items()},
            "lines", [(n, [round(v, 1) for v in a[:3:2]], [round(v, 1) for v in b[:3:2]]) for n, a, b in sneak.locators(c)])


def ship_in():
    # Door No. 3 of the battleship's hub cf1050 wants Card No. 3, which lies in cf1010: cf1780 trigger 2 (ST1780 entered
    # 1) to cf1040, its trigger 2 to the hub cf1050.  cf1040's lines 0 and 1 (x 9; ST1040 KickEvent 100 0 and 1) are
    # traps: each crossing brings two soldiers into a fight, until Jr. shoots their boxes, map units 37 and 38 (ST1040
    # broken(1) and (2), flags 6003 and 6004).  Trigger 2 is behind Door No. 4, whose switch (line 3, z 6.7; flag 6001)
    # is behind a shutter (line 8 says it is closed) that the switch at line 2 (z -24.9; flag 6002) opens.  Each switch:
    # CIRCLE facing north (ST1040 turns Jr. to 160 .. 180 degrees there), yes to its question
    ship_rooms((2, "cf1040"))
    # (37 is in the west half; 38 in a spur of the east room, reached through the middle corridor once its trap is
    # broken, not the north one: .work/shots/log/floor_elsa_tour.png)
    for unit, bit in ((37, 6003), (38, 6004)):
        if unit == 38:
            walk_on(14.0, -7.5, tol=0.6)
        for _ in range(3):   # a fight on the way (a soldier saw him): to its end, then at the box again
            st = auto(3000) if nav.shoot(c, unit).get("mode") == 2 else auto(40000)   # its scene, or the fight
            while st.get("mode") == 5:
                st = auto(40000)
            expect(st.get("mode") != 0, "the battle on the way won (mode 0: game over)")
            if flags.get(c, bit):
                break
        expect(flags.get(c, bit), f"cf1040's trap box {unit} shot (flag {bit})")
    # the shutter's switch is in the north-east room, behind the closed doors north of the east room (line 9 there only
    # shows it, and its talk keeps the planner from marking the doors blocked): round by the west room and the north
    # corridor
    nav.BLOCKED.append((20.5, -18.3, 0.0))
    walk_on(2.5, -14.0, tol=0.6)
    walk_on(5.0, -21.5, tol=0.6)
    for x, z, bit, what in ((20.3, -24.4, 6002, "shutter"), (15.15, 7.4, 6001, "Door No. 4")):
        walk_on(x, z + 0.6, tries=3, tol=0.3)
        nav.walk_to(c, x, z, tol=0.15, max_steps=20)   # up against the console: from a metre off CIRCLE does nothing
        door(x, z, x, z - 3.0)
        auto(3000)
        expect(flags.get(c, bit), f"cf1040's {what} opened (flag {bit})")
    ship_rooms((2, "cf1050"))


def press_line(n, off=0.5):
    """CIRCLE at the middle of the room's kick line n (sneak.locators), from off metres on the side she is on, facing
    it: the switches and things to pick up that ask first."""
    import sneak
    _, a, b = [k for k in sneak.locators(c) if k[0] == n][0]
    mx, mz = (a[0] + b[0]) / 2, (a[2] + b[2]) / 2
    dx, dz = b[0] - a[0], b[2] - a[2]
    ln = math.hypot(dx, dz)
    nx, nz = -dz / ln, dx / ln
    p = state()["player"]
    side = 1 if (p[0] - mx) * nx + (p[2] - mz) * nz > 0 else -1
    walk_on(mx + side * nx * (off + 0.6), mz + side * nz * (off + 0.6), tries=3, tol=0.3)
    nav.walk_to(c, mx + side * nx * off, mz + side * nz * off, tol=0.15, max_steps=20)
    door(mx + side * nx * off, mz + side * nz * off, mx, mz)
    return auto(3000)


def ship_card():
    # the hub's trigger 2 to cf1060, its trigger 4 to cf1010, whose line 0 (KickEvent 100 0) asks to pick the card up
    # (yes, the first answer); back by cf1010 trigger 1 and cf1060 trigger 2
    ship_rooms((2, "cf1060"), (4, "cf1010"))
    press_line(0)
    ship_rooms((1, "cf1060"), (2, "cf1050"))


def ship_door3():
    # Door No. 3 of the hub cf1050: the card reader (line 1, ST1050 KickEvent 100 1) takes Card No. 3 (yes; flag 6014),
    # then its switch (line 2) opens the door (yes; flag 6010); trigger 7 behind it to cf1030, whose flashing terminal
    # (line 0, yes) brings the U-TIC soldiers: the fight's end sets 152 and plays ev2380 (SCE02038)
    press_line(1)
    expect(flags.get(c, 6014), "Card No. 3 in Door No. 3's reader (flag 6014; the card was picked up in cf1010)")
    press_line(2)
    for _ in range(10):   # the flag comes after the door's scene, which stands still long enough for auto to stop
        if flags.get(c, 6010):
            break
        c(op="step", n=30)
    expect(flags.get(c, 6010), "Door No. 3 opened (flag 6010)")
    ship_rooms((7, "cf1030"))
    press_line(0)
    for _ in range(40):   # the terminal's scene talks on a clock (ST1030 CF_EVENT) with Jr. free to move: on to the fight
        if flags.get(c, 152):
            break
        auto(40000)
        c(op="step", n=60)
    play_out(152, "cf1030's fight won (ev2380)")

def elsa_lift(z0, z1):
    """The Elsa's lift between cf0520 and cf0540 (at x -13.4 in both; the line at z 0 asks, ST0520 kick 3 and
    ST0540 kick 2): from z0 over the line to z1, yes to the question.  Its doors open at the button, facing the line in
    front of them (x -8.9, kick 1 of both, a button line); until they stand open (30 frames) a wall of the script's (tA)
    fills the doorway, which go_to would mark blocked, finding no other way in.  They shut again once she is 4.5 units
    from the lift (automatic_door), which learn_map's push east from in front of them does.  So: the stick learned
    first, the button, wait, then in by what was learned."""
    room = state()["scene"]
    walk_on(-7.8, -0.35, tries=3, tol=0.5)
    m = nav.learn_map(c)
    press_line(1)
    c.g.step(0, n=45)
    nav.BLOCKED[:] = []
    walk_on(-13.4, z0, tries=3, tol=0.4, m=m)
    if state()["scene"] == room:   # (the way to z0 can cross the line already)
        nav.walk_to(c, -13.4, z1, tol=0.3, m=m, stop=lambda s: s.get("mode") != 2 or autoplay.windows(c))
    auto(4000)


def cross_line(n, past=0.8, m=None):
    """Over the middle of the room's kick line n (sneak.locators), from the side she is on, until something
    starts.  m: the stick's ways (walk_to's probe can take her out of a door near the room's entrance)"""
    import sneak
    _, a, b = [k for k in sneak.locators(c) if k[0] == n][0]
    mx, mz = (a[0] + b[0]) / 2, (a[2] + b[2]) / 2
    dx, dz = b[0] - a[0], b[2] - a[2]
    ln = math.hypot(dx, dz)
    nx, nz = -dz / ln, dx / ln
    p = state()["player"]
    side = 1 if (p[0] - mx) * nx + (p[2] - mz) * nz > 0 else -1
    walk_on(mx + side * nx * past, mz + side * nz * past, tries=3, tol=0.3, m=m)
    nav.walk_to(c, mx - side * nx * past, mz - side * nz * past, tol=0.3,
                stop=lambda s: s.get("mode") != 2 or autoplay.windows(c), m=m)
    auto(4000)


CF0860_STICK = ((0.0, -0.75), (0.7, 0.0))   # the stick's ways in cf0860 (up -z, right +x), for walk_to without its probe
ELSA_STICK = CF0860_STICK   # the same in the Elsa's cf0580 and cf0620


def climb(n, down, tries=3, m=None):
    """nav.ladder, again after a fight that came on the way to it."""
    for _ in range(tries):
        st = nav.ladder(c, n, down=down, m=m)
        if st and st.get("mode") == 2:
            return st
        auto(40000)
    return None


def walk_on(x, z, tries=8, tol=0.5, line=False, m=None):
    """To (x, z) on foot, through the fights and scenes on the way (each played out, the fights by the game's automatic
    battle where the leg has it on); True once there.  line: straight there, not by the planner's path"""
    room = state()["scene"]
    for _ in range(tries):
        if line:
            st = nav.walk_to(c, x, z, tol=tol, stop=lambda s: s.get("mode") != 2 or s.get("scene") != room, m=m)
            there = st.get("mode") == 2 and math.hypot(st["player"][0] - x, st["player"][2] - z) < tol
        else:
            st, there = nav.go_to(c, x, z, tol=tol, m=m,
                                  stop=lambda s: s.get("mode") != 2 or s.get("scene") != room or c.g.pm_screen())
        if state()["scene"] != room:   # a lift or a door on the way took her on: the caller sees where she is
            say("  left", room, "for", state())
            return False
        close_screens()   # the mail reader, opened by a mail on the way: autoplay does not close it
        auto(40000)
        if there:
            say("  at", (x, z), state())
            return True
    say("  not at", (x, z), state())
    return False


def grind(level=7, room_trigger=1, home="cf0330", rounds=20):
    """Fight the field enemies next door, then rest and save at home's save point; until every
    party member has the level.  Mission 3: Shion's room <-> D1."""
    import math
    import party
    import sneak
    for r in range(rounds):
        lv = {n: v["lv"] for n, v in party.stats(c).items()}
        say("  round", r, lv)
        if all(v >= level for v in lv.values()):
            return
        goto_trigger(room_trigger)
        fights = 0
        while fights < 4:
            p = state()["player"]
            es = [e for e in sneak.senses(c) if e["active"] and e["state"] != 0]
            es = [e for e in es if abs(e["y"] - p[1]) < 1.0]
            if not es:
                break
            e = min(es, key=lambda e: math.hypot(e["x"] - p[0], e["z"] - p[2]))
            st = nav.walk_to(c, e["x"], e["z"], tol=0.3, max_steps=200, stop=lambda s: s.get("mode") != 2)
            if st.get("mode") != 5:
                break
            st = auto(40000)
            while st.get("mode") == 5:
                st = auto(40000)
            expect(st.get("mode") != 0, "the grind battle won")
            fights += 1
        # home: the door back is the trigger nearest the entry
        tr = nav.triggers(c)
        k = min(tr, key=lambda k: math.hypot(tr[k]["x"] - 13.2, tr[k]["z"] + 15.0))
        nav.go_to(c, 13.2, -15.0, y=0.0, tol=0.3)
        nav.face(c, 15.0, -15.0)
        c(op="press", buttons="CIRCLE", hold=2, gap=40)
        goto_trigger(k, home)
        save_game()


SLOW = {hide_from_gnosis, past_the_bozo, command_center, lure_the_gnosis, d4_crane, vaporizer, fences, to_the_soldier, tag}   # steps where script timing matters (no skip_events)

# ---- legs: one run of the game each --------------------------------------------------

# name, steps, what is checked at its end: the scene, flags {bit: value}, the Log's goal (its title)
LEGS = [
    ("simulator", [title, tutorial], {"scene": "cf0230", "flags": {5: 1}, "goal": "The combat test"}),
    ("ruins", [ruins, building], {"scene": "cf0250", "goal": "The combat test"}),
    ("drone_spx", [outside], {"scene": "cf0251", "flags": {1020: 1}, "goal": "The combat test"}),
    ("hangar", [down_the_ladder, vehicle, up_the_ladder, mission_key],
     {"scene": "cf0241", "flags": {1020: 1, 1001: 1, 1003: 1, 1004: 1}, "goal": "The combat test"}),
    ("drone_gx", [save_before_boss, boss_door], {"scene": "cf0010", "flags": {1002: 1}, "goal": "Back to work"}),
    ("lab", [lab], {"scene": "cf0020", "flags": {12: 1}, "goal": "Through the ship"}),
    ("corridor", [corridor], {"scene": "cf0030", "flags": {13: 1}, "goal": "Through the ship"}),
    ("hall", [to_the_hall], {"scene": "cf0040", "flags": {15: 1}}),
    ("lieutenant", [lieutenant], {"scene": "cf0040", "flags": {18: 1, 19: 1}, "goal": "The lieutenant's Realians"}),
    ("data", [fetch_data], {"scene": "cf0040", "goal": "The lieutenant's Realians"}),
    ("infirmary", [infirmary], {"scene": "cf0060", "flags": {20: 1}, "goal": "The lieutenant's Realians"}),
    ("realians", [realians], {"scene": "cf0060", "flags": {21: 1}, "goal": "The lieutenant's Realians"}),
    ("drill", [drill, to_d5], {"scene": "cf0120", "flags": {22: 1}, "goal": "Report to the bridge"}),   # (no saving in the drill's rooms)
    ("bridge", [bridge], {"scene": "cf0120", "flags": {23: 1}, "goal": "The rest of the day off"}),
    ("package", [package], {"scene": "cf0130", "flags": {7009: 1}, "goal": "The rest of the day off"}),
    ("catnap", [catnap], {"flags": {24: 1, 25: 1}}),
    ("attack", [mission3_start], {"scene": "cf0411", "goal": "Escape the Gnosis"}),
    ("hide", [hide_from_gnosis], {}),
    ("command_center", [past_the_bozo, command_center], {}),   # one run: loaded, the room puts the bozo back at its post
    ("lure", [lure_the_gnosis], {"flags": {3009: 1, 40: 1}}),
    # a Gnosis that catches Shion is a fight she cannot win (a defeat, as on the PS2): autoplay stops at it and the leg fails
    ("crane", [d4_crane], {"flags": {3004: 1}}),
    ("vaporizer", [vaporizer], {"scene": "cf0381"}),
    ("fences", [fences], {}),
    # helped: the chasers' touch starts no fight, so tag_helped walks straight up the ramp
    ("soldier", [to_the_soldier, tag_helped], {"cheats": ["no_encounters"]}),
    ("d4_exit", [d4_exit], {"flags": {41: 1}}),
    # one_hit: the auto battle wins ev1310's fight, but leaves KOS-MOS at 1 HP, nobody with EP, no healing items, and the
    # doors back (to a save point) shut; ev1390's fight, KOS-MOS's, is then lost.  Until the route buys Med Kits
    ("virgil", [virgil], {"scene": "cf0324", "flags": {36: 1, 3018: 1, 49: 1}, "goal": "Find a way off",
                          "cheats": ["one_hit"]}),
    ("way_off", [way_off], {"flags": {50: 1}, "cheats": ["one_hit"]}),
    ("elsa", [elsa_start], {"flags": {100: 1}}),
    ("pleroma", [pleroma_start], {"scene": "cf0810", "goal": "Into the facility"}),
    ("facility", [into_facility], {"flags": {104: 1}}),
    ("cells", [to_the_cells], {"scene": "cf0840", "goal": "The 100-Series Realian"}),
    ("first_cell", [first_cell], {"flags": {105: 1}}),
    ("momo", [master_key, momo_cell], {"flags": {107: 1}}),
    ("monitoring", [monitoring_room], {"scene": "cf0851", "flags": {108: 1}}),
    ("ladder_down", [down_from_monitoring], {"flags": {109: 1}}),
    # from here the fights are the game's automatic battle ([game] auto_battle), as a player may have them
    ("ledge", [to_the_ledge], {"auto_battle": True}),
    ("lower", [lower_passages], {"flags": {110: 1}, "auto_battle": True}),
    ("way_out", [way_out], {"flags": {111: 1}, "auto_battle": True}),
    # the Elsa, after the Pleroma
    ("elsa_crew", [elsa_crew], {"scene": "cf0580", "flags": {122: 1}, "auto_battle": True}),
    ("elsa_cabin", [elsa_cabin], {"flags": {123: 1}, "auto_battle": True}),
    ("elsa_bridge", [elsa_bridge], {"flags": {124: 1}, "auto_battle": True}),
    ("elsa_catapult", [elsa_catapult], {"flags": {125: 1}, "auto_battle": True}),
    ("elsa_report", [elsa_report], {"flags": {126: 1}, "auto_battle": True}),
    ("elsa_shop", [elsa_shop], {"scene": "cf0670", "auto_battle": True}),
    ("elsa_ladder", [elsa_ladder], {"flags": {3021: 1, 3023: 1}, "auto_battle": True}),
    ("elsa_deck", [elsa_deck], {"scene": "cf0720", "auto_battle": True}),
    ("elsa_hold", [elsa_hold], {"scene": "cf0740", "auto_battle": True}),
    # five runs of cf0730's fights (a level each, about): then .work/tools/log/spend_save.py elsa_train5 spends the
    # points and fills HP and EP, as a player does before the boss
    *[(f"elsa_train{n}", [elsa_train], {"scene": "cf0740", "auto_battle": True}) for n in ("", 2, 3, 4, 5)],
    # (a long fight: at the original pace the run's 120 s end it before the boss is down)
    ("elsa_gnosis", [elsa_gnosis], {"flags": {142: 1}, "auto_battle": True, "battle_speed": "fastest"}),
    ("elsa_tour", [elsa_tour], {"scene": "cf1780", "flags": {144: 1, 151: 1}, "auto_battle": True}),
    # (the battleship's legs run at the fastest battle pace to stay inside a run's 120 s)
    ("ship_in", [ship_in], {"scene": "cf1050", "auto_battle": True, "battle_speed": "fastest"}),
    ("ship_card", [ship_card], {"scene": "cf1050", "auto_battle": True, "battle_speed": "fastest"}),
    ("ship_door3", [ship_door3], {"flags": {152: 1}, "auto_battle": True, "battle_speed": "fastest"}),
]


def point():
    """The story's point, as the Log counts it (pm_log.c log_point): the menus' (menu_1.c MenuScenarioNoGet, the last of its
    flags set), but flag 51, set at the start of the attack on the Woglinde, does not count."""
    for no, hi, lo in ((500, 500, 500), (400, 400, 399), (399, 399, 300), (197, 197, 100), (56, 56, 1)):
        for k, bit in enumerate(range(hi, lo - 1, -1)):
            if flags.get(c, bit) and bit != 51:
                return no - k
    return no - k


def log_goal(g):
    """The Log's goal over the field (pm_log.h PmLogHud.title), "" with none."""
    b = g.u32("xsg_pm_shared") + g.u32("xsg_pm_loghud")
    return g.peek(b + 16, 48).split(b"\0")[0].decode(errors="replace")


def log_faults(g, seen):
    """New lines of the game's log that look like errors (playthrough.py's patterns)."""
    from playthrough import BAD_LOG, GOOD_LOG
    try:
        lines = open(g.log, errors="replace").read().splitlines()
    except OSError:
        return []
    new, seen[0] = lines[seen[0]:], len(lines)
    return [l.strip()[:200] for l in new if BAD_LOG.search(l) and not GOOD_LOG.search(l)]


def black(path):
    from PIL import Image, ImageStat
    return max(ImageStat.Stat(Image.open(path).convert("L")).extrema[0][1:]) < 16


# XSG_ROUTE_SIZE=3440x1440: the picture at that size (a look at the rooms at another shape), else the default 1920x1080
SIZE = os.environ.get("XSG_ROUTE_SIZE")
# XSG_ROUTE_AUTO_LOG=1: the automatic battle's choices in the game's log ([auto] lines, debug.auto_log)
AUTO_LOG = os.environ.get("XSG_ROUTE_AUTO_LOG")
class Trace:
    """XSG_ROUTE_TRACE=FILE: every input of the test player (step, press, idle), where the player stands after it, her
    ladder's state and what is written on the screen."""
    def __init__(self, inner, path):
        self.__dict__.update(inner=inner, f=open(path, "a"))

    def __getattr__(self, k):
        return getattr(self.inner, k)

    def __call__(self, **k):
        r = self.inner(**k)
        if k.get("op") in ("step", "press", "idle", "poke"):
            import autoplay
            st = self.inner(op="state")
            try:
                more = f"ladder {nav.ladder_state(self.inner)}"
            except Exception as e:   # no player in this mode
                more = type(e).__name__
            p = st.get("player") or (0, 0, 0)
            self.f.write(f"{st.get('frame')} {st.get('scene')} mode {st.get('mode')} ({p[0]:.2f}, {p[1]:.2f}, {p[2]:.2f}) {more} "
                         f"{' '.join(f'{a}={b}' for a, b in k.items())} {str(autoplay.windows(self.inner))[:160]}\n")
            self.f.flush()
        return r


# more settings for a try, "section.key=value ...": XSG_ROUTE_SET="debug.walk16=1"
MORE = [kv.split("=", 1) for kv in os.environ.get("XSG_ROUTE_SET", "").split()]


def start_leg(i):
    """The run of leg i, at the end of the leg before (its save loaded) or at the title."""
    from wingame import RUNS, WinGame
    name = LEGS[i][0]
    run = "route_" + name
    saves = os.path.join(RUNS, run, "saves")
    shutil.rmtree(saves, ignore_errors=True)
    os.makedirs(saves)
    src = None
    if i:
        src = os.path.join(ROUTE, LEGS[i - 1][0] + ".xsgsave")
        if not os.path.exists(src):
            raise SystemExit(f"no {src}: play the leg {LEGS[i - 1][0]} first")
        shutil.copy(src, saves)
    cheats = {k: "1" for k in LEGS[i][2].get("cheats", ())}   # help where a script cannot play it (written down in the leg)
    sets = dict(renderer={"engine": "new"},
                game={"fps_limit": "uncapped", "autosave": "0", "save_anywhere": "1",
                      **({"auto_battle": "1"} if LEGS[i][2].get("auto_battle") else {}),
                      **({"battle_speed": LEGS[i][2]["battle_speed"]} if "battle_speed" in LEGS[i][2] else {})},
                debug={"fast_until": "99999999", **({"ui_size": SIZE} if SIZE else {}),
                       **({"auto_log": "1"} if AUTO_LOG else {})}, **({"cheat": cheats} if cheats else {}))
    for k, v in MORE:
        section, key = k.split(".", 1)
        sets.setdefault(section, {})[key] = v
    g = WinGame.start(run, keep_saves=True, **sets)
    if src:
        from playthrough import file_id
        boot(g)
        onto(g, 1)
        if not g.pm_screen():
            g.press("CIRCLE", 3, 60)
        expect_g(g, g.until(lambda g: g.pm_screen() == LOAD, limit=900), "the load screen")
        g.step(0, n=30)
        title = g.scene
        code, _, msg = g.pm(903, file_id(os.path.basename(src)), 1)    # PM_SAVE_LOAD, where it was made
        expect_g(g, code == 0, f"{src} loaded ({msg})")
        import walkall
        # (a save from the story's save screen at a part's end starts the next part's events instead)
        expect_g(g, g.until(lambda g: walkall.free(g) or g.scene != title and g.scene.startswith("ev") and not g.pm_screen(),
                            limit=3000), "the field after loading")
    return g


def expect_g(g, cond, what):
    global c
    if c is None:
        import winctl
        c = winctl.Ctl(g) if not os.environ.get("XSG_ROUTE_TRACE") else Trace(winctl.Ctl(g), os.environ["XSG_ROUTE_TRACE"])
    expect(cond, what)


def disc_free(g, seconds=10):
    """Until no disc read is going on (xglCdSync, LW+0x30), which the field's menu waits for (game.c GameModeCfMain, as
    on the PS2).  A scene's sound stream (the shuttle's ride: about 10 s of sound) follows the game's vblanks and closes
    before she is free at 60 and at 240 fps; unthrottled with other games running it sometimes stops being read and stays
    open (TODO.md, "The menu that did not open"), and the leg fails at the menu: counted in seconds, as the sound is."""
    t = time.time()
    while g.u8("LW", 0x30) and time.time() - t < seconds:
        g.step(0, n=10)
    if time.time() - t > 1:
        say(f"  waited {time.time() - t:.1f} s for the disc")
    return not g.u8("LW", 0x30)


def end_leg(g, i, seen):
    """The leg's checks, then its save for the next one."""
    import walkall
    name, _, want = LEGS[i]
    for _ in range(3):   # a text the story put up on arrival (a ship broadcast, a line of Shion's): read on, as a player would
        if g.pm_screen() == 3 or g.until(walkall.free, limit=400):   # (or the story's own save screen, at a part's end)
            break
        auto(4000)
    shot = g.shot(os.path.join(SHOTS, name + ".png"))
    st, goal = state(), log_goal(g)
    say("  end", name, st["scene"], st["map"], "point", point(), "goal", repr(goal), shot)
    expect(g.proc.poll() is None, "the game still runs")
    expect(not black(shot), "a picture, not black")
    if "scene" in want:
        expect(st["scene"] == want["scene"], f"in {want['scene']}")
    for bit, v in want.get("flags", {}).items():
        expect(flags.get(c, bit) == v, f"flag {bit} = {v}")
    if "goal" in want:
        expect(goal == want["goal"], f"the Log's goal {want['goal']!r}")
    for line in log_faults(g, seen):
        say("  LOG", line)
    if g.pm_screen() != 3:   # the story's save screen at a part's end takes the save itself
        expect(walkall.free(g), "the field is the player's, to save")
        disc_free(g)
        for _ in range(3):                                 # the menu: it runs the commands (a press just after a
            g.press("TRIANGLE", 3, 20)                      # screen closed can go unseen)
            if g.until(lambda g: g.pm_screen() == 1, limit=120):
                break
        expect(g.pm_screen() == 1, "the menu open")
    g.step(0, n=20)
    code, _, msg = g.pm(901, 0, text="route " + name)     # PM_SAVE_WRITE, a new save (save_anywhere)
    expect(code == 0, f"the leg's save (code {code}: {msg})")
    for _ in range(6):
        if not g.pm_screen():
            break
        g.ui("back")
        g.step(0, n=20)
    d = os.path.join(g.dir, "saves")
    new = max((f for f in os.listdir(d) if f.endswith(".xsgsave")), key=lambda f: os.path.getmtime(os.path.join(d, f)))
    shutil.copy(os.path.join(d, new), os.path.join(ROUTE, name + ".xsgsave"))
    say("  saved", os.path.join(ROUTE, name + ".xsgsave"))


def play_leg(i):
    global c
    import winctl
    t0 = time.time()
    name, steps, _ = LEGS[i]
    say("leg", name)
    c = None
    g = start_leg(i)
    with g:
        c = winctl.Ctl(g) if not os.environ.get("XSG_ROUTE_TRACE") else Trace(winctl.Ctl(g), os.environ["XSG_ROUTE_TRACE"])
        seen = [0]
        for f in steps:
            autoplay.skip_events(c, f not in SLOW)
            say("step", f.__name__)
            f()
            say("  ok", state(), "point", point(), "goal", repr(log_goal(g)))
            for line in log_faults(g, seen):
                say("  LOG", line)
        end_leg(g, i, seen)
    say("  leg", name, f"done in {time.time() - t0:.0f} s")


def main():
    os.makedirs(SHOTS, exist_ok=True)
    names = [n for n, _, _ in LEGS]
    args = sys.argv[1:]
    if not args:
        for n, steps, want in LEGS:
            print(f"{n:16} {' '.join(f.__name__ for f in steps):60} {want}")
        return
    if args[0] == "--from":
        todo = names[names.index(args[1]):]
    else:
        todo = args
    if len(todo) == 1:
        play_leg(names.index(todo[0]))
        return
    import subprocess
    for n in todo:   # a process each: each leg has its own 120 s (wingame._end_in_time counts from a script's first game)
        if subprocess.run([sys.executable, os.path.abspath(__file__), n]).returncode:
            raise SystemExit(f"the leg {n} failed")


if __name__ == "__main__":
    main()
