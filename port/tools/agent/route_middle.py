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
    (people who speak as she passes stop her).  Ends early where the walk leaves the room or the story takes over."""
    here = route.state()["scene"]
    left = lambda s: s.get("mode") != 2 or s["scene"] != here
    for x, z in points:
        for _ in range(6):
            st = nav.walk_to(route.c, x, z, tol=tol, max_steps=steps, stop=left)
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
    st = route.state()
    station = st["scene"]
    expect(station != here and station[2:4] == "18", "at a station's top")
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


def to_the_dock():
    # 326, "The dive": after the soldiers in the Residential Area (cf1751) back to the Elsa.  "Too dangerous going
    # unarmed": the corridor's door to the station (5) opens once Shion has her gun, in the box (1, -3) of the room
    # behind door 1 (cf1881; it sets 3076).  Then the station (cf1841; soldiers on its platform) and the train to the Dock
    # (cf1801)
    goto_trigger(1, "cf1881")
    nav.go_to(route.c, 1.0, -1.6, tol=0.2)   # the box opens only from its front (+z): up to it, against it, CIRCLE
    nav.walk_to(route.c, 1.0, -3.0, tol=0.3, max_steps=20)
    c(op="press", buttons="CIRCLE", hold=2, gap=20)
    auto(4000)
    expect(flags.get(route.c, 3076), "Shion's gun from the box (flag 3076)")
    goto_trigger(1, "cf1751")
    down_to_the_train(5)
    fight_on()   # the soldiers on the platform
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


SLOW = set()
LEGS = [
    ("m_start", [], {}),
    ("m_durandal", [to_the_durandal], {"scene": "cf1760", "goal": "Aboard the Durandal"}),
    ("m_park", [to_the_park], {"scene": "cf1770", "flags": {304: 1}, "goal": "Aboard the Durandal"}),
    ("m_room", [to_your_room], {"scene": "cf1750", "flags": {305: 1, 310: 1}, "goal": "MOMO is waiting"}),
    ("m_kukai", [to_the_shuttle], {"scene": "cf2130", "flags": {311: 1, 7153: 1}, "goal": "The Kukai Foundation"}),
    ("m_hotel", [to_the_hotel], {"scene": "cf2130", "flags": {314: 1}, "goal": "The Kukai Foundation"}),
    ("m_elsa", [to_the_elsa], {"scene": "cf1751", "flags": {315: 1, 326: 1}, "goal": "The dive"}),
    ("m_dock", [to_the_dock], {"scene": "cf1801", "flags": {3076: 1}, "goal": "The dive"}),
    ("m_aboard", [aboard], {"scene": "cf0621", "goal": "The dive"}),
    ("m_dive", [into_the_dive], {"scene": "cf2420", "flags": {327: 1, 330: 1}, "goal": "Where are we?"}),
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
