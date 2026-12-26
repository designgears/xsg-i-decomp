"""The walkthrough from the U-TIC battleship to the Durandal, in legs as route.py plays them: the A.G.W.S. fight in cf1030
(the Log's point 152), the Dock Colony, the Cathedral Ship, on to ev3000 (point 197, where route_middle.py begins).

    python3 route_hunt.py                    the legs, and what each one checks at its end
    python3 route_hunt.py LEG [LEG ...]      play these legs, each from the save the leg before it left
    python3 route_hunt.py --from LEG         that leg and the ones after it, until one fails

route.py's machinery (start_leg, end_leg, the checks) with the auto battle on and no cheats; the saves are
.work/route/hunt_<leg>.xsgsave.  The first one, hunt_start, is not played: a copy of a save of the owner's memory card at point 151
(cf1100, on the U-TIC battleship), until route.py's legs reach it.  Every leg also leaves a picture at each scene change
(.work/route/shots/hunt_<leg>/) and, at its end, the menu's party, items, map and Log pages and a line with the party's HP,
EP and money: what the fights on the way have left, and what the story tells the player there.
"""
import math
import os
import shutil
import struct
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import autoplay  # noqa: E402
import fieldheal  # noqa: E402
import flags  # noqa: E402
import follow  # noqa: E402
import shop  # noqa: E402
import nav  # noqa: E402
import pages  # noqa: E402
import play_plan  # noqa: E402
import route  # noqa: E402
from route import expect, goto_trigger, say  # noqa: E402
from route_middle import at, c, choose, kick  # noqa: E402
from wingame import ROOT  # noqa: E402

CARD_SAVE = os.path.join(ROOT, ".work", "progress", "saves", "ps2-000000067bca02bd.xsgsave")   # point 151, cf1100
NAMES = {1: "chaos", 2: "KOS-MOS", 3: "Shion", 5: "Ziggy", 6: "MOMO", 7: "Jr."}
PM_CHARS_SWAP = 508   # (out, in): pm_chars.c, the party page's swap
PM_TECH_SET = 301     # (char, slot, tech): pm_tech.h
HEAVENS_WRATH = 47    # chaos's tech
leg_shots = None


route_auto = route.auto


def auto(frames=20000):
    """route.auto, with a picture at every scene change (rooms, cutscenes) into the leg's folder."""
    return route_auto(frames, shots=leg_shots)


route.auto = auto   # (goto_trigger's fights on the way go through it too)


def record(pid):
    """Where the live record of party member PID is (ov01 dataUnitOrgGet)"""
    return route.c.g.addr("orgData") + (pid - 1) * 0x180


def party():
    """The party's places (SaveData+0x10078: +0x30, party.h) and their records (orgData, 0x180 each from id 1: max HP
    and EP at +0, HP and EP at +0x34; SaveData's copy of them is only brought up to date by a save), and the money:
    a line for the log."""
    g = route.c.g
    sd = g.addr("SaveData")
    out = []
    for k in range(3):
        pid = g.s16(sd + 0x10078 + 0x30 + 4 * k)
        if pid in NAMES:
            rec = record(pid)
            mhp, mep = struct.unpack("<hh", g.peek(rec, 4))
            hp, ep = struct.unpack("<hh", g.peek(rec + 0x34, 4))
            lv = g.s16(rec + 0x14)
            out.append(f"{NAMES[pid]} Lv {lv} HP {hp}/{mhp} EP {ep}/{mep}")
    money = struct.unpack("<q", g.peek(g.addr("moneyBox"), 8))[0]
    return "; ".join(out) + f"; {money} G"


def quiet_trigger(k, scene_after):
    """goto_trigger at a walk (sneak.SPEED: no noise), for a room whose Gnosis hear a run from 4 but see only 3 ahead
    (sneak.senses); a fight on the way all the same is fought, and the walk goes on, as goto_trigger does."""
    import sneak
    here = route.state()["scene"]
    t = nav.triggers(route.c)[k]
    nav.go_to(route.c, t["x"], t["z"], y=t["y"], tol=0.4, speed=sneak.SPEED,
              stop=lambda s: s.get("mode") != 2 or s["scene"] != here)
    st = route.auto(4000)
    while st.get("mode") == 5:   # (the room's triggers are read only on the field)
        st = route.auto(40000)
    if st["scene"] != scene_after:
        goto_trigger(k, scene_after)


def walk_via(points, tries=4, m=None):
    """nav.go_to each (x, z) in turn, fighting what comes on the way: for a way nav's own plan sticks on (a wall the
    floor's triangles do not show).  m: the stick's ways (learn_away, by a door)"""
    for x, z in points:
        for _ in range(tries):
            st, there = nav.go_to(route.c, x, z, tol=0.5, m=m, stop=lambda s: s.get("mode") != 2)
            st = route.auto(4000)
            while st.get("mode") == 5:
                st = route.auto(40000)
            if there:
                break
        expect(there, f"walked to ({x}, {z})")


def refill():
    """What a player does between rooms in the camp menu (autoplay.heal_after_fight, as after every fight): the HP back
    with the healing Ethers and Med Kits, then an Ether Pack for each member under half EP.  The cathedral leaves Shion
    and chaos at 0 EP with 21 Ether Packs in the bag.  And the points the fights gave spent, the plan's way first
    (follow.spend: play_plan.SPEND, then grow.py)."""
    autoplay.heal_after_fight(route.c)
    route.c.g.step(0, n=30)
    g = route.c.g
    for _ in range(3):
        g.press("TRIANGLE", 3, 20)
        if g.pm_screen() == autoplay.PM_SCREEN_CAMP:
            follow.spend(g, play_plan.spend(route.point()), log=say)
            g.pm(autoplay.PM_CORE_CLOSE)
            g.until(lambda g: not g.pm_screen(), limit=120)
            break
    say("  party", party())


def look():
    """What the party has left at the leg's end and where the story stands: the line, and the camp menu's pictures (the
    party, the items, the map, the Log)."""
    g = route.c.g
    say("  party", party())
    for _ in range(3):
        g.press("TRIANGLE", 3, 20)
        if g.until(lambda g: g.pm_screen() == 1, limit=120):
            break
    g.step(0, n=40)
    g.shot(os.path.join(leg_shots, "camp.png"))
    for page, name in ((1, "items"), (9, "map"), (10, "log")):   # (pcui.cpp kPageDef's order)
        g.ui(f"page={page}")
        g.step(0, n=30)
        g.shot(os.path.join(leg_shots, f"{name}.png"))
    g.pm(1)   # PM_CORE_CLOSE
    g.until(lambda g: not g.pm_screen(), limit=300)
    g.step(0, n=30)


# ---- The U-TIC battleship ------------------------------------------------------------

