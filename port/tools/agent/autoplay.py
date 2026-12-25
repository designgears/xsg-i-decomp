"""Play through everything that needs no navigation, then hand back (talks to agentd.py).

    python3 autoplay.py [--max-frames N] [--shots DIR]

Handles: text windows (CIRCLE when one waits for a key), choice menus (the default, CIRCLE),
skippable cutscenes (a screenshot, then TRIANGLE held), battles (messages CIRCLE, commands
SQUARE).  Stops and prints the state when the field is idle (the player must be moved), or
after N frames.  Every scene change is logged with a screenshot in DIR.
"""
import argparse
import json
import os
import socket
import struct
import time

TC_SIZE = 0x5B0


class Ctl:
    def __init__(self, path="/srv/projects/xsg-i-decomp/.work/agent/ctl.sock"):
        s = socket.socket(socket.AF_UNIX)
        s.connect(path)
        self.f = s.makefile("rwb", buffering=0)

    def __call__(self, **c):
        self.f.write((json.dumps(c) + "\n").encode())
        r = json.loads(self.f.readline())
        if "err" in r:
            raise RuntimeError(r["err"])
        return r


def windows(ctl):
    """[(slot, flags, state, kind)] of the open text components (twsys_init.c tcomponent)."""
    out = []
    raw = bytes.fromhex(ctl(op="peek", addr="tcomponent", off=0, n=3 * TC_SIZE + 0x18)["hex"])   # one round trip
    for i in range(4):
        flags, state, kg = struct.unpack_from("<IHH", raw, i * TC_SIZE + 0x10)
        if flags & 0x10:
            out.append((i, flags, state, kg & 0xF))
    return out


def skip_events(ctl, on=True):
    """Story scripts' sleeps collapse to one tick ([debug] skip_events, kernel.c): events and
    dialogue run through without their pauses (flags are still set).  Off where timing matters."""
    ctl(op="poke", addr="xsg_skip_events", hex=("01000000" if on else "00000000"))


def can_move(ctl):
    a = ctl(op="state")["player"]
    b = None
    for lx, ly in ((128, 0), (128, 255), (0, 128), (255, 128)):
        b = ctl(op="step", lx=lx, ly=ly, n=8)["player"]
        if a and b and abs(a[0] - b[0]) + abs(a[2] - b[2]) > 0.01:
            return True
    return False


def unstick(ctl, tries=6):
    """The field does not move and no text window is open: a UMN screen (mail that arrived
    on the way, its dialogue) holds the controls.  Back out (CROSS), go through any dialogue
    (CIRCLE), back out again, until the player moves."""
    for _ in range(4):   # the mail reader: CIRCLE replies there, CROSS backs out
        if can_move(ctl):
            return True
        ctl(op="press", buttons="CROSS", hold=2, gap=40)
    for _ in range(tries):
        if can_move(ctl):
            return True
        ctl(op="press", buttons="CROSS", hold=2, gap=40)
        for _ in range(12):
            ctl(op="press", buttons="CIRCLE", hold=2, gap=15)
        ctl(op="press", buttons="CROSS", hold=2, gap=40)
    return can_move(ctl)


def run(ctl, max_frames=20000, shots=None, idle_stop=90, quiet=False):
    """Autoplay until the field needs moving; returns the last state.  shots: a folder for a picture at every scene change
    (None: none, each costs a moment)."""
    if shots:
        os.makedirs(shots, exist_ok=True)
    class A: pass
    a = A(); a.max_frames = max_frames; a.shots = shots; a.idle_stop = idle_stop
    return _loop(ctl, a, quiet)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--max-frames", type=int, default=20000)
    ap.add_argument("--shots", default="/srv/projects/xsg-i-decomp/.work/agent/shots")
    ap.add_argument("--idle-stop", type=int, default=90, help="field frames with nothing to do before handing back")
    a = ap.parse_args()
    os.makedirs(a.shots, exist_ok=True)
    st = _loop(Ctl(), a, False)


def fights_lost(ctl):
    """How many fights the party has lost (pm_fight.c xsg_fights_lost); None in a build without the count."""
    a = ctl(op="sym", name="xsg_fights_lost")["addr"]
    return int.from_bytes(bytes.fromhex(ctl(op="peek", addr=a, n=4)["hex"]), "little") if a else None


PM_CORE_CLOSE = 1   # pcmenu/pm.h: leave the menu
PM_SCREEN_CAMP = 1


