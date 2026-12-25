"""The end of the story in legs, as route.py plays them: from the Dock Colony after MOMO (the Log's point 373) through the
Song of Nephilim (to 389) and the Proto Merkabah (390 to 399) to the ending's clear save.

    python3 route_end.py                    the legs, and what each one checks at its end
    python3 route_end.py LEG [LEG ...]      play these legs, each from the save the leg before it left
    python3 route_end.py --from LEG         that leg and the ones after it, until one fails

route.py's machinery (start_leg, end_leg, the checks); the saves are <route dir>/end_<leg>.xsgsave.  The first one, end_start,
is not played: card save 9 (cf1210, point 373) loaded and saved again, put there by hand.  Events and films skipped (the
game's own skip), fights by route.auto, a lost one tried again; helped legs (cheat.one_hit, from the Song of Nephilim's hall
on) say so in their checks.  The legs were played with the owner's settings (the third-person camera, films on: SETTINGS),
which main() sets for its own process only.

Towers 2 and 3 of the Song of Nephilim are not on the story's way: their legs (end_tw_2a to end_tw_3g) start from tower 1's
end_tw_1e ("from" in their checks) and come out where end_tw_down does, at cf2710; end_tw_sa12 goes from end_tw_2s through
Segment Address 12 into cf2810.  Room scripts: .work/progress/src/scene_stNNNN.evt.java.
"""
import os
import struct
import subprocess
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import autoplay  # noqa: E402
import flags  # noqa: E402
import nav  # noqa: E402
import route  # noqa: E402
import sneak  # noqa: E402
import wingame  # noqa: E402
from route import auto, expect, say, state  # noqa: E402
from wingame import ROOT  # noqa: E402

# the owner's look, as the legs were played (route.py's own sections still win: its fast start, no autosave, save anywhere)
SETTINGS = {"display": {"ui": "modern", "widescreen": "auto", "frame_rate": "display", "filter": "linear",
                        "prompts": "keyboard"},
            "renderer": {"native": "1", "sky": "enhanced", "engine": "new", "lighting": "perpixel", "shadows": "100",
                         "native_scale": "auto"},
            "game": {"camera": "free", "movies": "1", "text_auto": "1", "text_speed": "instant", "agws_controls": "pc"}}


def scene():
    return state()["scene"]


def on_to_field(limit=40):
    """Events, fights (auto battle) and pages played on until the field is the player's again"""
    import walkall
    g = route.c.g

    def free():   # (under a film the field counts as free)
        return walkall.free(g) and not g.u32("xsg_mpeg_active")
    for _ in range(limit):
        if g.u32("xsg_mpeg_active"):   # a film (on in the owner's settings): TRIANGLE held is the game's own skip
            g.press("TRIANGLE", 70, 10)
            continue
        auto(8000)
        if free():
            g.step(0, n=30)   # (and between two films in a row too, for a moment)
            if free():
                break
    say("  on", state(), "point", route.point(), "goal", repr(route.log_goal(route.c.g)))


def menu(op, *args):
    """A command of the native menu, opened with TRIANGLE as a player does, then closed again -> its code"""
    g = route.c.g
    for _ in range(3):
        g.press("TRIANGLE", 3, 20)
        if g.until(lambda g: g.pm_screen() == 1, limit=120):
            break
    expect(g.pm_screen() == 1, "the menu open")
    g.step(0, n=20)
    code, _, msg = g.pm(op, *args)
    for _ in range(6):
        if not g.pm_screen():
            break
        g.ui("back")
        g.step(0, n=20)
    return code


def chars_op(name):
    """PM_CHARS_<name>'s number (as tests/test_pm_chars.py reads it)"""
    import re
    pm = os.path.join(ROOT, "port", "runtime", "pcmenu")
    pages = re.search(r"enum \{ PM_PAGE_CORE = 0,(.*?)PM_PAGE_COUNT", open(os.path.join(pm, "pm.h"), encoding="utf-8").read(), re.S)[1]
    page = [x.strip() for x in pages.split(",")].index("PM_PAGE_CHARS") + 1
    m = re.search(r"PM_CHARS_%s = PM_OP\(PM_PAGE_CHARS, (\d+)\)" % name, open(os.path.join(pm, "pm_chars.h"), encoding="utf-8").read())
    return page * 100 + int(m[1])


def line():
    """The battle line: member ids (1 chaos, 2 KOS-MOS, 3 Shion, 5 Ziggy, 6 MOMO, 7 Jr.)"""
    g = route.c.g
    return [g.u16("SaveData", 0x10078 + 0x30 + 4 * i) for i in range(3)]


def swap_out(who, by=(7, 5, 1, 3, 2)):
    """who out of the line through the menu's Party command, the first of `by` who may come in"""
    was = line()
    if who not in was:
        return
    for new in by:
        if new not in was and menu(chars_op("SWAP"), who, new) == 0:
            say("  line", was, "->", line())
            return
    expect(False, f"{who} out of the line {was}")


def walk_over(n, done, limit=6):
    """Over event locator n (its two ends' middle) until done()"""
    g = route.c.g
    for _ in range(limit):
        if done():
            return
        loc = {k: (a, b) for k, a, b in sneak.locators(route.c)}
        expect(n in loc, f"event {n} in {scene()}")
        a, b = loc[n]
        nav.go_to(route.c, (a[0] + b[0]) / 2, (a[2] + b[2]) / 2, y=a[1], tol=0.3,
                  stop=lambda s: s.get("mode") != 2 or done())
        g.step(0, n=30)
        auto(3000)
    expect(done(), f"event {n} in {scene()} did it")


def talk(x, z, y=None, tries=4):
    """Up to the person at (x, z), turned to them, CIRCLE: until a text opens (True)."""
    g = route.c.g
    for k in range(tries):
        nav.interact(route.c, x, z, y=y, reach=0.6 if k else 1.0)
        nav.face(route.c, x, z)
        g.press("CIRCLE", 2, 30)
        if g.hud.read().get("text", {}).get("win") or state().get("mode") != 2:
            return True
    expect(False, f"a talk with the one at ({x}, {z})")


def answer(word, limit=3000, must=True):
    """Read on to the next menu and pick the answer with this word in it, as a player would (UP/DOWN, CIRCLE).
    must=False: a talk without a menu is fine too (False when it ended without one)."""
    from hudview import plain
    g = route.c.g
    end = g.frame + limit
    while g.frame < end:
        t = g.hud.read().get("text", {})
        ch = t.get("choice", {})
        if ch.get("on"):
            items = [plain(x) for x in ch["item"][:ch["n"]]]
            want = next((i for i, x in enumerate(items) if word.lower() in x.lower()), None)
            expect(want is not None, f"an answer with {word!r} in {items}")
            say("  menu", items, "->", items[want])
            for _ in range(2 * len(items) + 2):
                ch = g.hud.read().get("text", {}).get("choice", {})
                if ch.get("sel") == want:
                    break
                g.press("DOWN" if want > ch.get("sel", 0) else "UP", 2, 6)
            for _ in range(8):
                g.press("CIRCLE", 2, 16)
                if not g.hud.read().get("text", {}).get("choice", {}).get("on"):
                    return
            expect(False, f"the menu took {word!r}")
        if any(w["wait"] and w["kind"] for w in t.get("win", [])):
            g.press("CIRCLE", 2, 4)
        elif not must and not t.get("win") and state().get("mode") == 2:
            return False
        else:
            g.step(0, n=6)
    expect(False, f"a menu with {word!r}")


def doors():
    """The room's doors (map units flagged 0x80000000): [(x, y, z)]"""
    base = route.c(op="sym", name="MapUnit")["addr"]
    out = []
    for i in range(64):
        u = route.c.g.peek(base + i * nav.MAPUNIT_SIZE, 0xA8)
        if struct.unpack_from("<I", u, 0)[0] & 0x80000000 and struct.unpack_from("<h", u, 0xA4)[0] != -1:
            out.append(struct.unpack_from("<3f", u, 0x10))
    return out


def open_door():
    """A closed door she stands before (some exits have a type-4 half that opens only to CIRCLE): face it, CIRCLE"""
    import math
    g = route.c.g
    p = g.player_pos()
    near = [d for d in doors() if math.hypot(d[0] - p[0], d[2] - p[2]) < 2.5 and abs(d[1] - p[1]) < 2.0]
    if not near or state().get("mode") != 2:
        return
    d = min(near, key=lambda d: math.hypot(d[0] - p[0], d[2] - p[2]))
    nav.face(route.c, d[0], d[2])
    g.press("CIRCLE", 2, 40)
    g.step(0, n=60)                                 # (it slides open)
    nav.BLOCKED[:] = [b for b in nav.BLOCKED if math.hypot(b[0] - d[0], b[1] - d[2]) > 2.0]   # (no wall there now)