def to_the_agws_fight():
    # 151: the hangar (cf1030) is the corridor's (cf1050) trigger 7 (its script's case 6); from cf1100 by its only one.
    # Coming in, the line at the terminal (KickEvent(100, 0)): "The terminal is flashing. Operate it?", Yes (autoplay's
    # default) plays the scene with the A.G.W.S. and sets it loose (Boss.kickEnepc(14)); touching it starts the fight, whose
    # end (EOB) sets 152 and plays SCE02038 (ev2380) and the scenes after it, to the Elsa's bridge (cf0510, point 158)
    goto_trigger(1, "cf1050")
    goto_trigger(7, "cf1030")
    st = auto(4000)
    if st.get("mode") == 2 and st["scene"] == "cf1030":
        kick(0)
        st = auto(20000)
    import walkall
    for _ in range(200):   # the scene (CF_EVENT, ~1080 script frames, its pages) hands back to autoplay between its windows
        st = route.state()
        if st.get("mode") != 2 or st["scene"] != "cf1030":
            break
        if walkall.free(route.c.g):
            nav.fight_nearest(route.c)
        elif autoplay.windows(route.c):
            c(op="press", buttons="CIRCLE", hold=2, gap=10)
        else:
            c(op="step", n=30)
    expect(st.get("mode") == 5 or flags.get(route.c, 152), "the A.G.W.S. fight began")
    st = auto(60000)
    while st.get("mode") == 5 or st["scene"].startswith("ev"):
        st = auto(60000)
    at()


def actors_near(places, r=2.0):
    """Every live actor within r of one of places, with what nav.script_actors judges by (for a failure's message)."""
    raw = b"".join(nav._peek(route.c, "actor", off, nav.ACTOR_SIZE) for off in range(0, 64 * nav.ACTOR_SIZE, nav.ACTOR_SIZE))
    out = []
    for i in range(64):
        a = raw[i * nav.ACTOR_SIZE:(i + 1) * nav.ACTOR_SIZE]
        if struct.unpack_from("<h", a, 0x86)[0] == 0:
            continue
        x, y, z = struct.unpack_from("<3f", a, 0x10)
        if min(math.hypot(x - px, z - pz) for px, pz in places) < r:
            out.append({"i": i, "group": a[0x80], "x": round(x, 2), "y": round(y, 2), "z": round(z, 2),
                        "sf": hex(struct.unpack_from("<I", a, 0x124)[0]),
                        "talk": hex(struct.unpack_from("<I", a, 0x9F4)[0])})
    return out


def talk_to_one_of(places, why, m=None):
    """CIRCLE at the actor who talks standing at one of places (where the room's script puts him, by the story's point),
    then read on to what comes of it.  m: the stick's ways, for rooms where walk_to's probe beside him goes wrong."""
    near = [(a, min(math.hypot(a["x"] - x, a["z"] - z) for x, z in places)) for a in nav.script_actors(route.c) if a["talk"]]
    expect(near and min(d for _, d in near) < 0.6, f"{why} at one of {places}; actors near: {actors_near(places)}")
    a = min(near, key=lambda t: t[1])[0]
    nav.interact(route.c, a["x"], a["z"], m=m)
    for _ in range(3):   # the walk can stop short at furniture, beyond the field's reach (game.c checkTalk: about 1.1)
        if autoplay.windows(route.c) or route.state().get("mode") != 2:
            return
        nav.walk_to(route.c, a["x"], a["z"], tol=0.5, max_steps=10, m=m)
        c(op="step", n=2)
        c(op="press", buttons="CIRCLE", hold=2, gap=20)
    expect(autoplay.windows(route.c), f"{why} talks; she is at {route.state()['player']}")


# ---- The Dock Colony -----------------------------------------------------------------

def to_the_colony():
    # 158: the Elsa has put in at the Dock Colony.  The bridge (cf0510) trigger 1 is the corridor (cf0520), whose trigger 2
    # is the colony's dock (cf1210 while flag 7033 is set, else cf1211).  There the line at the dock's front (kick 3) plays
    # ev2403 (159); then the line by Hammer (kick 4) sets 7036 and comes into cf1211, where his "help" scene plays ev2404
    # (160 to 162) and the scenes after it, back on the Elsa (cf0580, 162: "Leave the colony").
    # The airlock stays shut (ST0520 KickEvent 2 has chaos say so) until Ziggy on the bed in cf0580 (npcset_5) has
    # been spoken to: his Talk_npc7_2 sets 7015, puts Ziggy in the party and opens the door (ST0520 doorset_2).  The
    # way there is cf0520's lift down to cf0540 (route.elsa_catapult), its trigger 3, and back up the same way.
    goto_trigger(1, "cf0520")
    if not flags.get(route.c, 7015):
        route.elsa_lift(1.5, -2.0)
        expect(route.state()["scene"] == "cf0540", "cf0520's lift down to cf0540")
        goto_trigger(3, "cf0580")
        # His actor lacks the field's talk bit (+0x124 0x10000: 0x1c, the same in .work/original), so talk_to_one_of
        # finds nobody; CIRCLE by the bed's side still starts his talk (seen: .work/tools/hunt/ziggy_probe.py)
        route.walk_on(1.0, 1.0, tries=3, tol=0.5, m=route.ELSA_STICK)
        route.walk_on(1.32, 1.53, tries=2, tol=0.3, m=route.ELSA_STICK)
        nav.walk_to(route.c, 1.32, 0.63, tol=0.5, max_steps=10)
        c(op="step", n=2)
        c(op="press", buttons="CIRCLE", hold=2, gap=20)
        auto(4000)
        expect(flags.get(route.c, 7015), "Ziggy's talk (flag 7015)")
        goto_trigger(2, "cf0540")
        route.elsa_lift(-1.5, 1.5)
        expect(route.state()["scene"] == "cf0520", "cf0540's lift up to cf0520")
    st = goto_trigger(2)
    expect(st["scene"] in ("cf1210", "cf1211"), "on the colony's dock")
    # ev2403's line (x -2.25 to 2.4 at z -4.12) answers to being crossed: stopped on it a quarter short, she waited
    # there for good (two runs of three on 2026-12-25)
    kick(3, over=1.0)
    field()
    expect(flags.get(route.c, 159), "ev2403 (flag 159)")
    colony_shop()
    import sneak
    say("  lines", [k for k in sneak.locators(route.c) if k[0] in (3, 4)], "at", route.state()["player"])
    # ev2403 leaves her standing on Hammer's line, which answers only to being stepped onto: over it and back
    route.cross_line(4)
    if not flags.get(route.c, 7036) and route.state()["scene"] == "cf1210":
        route.cross_line(4)
    field(lambda: flags.get(route.c, 162))
    at()


