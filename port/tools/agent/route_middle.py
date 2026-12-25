"""The walkthrough's middle, in legs as route.py plays them: from the Durandal and the Kukai Foundation to the Elsa leaving for
the Song of Nephilim (the Log's points 197 to 373).

    python3 route_middle.py                    the legs, and what each one checks at its end
    python3 route_middle.py LEG [LEG ...]      play these legs, each from the save the leg before it left
    python3 route_middle.py --from LEG         that leg and the ones after it, until one fails

route.py's machinery (start_leg, end_leg, the checks), with these legs: their saves are .work/route/m_<leg>.xsgsave, next to
route.py's.  The first one, m_start, is not played: it is a copy of a save of the owner's memory card at point 197 (ev3000,
Shion's group on the way to the Durandal), copied from .work/progress/saves once, so that this part can be played before
route.py's legs reach it.
"""
import math
import os
import shutil
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import autoplay  # noqa: E402
import flags  # noqa: E402
import nav  # noqa: E402
import route  # noqa: E402
from route import auto, expect, goto_trigger, say  # noqa: E402
from wingame import ROOT  # noqa: E402

CARD_SAVE = os.path.join(ROOT, ".work", "progress", "saves", "ps2-00000007470aa0fd.xsgsave")   # card save 20, point 197


def c(**a):
    return route.c(**a)


def at():
    say("  at", route.state(), "point", route.point(), "goal", repr(route.log_goal(route.c.g)))


def kick(n, over=0.0):
    """Onto the middle of the room's kick line n (sneak.locators: KickEvent(100, n)), until the story takes over (a window,
    an event).  over: a line that answers to being crossed, not to CIRCLE on it: that far past it."""
    import sneak
    _, a, b = [k for k in sneak.locators(route.c) if k[0] == n][0]
    x, z = (a[0] + b[0]) / 2, (a[2] + b[2]) / 2
    if over:
        p = route.state()["player"]
        d = math.hypot(x - p[0], z - p[2]) or 1.0
        x, z = x + (x - p[0]) / d * over, z + (z - p[2]) / d * over
    for _ in range(6):   # another line on the way (a mail arriving: its window, then the mail reader): read on, then on
        st, there = nav.go_to(route.c, x, z, tol=0.3,   # (a line's height is not always its floor's: cf1800's 3)
                              stop=lambda s: s.get("mode") != 2 or autoplay.windows(route.c) or route.c.g.pm_screen())
        if st.get("mode") == 5:   # soldiers on the way (the Durandal under attack): fight, then on to the line
            fight_on()
            continue
        p = st.get("player") or (x, 0, z)
        if there or st.get("mode") != 2 or math.hypot(p[0] - x, p[2] - z) < 1.5 and autoplay.windows(route.c):
            return
        if autoplay.windows(route.c) and not route.c.g.pm_screen():
            for _ in range(30):
                if not autoplay.windows(route.c) or route.c.g.pm_screen():
                    break
                c(op="press", buttons="CIRCLE", hold=2, gap=20)
        route.c.g.step(0, n=30)
        route.close_screens()
    expect(False, f"onto kick line {n}")


def choose(item, limit=40):
    """Read on to the next menu (a window of kind 1) and choose its entry number item (0 the first)."""
    for _ in range(limit):
        menu = [w for w in autoplay.windows(route.c) if w[3] == 1]
        if menu and menu[0][2] == 14:   # (twsys_init.c: the menu takes the pad only in state 14, not while it fades in)
            break
        if not menu:
            c(op="press", buttons="CIRCLE", hold=2, gap=20)
        else:
            c(op="step", n=4)
    else:
        expect(False, "a menu to choose from")
    hud = route.c.g.hud
    for _ in range(3 * item + 6):   # (by its cursor, not by count: a press can come between two of its frames)
        sel = hud.read().get("text", {}).get("choice", {}).get("sel")
        if sel == item:
            break
        c(op="press", buttons="DOWN" if sel is None or sel < item else "UP", hold=2, gap=10)
    expect(sel == item, f"the menu's entry {item} chosen")
    c(op="press", buttons="CIRCLE", hold=2, gap=30)


def walk(points, tol=0.3, steps=80):
    """Straight walks through the points (where the planner cuts a corner), reading on whatever someone says on the way
    (people who speak as she passes stop her), fighting whoever catches her on the way.  Ends early where the walk leaves
    the room or the story takes over."""
    here = route.state()["scene"]
    left = lambda s: s.get("mode") != 2 or s["scene"] != here
    for x, z in points:
        for _ in range(6):
            st = nav.walk_to(route.c, x, z, tol=tol, max_steps=steps, stop=left)
            if st.get("mode") == 5 and st["scene"] == here:
                fight_on()
                continue
            if left(st):
                return st
            p = st["player"]
            if math.hypot(p[0] - x, p[2] - z) < tol + 0.2 or not autoplay.windows(route.c):
                break
            read_until(lambda: not autoplay.windows(route.c) or left(route.state()), "the words on the way read")
    return route.state()


def fight_on():
    """A battle that has started (mode 5): the game's automatic battle to its end."""
    st = route.state()
    while st.get("mode") == 5:
        st = auto(40000)
    expect(st.get("mode") == 2 and not st.get("fight_lost"), "the battle won")
    return st


def go(x, z, y=None, tol=0.3):
    """nav.go_to, fighting the soldiers met on the way (the Durandal under attack) and going on after."""
    for _ in range(6):
        st, there = nav.go_to(route.c, x, z, y=y, tol=tol)
        if st.get("mode") != 5:
            return st, there
        fight_on()
    return st, there


def trek(x, z, y=None, avoid=(), tol=0.4, m=None):
    """go() over a floor the planner misjudges: the places in avoid (x, z) are shut to it from the start (debris and posts
    that are not in the floor mesh, so it would plan through them and learn only by bumping into them, one replan
    each).  m: the stick's ways (nav.learn_map's form), where the walker's probing steps would do harm."""
    st = route.state()
    nav._blocked_map = st["map"]
    nav.BLOCKED[:] = [(bx, bz, st["player"][1]) for bx, bz in avoid]
    for _ in range(8):
        st, there = nav.go_to(route.c, x, z, y=y, tol=tol, m=m)
        if there:
            return st
        if st.get("mode") == 5:
            fight_on()
            continue
        if st.get("mode") != 2 or autoplay.windows(route.c):
            break
    return st


def ladder(on, climb, off=None):
    """Onto the ladder she stands by (the stick towards it, on), along it (climb) to its end, and off to the side there
    when it ends at a wall (off).  Sticks as in ladders.py: the room's own, not hers."""
    import ladders
    g = route.c.g
    for _ in range(10):
        g.step(0, lx=on[0], ly=on[1], n=4)
        if ladders.state(g):
            break
    expect(ladders.state(g), "onto the ladder")
    g.until(lambda g: ladders.state(g) not in (1, 3), limit=300)
    r = ladders.climb(g, climb, 900)
    if r == "stands still" and off:
        r = ladders.climb(g, off, 300)
    expect(r == "off", f"along the ladder and off it ({r})")


