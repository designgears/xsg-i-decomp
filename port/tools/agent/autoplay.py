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
    for i in range(4):
        b = bytes.fromhex(ctl(op="peek", addr="tcomponent", off=i * TC_SIZE + 0x10, n=8)["hex"])
        flags, state, kg = struct.unpack("<IHH", b)
        if flags & 0x10:
            out.append((i, flags, state, kg & 0xF))
    return out


def run(ctl, max_frames=20000, shots="/srv/projects/xsg-i-decomp/.work/agent/shots", idle_stop=90, quiet=False):
    """Autoplay until the field needs moving; returns the last state."""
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


def _loop(ctl, a, quiet):
    st = ctl(op="state")
    start = st["frame"]
    last_scene = None
    idle = 0
    battle_tick = 0
    while st["frame"] - start < a.max_frames:
        if st["scene"] != last_scene:
            last_scene = st["scene"]
            p = os.path.join(a.shots, f"{st['frame']:07d}_{st['scene']}_{st['map']}.png")
            ctl(op="idle", n=20)
            ctl(op="shot", path=p)
            print(time.strftime("%H:%M:%S"), "scene", st["scene"], st["map"], "mode", st.get("mode"), flush=True)
        w = windows(ctl)
        waiting = [x for x in w if x[3] in (0, 3, 4) and x[2] in (8, 0x11)]
        menu = [x for x in w if x[3] == 1]
        mode = st.get("mode")
        if waiting:
            st = ctl(op="press", buttons="CIRCLE", hold=2, gap=4)
            idle = 0
        elif menu:
            print("menu at", st["frame"], st["scene"], "- default choice", flush=True)
            ctl(op="idle", n=10)
            ctl(op="shot", path=os.path.join(a.shots, f"{st['frame']:07d}_menu.png"))
            st = ctl(op="press", buttons="CIRCLE", hold=2, gap=10)
            idle = 0
        elif mode == 3:
            st = ctl(op="step", buttons="TRIANGLE", n=45)
            st = ctl(op="idle", n=10)
            idle = 0
        elif mode == 5:
            battle_tick += 1
            # TRIANGLE: the far attack (the only one that reaches flying enemies), SQUARE the
            # near one, CIRCLE confirms messages
            st = ctl(op="press", buttons=("TRIANGLE", "SQUARE", "TRIANGLE", "CIRCLE")[battle_tick % 4], hold=2, gap=8)
            idle = 0
        elif mode == 2 and not w:
            idle += 1
            st = ctl(op="idle", n=1)
            if idle >= a.idle_stop:
                break
        else:
            st = ctl(op="idle", n=2)
    p = os.path.join(a.shots, f"{st['frame']:07d}_handback.png")
    ctl(op="shot", path=p)
    if not quiet:
        print("HANDBACK", json.dumps(st), p, flush=True)
    return st


if __name__ == "__main__":
    main()