COLONY_BAG = [(shop.REVIVE, 10), (shop.ETHER_PACK, 40), (shop.MED_KIT, 40)]   # a player's stock for the Cathedral Ship


COLONY_STEP = next(s for s in play_plan.STEPS if s["room"] == "cf1240" and "buy" in s)


def colony_shop():
    """The Dock Colony's shop (cf1240, shop 4: open while the Elsa is at the Dock, points 158 to 170, the only one with
    D Unit V3, VOLG20, Stylish Armor and others): through the dock's trigger 3 and back by cf1240's trigger 1 (ST1210's
    entered(2), ST1240's entered(0): nav's trigger n is the script's n - 1; the dock's 2 is the clinic, cf1220).  The
    plan's step (play_plan: sell, buy, keep, equip), then COLONY_BAG with the rest of the money: the step's keep (the
    investment mail at point 303) is earned in the fights up to then, while a member who falls in a fight loses its EXP
    and points (calc.c calcResult), and the auto battle revives with the bag's Revives.  The Cathedral Ship's run of
    fights from cf1450 to cf1510 used 41 Med Kits, 28 Ether Packs and 9 Revives (2026-12-25)."""
    goto_trigger(3, "cf1240")
    g = route.c.g
    expect(shop.open_here(route.c), "cf1240's shop open")
    keep = COLONY_STEP.get("keep", 0)
    shop.sell(g, COLONY_STEP.get("sell", []), log=say)
    shop.buy(g, COLONY_STEP["buy"], keep=keep, log=say)
    follow.equip(g, COLONY_STEP.get("equip", {}), log=say)
    shop.buy(g, COLONY_BAG, log=say)
    shop.close(route.c)
    auto(2000)
    goto_trigger(1, "cf1210")
    say("  party", party())


def field(done=lambda: True, tries=8):
    """Read and watch on until she walks the field again and done() holds.  (ev2403 plays inside cf1210, mode 3, not as an
    ev scene: a kick line walked to before it ends does nothing)"""
    for _ in range(tries):
        st = auto(40000)
        if st.get("mode") == 2 and not st["scene"].startswith("ev") and done():
            return st
    expect(False, "back on the field")


# ---- The Elsa leaves ------------------------------------------------------------------

def depart():
    # 162: "Leave the colony": the Captain on the bridge (cf0510): from cf0580 its trigger 2 to cf0540, up its lift to
    # cf0520 (route.elsa_lift), whose trigger 1 is the bridge.  "Yes, please depart" (his Talk_npc1_8) sets 164 and plays
    # ev2430 and the scenes after it, to the Cathedral Ship (cf1410, point 170)
    if route.state()["scene"] == "cf0580":
        goto_trigger(2, "cf0540")
        route.elsa_lift(-1.5, 1.5)
        expect(route.state()["scene"] == "cf0520", "cf0540's lift up to cf0520")
    if route.state()["scene"] == "cf0520":
        goto_trigger(1, "cf0510")
    # (the stick's ways given: probed against his seat, 'up' moves her 0.01 and the walk led her away from him)
    talk_to_one_of([(-1.9, 1.04), (-3.0, 2.85), (-2.02, 1.66), (-0.86, 6.0)], "the Captain", m=route.ELSA_STICK)
    choose(0)
    st = auto(60000)
    while st["scene"].startswith("ev"):
        st = auto(60000)
    at()


# ---- The Cathedral Ship --------------------------------------------------------------

def play_on():
    """Through an event and the scenes after it, to the field again."""
    st = auto(60000)
    while st["scene"].startswith("ev") or st.get("mode") == 5:
        st = auto(60000)
    return st


def kick_until(n, flag, why, tries=4, over=0.0):
    """Onto kick line n and through what it starts until the story flag is set: the Gnosis on the way start fights,
    which end kick()'s walk before the line.  over: as kick()'s, for a line that answers to being crossed."""
    for _ in range(tries):
        kick(n, over)
        play_on()
        if flags.get(route.c, flag):
            return
    expect(False, f"{why} (flag {flag})")


def kick_to_window(n, tries=4):
    """Onto kick line n until its window is up, through the fights that end kick()'s walk before the line."""
    for _ in range(tries):
        kick(n)
        if autoplay.windows(route.c):
            return
        play_on()
    expect(False, f"kick line {n}'s window")


def cf1430_lift():
    # cf1430's way on is its lift (kick 0, yes): "Something seems to be stuck underneath" until the Vaporizer has broken
    # the box under it (ST1430 broken(1): flag 8091); the ride down sets 8013.  The box stands on the floor below
    # (y -2, reached by the slope); the Vaporizer marks only what is within 0.3 of her own height (AimHeightCheck), so
    # not from the top or from the jammed lift, which stops about 2 above it
    if flags.get(route.c, 8013):
        return
    if not flags.get(route.c, 8091):
        box = [b for b in nav.breakables(route.c) if b["id"] == 58]   # ST1430 box: Uwamono(58, 4), SetCallNo(1)
        expect(box, f"cf1430's box; breakables {nav.breakables(route.c)}")
        for _ in range(3):   # (a Gnosis on the slope starts a fight, which ends the walk)
            nav.shoot(route.c, box[0]["i"])
            play_on()
            if flags.get(route.c, 8091):
                break
        expect(flags.get(route.c, 8091), f"the box under cf1430's lift broken (flag 8091); she is at {route.state()['player']}")
    kick_to_window(0)
    choose(0)
    field(lambda: flags.get(route.c, 8013))


def into_the_cathedral():
    # 170: cf1410 trigger 1 is cf1420, whose line (kick 0) plays ev2500 (171, then 172 "Toward the center")
    goto_trigger(1, "cf1420")
    kick_until(0, 171, "ev2500")
    at()


def down_the_lift():
    # 172: cf1420 trigger 2 into cf1430, down its lift (cf1430_lift), trigger 2 into cf1440.  (A leg of its own: the
    # Gnosis on the way take the time of one)
    goto_trigger(2, "cf1430")
    cf1430_lift()
    goto_trigger(2, "cf1440")
    at()


def cf1440_bridge():
    # cf1440's way on to cf1450 (trigger 2) is the floor the Vaporizer drops: the stone (ST1440 Uwamono(82, 17),
    # SetCallNo(1)) broken sets 8020 and lowers it 4.7 (the script's 橋が落ちる, "the bridge falls")
    if flags.get(route.c, 8020):
        return
    stone = [b for b in nav.breakables(route.c) if b["id"] == 82]
    expect(stone, f"cf1440's stone; breakables {nav.breakables(route.c)}")
    for _ in range(3):   # (a Gnosis on the way starts a fight, which ends the walk)
        nav.shoot(route.c, stone[0]["i"])
        play_on()
        if flags.get(route.c, 8020):
            break
    expect(flags.get(route.c, 8020), f"the stone in cf1440 broken (flag 8020); she is at {route.state()['player']}")
    field()