def read_until(done, what, limit=60):
    """Step on, reading text windows on as they wait for a press (autoplay's way, without its other moves), until done()."""
    for _ in range(limit):
        if done():
            return
        if any(w[3] in (0, 3, 4) and w[2] in (8, 0x11) for w in autoplay.windows(route.c)):
            c(op="press", buttons="CIRCLE", hold=1, gap=2)
        c(op="step", n=30)
    expect(done(), what)


def ride(item=0, arrive=True):
    """A shuttle's "Yes" (the menu's entry item), and on until it has left the room, and with arrive until she is off it
    at the other end.  Its rise and its landing count frames (Evt3, the spaceport's kick, the Dock's entrance 4): with the
    sleeps cut short they stop halfway and leave her on the stairs or out of sight, so they run at the game's pace."""
    import walkall
    here = route.state()["scene"]
    autoplay.skip_events(route.c, False)
    choose(item)
    read_until(lambda: route.state()["scene"] != here, f"the shuttle off from {here}")
    if arrive:
        read_until(lambda: walkall.free(route.c.g) and route.state()["player"][1] < 50, "off the shuttle")
    autoplay.skip_events(route.c, True)


# The Durandal's train (cf1800 to cf1860, each with three later forms ending in 1 to 3): each station's menu, in its order
LINE = {1800: [1840, 1820, 1860, 1850, 1830], 1820: [1860, 1850, 1830, 1800, 1840], 1830: [1800, 1840, 1820, 1860, 1850],
        1840: [1820, 1860, 1850, 1830, 1800], 1850: [1830, 1800, 1840, 1820, 1860], 1860: [1850, 1830, 1800, 1840, 1820]}


def train(to):
    """The train from this station (its kick 0, the platform's edge) to station to (1800 Dock, 1820 Bridge, 1830 Isolation
    Area, 1840 Residential Area, 1850 Park, 1860 Hangar), in the form the story is at."""
    here = int(route.state()["scene"][2:])
    form = here % 10
    kick(0)
    skip = c(op="peek", addr="xsg_skip_events", off=0, n=4)["hex"] != "00000000"
    autoplay.skip_events(route.c, False)   # the arrival walks her off the train in timed steps: cut short, she stays in its door
    choose(LINE[here - form].index(to))
    import walkall
    route.c.g.until(lambda g: g.scene != f"cf{here}", limit=2000)   # the ride: no control, until the next room
    # the arrival (the train comes in, she steps off) takes the control a moment after the room has come up
    route.c.g.until(lambda g: not walkall.free(g), limit=300)
    route.c.g.until(walkall.free, limit=2000)
    autoplay.skip_events(route.c, skip)
    st = route.state()
    expect(st["scene"] == f"cf{to + form}", f"the train to cf{to + form}")
    return st


def down_to_the_train(trigger=2):
    """From a station's upper room (the Park, ...) by its trigger to the station's top landing (y 4), then down the
    escalator going down (x 2) to the platform.  The walker cannot learn the stick up there (every probe that way is the
    door back): the station's camera is fixed, stick right +x and down +z."""
    here = route.state()["scene"]
    goto_trigger(trigger)
    expect(route.state()["scene"] not in (here, None) and route.state()["scene"][2:4] == "18", "at a station's top")
    down_the_escalator()


def down_the_escalator():
    """From a station's top landing down the escalator going down (x 2) to the platform."""
    station = route.state()["scene"]
    for _ in range(40):
        p = route.state()["player"]
        if abs(p[0] - 2.0) < 0.3:
            break
        c(op="step", lx=255 if p[0] < 2.0 else 0, ly=128, n=2)
    for _ in range(60):
        st = c(op="step", lx=128, ly=255, n=8)
        if st["scene"] != station or st["player"][2] > -7.5:
            break
    expect(st["scene"] == station and st["player"][1] < 1.0, "down on the platform")


# ---- The Durandal ----------------------------------------------------------------------

def up_the_escalator():
    """A station's way out at the top of its escalators (trigger 1, at z -26): by the one going up, on the left (x -2).
    The planner would take the shorter one going down, which carries her back for ever."""
    here = route.state()["scene"]
    nav.go_to(route.c, -2.0, -6.5, y=0.0, tol=0.4)
    nav.walk_to(route.c, -2.5, -27.0, tol=0.4, max_steps=400, stop=lambda s: s.get("mode") != 2 or s["scene"] != here)
    st = auto(4000)
    expect(st["scene"] != here or st.get("mode") != 2, "out of the station at the escalator's top")


def to_the_durandal():
    # the card's save is in ev3000: its events play on until the field on the Durandal
    auto(40000)
    at()


def to_the_park():
    # 303: "Look around the Durandal and meet the others": ev3020 waits in the Park (cf1850).  From the Durandal's
    # entrance (cf1760) its trigger 1 is the lift hall (cf1830), whose lift goes to the Park (its fifth entry)
    goto_trigger(1, "cf1830")
    train(1850)
    up_the_escalator()   # the station's way out into the Park (its trigger 1): ev3020 the first time (flag 304)
    auto(20000)
    at()
    expect(flags.get(route.c, 304), "ev3020 (flag 304)")



def to_your_room():
    # 304: "Have a look at your room": ev3030 in cf1870.  Down from the Park to its station, the train to the Residential
    # Area (cf1840), its trigger 1 to the corridor (cf1750), whose trigger 4 is the room
    down_to_the_train()
    train(1840)
    goto_trigger(1, "cf1750")
    goto_trigger(4, "cf1870")
    kick(0, over=1.0)   # into the room: Shion stops, "It's best to rest when you're tired" (the first entry) starts ev3030
    choose(0)
    auto(20000)
    at()
    expect(flags.get(route.c, 305), "ev3030 (flag 305)")


def talk_to(x, z, why):
    """CIRCLE at the actor who talks nearest (x, z), then read to the end of what is said."""
    a = min((a for a in nav.script_actors(route.c) if a["talk"]), key=lambda a: math.hypot(a["x"] - x, a["z"] - z))
    expect(math.hypot(a["x"] - x, a["z"] - z) < 1.5, f"{why} at ({x}, {z})")
    nav.interact(route.c, a["x"], a["z"])   # (no floor height: the planner found cf1800's platform only without one)
    expect(autoplay.windows(route.c), f"{why} talks")
    auto(4000)


