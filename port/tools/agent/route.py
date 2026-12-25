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
        while s2.get("mode") == 5:   # a battle on the way: to its end
            s2 = auto(40000)
        expect(s2.get("mode") != 0, "the battle on the way won (mode 0: game over)")
        if (s2["scene"], s2["map"]) != here:
            break
        if s2.get("mode") == 2:
            if not autoplay.unstick(c):   # a mail screen (its text counts as a window) holds the controls
                nav.unwedge(c)            # or she is wedged in the collision (logged)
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
    c(op="idle", n=60)
    c(op="press", buttons="CIRCLE", hold=2, gap=60)   # the new game's screen: Start has the focus, a plain new game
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
# where pressing CIRCLE at the save point worked (furniture blocks the usual ring of spots)
SAVE_SPOTS = {"MC_VOK05": [(0.0, 1.0)], "MC_VOK05B": [(0.0, 1.0)], "MC_VOK09B": [(-1.86, 0.58)],
              "MC_VOK09": [(-1.86, 0.58)]}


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


# ---- Mission 2: explore Woglinde (from Shion's room with the Maintenance Data) -----------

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
    goto_trigger(3, "cf0060")
    # "speak to all six Realians": the scene (ev1140) comes after the last one
    acts = [a for a in nav.script_actors(c) if a["talk"] and abs(a["x"]) < 90]
    seen = []
    for a in acts:
        nav.interact(c, a["x"], a["z"], y=a["y"])
        seen.append(bool(autoplay.windows(c)))
        auto(8000)
    say("  talked", sum(seen), "of", len(acts))


def drill():
    import drill as dr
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


def load_game():
    """Title -> Continue -> slot 1, file 01 (route.save_game's file)."""
    fresh = state()["scene"] == "-"
    if fresh:   # a new process: the title after the logos
        for _ in range(60):
            if c(op="idle", n=30)["frame"] > 700:
                break
        c(op="press", buttons="START", hold=2, gap=120)
        c(op="press", buttons="DOWN", hold=2, gap=20)        # Continue
    else:       # after a game over (mode 0; the scene name stays): its screens lead to the
        for _ in range(40):   # title with Continue already chosen
            if state()["mode"] == 0:
                break
            c(op="press", buttons="CIRCLE", hold=2, gap=20)
        c(op="idle", n=300)
    for _ in range(5):
        c(op="press", buttons="CIRCLE", hold=2, gap=120)
    st = auto(3000)
    expect(st["mode"] == 2, "the saved game loaded")


def mission3_start():
    # "engage the battle with first enemy you see. Do whatever and Shion auto-moves to D5"
    nav.fight_nearest(c)
    autoplay.run(c, max_frames=30000, idle_stop=200, quiet=True)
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
    save_game()
    near = [e for e in sneak.senses(c) if abs(e["z"] + 27) < 2 and abs(e["x"]) < 2]
    expect(not near, "the junction Gnosis gone")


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
    # the man by the desk (npc1, the E one): the plug-in, then his shop
    nav.interact(c, 7.5, 12.3, y=0.0)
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


def cc_to_d4():
    # from the Command Center save: W along the corridor (W of the S nook's Gnosis at
    # (12.4, -29.2), sight 4) into D4
    if state()["player"][2] < -20.2:
        nav.walk_to(c, 14.0, -21.3, tol=0.25, max_steps=40)
        nav.face(c, 14.0, -19.0)
        c(op="press", buttons="CIRCLE", hold=2, gap=30)
        nav.walk_to(c, 14.0, -17.8, tol=0.3, max_steps=40)
    m = nav.learn_map(c)
    for wx, wz in ((8.0, -17.6), (4.0, -20.0), (4.0, -24.0), (2.0, -26.5), (0.0, -27.5), (-6.0, -27.5)):
        st = nav.walk_to(c, wx, wz, tol=0.4, max_steps=200, speed=0.55, m=m, stop=lambda s: s.get("mode") != 2)
        expect(st["mode"] == 2, "past the S nook's Gnosis")
    goto_trigger(1, "cf0381")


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


SLOW = {hide_from_gnosis, past_the_bozo, command_center, lure_the_gnosis, d4_crane, vaporizer, fences, cc_to_d4, to_the_soldier, tag}   # steps where script timing matters (no skip_events)

STEPS = [title, tutorial, ruins, building, outside, down_the_ladder, vehicle, up_the_ladder, mission_key,
         save_before_boss, boss_door, infirmary, drill, to_d5, bridge, package, catnap, mission3_start, hide_from_gnosis, past_the_bozo, command_center, lure_the_gnosis, d4_crane, vaporizer, cc_to_d4, fences, to_the_soldier, tag]


def main():
    global c
    c = autoplay.Ctl()
    first = sys.argv[1] if len(sys.argv) > 1 else STEPS[0].__name__
    names = [f.__name__ for f in STEPS]
    if "--load" in sys.argv:   # a fresh game process (the title after a game over is unreliable)
        import subprocess
        subprocess.run(["/srv/projects/xsg-i-decomp/.work/tools/restart_game.sh"])
        c = autoplay.Ctl()
    pre = [load_game] if "--load" in sys.argv else []
    for f in pre + STEPS[names.index(first):]:
        autoplay.skip_events(c, f not in SLOW)
        say("step", f.__name__)
        f()
        say("  ok", state())


if __name__ == "__main__":
    main()