def over_the_bridge():
    # in cf1440: its bridge (cf1440_bridge), trigger 2 into cf1450.  (A leg of its own: the Gnosis on the way.)  Across
    # by CF1440_EAST, the way training takes: nav's own plan to trigger 2 stuck on the tip of the floor at y 1
    # (-4.7, 6.7), in route_all's pass2 both tries (2026-12-25) as in training.  From a waypoint near her: the stone's
    # shot can leave her up at (-12.7, 7, -1.4), from where nav found no way back to the first, or down at y -1.5 under
    # the nearest by x and z (the room's floors lie over each other): the nearest of them nav reaches (2026-12-25)
    cf1440_bridge()
    p = route.state()["player"]
    near = sorted(range(len(CF1440_EAST)),
                  key=lambda k: math.hypot(CF1440_EAST[k][0] - p[0], CF1440_EAST[k][1] - p[2]))
    for k in near[:6]:
        _, there = nav.go_to(route.c, *CF1440_EAST[k], tol=0.5, stop=lambda s: s.get("mode") != 2)
        st = route.auto(4000)
        while st.get("mode") == 5:   # (a fight on the way: the next waypoint is tried from where it leaves her)
            st = route.auto(40000)
        if there:
            break
    expect(there, f"a waypoint of CF1440_EAST near {p}")
    walk_via(CF1440_EAST[k + 1:])
    goto_trigger(2, "cf1450")
    at()


def kosmos_for_shion():
    """A player's choice before cf1450's center, in the camp menu (PM_CHARS_SWAP): KOS-MOS in for Shion, whose 362 HP
    fall to two of the GUNO005's blows.  From hunt_bridge's save the auto battle won the store's group 7 times of 10
    with KOS-MOS, 4 of 10 with Shion (.work/tools/hunt/fight_bench.py)."""
    g = route.c.g
    sd = g.addr("SaveData")
    if 2 in [g.s16(sd + 0x10078 + 0x30 + 4 * k) for k in range(3)]:
        return
    for _ in range(3):
        g.press("TRIANGLE", 3, 20)
        if g.pm_screen() == autoplay.PM_SCREEN_CAMP:
            break
    g.pm(PM_CHARS_SWAP, 3, 2)
    g.pm(autoplay.PM_CORE_CLOSE)
    g.step(0, n=60)
    expect(2 in [g.s16(sd + 0x10078 + 0x30 + 4 * k) for k in range(3)], f"KOS-MOS in the party: {party()}")


def camp():
    """The camp menu open (Triangle, as a player opens it); False when it would not open."""
    g = route.c.g
    for _ in range(3):
        g.press("TRIANGLE", 3, 20)
        if g.pm_screen() == autoplay.PM_SCREEN_CAMP:
            return True
    return False


def set_party(front):
    """The attack line made front (party ids), whoever of it is not in the line swapped in for whoever is not in front
    (PM_CHARS_SWAP), the camp menu open."""
    g = route.c.g
    sd = g.addr("SaveData")
    line = [g.s16(sd + 0x10078 + 0x30 + 4 * k) for k in range(3)]
    for out, into in zip([p for p in line if p not in front], [p for p in front if p not in line]):
        g.pm(PM_CHARS_SWAP, out, into)
    g.step(0, n=10)


BOSS_STEP = next(s for s in play_plan.STEPS if s.get("boss") == "cf9014")


def guide_party():
    """The plan's party for cf9014 (play_plan: BOSSES["cf9014"] and its step), set in the camp menu: Shion, chaos and
    MOMO in front, the points spent in the plan's order (SPEND: Heaven's Wrath's SPEED first, the PDEF Guard and Lost
    Guard skills from the pendants and the hat in the bag), then the step's pieces put on, and chaos's Heaven's Wrath
    (lightning and slash, both the Gargoyle's weaknesses) in every slot it fits (PM_TECH_SET): the two Oudogogue, which
    heal the Gargoyle and hit the whole party, go first.  At 14 to 16, with KOS-MOS or Ziggy, or this party with no
    skills, the auto battle lost the fight 17 times in 17 (2026-12-25)."""
    g = route.c.g
    sd = g.addr("SaveData")
    front = BOSS_STEP["party"]["front"]
    expect(camp(), "the camp menu open")
    set_party(front)
    follow.spend(g, play_plan.spend(route.point()), log=say)
    follow.equip(g, COLONY_STEP.get("equip", {}), log=say)   # the pieces of those away at the colony's shop
    follow.equip(g, BOSS_STEP.get("equip", {}), log=say)
    wrath = next(t for t in pages.tech(g)[1]["techs"] if t["id"] == HEAVENS_WRATH)
    for slot in range(6):
        if wrath["fit"] >> slot & 1:
            g.pm(PM_TECH_SET, 1, slot, HEAVENS_WRATH)
    g.step(0, n=10)
    say("  chaos's slots", pages.tech(g)[1]["slots"])
    g.pm(autoplay.PM_CORE_CLOSE)
    g.step(0, n=60)
    expect(set(front) == {g.s16(sd + 0x10078 + 0x30 + 4 * k) for k in range(3)}, f"the plan's party: {party()}")


def to_the_center():
    # cf1450's floor is two parts with no way between them (the mesh's triangles share no edge): she comes in on the
    # lower one; its line (kick 0, ev2520: 173) is on the upper.  The way up is through cf1460, the store, and cf1470
    # behind it (cf1460_across), back into cf1450's upper part
    # (the Gnosis on the way: groups of two GUNO005 and a GUNO007 that raises their attack, about 300 a blow and up to
    # 440.  The party at 12 to 14 wins against one, then lost to the next, met at a run a moment later: EP and HP
    # first, and a quiet walk)
    kosmos_for_shion()
    refill()
    restock()
    quiet_trigger(3, "cf1460")
    cf1460_across()
    center_line()


def restock():
    """cf1450's shop (shop 5, beside the door to cf1460 she leaves by) before the rest of the Cathedral Ship: COLONY_BAG
    again, for the bag the fights since the colony have emptied."""
    g = route.c.g
    # open_here's straight line to the counter (35.2, -1.6) holds from where cf1460's door back (its trigger 5) lets
    # her in, at (32.7, -7.4); from the door in from cf1440, where training leaves her, it runs into a ledge at
    # (13.7, 0), and nav's plan to that spot took the door to cf1460 beside it (2026-12-25).  So through that door
    # and back, the fights on the way fought as goto_trigger does
    if st_scene() == "cf1450":
        quiet_trigger(3, "cf1460")
    goto_trigger(5, "cf1450")
    expect(shop.open_here(route.c, m=learn_away()), "cf1450's shop open")
    shop.items(g, COLONY_BAG, log=say)
    shop.close(route.c)
    auto(2000)