def heal_after_fight(ctl):
    """After a fight, as a player does before walking on: the menu (TRIANGLE), the Ethers that heal while there is EP,
    then the items page's Heal (Med Kits) for whoever is still under 90 %, then Ether Packs for whoever is under half EP
    (fieldheal.py), back to the game.  The menu takes it only while open.  Only on the Linux and Windows game
    (winctl.Ctl), whose pm commands reach the menu."""
    g = getattr(ctl, "g", None)
    if g is None or not hasattr(g, "pm") or g.pm_screen():
        return
    for _ in range(3):
        g.press("TRIANGLE", 3, 20)
        if g.pm_screen() == PM_SCREEN_CAMP:
            break
    else:
        return
    import fieldheal
    log = lambda m: print(time.strftime("%H:%M:%S"), m, flush=True)
    # again after Ether Packs: with the Med Kits gone (the Cathedral Ship's run of fights) the EP they give back is
    # what heals, and cf1510's third fight was lost four times by a party that went in with it unspent
    for _ in range(3):
        fieldheal.ethers(g, log=log)
        code, msg = fieldheal.items(g)
        log(("healed: " if code == 0 else "no heal: ") + msg)
        if not fieldheal.ep(g, log=log):
            break
    g.pm(PM_CORE_CLOSE)
    for _ in range(60):
        if not g.pm_screen():
            break
        g.step(0, n=2)


def _loop(ctl, a, quiet):
    st = ctl(op="state")
    start = st["frame"]
    lost = fights_lost(ctl)
    last_scene = None
    idle = 0
    battle_tick = 0
    was_fight = False
    while st["frame"] - start < a.max_frames:
        if was_fight and st.get("mode") == 2:
            heal_after_fight(ctl)
        was_fight = st.get("mode") == 5 or (was_fight and st.get("mode") != 2)
        if st["scene"] != last_scene:
            last_scene = st["scene"]
            if a.shots:
                ctl(op="idle", n=20)
                ctl(op="shot", path=os.path.join(a.shots, f"{st['frame']:07d}_{st['scene']}_{st['map']}.png"))
            print(time.strftime("%H:%M:%S"), "scene", st["scene"], st["map"], "mode", st.get("mode"), flush=True)
        w = windows(ctl)
        mode = st.get("mode")
        import battle
        # the game's auto battle turns the fight's pages itself, and a press would switch it off
        by_itself = mode == 5 and (battle.auto_fight(ctl) or (0, 0))[0]
        waiting = [x for x in w if x[3] in (0, 3, 4) and x[2] in (8, 0x11)] if not by_itself else []
        menu = [x for x in w if x[3] == 1] if not by_itself else []
        if waiting:
            st = ctl(op="press", buttons="CIRCLE", hold=1, gap=2)
            idle = 0
        elif menu:
            print("menu at", st["frame"], st["scene"], "- default choice", flush=True)
            if a.shots:
                ctl(op="idle", n=10)
                ctl(op="shot", path=os.path.join(a.shots, f"{st['frame']:07d}_menu.png"))
            st = ctl(op="press", buttons="CIRCLE", hold=2, gap=10)
            idle = 0
        elif mode == 3:
            st = ctl(op="step", buttons="TRIANGLE", n=45)
            st = ctl(op="idle", n=10)
            idle = 0
        elif mode == 5:
            if lost is not None and fights_lost(ctl) != lost:
                # the defeat screen: its first choice fights again, and a fight the party cannot win (a Gnosis that
                # caught Shion in Mission 3) would come back for ever; the caller decides
                st["fight_lost"] = True
                print(time.strftime("%H:%M:%S"), "fight lost", flush=True)
                break
            battle_tick += 1
            try:
                battle.turn(ctl, battle_tick)
            except Exception:   # playerData not set up yet (battle intro)
                ctl(op="press", buttons="CIRCLE", hold=2, gap=8)
            st = ctl(op="state")
            idle = 0
        elif mode == 2 and not w:
            idle += 1
            st = ctl(op="idle", n=1)
            if idle >= a.idle_stop:
                break
        else:
            st = ctl(op="idle", n=2)
    p = os.path.join(a.shots, f"{st['frame']:07d}_handback.png") if a.shots else None
    if p:
        ctl(op="shot", path=p)
    if not quiet:
        print("HANDBACK", json.dumps(st), p, flush=True)
    return st


if __name__ == "__main__":
    main()