def climb(to_y):
    """The two shafts' switchback stairs, cf3050 and cf3060 (its mirror in x): landings every 5 (cf3050's odd ones,
    5 to 35, west; its even ones, 10 to 30, east; its bottom 0 the whole floor), the ramps along z 1.75 and z -2.75.
    Up and down their middle, as the path-finder hugs the stair well's rail and sticks there."""
    g = route.c.g
    here = scene()
    if here not in ("cf3050", "cf3060"):
        return
    m = 1 if here == "cf3050" else -1
    for _ in range(12):
        p = g.player_pos()
        if abs(p[1] - to_y) < 1.0 or scene() != here:
            return
        odd = round(p[1] / 5) % 2 == 1
        if p[1] < 2.5:                              # cf3050's bottom: to the first ramp's foot
            nav.go_to(route.c, 2.6, -2.75, y=0.0, tol=0.5)
            pts = [(-4.6, -2.75)]
        elif to_y > p[1]:
            pts = [(-4.6, 1.75), (1.6, 1.75)] if odd else [(5.2, 1.75), (5.2, -2.75), (2.0, -2.75), (-4.6, -2.75)]
        else:
            pts = [(-4.6, -2.75), (2.0, -2.75)] if odd else [(5.2, -2.75), (5.2, 1.75), (1.6, 1.75), (-4.6, 1.75)]
        for x, z in pts:
            nav.walk_to(route.c, m * x, z, tol=0.5, max_steps=80)
            if state().get("mode") != 2:
                auto(8000)


def walk_in(k, scene_after, no="not yet", tries=6):
    """Into the walk-in trigger k; who talks on the way gets the answer with `no` in it (a player who says no thanks)."""
    g = route.c.g
    here = scene()
    fights = 0
    while tries > 0 and scene() == here:
        if g.hud.read().get("text", {}).get("win"):
            answer(no, must=False)
            tries -= 1
            continue
        if state().get("mode") != 2 and fights < 12:   # a fight on the way: the game's auto battle
            fights += 1
            auto(8000)
            continue
        tries -= 1
        t = nav.triggers(route.c)[k]
        # around the other exits (a shaft's ramp passes the lower floors' doors on the way up)
        mesh = [m for m in nav.with_lifts(nav.floor_mesh(route.c), nav.lift_heights(route.c))
                if m[3] & 0xE000 or (m[3] >> 8 & 0x1F) in (0, k)]
        say("  walk_in", k, "from", [round(v, 2) for v in g.player_pos()], "to", t, "tris", len(mesh), "free", nav.free_map(route.c))
        climb(t["y"])
        nav.go_to(route.c, t["x"], t["z"], y=t["y"], tol=0.4, mesh=mesh,
                  stop=lambda s: s.get("mode") != 2 or s["scene"] != here or bool(g.hud.read().get("text", {}).get("win")))
        if scene() == here:
            open_door()
        g.step(0, n=30)
    auto(8000)
    expect(scene() in scene_after.split("|"), f"trigger {k} leads to {scene_after}")


# ---- the Proto Merkabah -----------------------------------------------------------------------------------------------
def step_on(n):
    """Onto event locator n's middle (a console that asks), no answers given"""
    g = route.c.g
    here = scene()
    loc = {k: (a, b) for k, a, b in sneak.locators(route.c)}
    expect(n in loc, f"event {n} in {here}")
    a, b = loc[n]
    x, z = (a[0] + b[0]) / 2, (a[2] + b[2]) / 2
    p = g.player_pos()
    d = max(1e-6, ((x - p[0]) ** 2 + (z - p[2]) ** 2) ** 0.5)
    ux, uz, mx, mz = (x - p[0]) / d, (z - p[2]) / d, x, z
    x, z = x + 0.6 * ux, z + 0.6 * uz      # (a line goes off when it is crossed: a step past it)
    stop = lambda s: s.get("mode") != 2 or s["scene"] != here or bool(g.hud.read().get("text", {}).get("win")) or g.pm_screen()
    for _ in range(8):          # (a lift's door opens a moment after it stops; a mail on the way opens its reader)
        st, ok = nav.go_to(route.c, x, z, y=a[1], tol=0.3, stop=stop)
        if ok or (stop(state()) and not g.pm_screen()):
            return
        # past the line's middle and held: its scene took her over without a window yet (cf3170's ev3560, pass1)
        q = g.player_pos()
        if (q[0] - mx) * ux + (q[2] - mz) * uz > 0:
            say("  past event", n, "at", [round(v, 2) for v in q])
            return
        settle()
    expect(False, f"onto event {n} at ({x:.2f}, {z:.2f})")


def settle(limit=30):
    """A mail that came (its reader opens by itself) read and closed, the lift's ride over: the field free again"""
    import walkall
    g = route.c.g
    for _ in range(limit):
        route.close_screens()
        if state().get("mode") != 2:     # a fight or a film came in between: played on
            auto(8000)
            continue
        if walkall.free(g):
            g.step(0, n=30)
            if walkall.free(g):
                return
        g.step(0, n=60)
    expect(walkall.free(g), "the field free")


def wait_scene(want, limit=40):
    for _ in range(limit):
        if scene() in want.split("|"):
            return
        route.c(op="idle", n=120)
    expect(scene() in want.split("|"), f"in {want}")


def walkall_free():
    import walkall
    return walkall.free(route.c.g)


def press_switch(n, flag, want=None):
    """Onto switch line n, "Press the switch?" Yes; a fight on the way fought out.  The platform's flag must change."""
    g = route.c.g
    before = flags.get(route.c, flag)
    loc = {k: (a, b) for k, a, b in sneak.locators(route.c)}
    a, b = loc[n]
    x, z = (a[0] + b[0]) / 2, (a[2] + b[2]) / 2
    for _ in range(6):
        nav.go_to(route.c, x, z, y=a[1], tol=1.0)       # (the line lies in the console: to it, then CIRCLE at it)
        if state().get("mode") == 2 and not g.hud.read().get("text", {}).get("win"):
            nav.face(route.c, x, z)
            g.press("CIRCLE", 2, 30)
        if g.hud.read().get("text", {}).get("win"):
            answer("Yes")
            settle()
            break
        settle()
    say("  switch", n, "flag", flag, before, "->", flags.get(route.c, flag), "at", [round(v, 2) for v in route.c.g.player_pos()])
    expect(flags.get(route.c, flag) != before, f"switch {n} moved its platform (flag {flag})")


def go(x, z, y=None, what=""):
    """A walk there by the floor's paths; fights on the way fought out."""
    for _ in range(6):
        st, ok = nav.go_to(route.c, x, z, y=y, tol=0.5)
        if ok:
            return
        if state().get("mode") != 2:
            auto(8000)
        settle()
    expect(False, f"at ({x}, {z}) {what}")


def console(n, y_after=None, word="Yes"):
    """Before event n's console: CIRCLE, its question answered (`word`), the script's own pace; with y_after, until
    she stands that high (a lift's ride)"""
    g = route.c.g
    autoplay.skip_events(route.c, False)
    loc = {k: (a, b) for k, a, b in sneak.locators(route.c)}
    a, b = loc[n]
    x, z = (a[0] + b[0]) / 2, (a[2] + b[2]) / 2
    asked = None
    for k in range(6):
        if state().get("mode") != 2:
            auto(8000)
            continue
        if k % 2 == 0:
            try:
                step_on(n)
            except SystemExit:
                pass
        else:
            nav.go_to(route.c, x, z, y=a[1], tol=0.9)
            nav.face(route.c, x, z)
            g.press("CIRCLE", 2, 30)
        text = g.hud.read().get("text", {})
        if text.get("win"):
            asked = [l for w in text["win"] for l in w.get("line", []) if l]
            say("  console", n, asked)
            answer(word, limit=600, must=False)
            break
        settle()
    for _ in range(80):
        g.step(0, n=20)
        p = g.player_pos()
        if walkall_free() and (y_after is None or abs(p[1] - y_after) < 1.0):
            break
    autoplay.skip_events(route.c, True)
    say("  after console", n, [round(v, 2) for v in g.player_pos()])
    return asked


# ---- the Song of Nephilim ---------------------------------------------------------------------------------------------
def to_the_elsa():
    # point 373 with flag 7086 (the Elsa came here from the Durandal): Matthews (npc20) stands on the port's gangway
    # (trigger 1) and asks "back to the Durandal?" (Talk_npc1_DOCK): yes, the Elsa flies there (cf9053), the Durandal's
    # dock cf1802; its trigger 1 into the Elsa (cf0521), its trigger 1 up to the bridge cf0511
    if scene() == "cf1210":
        walk_in(1, "cf9053|cf1802", no="Yes")
        for _ in range(20):
            if scene() == "cf1802":
                break
            route.c(op="idle", n=120)
        expect(scene() == "cf1802", "the Elsa at the Durandal's dock")
    if scene() == "cf1802":
        walk_in(1, "cf0521")
    if scene() == "cf0521":
        walk_in(1, "cf0511")