def top_up():
    """EP filled with Ether Packs before a boss, as a player does at the door (refill fills only up to half)."""
    g = route.c.g
    for _ in range(3):
        g.press("TRIANGLE", 3, 20)
        if g.pm_screen() == autoplay.PM_SCREEN_CAMP:
            fieldheal.ep(g, log=say, share=1.0)
            g.pm(autoplay.PM_CORE_CLOSE)
            g.until(lambda g: not g.pm_screen(), limit=120)
            break
    say("  party", party())


def center_line():
    # cf1450's line 0 lies across the upper part's way north (x -2 to 6 at z -31): crossed, not stood on.  First a few
    # steps east, off the door she came in by (trigger 2, back to cf1460, a step north of her; learn_away)
    field()
    nav.go_to(route.c, 23.1, -15.0, tol=0.5, m=learn_away(), stop=lambda s: s.get("mode") != 2 or s["scene"] != "cf1450")
    expect(st_scene() == "cf1450", "off cf1450's door back to cf1460")
    kick_until(0, 173, "ev2520", over=1.5)
    at()


def cf1460_across():
    # The doors (the rooms' scripts, entered: a trigger's jumpCF names the room and the entry, which is by the
    # trigger of that number there): cf1460 comes in four floors with no shared edge: hers from cf1450 (trigger 2, a
    # door up to cf1470), the walkway (trigger 1 to cf1470, trigger 4 to cf1450's upper part), the lift's foot and the
    # lift.  cf1470's upper floor joins its doors 3 and 2: in by cf1460's door 2, out by its own 2 onto the walkway.
    # The way to door 2 goes round a ridge of Gnosis flesh and up the stairs at x 10; nav's own plan sticks at the
    # ridge (5, -2)
    walk_via([(5.6, -0.7), (6.0, 1.0), (6.2, 5.5), (10.0, 4.4), (10.0, -6.6), (8.0, -10.6)])
    refill()
    goto_trigger(2, "cf1470")
    walkway()


def learn_away():
    """nav.learn_map's stick-to-world map with probes of 3 vblanks, not 6: a door's entry leaves her a step from the
    door back (cf1460's walkway at (-5, 4, -12), its trigger 1 from z -13; cf1450's upper part at (20.7, 12, -17),
    its trigger 2 from z -18), and a probe of 6 that went that way took her through it (three runs of five)"""
    up, _ = nav._probe(route.c, 128, 0, n=3)
    right, _ = nav._probe(route.c, 255, 128, n=3)
    return up, right


def walkway(tries=3):
    # cf1470's door 2 lets her in on cf1460's walkway a step from its door back (trigger 1, x -5 z -15): the stick
    # learned by short probes (learn_away), first to the walkway's west side, else nav's way to trigger 4 starts over
    # that door; should she go through it all the same, back, and once more
    for _ in range(tries):
        if st_scene() == "cf1470":
            refill()
            goto_trigger(2, "cf1460")
        field()
        refill()
        say("  on the walkway at", route.state()["player"])
        m = learn_away()
        for x, z in [(-6.0, -10.5), (-9.0, -7.0), (-10.4, -3.0)]:
            nav.go_to(route.c, x, z, tol=0.5, m=m, stop=lambda s: s.get("mode") != 2 or s["scene"] != "cf1460")
            while route.state().get("mode") == 5:
                auto(40000)
            if st_scene() != "cf1460":
                say("  back through the door at", (x, z), "into", st_scene())
                break
        else:
            goto_trigger(4, "cf1450")
            return
    expect(False, "along cf1460's walkway to trigger 4")


# the plan's level for the boss's front line (play_plan.LEVELS at 175: the walkthroughs' 18)
TRAINED = {p: play_plan.level(175)["front"] for p in BOSS_STEP["party"]["front"]}
# who fights the training: Shion, chaos and MOMO lose cf1450's Ogre fights (2 Ogres and a Fairy) within seconds at 13,
# 14 and 11, and Ziggy in her place wins them.  A reserve member is not left behind: calcResult gives the reserve 3/4 of
# a share (ov01/calc.c), and only the fallen get nothing (train: the boss's line once two of it are trained)
TRAIN_LINE = [3, 1, 5]
# where the training goes: across cf1440 and back by CF1440_EAST, out by its trigger 1 to cf1430 and in again, the
# Gnosis of cf1440 met on the way each time; turned back by the door to cf1450 (trigger 2 at (17.6, -7.9)), not
# through it: cf1450's Ogres met the party on the step in (2026-12-25).  The two doors to cf1430 face each other, and
# hopping between them alone met nobody after the first round.  Not cf1450's lower part: its Ogres (800 HP each) beat
# Shion, chaos and Ziggy at 12 to 14, twice in a row, where every fight of cf1410 to cf1440 on the way was won
#
# cf1440's way from its door from cf1430 (entry at (-20.5, 17)) to its trigger 2, as nav walked it once
# (cross_probe.py, 2026-12-25): up a ramp to a platform at y 2, down by steps to y 1 and on to the floor below (y -1.7),
# west along it, up the stairs to y 5 and y 11 and east along the top walkway.  nav's own plans across stuck one walk
# in three: on a tip of the y 1 floor at (-4.7, 6.6) that ends at the platform's edge, on the floor below, on the
# walkways; these are where she stood, every few metres.  At (11.3, -9.8), by the end, a straight step north is
# refused; north-east toward (13.2, -7.9) goes
CF1440_EAST = [(-17.04, 17.13), (-13.53, 18.06), (-10.14, 17.34), (-7.66, 16.12), (-4.75, 14.87), (-2.02, 13.84),
               (-0.84, 11.54), (0.13, 9.71), (0.24, 7.99), (0.31, 5.76), (0.1, 4.8), (-1.81, 2.7), (-3.93, 3.7),
               (-5.11, 4.32), (-8.57, 5.31), (-11.88, 4.95), (-13.44, 5.66), (-14.83, 6.76), (-15.46, 7.92),
               (-15.38, 9.29), (-14.02, 10.0), (-10.86, 10.62), (-8.62, 9.74), (-7.23, 9.1), (-7.02, 8.25),
               (-8.33, 7.22), (-10.19, 7.39), (-12.1, 7.5), (-13.72, 6.69), (-16.66, 5.86), (-17.49, 5.9),
               (-19.57, 5.82), (-20.63, 5.47), (-22.11, 3.9), (-23.4, 2.54), (-24.66, 2.01), (-29.21, 2.05),
               (-30.15, 0.92), (-30.58, -0.22), (-29.31, -1.25), (-28.41, -2.41), (-26.9, -3.79), (-24.73, -5.96),
               (-22.96, -7.62), (-21.9, -8.06), (-21.45, -7.22), (-21.01, -5.82), (-21.78, -4.45), (-22.13, -3.03),
               (-21.75, -2.32), (-21.34, -1.48), (-21.16, -0.3), (-20.23, 0.09), (-19.37, 0.54), (-18.25, 0.46),
               (-17.15, -1.16), (-16.77, -1.85), (-17.34, -4.02), (-17.16, -7.15), (-16.75, -8.46), (-17.17, -10.74),
               (-16.02, -11.9), (-14.49, -12.35), (-12.81, -13.22), (-11.32, -12.12), (-9.84, -11.02), (-7.79, -11.22),
               (-6.11, -11.09), (-3.87, -11.26), (-2.19, -12.13), (-1.23, -12.29), (-0.58, -13.45), (0.53, -15.06),
               (2.57, -14.99), (3.43, -13.47), (4.59, -12.38), (5.75, -12.25), (6.5, -12.95), (6.93, -12.86),
               (8.91, -10.56), (10.77, -9.67), (11.09, -9.99), (13.24, -7.88), (14.39, -7.72)]