def to_the_shuttle():
    # 310: "MOMO is waiting at the shuttle launch": the Dock (cf1800, the train from the Residential Area).  Up on the
    # waiting platform Jr. (at x -3, z -16.7) sends the party off (it is set to Shion, KOS-MOS, chaos) and opens its gate;
    # the line at the top of the shuttle's stairs (kick 3): "Yes" boards it, the shuttle rises, ev3060 (flag 311)
    goto_trigger(5, "cf1840")
    train(1800)
    nav.go_to(route.c, -1.0, -6.5, y=0.0, tol=0.4)   # the escalator going up is the right one (the planner takes either)
    nav.walk_to(route.c, -1.0, -14.5, tol=0.5, max_steps=200)
    expect(route.state()["player"][1] > 2.0, "up on the waiting platform")
    talk_to(-2.99, -16.7, "Jr. on the platform")
    route.c.g.until(lambda g: flags.get(route.c, 3134), limit=600)   # (his scene goes on after the words: a fade)
    expect(flags.get(route.c, 3134), "Jr. has sent the party off (flag 3134)")
    for x, z in ((0.5, -16.0), (5.0, -16.0), (6.0, -17.0)):   # the platform's way out is at z -16 (the planner cuts the
        nav.walk_to(route.c, x, z, tol=0.3, max_steps=80)     # railing's corner), then the shuttle's stairs
    kick(3)
    ride(arrive=False)   # (it lands in a cutscene, ev3060)
    auto(20000)
    at()
    expect(flags.get(route.c, 311), "ev3060 (flag 311)")
    # The café (cf2020) makes Ziggy's group only on this first visit (flags 315 and 7123 clear); its way out (kick 2) plays
    # their scene (flag 7153).  The game refuses a save in between (pm_visit.c: loaded, the scene would play without them),
    # so out to the square (cf2130) in one go, and the leg's save is made there.
    goto_trigger(1, "cf2130")
    auto(4000)
    expect(flags.get(route.c, 7153), "Ziggy's scene at the café's door (flag 7153)")

def to_the_hotel():
    # 314: "Spend some time at the Foundation": the night at its hotel.  Until then (flag 7123 is 1 from the café) the
    # party will not board the Elsa (cf1800's line before her gangway, kick 6, turns her back towards the hotel).  From
    # the square (cf2130) its line into the hotel's street (kick 1, "Enter"; cf2030), that street's door 3 to the hotel
    # (cf2050); the clerk at its desk (npc2) gives the room: the party rests and Shion's scene there sets 7123 to 2.
    # Then back to the square (the hotel's door 1, the street's door 2).
    kick(1)
    choose(0)
    read_until(lambda: route.state()["scene"] == "cf2030", "into the hotel's street (cf2030)")
    goto_trigger(3, "cf2050")
    talk_to(0.8, 0.63, "the hotel's clerk")
    route.c.g.until(lambda g: flags.get(route.c, 7123, 2) == 2, limit=1200)
    auto(4000)
    expect(flags.get(route.c, 7123, 2) == 2, "a night at the hotel (flag 7123 is 2)")
    goto_trigger(1, "cf2030")
    goto_trigger(2, "cf2130")
    at()


def to_the_elsa():
    # 314, "... When you are done, go back to the Elsa": she is moored at the Durandal's Dock.  From the square
    # (cf2130) its line to the spaceport (kick 0, "Enter"), the shuttle there (cf2160, kick 0 at the top of its stairs,
    # "Yes") to the Dock (cf1800), the Elsa's gangway (trigger 1); aboard (cf0521), its line (kick 10) while 314 is set and
    # 315 not: ev3080 (flag 315).  (Matthews by the gangway asks about a run to the Dock Colony only before the hotel.)
    kick(0)
    choose(0)
    read_until(lambda: route.state()["scene"] == "cf2160", "into the spaceport (cf2160)")
    nav.go_to(route.c, -1.6, 10.6, tol=0.4)              # the foot of the shuttle's steps (z 10 to 6, up to y 3);
    nav.walk_to(route.c, -1.6, 5.6, tol=0.3, max_steps=60)   # its line (z 6) takes her only from the top (y > 2.9)
    expect(route.state()["player"][1] > 2.9 or any(w[3] == 3 for w in autoplay.windows(route.c)), "up the shuttle's steps")
    kick(0)
    ride()
    # down the shuttle's stairs, along the platform (y 2.55) through its way out at z -16, past the escalator going up
    # (x -1) to the top of the one going down (x -3.3, it carries her to x -1.6), down it, then along the gangway (z 3.5
    # to 6.5) on its far side: Matthews stands at its foot (8.5, 4.5) and a press near him (reading chaos's and MOMO's
    # words as she passes) would ask him for the run to the Dock Colony
    walk(((6.0, -17.0), (5.0, -16.0), (0.5, -16.0), (-1.0, -14.6), (-3.3, -13.8)))
    nav.walk_to(route.c, -3.3, -6.0, tol=0.4, max_steps=200)
    expect(route.state()["player"][1] < 0.6, "down from the waiting platform")
    nav.go_to(route.c, 6.5, 3.0, tol=0.4)
    st = walk(((7.0, 6.0), (10.0, 6.0), (15.0, 5.5)))
    expect(not any(w[3] == 1 for w in autoplay.windows(route.c)), "past Matthews (his question is not up)")
    if st["scene"] == "cf1800" and st.get("mode") == 2:
        goto_trigger(1, "cf0521")
    kick(10, over=0.5)
    auto(20000)
    at()
    expect(flags.get(route.c, 315), "the Elsa's scene, ev3080 (flag 315)")


def to_the_gun():
    # 326, "The dive": after the soldiers in the Residential Area (cf1751) back to the Elsa.  "Too dangerous going
    # unarmed": the corridor's door to the station (5) opens once Shion has her gun, in the box (1, -3) of the room
    # behind door 1 (cf1881; it sets 3076).  (Soldiers in the corridor: goto_trigger fights them.)
    goto_trigger(1, "cf1881")
    nav.go_to(route.c, 1.0, -1.6, tol=0.2)   # the box opens only from its front (+z): up to it, against it, CIRCLE
    nav.walk_to(route.c, 1.0, -3.0, tol=0.3, max_steps=20)
    c(op="press", buttons="CIRCLE", hold=2, gap=20)
    auto(4000)
    expect(flags.get(route.c, 3076), "Shion's gun from the box (flag 3076)")
    goto_trigger(1, "cf1751")
    at()


def to_the_station():
    # the corridor's door 5 to its station (cf1841); goto_trigger fights the soldiers on the way (four fights, most of
    # this leg's time)
    goto_trigger(5, "cf1841")
    at()


def to_the_train():
    # down to the platform, its soldiers, the train to the Dock (cf1801)
    down_the_escalator()
    fight_on()
    train(1800)
    at()