def captain():
    # cf0511: the Captain (npc1 at (-2.02, 1.66), unit 275) at 373: Talk_npc1_6, "Go to the Song of Nephilim":
    # flags 7087 and 374, ev3461, then the ship's first room cf2860
    talk(-2.02, 1.66, y=-0.5)
    answer("Nephilim")
    on_to_field()   # (ev3461 comes back to the bridge)
    say("  on", state(), "point", route.point(), "goal", repr(route.log_goal(route.c.g)), "flag 374", flags.get(route.c, 374))
    expect(flags.get(route.c, 374), "flag 374: off to the Song of Nephilim")


def board():
    # 374: the bridge's door (trigger 1) to the deck cf0521, its gangway (trigger 2, entered(1): where the Elsa lies,
    # here cf2860, the Song of Nephilim's hangar)
    if scene() == "cf0511":
        walk_in(1, "cf0521")
    if scene() == "cf0521":
        walk_in(2, "cf2860")
    if not flags.get(route.c, 375):   # the hangar's trigger 2 (entered(1)) sets 375, plays ev3470, back at its entry 3
        walk_in(2, "cf2860|ev3470")
    on_to_field()


# tower 1 (cf2720): a lift loaded with ten crates; each destroyed one makes it lighter by its weight (map unit id:
# weight, ST2720 broken/hantei), and with the weight taken off a multiple of 3 (light on) its console (event 0) sends
# it up to y = -8 + (w + 3) / 3 * 10: 6 off -> 22, the door to cf2740 (the hall's floor 18, tower 1's button)
WEIGHT = {14: 1, 15: 2, 16: 1, 33: 1, 34: 2, 43: 4, 44: 2, 46: 1, 47: 1, 45: 3}


def lighten(ids):
    for ident in ids:
        u = [b for b in nav.breakables(route.c) if b["id"] == ident]
        if not u:
            say("  crate", ident, "already gone")
            continue
        for _ in range(3):
            nav.shoot(route.c, u[0]["i"])
            auto(6000)
            on_to_field()
            if not [b for b in nav.breakables(route.c) if b["id"] == ident]:
                break
        say("  crate", ident, "weight", WEIGHT[ident], "gone" if not [b for b in nav.breakables(route.c) if b["id"] == ident] else "STILL THERE")


def lift_up(to_trigger, scene_after):
    """The lift's console (event 0, in its middle): CIRCLE before it, "Operate the elevator?" Yes, the ride up at the
    script's pace, then off at the door it stops by"""
    g = route.c.g
    autoplay.skip_events(route.c, False)
    loc = {k: (a, b) for k, a, b in sneak.locators(route.c)}
    a, b = loc[0]
    x, z = (a[0] + b[0]) / 2, (a[2] + b[2]) / 2
    for dz in (0.9, -0.9, 0.0):
        nav.go_to(route.c, x, z + dz, y=2.0, tol=0.3)
        nav.face(route.c, x, z)
        g.press("CIRCLE", 2, 30)
        text = g.hud.read().get("text", {})
        say("  console from dz", dz, [round(v, 2) for v in g.player_pos()], text)
        if text.get("win"):
            answer("Yes", limit=600)                # (the Yes/No comes a moment after the question)
            break
    for _ in range(60):
        g.step(0, n=20)
        if walkall_free() and nav.lift_heights(route.c)[1] > 2.5:
            break
    autoplay.skip_events(route.c, True)
    say("  lift at", round(nav.lift_heights(route.c)[1], 2), "player", [round(v, 2) for v in g.player_pos()])
    walk_in(to_trigger, scene_after)


def tw_hall():
    if scene() == "cf2860":
        walk_in(4, "cf2870")
    walk_in(2, "cf2720")
    on_to_field()


def tw_1a():
    lighten([43, 15])
    lift_up(3, "cf2740")
    on_to_field()


def tw_1b():
    # cf2740's door to the hall (trigger 2), on the hall's floor 18 tower 1's button (event 0): bridge h1, flag 8055
    if scene() == "cf2740":
        walk_in(2, "cf2870")
    on_to_field()
    press_switch(0, 8055)
    on_to_field()


def tw_1c():
    # back into tower 1: the hall's floor 18 door (trigger 3) to cf2740, its drop (trigger 3) down onto the lift
    if scene() == "cf2870":
        walk_in(3, "cf2740")
    if scene() == "cf2740":
        walk_in(3, "cf2720")
    on_to_field()


def tw_1d():
    # the crates are back after the drop: 15 off (all but three of weight 1) -> y 52, the door to cf2770
    lighten([43, 45, 15, 34, 44, 14, 16])
    lift_up(6, "cf2770")
    on_to_field()


def tw_1e():
    # cf2770's door (trigger 3) onto the hall's middle bridge (y 40)
    if scene() == "cf2770":
        walk_in(3, "cf2870")
    on_to_field()


def tw_down():
    # the middle elevator (event 4, "Operate the elevator?") from the bridge (y 40) down to the door's floor (y 0)
    # (one leg with the door: a save down here loads with the elevator back up at 40, ST2870 init, and her stuck below)
    swap_out(6)
    console(4, y_after=0.0)
    # event 10 without MOMO in the line: the middle door opens (flag 376, ev3471)
    walk_over(10, lambda: flags.get(route.c, 376) or scene() != "cf2870")
    # the door's event (ev3471) comes a moment later: on through it, the fight (cf9022) and ev3480 to cf2710
    for _ in range(40):
        if scene() == "cf2710" and state().get("mode") == 2 and walkall_free() and not route.c.g.u32("xsg_mpeg_active"):
            break
        if state().get("mode") == 5:
            auto(8000)
        elif route.c.g.u32("xsg_mpeg_active") or state().get("mode") == 3 or not walkall_free():
            route.c.g.step("TRIANGLE", n=40)       # (held: the game's own skip; a film leaves the field "free")
            route.c.g.step(0, n=20)
        else:
            route.c.g.step(0, n=60)


def inner():
    # 382, cf2710: the one in the middle (npc1, 0, 5.2): a talk, flag 383, ev3503 and on
    talk(0.0, 5.2, y=0.5)
    for _ in range(3):   # the fight in cf9023, its films, then cf2711 (384)
        on_to_field()
        if scene() == "cf2711":
            break
    expect(scene() == "cf2711", "on to cf2711 after the fight")


def out():
    # 384, cf2711: its trigger 1 (the door at the corridor's end), ev3510, and on (back to the Elsa: 389)
    walk_in(1, "ev3510|cf1713")
    for _ in range(4):
        if route.point() >= 389:
            break
        on_to_field()
    expect(route.point() >= 389, "out of the Song of Nephilim (389)")


def to_captain2():
    # 389, the Durandal (cf1713): its lift (event 0, "Yes") down to the tram cf1823; the tram's console (event 0) "Dock"
    # -> cf1803; its trigger 1 into the Elsa (cf0521), trigger 1 up to the bridge cf0511; the Captain (Talk_npc1_8)
    # "Go to Proto Merkabah": flag 390, then the way in
    # the lifts at their scripts' pace: with sleeps skipped the arrival (cf1823 Evt2) walks her out and shuts the door
    # while the cabin is still high up, and she stays shut in it
    autoplay.skip_events(route.c, False)
    if scene() == "cf1713":
        step_on(0)
        answer("Yes")
        wait_scene("cf1823")
    settle()
    if scene() == "cf1823":
        step_on(0)
        answer("Dock")
        wait_scene("cf1803")
        settle()
    autoplay.skip_events(route.c, True)
    if scene() == "cf1803":
        walk_in(1, "cf0521")
    if scene() == "cf0521":
        walk_in(1, "cf0511")
    for x, z, y in ((0.01, -3.65, -1.1), (-2.02, 1.66, -0.5)):   # (the Captain sits lower than the floor by the door)
        talk(x, z, y=y)
        if answer("Proto Merkabah", must=False) is None:
            break
    on_to_field()