def keep_round():
    """The levels of a round kept: a save in the camp menu (end_leg's PM_SAVE_WRITE) copied as the leg's own, by cf1440's
    door to cf1450 where a round ends.  A leg that stops on the way (a walk that sticks after all, the time) takes no
    save of its own: the next training leg goes on from this one."""
    g = route.c.g
    if not camp():
        return
    g.step(0, n=20)
    code, _, msg = g.pm(901, 0, text="route training round")   # PM_SAVE_WRITE, a new save (save_anywhere)
    for _ in range(6):
        if not g.pm_screen():
            break
        g.ui("back")
        g.step(0, n=20)
    if code:
        say("  no save of the round:", code, msg)
        return
    d = os.path.join(g.dir, "saves")
    new = max((f for f in os.listdir(d) if f.endswith(".xsgsave")), key=lambda f: os.path.getmtime(os.path.join(d, f)))
    name = os.path.basename(g.dir)[len("route_"):]   # route.start_leg's run folder, route_<leg>
    shutil.copy(os.path.join(d, new), os.path.join(route.ROUTE, name + ".xsgsave"))
    say("  round kept", name, {NAMES[p]: level(p) for p in TRAINED})


def level(pid):
    return route.c.g.s16(record(pid) + 0x14)


ROUND_TIME = 150   # the longest round across cf1440 and back seen (94 to 143 s on 2026-12-25)
LEG_SPARE = 40     # of a leg's time, what is not training: the game's start and load, the way into cf1450, the save


def train(budget=None):
    """What a player does before cf1450's center: fights the party wins, across cf1440 and back (see above), until the
    front line is at TRAINED or no other round fits in the leg's time, then into cf1450, where the leg began.  The time
    is the test's (XSG_TEST_SECONDS, the runner's limit) unless budget says; a round begun too late ran over it and
    took the leg down.  TRAIN_LINE fights, MOMO in reserve."""
    import time
    if budget is None:
        budget = int(os.environ.get("XSG_TEST_SECONDS", "120")) - LEG_SPARE
    end = time.time() + budget
    if camp():
        # the boss's line itself once two of it are at TRAINED: a reserve's 3/4 share kept MOMO two levels behind
        # (Shion 18, chaos 19, MOMO 16 after twelve legs on 2026-12-25), and cf1440's Gnosis are no match for them then
        at = sum(level(p) >= lv for p, lv in TRAINED.items())
        set_party(list(TRAINED) if at >= 2 else TRAIN_LINE)
        follow.equip(route.c.g, COLONY_STEP.get("equip", {}), log=say)   # MOMO's, away at the colony's shop
        route.c.g.pm(autoplay.PM_CORE_CLOSE)
        route.c.g.until(lambda g: not g.pm_screen(), limit=120)
    if st_scene() == "cf1450":
        goto_trigger(4, "cf1440")
    while time.time() + ROUND_TIME < end and any(level(p) < lv for p, lv in TRAINED.items()):
        refill()
        walk_via(CF1440_EAST[::-1])
        goto_trigger(1, "cf1430")
        goto_trigger(2, "cf1440")
        walk_via(CF1440_EAST)
        keep_round()
    refill()
    if st_scene() != "cf1450":
        goto_trigger(2, "cf1450")
    say("  levels", {NAMES[p]: level(p) for p in TRAINED})


def st_scene():
    return route.state()["scene"]


SAFETIES = range(8, 14)   # ST1490 safety01..06: map units 8 to 13; broken(id - 7) sets flag 7999 + id (8007 to 8012)


def shoot_safety(ident):
    """The Vaporizer at cf1490's safety ident (they sit either side of the lift's shaft at x -2.6 / 2.6, z -8): walk
    nearer by steps until AimMapUnit marks it (init_uwamono_sys.c: within 3 of a corner, at her height, nothing in the
    way (UnduCheck), so not from every spot within reach), then SQUARE.  A fight on the way ends a walk: once more."""
    for _ in range(3):
        field()
        if flags.get(route.c, 7999 + ident):
            return
        u = [u for u in nav.breakables(route.c) if u["id"] == ident]
        expect(u, f"cf1490's safety {ident} in the room")
        u = u[0]
        for r in (2.2, 1.6, 1.1, 0.7):
            st, _ = nav.go_to(route.c, u["x"], u["z"], y=u["y"], tol=r, stop=lambda s: s.get("mode") != 2)
            if st.get("mode") != 2:
                break
            route.c(op="idle", n=4)
            if nav.unit_flags(route.c, u["i"]) & 0x40000:
                route.c(op="press", buttons="SQUARE", hold=2, gap=60)
                break
        play_on()
    expect(flags.get(route.c, 7999 + ident), f"cf1490's safety {ident} shot (flag {7999 + ident})")


# cf1500, the office between cf1490's floors: its ground floor's cubicles, and a stair up each side to a landing with a door
# back (west: trigger 3, east: trigger 4); the landings do not meet.  The ways nav finds there, as waypoints: its own
# walks left her in a cubicle (x -5.7, z 5.8) and on the east landing, bound for the west one
OFFICE_TO_EAST = [(-8.3, 3.0), (-8.3, -3.3), (-6.1, -4.6), (0.0, -4.2), (3.5, -6.3), (7.2, -8.8), (10.3, -8.9),
                  (11.5, -6.0)]