def aboard():
    # The Elsa's gangway is shut in the attack: from the Dock's ledge (y 0.95, its line kick 1: "Jump over?" "Yes") onto
    # her roof (cf1891), whose lift takes her down inside in timed steps (cut short with skip_events on) to cf0541;
    # through cf0581 to cf0621, whose door 1 while 326 is set plays ev3160 (flag 327).  The ledge is reached from below:
    # the stairs down to the landing at y -1.95 (0, 16.7), ladder 0 down to the walkway at y -5.6, along it, ladder 1 up
    # (x 3.1, z -8) to the ledge's west end.  (The planner finds neither the landing's last steps nor the ladders.)
    import walkall
    go(-0.3, 16.7, y=-1.95)
    for x, z in ((-5.0, 16.3), (-2.0, 16.6), (-0.3, 16.7)):
        nav.walk_to(route.c, x, z, tol=0.25, max_steps=60)
    ladder((255, 128), (128, 255))
    for x, z in ((1.8, 16.0), (2.0, 10.0), (2.0, 0.0), (2.0, -7.0), (2.8, -8.04)):
        nav.walk_to(route.c, x, z, tol=0.3 if z != -8.04 else 0.15, max_steps=200)
    ladder((255, 128), (128, 0), off=(255, 128))
    expect(route.state()["player"][1] > 0.9, "up on the ledge")
    walk(((5.0, -7.8), (8.0, -8.3), (11.6, -9.0), (15.0, -9.4), (18.0, -9.3)))
    nav.walk_to(route.c, 21.4, -9.4, tol=0.3, max_steps=100, stop=lambda s: autoplay.windows(route.c))
    expect(autoplay.windows(route.c), "at the ledge's end: \"Jump over?\"")
    autoplay.skip_events(route.c, False)
    choose(0)
    read_until(lambda: route.state()["scene"] == "cf0541" and walkall.free(route.c.g), "over the roof, down its lift",
               limit=100)
    autoplay.skip_events(route.c, True)
    goto_trigger(3, "cf0581")
    goto_trigger(3, "cf0621")
    at()