def pm_board():
    # 390: the bridge's door (trigger 1) to the deck cf0521, its gangway (trigger 2) where the Elsa lies: the Proto
    # Merkabah's first room cf3030
    if scene() == "cf0511":
        walk_in(1, "cf0521")
    say("  flags 3161 7088 7086 389 390", [flags.get(route.c, b) for b in (3161, 7088, 7086, 389, 390)])
    if scene() == "cf0521" and not flags.get(route.c, 3161):
        # the gangway's door is locked here: its panel (npc20, unseen, at the door) asks "Disarm?" (flag 3161)
        talk(-10.81, -25.34, y=0.4)
        answer("Disarm")
        expect(flags.get(route.c, 3161), "the gangway's lock disarmed (flag 3161)")
    if scene() == "cf0521":
        # the gangway's door is door type 4 (MjDoorStanbyFunc): it opens only to CIRCLE pressed close by, facing it
        t = nav.triggers(route.c)[2]
        nav.go_to(route.c, -10.0, t["z"], y=t["y"], tol=0.4)
        nav.face(route.c, t["x"], t["z"])
        route.c.g.press("CIRCLE", 2, 30)
        route.c.g.step(0, n=60)
        walk_in(2, "cf3030")
    on_to_field()


def pm_a():
    # 390: the first room's far door (trigger 2) to cf3040, the lift room
    if scene() == "cf3030":
        walk_in(2, "cf3040")
    on_to_field()


def walkway_ladder(down):
    """cf3040's ladder 0 (the middle island's east end, x 11.7 z 5.4, 5 m): the only way between the walkway and the floor"""
    for _ in range(4):
        y = route.c.g.player_pos()[1]
        if (y < 1.0) == down:
            return
        if down and not nav.ladder_state(route.c):
            # round the crate on the island's east arm (the floor has no walls: the path finder goes into it)
            go(8.0, 3.5, y=5.0, what="the island's east arm")
            for x, z in ((8.6, 4.9), (9.4, 5.8), (10.4, 5.5)):
                nav.walk_to(route.c, x, z, tol=0.3, max_steps=60)
            say("  by the ladder", [round(v, 2) for v in route.c.g.player_pos()])
        nav.ladder(route.c, 0, down=down)
        route.c.g.step(0, n=30)
        if nav.ladder_state(route.c):   # she took hold a moment after nav gave up on it: it climbs on in the next round
            continue
        if state().get("mode") != 2:
            auto(8000)
        settle()
    expect((route.c.g.player_pos()[1] < 1.0) == down, "down the ladder" if down else "up the ladder")


def lift_room():
    # cf3040: the walkway (5 m up) to the elevator (event 4) goes over four platforms that switches in alcoves on the
    # floor below raise and lower (events 0..3, flags 3079..3082; at first 1 and 3 up, 2 and 4 down).  Down the ladder
    # off the middle island; 4 up (e3); 3 down (e2) to cross under it; 2 up (e1); 1 down (e0) to cross back; 3 up again
    # (e2); up the ladder and along the walkway, all four up but the first, to the elevator
    if scene() != "cf3040":
        return
    walkway_ladder(True)
    press_switch(3, 3082)
    press_switch(2, 3081)
    press_switch(1, 3080)
    press_switch(0, 3079)
    go(-4.0, 9.0, y=0.0, what="past the first platform, below")
    press_switch(2, 3081)
    # platforms 3 and 4 up: the floor's south end is shut off but for the middle stair up to the island
    go(4.1, -20.0, y=0.0, what="the stair's foot")
    for x, z in ((4.1, -16.0), (4.1, -12.0), (4.1, -6.0), (4.1, 0.0), (4.1, 3.0)):   # (one way: shut at the top)
        nav.walk_to(route.c, x, z, tol=0.4, max_steps=80)
    expect(route.c.g.player_pos()[1] > 4.0, "up the middle stair")
    # the ride at the script's pace: with every script sleep one tick (skip_events) the elevator's door below shuts
    # before she has walked out, and she stands on its line again ("Use the elevator?" once more)
    autoplay.skip_events(route.c, False)
    for _ in range(6):
        step_on(4)
        if route.c.g.hud.read().get("text", {}).get("win"):
            answer("Yes")
            break
        settle()
    wait_scene("cf3050")
    settle()
    autoplay.skip_events(route.c, True)


def to_3080():
    # cf3050, the shaft: its second floor's door (trigger 2, 15 m up) to cf3080, the room with the switch (flag 3089)
    # that lowers cf3120's bulkhead
    if scene() == "cf3050":
        walk_in(2, "cf3080")
    on_to_field()


def bulkhead():
    # The rooms off the two shafts are each split in two: their east halves open on cf3050, their west halves on cf3060,
    # and only the top floor, cf3120, joins the shafts.  cf3080's east half has the party's talk over the soldiers'
    # records (event 1, flag 3142); its west half the switch (event 0) that lowers cf3120's bulkhead (3089; a look at
    # cf3121, then back).  So: cf3050's stair to the top, cf3120, cf3060's stair down to cf3080's west half, the switch,
    # back up cf3060 to cf3120, its bulkhead down.
    if scene() == "cf3080" and not flags.get(route.c, 3089):
        if not flags.get(route.c, 3142):
            step_on(1)
            settle()
        walk_in(2, "cf3050")
    if scene() == "cf3050":
        walk_in(4, "cf3120")
    if scene() == "cf3120" and not flags.get(route.c, 3089):
        walk_in(1, "cf3060")
    if scene() == "cf3060" and not flags.get(route.c, 3089):
        walk_in(2, "cf3080")
    if scene() == "cf3080" and not flags.get(route.c, 3089):
        on_to_field()
        press_switch(0, 3089)
        wait_scene("cf3080")
        settle()


def to_3120():
    # from cf3080's west half up cf3060 to cf3120, its bulkhead now down
    if scene() == "cf3080":
        walk_in(1, "cf3060")
    if scene() == "cf3060":
        walk_in(4, "cf3120")
    on_to_field()


def to_3130():
    # past the lowered bulkhead (cf3120's trigger 3) to cf3130, the walkway over a drop: "Would you like to jump down?"
    walk_in(3, "cf3130")
    on_to_field()


def jump_down():
    # cf3130: the walkway's end (event 0), "Would you like to jump down?" Yes: she drops into the pit below (3150), three
    # guards wake (a fight); the pit's ladder 0 (x -13.3, z 1.9) up to the ledge with the door (trigger 1) to cf3140
    for _ in range(4):                              # (a fight on the walkway first)
        if flags.get(route.c, 3150):
            break
        if state().get("mode") != 2:
            auto(8000)
            continue
        step_on(0)
        if state().get("mode") == 2 or route.c.g.hud.read().get("text", {}).get("win"):
            answer("Yes")
            settle()
        for _ in range(6):
            if state().get("mode") == 2 and not route.c.g.hud.read().get("text", {}).get("win"):
                break
            auto(8000)
            settle()
    expect(flags.get(route.c, 3150) == 1, "jumped down (3150)")
    for _ in range(3):
        if route.c.g.player_pos()[1] > -5.0:
            break
        nav.ladder(route.c, 0, down=False)
        for k in range(40):                         # (a long ladder: still climbing when nav.ladder lets go)
            if nav.ladder_state(route.c) in (0, 8) or state().get("mode") != 2:
                break
            route.c(op="step", lx=128, ly=0, n=6)
        for stick in ((0, 128), (255, 128), (128, 255), (128, 0)):     # at the top: off to the side the ledge is on
            if nav.ladder_state(route.c) != 4:
                break
            route.c(op="step", lx=stick[0], ly=stick[1], n=12)
            route.c(op="step", n=20)
        say("  ladder", nav.ladder_state(route.c), [round(v, 2) for v in route.c.g.player_pos()])
        if state().get("mode") != 2:
            auto(8000)
        settle()
    expect(route.c.g.player_pos()[1] > -5.0, "up the pit's ladder")
    walk_in(1, "cf3140")
    on_to_field()


def to_3010():
    # cf3140: the party's talk over Lost Jerusalem (event 1, flag 3140), the lock on the door back to cf3120 taken off
    # (event 0, "Remove the lock?" Yes, 3086: the short way back); trigger 1 on to cf3010
    if not flags.get(route.c, 3140):
        step_on(1)
        settle()
        if not flags.get(route.c, 3140):
            route.c.g.press("CIRCLE", 2, 30)
            settle()
    expect(flags.get(route.c, 3140) == 1, "the talk in cf3140 (3140)")
    if not flags.get(route.c, 3086):
        press_switch(0, 3086)
    walk_in(1, "cf3010")
    on_to_field()


def momo_3550():
    # cf3010's trigger 1 to cf3150, the control room: MOMO at the console (391), then the story event 3550
    if not flags.get(route.c, 391):
        walk_in(1, "cf3150|ev3550|cf3010")
    for _ in range(6):
        if flags.get(route.c, 391) and scene().startswith("cf") and state().get("mode") == 2:
            break
        auto(20000)
    on_to_field()