EAST_TO_WEST = [(11.4, 2.0), (11.5, -6.0), (10.3, -8.9), (7.2, -8.8), (3.5, -6.3), (0.0, -4.2), (-3.5, -6.3), (-7.2, -8.8),
                (-10.3, -8.9), (-11.5, -6.0)]
WEST_TO_HALL = [(-11.4, 2.0), (-11.5, -6.0), (-10.3, -8.9), (-7.2, -8.8), (-3.5, -6.3), (-6.1, -4.6), (-8.3, -3.3),
                (-8.3, 3.0), (-8.0, 7.5)]


def unlock_the_lift():
    # cf1490's lift comes down only when the six safeties of its shaft are shot (broken(1..6) -> 8007..8012; with the
    # last, hantei plays the lift's fall and sets 8014, which opens its door).  Two on each floor, the middle floor's
    # walkway cut in two by the shaft.  The hall's pair (ids 8, 9); cf1500 (trigger 4 to its ground floor, up its
    # stairs) to the middle floor's east half (cf1500 trigger 4, cf1490 trigger 3): its safety (11), then the switch on
    # kick line 1, yes, lowers the ladder on the west half (8015; ST1490 hasigo); back through cf1500 to the west half
    # (cf1500 trigger 3, cf1490 trigger 2): its safety (10), up that ladder (0) to the top floor's pair (12, 13).  Down
    # the ladder, out by the west door and down cf1500's stairs to its door to the hall (trigger 5).  (cf1500's ways:
    # OFFICE_TO_EAST and the rest above)
    if flags.get(route.c, 8014):
        return
    for ident in (8, 9):
        shoot_safety(ident)
    goto_trigger(4, "cf1500")
    walk_via(OFFICE_TO_EAST)
    goto_trigger(4, "cf1490")
    shoot_safety(11)
    if not flags.get(route.c, 8015):
        kick_to_window(1)
        choose(0)
        play_on()
        expect(flags.get(route.c, 8015), "the ladder lowered (flag 8015)")
    goto_trigger(3, "cf1500")
    walk_via(EAST_TO_WEST)
    goto_trigger(3, "cf1490")
    # the west walkway (x -14 to -3.5, z -8 to -6): the ladder now down has its foot on it (x -9.3, z -8.3), in line
    # with the door, and the game takes hold of a ladder stepped on: along its south side to the safety
    walk_via([(-12.5, -6.3), (-6.0, -6.3)])
    shoot_safety(10)
    for _ in range(3):   # her last step can stop beside the strip (x -9.13 of -9.3 to -9.2): off it, and again
        if nav.ladder(route.c, 0, down=False) is not None:
            break
        walk_via([(-7.5, -6.5)])
    expect(route.state()["player"][1] > 11, "up cf1490's ladder 0 to the top floor")
    for ident in (12, 13):
        shoot_safety(ident)
    play_on()
    expect(flags.get(route.c, 8014), "the lift unlocked (flag 8014)")
    expect(nav.ladder(route.c, 0, down=True) is not None, "down cf1490's ladder 0")
    goto_trigger(2, "cf1500")
    walk_via(WEST_TO_HALL)
    goto_trigger(5, "cf1490")


def to_the_hall():
    # 173: cf1450 trigger 1 is cf1480, its trigger 1 cf1490 (the lift hall), where the lift is locked until its six
    # safeties are shot (unlock_the_lift)
    goto_trigger(1, "cf1480")
    goto_trigger(1, "cf1490")
    unlock_the_lift()


def up_the_lift():
    # the walk round the floors leaves the party at a fifth of its HP with no Med Kits, and the save points of the ship
    # offer no rest: the healing Ethers, an Ether Pack, the Ethers again (two refills: 115 -> 547 of 556 on 2026-12-25).
    # Then the lift's floor (kick 3) readies it and its line (kick 2) asks to ride: yes takes her up to cf1510.  The
    # ride is the field (mode 2, she stands on the lift): on until it stops, at the foot of cf1510's corridor
    refill()
    refill()
    ride_the_lift()
    choose(0)
    field(done=lambda: st_scene() == "cf1510", tries=12)
    lift_stops()


def lift_stops(to=None):
    """On while she rides a lift (her height still changing); to: the height it stops at, for a lift that waits a moment
    before it moves (cf1510's inner one: still at the top when its menu closes)"""
    for _ in range(90):
        y = route.state()["player"][1]
        route.c.g.step(0, n=20)
        if abs(route.state()["player"][1] - y) < 0.01 and (to is None or abs(y - to) < 0.5):
            break


def to_cf1510():
    # cf1510: the lift from cf1490 stops at 127.5, at the end of a corridor whose far end is the top of a second lift
    # (ST1510 elel; its line, kick 2: "Operate elevator?", yes takes it down to 0).  The room's door is at the bottom
    # (trigger 1, ST1510 entered(0)): it plays ev2540 (175), then the scenes and the fight after it
    up_the_lift()
    # the corridor north of the lift from cf1490 ends on a ring round a pit; the second lift stands in the pit, on a
    # bridge from the ring's south side: round its west side, through its fights.  First off the lift she came by (its
    # line, kick 1, asks to ride back down: nav.learn_map's probes took her onto it): north on short probes (learn_away)
    nav.go_to(route.c, 0.0, -20.0, tol=0.5, m=learn_away(),
              stop=lambda s: s.get("mode") != 2 or autoplay.windows(route.c))
    expect(not autoplay.windows(route.c) and st_scene() == "cf1510", "off the lift from cf1490, into cf1510's corridor")


def round_the_ring():
    # the ring's three Gnosis (ST1510 enemy1..3, one group each) all meet her on the way.  No leg ends in cf1510: a
    # save there loads with her riding in again by the lift from cf1490 (pm_visit.c pm_visit_loaded), so a leg after
    # it would start at the corridor's foot, not where this one stopped
    walk_via([(0.0, -12.0), (-8.0, -7.5), (-14.0, 0.0), (-14.5, 6.0), (-12.0, 15.0), (-5.0, 20.0), (0.0, 18.0),
              (0.0, 10.0)])


def to_the_door():
    kick_to_window(2)
    choose(0)
    lift_stops(to=0.0)
    # the door at the bottom shows LOCKED until the button beside the lift (kick 0, "There's a button. Press it?") has
    # turned its wheel (ST1510 kaiten_move: flag 8019, set some 500 vblanks after yes; the wheel and its dust go on
    # for 220 more, and the menu did not open in them once: the leg's save failed)
    if not flags.get(route.c, 8019):
        kick_to_window(0)
        choose(0)
        field(done=lambda: flags.get(route.c, 8019), tries=12)
        route.c.g.step(0, n=240)
    expect(flags.get(route.c, 8019), "cf1510's door unlocked (flag 8019)")
    # and at the lift's foot with 8019 set before, the menu stayed shut at the leg's save, twice in three runs
    # (2026-12-25, hunt_lift16 and after training): until the menu opens, as a player waits out what still moves
    g = route.c.g
    for _ in range(8):
        if camp():
            break
        g.step(0, n=60)
    expect(g.pm_screen() == autoplay.PM_SCREEN_CAMP, "the camp menu open at cf1510's door")
    g.pm(autoplay.PM_CORE_CLOSE)
    g.until(lambda g: not g.pm_screen(), limit=120)
    at()