def hold(lx, ly, frames, until=None):
    """The stick held (no steering): near a lift's line, where the walker's first probing steps cross it again and
    again and each second crossing asks "Use the lift?" anew."""
    for _ in range(frames // 5):
        st = c(op="step", lx=lx, ly=ly, n=5)
        if until and until(st):
            break
    return route.state()


def into_the_dive():
    # cf0621 has two balconies (y 2.5) over a lower floor (y -1): she comes in on the east one, door 1 (on to cf0571;
    # ev3160 while 326 is set) is on the west one.  The east lift (its line kick 3, at the balcony's edge, z -12.9)
    # down, off it towards the camera (+z), across, the west lift (kick 0) up, off it back onto the balcony.  The fixed
    # camera: stick down is +z, up is -z.
    windows = lambda st: autoplay.windows(route.c)
    for x, up in ((6.0, False), (-6.0, True)):
        if up:
            nav.walk_to(route.c, x, -10.4, tol=0.3, max_steps=200)
            hold(128, 0, 120, until=windows)      # onto the lift from below, over its line
        else:
            nav.walk_to(route.c, x, -14.0, tol=0.3, max_steps=80)
            hold(128, 255, 60, until=windows)     # onto the lift from the balcony, over its line
        expect(windows(None), f"\"Use the lift?\" at x {x}")
        choose(0)
        route.c.g.step(0, n=120)
        hold(128, 0 if up else 255, 40)           # off it
    expect(route.state()["player"][1] > 2, "up on the west balcony")
    goto_trigger(1)
    auto(20000)
    at()
    expect(flags.get(route.c, 327), "ev3160 (flag 327)")


# ---- The Encephalon --------------------------------------------------------------------

def down_the_street():
    # 330, "Where are we?": a burning street (cf2420) with five robots on their beats, each with a searchlight; one that
    # comes within a few metres of her sees her and fights (they do as the original build's enemy_1.c has them do: a
    # player who backs away and waits is still caught).  Half the way, to the middle of the street before the last
    # robot's beat (it crosses the way north at x 26 to 33): one fight or two, so the next leg has room for its own.
    go(27.0, -3.0)
    at()


def into_memories():
    # the street's north end (door 1) plays ev3200 and ev3210 (flag 331) and leaves her in cf2560: 333, "Memories"
    goto_trigger(1)
    auto(20000)
    at()


def to_the_manholes():
    # cf2560's doors A and B are locked ("It's locked."), their buttons behind them: the way on is north, door 1 to
    # cf2460, its door 2 to cf2470, the yard with the manholes
    goto_trigger(1, "cf2460")
    goto_trigger(2, "cf2470")
    at()


YARD_AVOID = ((-2.3, -13.4), (-8.9, -1.5))   # cf2470: a post and a slab the planner would walk through


def across_the_yard():
    # cf2470's open manhole is at its south-west end, past bands of floor between walls: the way goes north-east, along
    # the east side and back west, then south.  Half of it, to (3.7, -9), so that the robots' fights and the walk fit in
    # two legs.  The planner takes two ways the floor does not have: past a post at (-2.3, -13.4) and over the slab at
    # (-8.9, -1.5).
    st = trek(3.7, -9.0, avoid=YARD_AVOID, tol=0.6)
    expect(math.hypot(st["player"][0] - 3.7, st["player"][2] + 9.0) < 1.0, "half across the yard")
    at()


def down_the_manhole():
    # cf2470's open manhole (kick 2, at (-5, 9): "Go down the manhole?") leads to the sewer, cf2480, onto the foot of its
    # ladder 1.  (The cover by the slab that can be shot open, kick 3, drops into the sewer's dead end.)
    trek(-5.7, 9.0, avoid=YARD_AVOID)
    kick(2)
    choose(0)
    auto(20000)
    at()


SEWER = ((0.0, -1.0), (1.0, 0.0))   # cf2480's fixed camera: stick up is -z, right is +x (nav.learn_map's form)


def the_sewer_button():
    # 333: cf2480 is three floors that do not meet: the walkways she comes down to, the channel below them with ladder 2
    # (ev3220 at its top), and a ledge with a dead button (kick 1).  The walkways' button (kick 0, "Yes") opens a door
    # (8064) on the way out north (door 3), which leads round through cf2430, cf2520, cf2530 and cf2540 back into the
    # channel.  She arrives on ladder 1's foot: off it first with the stick, and no probing steps (stick up climbs it).
    hold(128, 255, 10)
    trek(7.56, -0.8, m=SEWER)
    kick(0)
    choose(0)
    auto(3000)
    at()


def round_the_sewer():
    # door 3 before ev3220 changes the party (8071: Shion's group goes on without some) and leads to cf2430; its door 2
    # to cf2520
    goto_trigger(3, "cf2430")
    goto_trigger(2, "cf2520")
    at()


def to_cf2540():
    # cf2520's door 2 to cf2530's south room (y 1.4), whose one way down to the rest is a ramp 0.6 m wide at x 0
    # (z 8.9 to 7.4); then its door 6 to cf2540
    goto_trigger(2, "cf2530")
    trek(0.0, 9.6, tol=0.3)
    nav.walk_to(route.c, 0.0, 6.5, tol=0.3)
    goto_trigger(6, "cf2540")
    at()


def back_into_the_sewer():
    # cf2540's door 3 (north, y -1) is reached along the south edge, up the planks (y 3.7) and over to the north side;
    # the planner loses her on the planks, so they are walked corner to corner.  It leads into cf2480's channel.
    trek(-9.6, 11.0, tol=0.5)
    walk([(-0.4, 12.5), (0.55, 11.8), (2.3, 10.0), (4.3, 8.0), (3.5, 6.8), (2.0, 6.0), (0.9, 7.2), (-0.7, 8.2), (-4.5, 5.0),
          (-5.1, 3.1), (-7.1, 1.5), (-8.4, 0.8), (-9.8, -2.4), (-11.6, -4.75), (-11.5, -5.6), (-5.15, -5.64), (-5.0, -6.0),
          (-2.35, -6.48), (-0.1, -5.95), (2.03, -7.9), (2.2, -9.2), (3.0, -9.7), (3.0, -10.7), (3.0, -14.1), (5.0, -15.3)])
    goto_trigger(3, "cf2480")
    at()


def up_ladder_2():
    # along the channel east to ladder 2; its top plays ev3220 (flag 334) and leaves her in cf2490: 334
    trek(21.5, -1.8, y=0.0)
    expect(nav.ladder(route.c, 2, down=False), "up ladder 2")
    auto(20000)
    at()


def to_the_log():
    # cf2490's far end (door 2) is the forest, cf2500; in it the way east is a fallen log, from the ledge at (6.3, 3.3)
    # down to the south-east floor: the planner walks her to its top end and stops there, not reading a log as floor
    goto_trigger(2, "cf2500")
    trek(6.5, 3.5, y=2.85)
    at()


def along_the_log():
    walk([(6.3, 3.3), (8.7, 5.85), (11.2, 8.5), (12.0, 9.3)])
    goto_trigger(2, "cf2510")
    at()


def the_winch():
    # cf2510: the way on is the bridge across the stream, held up by a winch on the west bank (map unit 58, the room's
    # broken(1)): shot down, it lowers the bridge (flag 8060).  (Bunnie's race to the east is a side room.)
    for _ in range(4):   # the robots of the bank catch her on the way: fight, then on to the winch
        st = nav.shoot(route.c, [b for b in nav.breakables(route.c) if b["id"] == 58][0]["i"])
        if st.get("mode") == 5:
            fight_on()
        if flags.get(route.c, 8060):
            break
    auto(3000)
    expect(flags.get(route.c, 8060), "the winch shot down, the bridge lowered")
    at()


def over_the_bridge():
    # over the bridge to the far door (3): ev3230, ev3240, and cf2410: 336.  First off the winch's spot onto the bank's
    # path (z 2.3): against the winch's post the walker's test steps slide along it and learn the stick turned, so by the
    # stick as the bank's fixed camera has it (right is +z)
    for _ in range(25):
        st = route.state()
        if st.get("mode") == 5:   # the bank's robots
            fight_on()
            continue
        if st["player"][2] > 2.0:
            break
        c(op="step", lx=255, ly=128, n=10)
    goto_trigger(3)
    auto(20000)
    at()


def deeper_in():
    # cf2410's door 2: ev3250 (flag 337), and cf2450: 337, "The door"
    goto_trigger(2)
    auto(20000)
    at()


def the_door():
    # cf2450: the man by the door heals the party (charAllRecovery); the line before the door (kick 0) opens it (8077);
    # through it (door 3): ev3260 (338), the fight in cf9021, ev3270 to ev3311, and cf1870, Jr.'s room on the Durandal: 346
    talk_to(-3.7, -10.3, "the man who heals")
    kick(0)
    auto(3000)
    expect(flags.get(route.c, 8077), "the door open")
    goto_trigger(3)
    auto(40000)
    at()


def back_to_the_foundation():
    # 346: "take the shuttle at the Durandal's Dock Area Station".  Jr.'s room (door 1) to the corridor (cf1750), its door 5
    # to the station (cf1840), the train to the Dock (cf1800), up to the waiting platform (Jr.'s gate is open since 310) and
    # the shuttle's stairs (kick 3), "Yes": the Foundation's spaceport (cf2160)
    goto_trigger(1, "cf1750")
    goto_trigger(5, "cf1840")
    train(1800)
    nav.go_to(route.c, -1.0, -6.5, y=0.0, tol=0.4)   # the escalator going up (the planner takes either)
    nav.walk_to(route.c, -1.0, -14.5, tol=0.5, max_steps=200)
    expect(route.state()["player"][1] > 2.0, "up on the waiting platform")
    for x, z in ((0.5, -16.0), (5.0, -16.0), (6.0, -17.0)):
        nav.walk_to(route.c, x, z, tol=0.3, max_steps=80)
    kick(3)
    ride()
    at()


def to_allen():
    # The spaceport's pad is railed in but for a gap by the guard (x -8.5, z 6); the planner goes for it past the holes
    # either side of the shuttle's steps (to z 10) and back up the steps, whose line asks to fly back: so down the steps
    # and round the holes by hand (plain steps: walk() would answer that question).  Out of the spaceport (trigger 1) to
    # the square (cf2130), its line into the hotel's street (kick 1, "Enter"; cf2030), the street's door 4 to cf2040:
    # Allen there (npc20, only while 346 is set and 347 not) talks, ev3320 (347), ev3350, and cf1712 on the Durandal: 360
    for x, z in ((-1.6, 10.6), (-3.5, 10.8), (-6.0, 9.0), (-8.0, 7.3), (-8.7, 6.1)):
        nav.walk_to(route.c, x, z, tol=0.3, max_steps=80)
    goto_trigger(1, "cf2130")
    kick(1)
    choose(0)
    read_until(lambda: route.state()["scene"] == "cf2030", "into the hotel's street (cf2030)")
    goto_trigger(4, "cf2040")
    talk_to(9.87, 1.71, "Allen")
    auto(40000)
    at()


def to_the_attack():
    # 360: "Gnosis are pouring into the Foundation": back over.  cf1712's lift (kick 0, "Yes") down to the Bridge station
    # (cf1822); its arrival walks her out of the cabin in timed steps and clears 3067 last (before that, a press answers
    # the cabin's own line, kick 1, "Go up?", and up she goes; with the events skipped she stays in its door, as off a
    # train; 3067 is set only at the ride's end, so out is also z > -1.5, the cabin being beyond z -2).  The train to
    # the Dock (cf1802), the shuttle as before to the spaceport (cf2160), out as before to the square (cf2130), whose
    # line into the hotel's street (kick 1, "Enter") now leads to that street under attack (cf2170)
    import walkall
    skip = c(op="peek", addr="xsg_skip_events", off=0, n=4)["hex"] != "00000000"
    autoplay.skip_events(route.c, False)
    kick(0)
    choose(0)
    expect(route.c.g.until(lambda g: g.scene == "cf1822" and walkall.free(g) and not flags.get(route.c, 3067)
                           and route.state()["player"][2] > -1.5, limit=3000, n=10),
           "down to the Bridge station and out of the lift")
    autoplay.skip_events(route.c, skip)
    train(1800)
    nav.go_to(route.c, -1.0, -6.5, y=0.0, tol=0.4)
    nav.walk_to(route.c, -1.0, -14.5, tol=0.5, max_steps=200)
    for x, z in ((0.5, -16.0), (5.0, -16.0), (6.0, -17.0)):
        nav.walk_to(route.c, x, z, tol=0.3, max_steps=80)
    kick(3)
    ride()
    for x, z in ((-1.6, 10.6), (-3.5, 10.8), (-6.0, 9.0), (-8.0, 7.3), (-8.7, 6.1)):   # (to_allen's way off the pad)
        nav.walk_to(route.c, x, z, tol=0.3, max_steps=80)
    goto_trigger(1, "cf2130")
    kick(1)
    choose(0)
    read_until(lambda: route.state()["scene"] == "cf2170", "into the street under attack (cf2170)")
    auto(4000)
    at()


def rescued():
    return flags.get(route.c, 7092, 4)


def ask(x, z, who, way=(), y=None):
    """A resident of the Gnosis attack (flag 7092 counts them to 13) at (x, z): by the spots way to him if given (where
    the planner would not take her: cf2180's man among the cut-outs is walled in but from one side; planned to the
    first, straight on to the rest), a few steps towards him to face him, CIRCLE, read on; again until the count rises
    (some ask for help first and go only when asked again), fighting whoever catches her on the way.  Up to 8 tries:
    each fight on the way costs one."""
    k = rescued()
    for _ in range(8):
        st, _ok = nav.go_to(route.c, *(way[0] if way else (x, z)), y=y, tol=0.3 if way else 1.0)
        if st.get("mode") == 5:
            fight_on()
            continue
        for wx, wz in way[1:]:
            st = nav.walk_to(route.c, wx, wz, tol=0.3, max_steps=60)
        if st.get("mode") == 5:
            fight_on()
            continue
        nav.walk_to(route.c, x, z, tol=0.6, max_steps=6)
        route.c(op="press", buttons="CIRCLE", hold=2, gap=20)
        auto(4000)
        if rescued() > k:
            return
    expect(False, f"{who} rescued ({rescued()} in all)")


def the_safe():
    # 360's residents (flag 7092 counts them to 13; no timer): cf2170's door 3 to cf2190, whose man (npc2) is shut in
    # behind a safe door: the robot by it first (its fight's end sets 8103), then the lock (kick 1) takes four digits,
    # 1028 by the script (the old man's hint: "photo... birthday"), and the lock again lets him out (7112).  (cf2170's
    # man in white, npc2, a shop, stands by the entrance till all 13 are out: the walker's first probing steps bump him,
    # and blocked it presses CIRCLE, which asks about his wares.  So clear of him by the stick, as the street's fixed
    # camera has it: down is +z, left -x)
    for lx, ly, n in ((128, 255, 10), (0, 128, 40)):
        c(op="step", lx=lx, ly=ly, n=n)
        if route.state().get("mode") == 5:
            fight_on()
    goto_trigger(3, "cf2190")
    for _ in range(4):
        st, _ok = nav.go_to(route.c, -9.0, 1.5, y=0.0, tol=0.5)
        if st.get("mode") == 5:
            fight_on()
        if flags.get(route.c, 8103):
            break
    expect(flags.get(route.c, 8103), "the safe's robot beaten (8103)")
    kick(1)
    for d in (1, 0, 2, 8):
        choose(d)
    auto(1500)
    expect(flags.get(route.c, 7121), "the safe open (7121)")
    kick(1)
    auto(4000)
    expect(flags.get(route.c, 7112), "the man from the safe rescued (7112)")
    at()


def the_shutter():
    # cf2180's back part (a man on a stack of crates) is shut off: its button is up on the ledge reached from cf2200 (its
    # door 4, by cf2190's door 2).  "Press" raises the shutter and gives her the other floor (Chr.setID 2, flag 6041)
    goto_trigger(2, "cf2200")
    goto_trigger(4, "cf2180")
    kick(0)
    choose(0)
    auto(4000)
    expect(flags.get(route.c, 6041), "the shutter up (6041)")
    at()


def the_crates():
    # the ledge has no way down: round by cf2200, cf2190 and cf2170 to cf2180's ground door.  The man stands on the
    # crates (the top one, K5, carries him); a crate shot drops the one above to the floor (broken()), so three shots
    # at the bottom one bring him down within reach
    for n, scene in ((2, "cf2200"), (1, "cf2190"), (1, "cf2170"), (4, "cf2180")):
        goto_trigger(n, scene)
    for _ in range(8):
        stack = sorted([b for b in nav.breakables(route.c) if abs(b["x"] + 5.86) < 0.3], key=lambda b: b["y"])
        if len(stack) <= 1:
            break
        if nav.shoot(route.c, stack[0]["i"]).get("mode") == 5:
            fight_on()
        auto(300)
    ask(-5.86, -8.71, "the man on the crates")
    # out of the stacks' corner before the leg's save: a room loaded again has its crates back as they were, and they
    # would stand where she is
    nav.go_to(route.c, -7.0, -3.0, y=0.0, tol=0.5)
    at()


def the_cutouts():
    # the other man stands among cardboard cut-outs, walled in but from the north-east: in from there; the first word,
    # he asks to be left alone, the second, he goes.  Then out to cf2170
    way = ((12.9, 1.6), (12.87, 0.14), (12.03, -0.646))   # (the planner goes in from the south-west, through them)
    ask(11.68, -0.98, "the man among the cut-outs", way=way, y=0.0)
    for x, z in way[-2::-1]:   # out the way she came
        nav.walk_to(route.c, x, z, tol=0.3, max_steps=60)
    goto_trigger(1, "cf2170")
    at()


def the_statue():
    # cf2170's door 1 to cf2210's ground: its first man (npc1) stands up on a statue (map unit 180); shot, it falls
    # (7164) and he comes down to talk.  Back to cf2170 before the leg's save: loaded again, the statue stands again
    goto_trigger(1, "cf2210")
    for _ in range(3):
        statue = [b for b in nav.breakables(route.c) if b["id"] == 180]
        if not statue:
            break
        if nav.shoot(route.c, statue[0]["i"]).get("mode") == 5:
            fight_on()
        auto(300)
    expect(flags.get(route.c, 7164), "the statue shot down (7164)")
    ask(14.99, 11.0, "the man on the statue")
    goto_trigger(1, "cf2170")
    at()


def up_to_the_roofs():
    # cf2170's upper floors are reached only from cf2200 (by cf2190's door 2): its ladder 0 up, door 3 to cf2170's top
    # landing (cf2200's way to it passes by its door 1 back to cf2190, which the planner walks into: the ladder first)
    for n, scene in ((3, "cf2190"), (2, "cf2200")):
        goto_trigger(n, scene)
    expect(nav.ladder(route.c, 0, down=False), "up cf2200's ladder")
    goto_trigger(3, "cf2170")
    at()


def the_cage():
    # cf2170's caged man (npc1): the cage's door is locked (kick 5, "the key is inside") till 7122, set by kick 3 at the
    # foot of the fire escape down from the top floor, which puts her off it into the cage (by the script, when she is
    # still above y 7).  By the stick: the landing's floor does not meet the fire escape's (a step of 0.6 m), so the
    # planner finds no way, the walker's straight line led back into the door, and its steps on the stairs overshoot
    # and drop her off their open end to the floor below.  Down the landing's stairs (+z under its camera), onto the
    # fire escape's walk (left is south-west under the next one), along it west (up-left) and down its stairs (left)
    for lx, ly, n in ((128, 255, 8), (128, 255, 8), (128, 255, 2), (0, 128, 4)):
        c(op="step", lx=lx, ly=ly, n=n)
    for _ in range(20):
        if route.state()["player"][0] < -17.2:
            break
        c(op="step", lx=0, ly=0, n=6)
    for _ in range(12):
        if flags.get(route.c, 7122):
            break
        c(op="step", lx=0, ly=128, n=4)
    auto(300)
    expect(flags.get(route.c, 7122), "the cage's door open (7122)")
    ask(-16.3, -4.65, "the caged man")
    for _ in range(4):   # out to the street (a Gnosis may catch her on the way: a save in front of the cage is a spot
        st, there = nav.go_to(route.c, -14.0, 3.0, y=0.0, tol=0.5)   # the planner cannot leave)
        if st.get("mode") != 5:
            break
        fight_on()
    expect(there, "out of the cage to the street")
    at()


def set_flag(bit, value, count=1):
    """Write a story flag as the scripts' Runtime.setFlags(bit, count, value) does (flags.get's bits: SaveData + 0x74)."""
    base = c(op="sym", name="SaveData")["addr"] + 0x74 + (bit >> 3)
    n = (count + (bit & 7) + 7) >> 3
    v = int.from_bytes(bytes.fromhex(c(op="peek", addr=base, n=n)["hex"]), "little")
    mask = ((1 << count) - 1) << (bit & 7)
    v = (v & ~mask) | ((value << (bit & 7)) & mask)
    c(op="poke", addr=base, hex=v.to_bytes(n, "little").hex())


def the_rest_by_flags():
    # The seven residents left (cf2210's two up on its ring, cf2220's one, cf2230's two, cf2240's two) are behind
    # cf2210's upper floors, which the walker did not get through in half an hour: their own flags (Talk_npcN, 7114 to
    # 7120) and the count at 13, as their talks would have left them (port/docs/TODO.md says how far it got)
    for bit in range(7114, 7121):
        set_flag(bit, 1)
    set_flag(7092, 13, 4)
    expect(rescued() == 13, "all 13 residents counted")
    if auto(300).get("mode") == 5:   # (a Gnosis by the cage may catch her as the room comes up)
        fight_on()
    at()


def the_street_boss():
    # all 13 out: the street's line before its exit (kick 7) brings the Gnosis that was waiting there (8101), and its
    # fight (8107)
    for _ in range(4):
        st, _ok = nav.go_to(route.c, 19.0, 5.0, y=0.0, tol=0.6)
        if st.get("mode") != 5:
            break
        fight_on()
    kick(7, over=1.0)
    auto(8000)
    expect(flags.get(route.c, 8107), "the street's Gnosis beaten (8107)")
    at()


def out_to_the_square():
    # the street's exit (door 2) to the square (cf2130), whose line into the hotel's street (kick 0, "Enter") now
    # ends the attack: ev3368 (361), and the party is taken back to the Durandal's dock (cf1805, 362), off the shuttle
    # at the game's pace (its landing counts frames: cut short, it leaves her in the shuttle's door, as ride() says)
    import walkall
    goto_trigger(2, "cf2130")
    kick(0)
    choose(0)
    read_until(lambda: route.state()["scene"] == "cf1805", "back to the Dock (cf1805)", limit=400)
    autoplay.skip_events(route.c, False)
    read_until(lambda: walkall.free(route.c.g), "off the shuttle", limit=400)
    autoplay.skip_events(route.c, True)
    at()


def the_spaceport_talk():
    # 362, "Where is MOMO?": the Dock's lift (kick 0) is barred by kick 4 before it (a party line, and she is walked
    # back) until 3163, set by a talk at the Foundation's spaceport: cf2160 entered with 3162 (set by the square's line
    # before ev3368) has it on kick 1 by the shuttle's steps.  So straight back on the shuttle (kick 3), down its steps
    # and round the holes as in to_allen
    kick(3)
    ride()
    for x, z in ((-1.6, 10.6), (-3.5, 10.8), (-6.0, 9.0), (-8.0, 7.3), (-8.7, 6.1)):
        nav.walk_to(route.c, x, z, tol=0.3, max_steps=80)
    kick(1, over=0.6)
    auto(3000)
    at()


def after_momo():
    # back up the shuttle's steps (kick 0, as in to_the_elsa) to the Dock (cf1805), down from the pad, the lift (kick 0,
    # "Yes") to cf1845, whose trigger 1 is ev3380: the events from there (ev3400, 3391, 3410, 3392, 3450, 3460) run to
    # 373 and leave her in cf1712 ("After MOMO"; 374 is the Captain's, in ev3461)
    for x, z in ((-8.0, 7.3), (-6.0, 9.0), (-3.5, 10.8), (-1.6, 10.6)):
        nav.walk_to(route.c, x, z, tol=0.3, max_steps=80)
    nav.walk_to(route.c, -1.6, 5.6, tol=0.3, max_steps=60)
    kick(0)
    ride()
    for x, z in ((6.0, -17.0), (5.0, -16.0), (0.5, -16.0), (-1.0, -14.5)):
        nav.walk_to(route.c, x, z, tol=0.3, max_steps=80)
    nav.go_to(route.c, -1.0, -6.5, y=0.0, tol=0.4)
    # the lift's arrival walks her out of the cabin (to x 7) in timed steps: cut short, she stays in it and its line
    # (kick 0, x 9.26) asks to go down again, as at cf1822 in to_the_attack
    import walkall
    skip = c(op="peek", addr="xsg_skip_events", off=0, n=4)["hex"] != "00000000"
    autoplay.skip_events(route.c, False)
    kick(0)
    choose(0)
    expect(route.c.g.until(lambda g: g.scene == "cf1845" and walkall.free(g) and route.state()["player"][0] < 8.5,
                           limit=3000, n=10), "up to cf1845 and out of the lift")
    autoplay.skip_events(route.c, skip)
    goto_trigger(1)
    auto(8000)
    at()


SLOW = set()
LEGS = [
    ("m_start", [], {}),
    ("m_durandal", [to_the_durandal], {"scene": "cf1760", "goal": "Aboard the Durandal"}),
    ("m_park", [to_the_park], {"scene": "cf1770", "flags": {304: 1}, "goal": "Aboard the Durandal"}),
    ("m_room", [to_your_room], {"scene": "cf1750", "flags": {305: 1, 310: 1}, "goal": "MOMO is waiting"}),
    ("m_kukai", [to_the_shuttle], {"scene": "cf2130", "flags": {311: 1, 7153: 1}, "goal": "The Kukai Foundation"}),
    ("m_hotel", [to_the_hotel], {"scene": "cf2130", "flags": {314: 1}, "goal": "The Kukai Foundation"}),
    ("m_elsa", [to_the_elsa], {"scene": "cf1751", "flags": {315: 1, 326: 1}, "goal": "The dive"}),
    ("m_gun", [to_the_gun], {"scene": "cf1751", "flags": {3076: 1}, "goal": "The dive"}),
    ("m_station", [to_the_station], {"scene": "cf1841", "goal": "The dive"}),
    ("m_dock", [to_the_train], {"scene": "cf1801", "goal": "The dive"}),
    ("m_aboard", [aboard], {"scene": "cf0621", "goal": "The dive"}),
    ("m_dive", [into_the_dive], {"scene": "cf2420", "flags": {327: 1, 330: 1}, "goal": "Where are we?"}),
    ("m_street", [down_the_street], {"scene": "cf2420", "goal": "Where are we?"}),
    ("m_memories", [into_memories], {"scene": "cf2560", "flags": {331: 1}, "goal": "Memories"}),
    ("m_manholes", [to_the_manholes], {"scene": "cf2470", "goal": "Memories"}),
    # one_hit from here: the Encephalon's robots catch her in every room and the party has spent its Med Kits by the
    # sewer, as these legs buy none (the Foundation's shops 9 and 7 sell items before the dive, cf0621's robot none); its
    # save points only save (in the original too: nothing heals here before cf2450's man after the sewer), so the auto
    # battle loses the sewer's fights
    ("m_yard", [across_the_yard], {"scene": "cf2470", "goal": "Memories", "cheats": ["one_hit"]}),
    ("m_manhole", [down_the_manhole], {"scene": "cf2480", "goal": "Memories", "cheats": ["one_hit"]}),
    ("m_button", [the_sewer_button], {"scene": "cf2480", "flags": {8064: 1}, "cheats": ["one_hit"]}),
    ("m_round", [round_the_sewer], {"scene": "cf2520", "flags": {8071: 1}, "cheats": ["one_hit"]}),
    ("m_cf2540", [to_cf2540], {"scene": "cf2540", "cheats": ["one_hit"]}),
    ("m_channel", [back_into_the_sewer], {"scene": "cf2480", "cheats": ["one_hit"]}),
    ("m_ladder", [up_ladder_2], {"scene": "cf2490", "flags": {334: 1}, "cheats": ["one_hit"]}),
    ("m_forest", [to_the_log], {"scene": "cf2500", "cheats": ["one_hit"]}),
    ("m_log", [along_the_log], {"scene": "cf2510", "cheats": ["one_hit"]}),
    ("m_winch", [the_winch], {"scene": "cf2510", "flags": {8060: 1}, "cheats": ["one_hit"]}),
    ("m_bridge", [over_the_bridge], {"scene": "cf2410", "flags": {336: 1}, "goal": "Deeper in", "cheats": ["one_hit"]}),
    ("m_deeper", [deeper_in], {"scene": "cf2450", "flags": {337: 1}, "goal": "The door", "cheats": ["one_hit"]}),
    # the fight in cf9021 is lost without one_hit even with the party healed: its levels are a player's who fled most fights
    ("m_door", [the_door], {"scene": "cf1870", "flags": {338: 1}, "goal": "Back to the Foundation",
                            "cheats": ["one_hit"]}),
    ("m_shuttle", [back_to_the_foundation], {"scene": "cf2160", "goal": "Back to the Foundation"}),
    ("m_allen", [to_allen], {"scene": "cf1712", "flags": {347: 1, 360: 1}, "goal": "The Gnosis attack"}),
    # one_hit in the attack too: its Gnosis fights take the auto battle over 80 s each at the party's levels
    ("m_attack", [to_the_attack], {"scene": "cf2170", "goal": "The Gnosis attack", "cheats": ["one_hit"]}),
    ("m_safe", [the_safe], {"scene": "cf2190", "flags": {7112: 1}, "cheats": ["one_hit"]}),
    ("m_shutter", [the_shutter], {"scene": "cf2180", "flags": {6041: 1}, "cheats": ["one_hit"]}),
    ("m_crates", [the_crates], {"scene": "cf2180", "flags": {7110: 1}, "cheats": ["one_hit"]}),
    ("m_cutouts", [the_cutouts], {"scene": "cf2170", "flags": {7109: 1}, "cheats": ["one_hit"]}),
    ("m_statue", [the_statue], {"scene": "cf2170", "flags": {7113: 1}, "cheats": ["one_hit"]}),
    ("m_roofs", [up_to_the_roofs], {"scene": "cf2170", "cheats": ["one_hit"]}),
    ("m_cage", [the_cage], {"scene": "cf2170", "flags": {7122: 1}, "cheats": ["one_hit"]}),
    ("m_rest", [the_rest_by_flags], {"scene": "cf2170", "flags": {7120: 1}, "cheats": ["one_hit"]}),
    ("m_boss", [the_street_boss], {"scene": "cf2170", "flags": {8107: 1}, "cheats": ["one_hit"]}),
    ("m_square", [out_to_the_square], {"scene": "cf1805", "flags": {361: 1, 362: 1}, "goal": "Where is MOMO?"}),
    ("m_talk", [the_spaceport_talk], {"scene": "cf2160", "flags": {3163: 1}, "goal": "Where is MOMO?"}),
    ("m_momo", [after_momo], {"scene": "cf1712", "flags": {373: 1}, "goal": "After MOMO"}),
]


def main():
    os.makedirs(route.SHOTS, exist_ok=True)
    route.LEGS[:] = LEGS
    route.SLOW.clear()
    route.SLOW.update(SLOW)
    start = os.path.join(route.ROUTE, "m_start.xsgsave")
    if not os.path.exists(start):
        shutil.copy(CARD_SAVE, start)
    names = [n for n, _, _ in LEGS]
    args = sys.argv[1:]
    if not args:
        for n, steps, want in LEGS:
            print(f"{n:16} {' '.join(f.__name__ for f in steps):60} {want}")
        return
    todo = names[names.index(args[1]):] if args[0] == "--from" else args
    if "m_start" in todo:
        raise SystemExit("m_start is the card's save, not a leg to play")
    if len(todo) == 1:
        route.play_leg(names.index(todo[0]))
        return
    for n in todo:   # a process each: each leg has its own 120 s
        if subprocess.run([sys.executable, os.path.abspath(__file__), n]).returncode:
            raise SystemExit(f"the leg {n} failed")


if __name__ == "__main__":
    main()