def ride(n, to):
    """Onto elevator line n, "Use the elevator?" Yes, the ride at the script's pace (with every script sleep one tick
    the door below shuts before she has walked out, and she stands on the line again) until scene `to`"""
    g = route.c.g
    autoplay.skip_events(route.c, False)
    loc = {k: (a, b) for k, a, b in sneak.locators(route.c)}
    a, b = loc[n]
    x, z = (a[0] + b[0]) / 2, (a[2] + b[2]) / 2
    for k in range(6):
        if state().get("mode") != 2:
            auto(8000)
            continue
        if k % 2 == 0:                              # a line she walks over
            try:
                step_on(n)
            except SystemExit:
                pass
        else:                                       # a line in a console: before it, CIRCLE
            nav.go_to(route.c, x, z, y=a[1], tol=0.9)
            nav.face(route.c, x, z)
            g.press("CIRCLE", 2, 30)
        if g.hud.read().get("text", {}).get("win"):
            answer("Yes")
            break
        settle()
    wait_scene(to)
    settle()
    autoplay.skip_events(route.c, True)


def down_3020():
    # cf3010's elevator (event 0, 3132) down to cf3020
    if scene() == "cf3010":
        ride(0, "cf3020")
    on_to_field()


def gauntlet():
    # cf3020's long elevator (event 0) stops half-way at cf3021, a platform where four guards come one after another
    # (3144 counts them, each fight starts when she walks into it; the fourth sets 3149 and the ride goes on down);
    # at the bottom, cf3020's trigger 1 to cf3160
    if scene() == "cf3020" and not flags.get(route.c, 3149):
        ride(0, "cf3021")
    for _ in range(80):
        if flags.get(route.c, 3149):
            break
        if state().get("mode") != 2:
            say("  guard", flags.get(route.c, 3144, 2) + 1)
            auto(20000)
            continue
        if scene() == "cf3021":
            nav.walk_to(route.c, -14.0, 30.0, tol=0.3, max_steps=40)
            route.c.g.step(0, n=60)                 # (he comes up to her)
        else:
            settle()
    expect(flags.get(route.c, 3149) == 1, "the four guards (3149)")
    wait_scene("cf3020")
    expect(route.c.g.player_pos()[1] < -70.0, "at the elevator's foot")      # (cf3020 clears 3149 as she arrives)
    on_to_field()


def to_3170():
    # from the elevator's foot: cf3020's trigger 1 to cf3160, its trigger 1 to cf3170, the last room before the end
    if scene() == "cf3020":
        walk_in(1, "cf3160")
    if scene() == "cf3160":
        on_to_field()
        walk_in(1, "cf3170")
    on_to_field()


def the_end():
    # cf3170's line (event 0) into ev3560: the last fights (Albedo, then Sophie Peithos), ev3562, ev3580, the credits film
    # ev3581, "TO BE CONTINUED", then the story's own save screen for the clear save (the leg's save is that save)
    import walkall
    g = route.c.g
    if scene() == "cf3170":
        step_on(0)
        for k in range(4):                          # (the line is CIRCLE's: before it, facing the way on)
            if scene() != "cf3170" or state().get("mode") != 2:
                break
            nav.face(route.c, 0.0, 50.0)
            g.press("CIRCLE", 2, 30)
            g.step(0, n=30)
            if scene() == "cf3170" and state().get("mode") == 2:
                nav.walk_to(route.c, 0.0, 61.0 - k, tol=0.3, max_steps=20)
    seen = []
    t0 = time.time()
    while time.time() - t0 < 100 and g.pm_screen() != 3:
        if not seen or seen[-1] != scene():
            seen.append(scene())
        if state().get("mode") == 5:
            auto(20000)
        elif g.u32("xsg_mpeg_active") or state().get("mode") == 3 or not walkall.free(g):
            g.step("TRIANGLE", n=40)                # (held: the game's own skip; a film leaves the field "free")
            g.step(0, n=20)
        else:
            auto(2000)
    say("  scenes", seen)
    expect(g.pm_screen() == 3, "the clear save's screen after the credits")


def shoot(ids):
    """The breakable map units with these ids, each until it is gone (a fight on the way fought out)"""
    for ident in ids:
        for _ in range(3):
            u = [b for b in nav.breakables(route.c) if b["id"] == ident]
            if not u:
                break
            nav.shoot(route.c, u[0]["i"])
            auto(6000)
            on_to_field()
        say("  unit", ident, "gone" if not [b for b in nav.breakables(route.c) if b["id"] == ident] else "STILL THERE")


# tower 2 (cf2790): a shaft with a ring (map unit 143) round the middle, at the top (y 30) or the bottom (y 0); the button
# by the console on the middle platform (y 29, locator 2) or on the bottom's middle (locator 0) sends it (8050: 1 down); she
# does not ride it; at the bottom two obstacles (broken 1 and 2: 8051, 8052)
# hide its boss (enemy 1, 20241), whose fight sets 8092; at y 20 Segment Address 12 (event 1) and a guard (enemy 2,
# 8102 and an item); the bottom's door (trigger 11) leads to the hall's floor 18 south, tower 2's button (8056)
def ring(n, y_after, flag=8050):
    """Before button n (cf2790's 0 below, 2 on top; the hall's 1 and 3 and its lift pad 2): CIRCLE, the script's
    "Press it?" Yes, then its pace until she stands at y_after (the ring's or the lift's ride)"""
    g = route.c.g
    autoplay.skip_events(route.c, False)
    loc = {k: (a, b) for k, a, b in sneak.locators(route.c)}
    a, b = loc[n]
    x, z = (a[0] + b[0]) / 2, (a[2] + b[2]) / 2
    for dz in (0.9, -0.9, 0.0):
        nav.go_to(route.c, x, z + dz, y=a[1], tol=0.3)
        asks = lambda: (lambda t: t.get("win") or t.get("choice", {}).get("on"))(g.hud.read().get("text", {}))
        if not asks():     # (the hall's lift pad asks by itself when she steps on it)
            nav.face(route.c, x, z)
            g.press("CIRCLE", 2, 30)
        if asks():
            answer("Yes", limit=900)
            break
    for _ in range(80):
        g.step(0, n=20)
        if walkall_free() and abs(g.player_pos()[1] - y_after) < 1.0:
            break
    autoplay.skip_events(route.c, True)
    say("  button", n, "at", [round(v, 2) for v in g.player_pos()], flag, flags.get(route.c, flag))


def tw_2a():
    # from the hall's middle bridge: tower 1's y-52 room (cf2770), its other door onto the hall's east bridge (y 40),
    # the hall's trigger 5 to cf2790's top, its trigger 1 into the stairs around the shaft (cf2800)
    if scene() == "cf2870":
        walk_in(13, "cf2770")
    if scene() == "cf2770":
        walk_in(2, "cf2870")
    if scene() == "cf2870":
        walk_in(5, "cf2790")
    on_to_field()
    walk_in(1, "cf2800")
    on_to_field()


def tower_ladder(n, down=True):
    """cf2800's ladder n, until she stands on the floor at its other end: a fight on the way to it or on it (its soldiers
    walk the stairs) fought out, and tried again; off its top rung if she is still on it"""
    foot = min(v[1] for t in nav.floor_mesh(route.c) if t[3] & 0xFFFFFFFF == 0x100000 + (n << 16) for v in t[:3])
    want = foot if down else foot + 10.0
    for _ in range(5):
        nav.ladder(route.c, n, down=down)
        if state().get("mode") != 2:
            on_to_field()
        for left in (False, True):   # (still on its top rung: off to one side, then the other)
            if nav.ladder_state(route.c) in (0, 8) or state().get("mode") != 2:
                break
            nav._side_off(route.c, left)
        if state().get("mode") != 2:
            on_to_field()
        if abs(route.c.g.player_pos()[1] - want) < 0.6 and nav.ladder_state(route.c) in (0, 8):
            break
    say("  ladder", n, "->", [round(v, 2) for v in route.c.g.player_pos()], "state", nav.ladder_state(route.c))
    expect(abs(route.c.g.player_pos()[1] - want) < 0.6, "ladder %d %s to y %g" % (n, "down" if down else "up", want))