def through_the_door():
    # (a leg of its own, from a save at the bottom: ST1510's init sets the room up as left, the wheel turned for
    # 8019 and the inner lift down for 8017.)  The door: ev2540 (175), ev2550 and cf9014's fight, the Gargoyle and
    # two Oudogogue that heal it.  Three tries at it: a line at the plan's level that loses three times running is
    # short of more than the dice
    route.RETRIES = 2
    guide_party()
    refill()
    top_up()
    goto_trigger(1)
    # not play_on: the scenes after the fight (ev2560 to ev2630) end in ev2640 (mode 2) on the story's own save
    # screen at the part's end ("The story continues after this"), which play_on waited at to the test's end
    # (2026-12-25).  The leg's save takes that screen (route.end_leg); closed, it is "Continue without saving" and the
    # story goes on to ev3000
    st = auto(60000)
    while st.get("mode") != 2:
        st = auto(60000)
    route.c.g.step(0, n=60)
    expect(route.c.g.pm_screen() == 3, f"the part's save screen after the fight: {route.state()}")
    expect(flags.get(route.c, 175), "cf1510's door: ev2540 (flag 175)")
    at()


def ride_the_lift():
    # The way into the lift is a strip 0.2 wide (x -0.1 to 0.1, z -5.6 to -6.7) that nav's plan does not take, with
    # line 3 across it (z -6.3: crossed, it readies the lift); the lift's floor beyond (x -0.9 to 0.9, z -7.1 to -8.9)
    # has line 2 along its middle (x 0, z -8 to -7.1), which asks to ride when walked over from the side.  So straight
    # down the strip and across, the stick learned in the hall first (its probes, in the strip, took her into a wall)
    route.walk_on(0.0, -4.0, tries=3, tol=0.3)
    m = nav.learn_map(route.c)
    route.walk_on(0.0, -5.0, tries=3, tol=0.15, m=m)
    asks = lambda s: s.get("mode") != 2 or autoplay.windows(route.c)   # noqa: E731
    for x, z in [(0.0, -7.3), (0.45, -7.6), (-0.45, -7.6)]:
        st = nav.walk_to(route.c, x, z, tol=0.15, m=m, stop=asks)
        if asks(st):
            return
    expect(False, f"the lift's question; she is at {route.state()['player']}")


LEGS = [
    ("hunt_start", [], {}),
    ("hunt_agws", [to_the_agws_fight, look], {"flags": {152: 1}, "auto_battle": True}),
    ("hunt_colony", [to_the_colony, look], {"flags": {159: 1, 160: 1, 162: 1}, "auto_battle": True}),
    ("hunt_depart", [depart, look], {"scene": "cf1410", "flags": {164: 1}, "auto_battle": True}),
    ("hunt_cathedral", [into_the_cathedral, look], {"flags": {171: 1}, "auto_battle": True}),
    ("hunt_down", [down_the_lift], {"scene": "cf1440", "flags": {8013: 1}, "auto_battle": True}),
    ("hunt_bridge", [over_the_bridge], {"scene": "cf1450", "flags": {8020: 1}, "auto_battle": True}),
    # the plan's level for the boss (TRAINED) in runs of a few minutes, each from the save the one before left (its
    # last round's, keep_round, should nav stick on the way); one that finds the front line there already only saves.
    # seconds: a leg's own time limit where a test's 120 s are too short (main): a round across cf1440 takes 95 to 190
    *[(f"hunt_train{n}", [train], {"scene": "cf1450", "auto_battle": True, "seconds": 330}) for n in range(1, 17)],
    # (over 120 s twice in route_all's pass3: cf1460's fights on the way)
    ("hunt_center", [to_the_center, look], {"flags": {173: 1}, "auto_battle": True, "seconds": 200}),
    ("hunt_unlock", [to_the_hall], {"scene": "cf1490", "flags": {8014: 1}, "auto_battle": True}),
    # (116 s once, over 120 once in route_all's pass2: the ring's fights)
    ("hunt_lift", [to_cf1510, round_the_ring, to_the_door], {"scene": "cf1510", "flags": {8019: 1},
                                                             "auto_battle": True, "seconds": 200}),
    # (no look: its camp menu would close the part's save screen the leg ends on, and the story would go on unsaved)
    ("hunt_boss", [through_the_door], {"flags": {175: 1}, "auto_battle": True, "seconds": 200}),   # (three tries)
]


def main():
    global leg_shots
    os.makedirs(route.SHOTS, exist_ok=True)
    route.LEGS[:] = LEGS
    route.SLOW.clear()
    # the Cathedral Ship's Gnosis against a party of 12 to 15: the dice decide many a fight (the auto battle won about
    # two in three on 2026-12-25, and lost cf1510's third four times running once), and a player takes it again
    route.RETRIES = 6
    start = os.path.join(route.ROUTE, "hunt_start.xsgsave")
    if not os.path.exists(start):
        shutil.copy(CARD_SAVE, start)
    names = [n for n, _, _ in LEGS]
    args = sys.argv[1:]
    if not args:
        for n, steps, want in LEGS:
            print(f"{n:16} {' '.join(f.__name__ for f in steps):60} {want}")
        return
    todo = names[names.index(args[1]):] if args[0] == "--from" else args
    if "hunt_start" in todo:
        raise SystemExit("hunt_start is the card's save, not a leg to play")
    if len(todo) == 1:
        # the leg's own limit (its checks' seconds) for this run, unless one was given from outside
        seconds = LEGS[names.index(todo[0])][2].get("seconds")
        if seconds and not os.environ.get("XSG_TEST_SECONDS"):
            os.environ["XSG_TEST_SECONDS"] = str(seconds)
        leg_shots = os.path.join(route.SHOTS, todo[0])
        os.makedirs(leg_shots, exist_ok=True)
        route.play_leg(names.index(todo[0]))
        return
    for n in todo:   # a process each: each leg has its own time (120 s, or its checks' seconds)
        if subprocess.run([sys.executable, os.path.abspath(__file__), n]).returncode:
            raise SystemExit(f"the leg {n} failed")


if __name__ == "__main__":
    main()