def ladder_mid(n, y, left=True):
    """Up ladder n from its foot only as far as the floor at height y, then off to one side there (cf2830's ladders
    pass floors at y 6 with a strip beside them on both sides: the stick left or right steps her off)"""
    c = route.c
    strip = [t for t in nav.floor_mesh(c) if t[3] & 0xFFFFFFFF == 0x100000 + (n << 16)]
    pts = [v for t in strip for v in t[:3]]
    mx, fy, mz = [(min(v[k] for v in pts) + max(v[k] for v in pts)) / 2 for k in range(3)]
    for _ in range(3):
        nav.go_to(c, mx, mz, y=fy, tol=0.2, stop=lambda s: nav.ladder_state(c) != 0)
        for _ in range(30):
            if nav.ladder_state(c):
                break
            nav.walk_to(c, mx, mz, tol=0.05, max_steps=1)
        if nav.ladder_state(c):
            break
        on_to_field()
    way = struct.unpack("<b", nav._peek(c, c(op="sym", name="GameLoopState")["addr"], nav.LADDER_TABLE + n, 1))[0]
    stick = nav.LADDER_UP[way]
    for _ in range(200):
        if route.c.g.player_pos()[1] >= y - 0.05 or nav.ladder_state(c) in (0, 8):
            break
        c(op="step", lx=stick[0], ly=stick[1], n=2)
    nav._side_off(c, left)
    say("  ladder", n, "to y", y, "->", [round(v, 2) for v in route.c.g.player_pos()], "state", nav.ladder_state(c))


def ladder_from(n, y, down=True):
    """Onto ladder n from the strip beside it at height y (a floor it passes), then down (or up) to its end"""
    c = route.c
    mesh = nav.floor_mesh(c)
    foot = [v for t in mesh if t[3] & 0xFFFFFFFF == 0x100000 + (n << 16) for v in t[:3]]
    fx = sum(v[0] for v in foot) / len(foot)
    strips = [[sum(v[k] for v in t[:3]) / 3 for k in range(3)] for t in mesh
              if 0x200000 <= t[3] & 0xFFFFFFFF <= 0x230000 and not t[3] & 0xFFFF]
    strips = [s for s in strips if abs(s[1] - y) < 0.5 and abs(s[0] - fx) < 1.3]
    p = route.c.g.player_pos()
    to = min(strips, key=lambda s: (s[0] - p[0]) ** 2 + (s[2] - p[2]) ** 2)
    for _ in range(3):
        nav.go_to(c, to[0], to[2], y=to[1], tol=0.2, stop=lambda s: nav.ladder_state(c) != 0)
        for _ in range(30):
            if nav.ladder_state(c):
                break
            nav.walk_to(c, to[0], to[2], tol=0.05, max_steps=1)
        if nav.ladder_state(c):
            break
        on_to_field()
    way = struct.unpack("<b", nav._peek(c, c(op="sym", name="GameLoopState")["addr"], nav.LADDER_TABLE + n, 1))[0]
    stick = (nav.LADDER_DOWN if down else nav.LADDER_UP)[way]
    for _ in range(200):
        st = c(op="step", lx=stick[0], ly=stick[1], n=4)
        if st.get("mode") != 2 or nav.ladder_state(c) in (0, 8):
            break
    on_to_field()
    say("  ladder", n, "from y", y, "->", [round(v, 2) for v in route.c.g.player_pos()], "state", nav.ladder_state(c))


# Tower 2 in a published walkthrough's order (facts only): from cf2790's top (the save point) its upper-left door to
# cf2800; down ladder 0 (a soldier), ladder 3 down, then up the far ladder 2 to a bridge into the sealed room (cf2790 at
# y 20): five boxes, the fourth hides Athra Series 26 (enemy 2, 8102), the fifth Segment Address 12.  Back, ladder 2 and 4
# down to the bottom's platform: its middle door (trigger 6) to the ring's switch, which lowers it; its right door (7) to
# the first power cell, its left (5) to the second, whose fall brings Rianon Se (enemy 1, 8092).  Then south (cf2790's
# trigger 11) out onto the hall: the switch on the right extends the bridge to tower 3 (8056), the lift pad at the lower
# left goes up to the top.
def tw_2s():
    tower_ladder(0)
    tower_ladder(3)
    tower_ladder(2, down=False)
    walk_in(4, "cf2790")
    on_to_field()
    shoot([104, 105, 106, 107, 108])
    on_to_field()


def segment_12():
    # cf2790 at y 20 (tw_2s's end): Segment Address 12's door (event 1, KickEvent 100 1).  The first time it is found
    # (3212); with Decoder 12 held (3232, from earlier in the game) the next decodes it (3292) and it opens to CIRCLE
    # (door type 4).  Behind it trigger 7 (entered(6)) to cf2810
    g = route.c.g
    loc = {k: (a, b) for k, a, b in sneak.locators(route.c)}
    a, b = loc[1]
    x, z = (a[0] + b[0]) / 2, (a[2] + b[2]) / 2
    for _ in range(4):
        if flags.get(route.c, 3292):
            break
        # straight to its line from the bridge's end: nav's plan leads off west (the landing is another part of the mesh)
        nav.walk_to(route.c, x, z + 0.6, tol=0.2, max_steps=80)
        nav.face(route.c, x, z)
        g.press("CIRCLE", 2, 30)
        on_to_field()   # (its page read)
        say("  Segment Address 12: found", flags.get(route.c, 3212), "decoded", flags.get(route.c, 3292))
    expect(flags.get(route.c, 3292), "Segment Address 12 decoded (3292)")
    walk_in(7, "cf2810")
    on_to_field()

def sa12_box():
    # cf2810, behind Segment Address 12: the room's box (map unit 28680, at (0, 0, -5)), the W Hammer Rod (3252), walked
    # up to as tw_3h's chest; back out by trigger 1 (entered(0)) to cf2790 at the door
    g = route.c.g
    box = [u for u in nav.units(route.c) if u["id"] == 28680]
    expect(box, "the box (unit 28680)")
    b = box[0]
    say("  box", b)
    for _ in range(3):
        if flags.get(route.c, 3252):
            break
        nav.interact(route.c, b["x"], b["z"], y=b["y"], reach=b["reach"] + 0.3)
        on_to_field()   # (its pages read)
        say("  box from", [round(v, 2) for v in g.player_pos()], "3252", flags.get(route.c, 3252))
    expect(flags.get(route.c, 3252), "the W Hammer Rod (3252)")
    g.shot(os.path.join(route.SHOTS, "end_tw_sa12b_box.png"))
    walk_in(1, "cf2790")
    on_to_field()


def tw_2t():
    walk_in(6, "cf2800")
    on_to_field()
    tower_ladder(2)
    tower_ladder(4)
    expect(route.c.g.player_pos()[1] < 1.0, "down to cf2800's y 0")
    walk_in(6, "cf2790")
    on_to_field()
    ring(0, 0.0)
    expect(flags.get(route.c, 8050) == 1, "the ring down")
    on_to_field()


def tw_2u():
    # with the ring down (part 2) the button's spoke is a floor of its own; each half of the middle joins one outer door's
    # spoke: out through cf2800's bottom, in at the lower-right door (its trigger 7, entry 10) for one obstacle, the
    # lower-left (trigger 5, entry 8) for the other
    for out, back, unit in ((9, 7, 248), (10, 5, 81)):
        walk_in(out, "cf2800")
        on_to_field()
        walk_in(back, "cf2790")
        on_to_field()
        shoot([unit])
    on_to_field()


def tw_2v():
    # the boss (enemy 1) waits in the middle; event 3 (locator 3, on the floor below y 15) sets it on her: the fight sets 8092
    for e in sneak.locators(route.c):
        if e[0] == 3:
            a, b = e[1], e[2]
            say("  event 3", a, b)
            x, z = (a[0] + b[0]) / 2, (a[2] + b[2]) / 2
            for dz in (1.5, -1.5, 1.5):     # across the line, both ways
                if state().get("mode") != 2:
                    break
                nav.go_to(route.c, x, z + dz, y=a[1], tol=0.4)
                say("  at", [round(v, 2) for v in route.c.g.player_pos()], "mode", state().get("mode"))
    for _ in range(4):
        if state().get("mode") == 2 and flags.get(route.c, 8092):
            break
        auto(8000)
        on_to_field()
    expect(flags.get(route.c, 8092) == 1, "tower 2's boss fought (8092)")
    on_to_field()


def tw_2w():
    # tower 2 done: its bottom's door (trigger 11) to the hall's floor 18 south; the switch on the right (event 1, 8056)
    # sends the bridge to tower 3 out; the lift pad (event 2) rides to the top (y 40)
    walk_in(11, "cf2870")
    on_to_field()
    ring(1, 18.0, 8056)
    ring(2, 40.0, 8058)
    on_to_field()
    # straight off the pad (event 2, a square touch event, x -7.82..-6.58, z -33.17..-31.93) to the south: she stands on
    # its east edge, and a path that crosses that edge back and forth enters it again each time (it asks each time)
    nav.walk_to(route.c, -6.9, -36.0, tol=0.4, max_steps=30)
    walk_in(7, "cf2790", no="No")     # back into the central room
    on_to_field()


def tw_3a():
    # from tower 2's top (the lift's top, trigger 7, led back there), its door 4 (across from the save point) onto the
    # bridge 8056 sent out, the bridge's door (8) into tower 3 (cf2820), its left doorway (trigger 2) into cf2830
    walk_in(4, "cf2870")
    on_to_field()
    walk_in(8, "cf2820")
    on_to_field()
    walk_in(2, "cf2830")
    on_to_field()


# cf2830 keeps its boxes only while she is in it (a loaded save has them all back, and her inside one): its steps run in
# one leg each, from a door to a door.  Its two stacks (right: units 10, 27 to 31, calls 1 to 6; left: 91 to 86, calls 12
# to 7) carry planks (125, 124) at y 12; three gone, a plank lies at y 6, six gone at y 0: bridges between the floors
# beside the stacks.  The planks are map units, not floor: she walks off them straight before the planner takes over.
def tw_3b():
    # from the entry (y 18) down the ladder (2) to the floor at y 6; the top three of the stack beside it: a bridge at
    # y 6; across it the barrel (127, the Field Ring); back, down to the bottom (a fight there); the stack's other three:
    # a bridge at y 0 to the middle; out by the southern stairs (trigger 3, the hall's dead end: the boxes come back)
    tower_ladder(2)
    ladder_mid(2, 6.0, left=True)
    on_to_field()
    shoot([10, 27, 28])
    shoot([127])
    on_to_field()
    nav.walk_to(route.c, 9.5, -1.0, tol=0.5, max_steps=40)
    ladder_from(2, 6.0)
    expect(route.c.g.player_pos()[1] < 1.0, "the bottom by ladder 2")
    shoot([29, 30, 31])
    on_to_field()
    nav.walk_to(route.c, 0.0, 0.0, tol=0.5, max_steps=40)
    say("  off the plank", [round(v, 2) for v in route.c.g.player_pos()])
    walk_in(3, "cf2870")
    on_to_field()


def tw_3c():
    # back in by the stairs (the hall's trigger 11; the boxes are back); up ladder 1 to the floor at y 6, the left
    # stack's top three: a bridge at y 6 into the third section; down its ladder (0) to the bottom; the left doorway
    # (trigger 2) into cf2840
    walk_in(11, "cf2830")
    on_to_field()
    ladder_mid(1, 6.0, left=True)
    on_to_field()
    shoot([91, 90, 89])
    on_to_field()
    nav.walk_to(route.c, -17.5, -1.0, tol=0.5, max_steps=60)
    say("  third section", [round(v, 2) for v in route.c.g.player_pos()])
    ladder_from(0, 6.0)
    expect(route.c.g.player_pos()[1] < 1.0, "the bottom by ladder 0")
    walk_in(2, "cf2840")
    on_to_field()


def tw_3h():
    # the hidden room (y 12, between the middle's ladder 1 and the west's bridge at y 18): ladder 1's top is shut ("something
    # above") until box 13 (unit 108, 8100) is broken from inside.  The way in is from above: tw_3c's way to the third
    # section, up its ladder (0) to the bridge at y 18 (its barrel, 126); box 14 (unit 109) there sets rakka (this visit
    # only), and with it the hole beside it (event 0) asks "Jump down?": Yes drops her to (-9.15, 12, 1.1).  Its chest
    # (item1, unit 28677 at (-1, 12, -5.01)): Decoder 17 (3237); box 13, then down ladder 1 and out by the stairs
    # (trigger 3).  Chests open to CIRCLE after a walk up to them (turned by nav.face alone, CIRCLE missed now and then)
    g = route.c.g
    walk_in(11, "cf2830")
    on_to_field()
    ladder_mid(1, 6.0, left=True)
    on_to_field()
    shoot([91, 90, 89])
    on_to_field()
    nav.walk_to(route.c, -17.5, -1.0, tol=0.5, max_steps=60)
    ladder_from(0, 6.0, down=False)
    expect(g.player_pos()[1] > 17.0, "the west bridge (y 18) by ladder 0")
    nav.go_to(route.c, -13.0, 0.2, y=18.0, tol=0.5)
    shoot([126, 109])   # (126: the bridge's barrel at its east end)
    loc = {k: (a, b) for k, a, b in sneak.locators(route.c)}
    a, b = loc[0]
    x, z = (a[0] + b[0]) / 2, (a[2] + b[2]) / 2
    for _ in range(3):
        nav.go_to(route.c, x - 1.5, z, y=18.0, tol=0.4)
        nav.walk_to(route.c, x + 1.0, z, tol=0.3, max_steps=60,
                    stop=lambda s: bool(g.hud.read().get("text", {}).get("win")))
        if answer("Yes", limit=300, must=False) is not False:
            break
    for _ in range(20):
        g.step(0, n=10)
        if abs(g.player_pos()[1] - 12.0) < 0.3 and walkall_free():
            break
    say("  the hole ->", [round(v, 2) for v in g.player_pos()])
    expect(abs(g.player_pos()[1] - 12.0) < 0.5, "down the hole into the room at y 12")
    chest = [u for u in nav.units(route.c) if u["id"] == 28677]
    expect(chest, "the chest (unit 28677)")
    b = chest[0]
    for _ in range(3):
        if flags.get(route.c, 3237):
            break
        # south of ladder 1's top strip (x -4.8 to -3.2, z -1.3): a straight path takes hold of it
        for x, z in ((-7.0, -3.5), (-2.5, -3.8)):
            nav.walk_to(route.c, x, z, tol=0.3, max_steps=60)
        nav.interact(route.c, b["x"], b["z"], y=b["y"], reach=b["reach"] + 0.3)
        on_to_field()   # (its pages read)
    expect(flags.get(route.c, 3237), "Decoder 17 (3237)")
    g.shot(os.path.join(route.SHOTS, "end_tw_3h_room.png"))   # (the leg's own picture is taken outside, in the hall)
    shoot([108])
    expect(flags.get(route.c, 8100), "box 13 broken (8100)")
    ladder_from(1, 12.0)
    expect(g.player_pos()[1] < 1.0, "the bottom by ladder 1")
    walk_in(3, "cf2870")
    on_to_field()


def tw_3d():
    # cf2840: three pillars of six segments, green (units 44 to 49), blue (50 to 55), red (20 to 25); with exactly one
    # green, three blue and four red broken (hantei) the door (unit 32) opens and 8054 is set; then its other door
    # (trigger 2) onto the hall's outside path. A shot breaks a pillar's lowest segment and the rest falls one down,
    # so the count is what is shot, not which ids are gone
    for x, z, n in ((4.0, -2.0, 1), (-4.0, -2.0, 3), (0.0, -9.0, 4)):
        pillar = lambda: sorted((b for b in nav.breakables(route.c) if (b["x"], b["z"]) == (x, z)), key=lambda b: b["y"])
        for _ in range(n):
            nav.shoot(route.c, pillar()[0]["i"])
            auto(6000)
            on_to_field()
        say("  pillar", (x, z), len(pillar()), "of 6 left")
    on_to_field()
    for _ in range(60):
        if flags.get(route.c, 8054):
            break
        route.c.g.step(0, n=20)
    on_to_field()
    expect(flags.get(route.c, 8054) == 1, "cf2840's door open (8054)")
    walk_in(2, "cf2870")
    on_to_field()


def tw_3e():
    # back on the hall's floor 18 by its west outside path: the switch there (event 3, 8057) puts out the last bridge
    # (unit 0) and lights the centre's lift (unit 53, event 4, rides between y 0 and 40)
    ring(3, 18.0, 8057)


def tw_3f():
    # the path's other door (trigger 9) into tower 3's lift room (cf2820): its lift (unit 85, event 0 on it, between
    # y 0 and 30) runs once 8057 is set; at its top the door onto the hall's y 40 (8053 says the lift is up)
    walk_in(9, "cf2820")
    on_to_field()
    ring(0, 30.0, 8053)
    # its top door to the east (trigger 3) comes out on the hall's y 40 by the third bridge (h3, unit 0, entrance 12);
    # in the same leg, as a save on the lift loads with her at its foot (leaving the lift it asks again: No)
    walk_in(3, "cf2870", no="No")
    on_to_field()


def tw_3g():
    # across the bridge to the centre's lift (unit 53, its pad event 4 at (0, 8.4); it asks by itself), down to y 0;
    # the door at its foot (event 10, CIRCLE): with Momo not in the party it opens and the story goes on (376, event
    # 3471), with her in it Momo talks and it stays shut
    # (the walker presses CIRCLE when held up, which would take the pad's Yes: onto it by steps, answered here)
    g = route.c.g
    nav.go_to(route.c, 0.0, 5.5, y=40.0, tol=0.3)
    autoplay.skip_events(route.c, False)
    for _ in range(30):
        if g.hud.read().get("text", {}).get("choice", {}).get("on"):
            break
        nav.walk_to(route.c, 0.0, 8.0, tol=0.2, max_steps=1)
    answer("Yes", limit=900)
    for _ in range(60):
        g.step(0, n=20)
        if walkall_free() and g.player_pos()[1] < 0.5:
            break
    autoplay.skip_events(route.c, True)
    say("  centre lift down at", [round(v, 2) for v in g.player_pos()])
    # (the line is at z -4.36; from z -3.4 the press does nothing, from -3.7 it works)
    nav.go_to(route.c, 0.19, -3.7, y=0.0, tol=0.15)
    nav.face(route.c, 0.19, -5.0)
    route.c.g.press("CIRCLE", 2, 30)
    route.c.g.step(0, n=60)
    expect(flags.get(route.c, 376) == 1, "the centre's door opened (376)")
    # then a film over the field, the story event (ev3471), the fight (cf9022) and ev3480 to cf2710
    # (TRIANGLE held is the game's own skip)
    g = route.c.g
    g.step(0, n=600)
    fights = set()
    for _ in range(60):
        st = state()
        if st["scene"] == "cf2710" and st.get("mode") == 2 and walkall_free() and not g.u32("xsg_mpeg_active"):
            break
        if st.get("mode") == 5:
            fights.add(st["scene"])
            auto(8000)
        elif g.u32("xsg_mpeg_active") or st.get("mode") == 3 or not walkall_free() or st["scene"].startswith("ev"):
            g.step("TRIANGLE", n=40)
            g.step(0, n=20)
        else:
            g.step(0, n=60)
    say("  fights", sorted(fights))
    on_to_field()


ONE_HIT = ("one_hit",)
LEGS = [
    ("end_start", [], {}),
    ("end_elsa", [to_the_elsa], {}),
    ("end_nephilim", [captain], {}),
    ("end_board", [board], {"scene": "cf2860", "flags": {375: 1}}),
    # helped from here on: cheat.one_hit (the auto battle against the Song of Nephilim's soldiers and Gnosis with the
    # party the Dock Colony left; a player there has trained)
    ("end_tw_hall", [tw_hall], {"scene": "cf2720", "cheats": ONE_HIT}),
    ("end_tw_1a", [tw_1a], {"scene": "cf2740", "cheats": ONE_HIT}),
    ("end_tw_1b", [tw_1b], {"scene": "cf2870", "flags": {8055: 1}, "cheats": ONE_HIT}),
    ("end_tw_1c", [tw_1c], {"scene": "cf2720", "cheats": ONE_HIT}),
    ("end_tw_1d", [tw_1d], {"scene": "cf2770", "cheats": ONE_HIT}),
    ("end_tw_1e", [tw_1e], {"scene": "cf2870", "cheats": ONE_HIT}),
    ("end_tw_down", [tw_down], {"scene": "cf2710", "flags": {376: 1}, "cheats": ONE_HIT}),
    ("end_inner", [inner], {"flags": {383: 1}, "cheats": ONE_HIT}),
    ("end_out", [out], {"cheats": ONE_HIT}),
    ("end_merkabah", [to_captain2], {"flags": {390: 1}}),
    ("end_pm_board", [pm_board], {"scene": "cf3030"}),
    ("end_pm_a", [pm_a], {"scene": "cf3040", "cheats": ONE_HIT}),
    ("end_pm_lifts", [lift_room], {"scene": "cf3050", "cheats": ONE_HIT}),
    ("end_pm_3080", [to_3080], {"scene": "cf3080", "cheats": ONE_HIT}),
    ("end_pm_3089", [bulkhead], {"scene": "cf3080", "flags": {3089: 1}, "cheats": ONE_HIT}),
    ("end_pm_3120", [to_3120], {"scene": "cf3120", "cheats": ONE_HIT}),
    ("end_pm_3130", [to_3130], {"scene": "cf3130", "cheats": ONE_HIT}),
    ("end_pm_3140", [jump_down], {"scene": "cf3140", "flags": {3150: 1}, "cheats": ONE_HIT}),
    ("end_pm_3010", [to_3010], {"scene": "cf3010", "flags": {3140: 1, 3086: 1}, "cheats": ONE_HIT}),
    ("end_pm_3550", [momo_3550], {"flags": {391: 1}, "cheats": ONE_HIT}),
    ("end_pm_3020", [down_3020], {"scene": "cf3020", "cheats": ONE_HIT}),
    ("end_pm_3021", [gauntlet], {"scene": "cf3020", "cheats": ONE_HIT}),
    ("end_pm_3170", [to_3170], {"scene": "cf3170", "cheats": ONE_HIT}),
    ("end_pm_end", [the_end], {"cheats": ONE_HIT}),
    # towers 2 and 3 (optional), from tower 1's end: cf2830 and cf2840 keep their boxes and pillars only while she is
    # in them, so those rooms go door to door in one leg each
    ("end_tw_2a", [tw_2a], {"from": "end_tw_1e", "scene": "cf2800", "cheats": ONE_HIT}),
    ("end_tw_2s", [tw_2s], {"scene": "cf2790", "cheats": ONE_HIT}),
    ("end_tw_2t", [tw_2t], {"scene": "cf2790", "cheats": ONE_HIT}),
    ("end_tw_2u", [tw_2u], {"scene": "cf2790", "cheats": ONE_HIT}),
    ("end_tw_2v", [tw_2v], {"scene": "cf2790", "cheats": ONE_HIT}),
    ("end_tw_2w", [tw_2w], {"scene": "cf2790", "cheats": ONE_HIT}),
    ("end_tw_3a", [tw_3a], {"scene": "cf2830", "cheats": ONE_HIT}),
    ("end_tw_3b", [tw_3b], {"scene": "cf2870", "cheats": ONE_HIT}),
    ("end_tw_3c", [tw_3c], {"scene": "cf2840", "cheats": ONE_HIT}),
    ("end_tw_3d", [tw_3d], {"scene": "cf2870", "cheats": ONE_HIT}),
    ("end_tw_3e", [tw_3e], {"scene": "cf2870", "cheats": ONE_HIT}),
    ("end_tw_3f", [tw_3f], {"scene": "cf2870", "cheats": ONE_HIT}),
    ("end_tw_3g", [tw_3g], {"scene": "cf2710", "cheats": ONE_HIT}),
    # Segment Address 12 (Decoder 12 came earlier in the game) into cf2810, from tw_2s's end
    ("end_tw_sa12", [segment_12], {"from": "end_tw_2s", "scene": "cf2810", "flags": {3292: 1}, "cheats": ONE_HIT}),
    ("end_tw_sa12b", [sa12_box], {"scene": "cf2790", "flags": {3252: 1}, "cheats": ONE_HIT}),
    # cf2830's hidden room (Decoder 17), from tw_3b's end
    ("end_tw_3h", [tw_3h], {"from": "end_tw_3b", "scene": "cf2870", "flags": {3237: 1, 8100: 1}, "cheats": ONE_HIT}),
]


def owner_settings():
    """SETTINGS over every game this process starts (sections a leg names itself still win)."""
    start = wingame.WinGame.start.__func__

    def with_settings(cls, name, *a, **sections):
        for k, v in SETTINGS.items():
            sections[k] = {**v, **sections.get(k, {})}
        return start(cls, name, *a, **sections)
    wingame.WinGame.start = classmethod(with_settings)


def play(name):
    """Leg NAME in this process, from the save of the leg before it, or of the one its "from" names."""
    names = [n for n, _, _ in LEGS]
    i = names.index(name)
    before = LEGS[i][2].get("from", LEGS[i - 1][0])
    route.LEGS[:] = [LEGS[names.index(before)], LEGS[i]]
    route.play_leg(1)


def main():
    os.makedirs(route.SHOTS, exist_ok=True)
    route.SLOW.clear()
    route.RETRIES = 2   # a fight lost (one_hit kills, but the Song's evasive Gnosis make the party miss): Try again
    names = [n for n, _, _ in LEGS]
    args = sys.argv[1:]
    if not args:
        for n, steps, want in LEGS:
            print(f"{n:16} {' '.join(f.__name__ for f in steps):40} {want}")
        return
    todo = names[names.index(args[1]):] if args[0] == "--from" else args
    if "end_start" in todo:
        raise SystemExit("end_start is the card's save, not a leg to play")
    if len(todo) == 1:
        owner_settings()
        play(todo[0])
        return
    for n in todo:   # a process each: each leg has its own 120 s
        if subprocess.run([sys.executable, os.path.abspath(__file__), n]).returncode:
            raise SystemExit(f"the leg {n} failed")


if __name__ == "__main__":
    main()
