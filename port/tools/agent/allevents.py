"""Every story event of the disc, played one after the other (evNNNN, by a test jump out of a field scene): does each one
come to its end, with nothing in the log and a text where the game waits for a button?

    allevents.py NAME [ev1010 ...]      --slice I/N   every Nth, from the Ith     --native 0|1 (1)
                                        --skip P (0)  how many of them are skipped with the held button

Uses the player and its Watch (playthrough.py): .work/play/NAME has the findings and the sheets, events.jsonl a line for
each event: how long, how many pages and subtitles, where it led.  The party is the test jump's, not the story's, so
somebody may be missing in a scene.
"""
import argparse
import json
import os
import re
import struct
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import playthrough as P
from hudview import Hud

LONGEST = 12 * P.MINUTE


def number(scene): return int(scene[2:]) + (0x10000000 if scene[:2] == "ev" else 0)


def to_field(g, p, limit=9000):
    """Until she walks somewhere: a jump only starts from there."""
    end = g.frame + limit
    while g.frame < end:
        if g.mode() == P.FIELD and p.free():
            return True
        p.skip[g.scene] = True
        p.once() if g.mode() != P.FIELD or g.pm_screen() else g.step("CIRCLE", n=2) or g.step(0, n=20)
    return False


def one(g, p, w, scene):
    g.poke(g.addr("xsg_room_go_in"), struct.pack("<i", -1))
    g.poke(g.addr("xsg_room_go"), struct.pack("<i", number(scene)))
    rec = {"scene": scene}
    end = g.frame + 1500
    while g.scene != scene and g.frame < end:
        p.once() if g.pm_screen() else g.step(0, n=4)       # (some places open with the question to save)
    if g.scene != scene:
        return {**rec, "failed": f"never started: in {g.scene}, mode {g.mode()}"}
    f, t, texts, pages = g.frame, time.time(), set(), p.count["pages of text"]
    p.busy_since = None
    while g.scene == scene and g.frame - f < LONGEST and g.mode() != P.BATTLE:
        p.once()
        for s in P.texts(g.hud.read()):
            texts.add(s)
    rec.update(frames=g.frame - f, s=round(time.time() - t), lines=len(texts), pages=p.count["pages of text"] - pages, then=g.scene, mode=g.mode())
    if g.scene == scene and g.mode() != P.BATTLE:
        rec["failed"] = "did not end"
    return rec


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("name")
    ap.add_argument("scenes", nargs="*")
    ap.add_argument("--slice", default="0/1")
    ap.add_argument("--native", default="1")
    ap.add_argument("--skip", type=float, default=0)
    o = ap.parse_args()
    o.seed, o.news, o.start = 1, 1000, "events"
    w = P.Watch(o.name)
    w.every = 900
    out = os.path.join(w.dir, "events.jsonl")
    done = {json.loads(l)["scene"] for l in open(out)} if os.path.exists(out) else set()
    again = set()
    while run(o, w, out, done, again):
        pass
    w.sheet()


def run(o, w, out, done, again):
    """One game, until every scene is done (False) or it goes down (True)."""
    g = P.Game.start("events_" + o.name, display={"widescreen": "auto"}, renderer={"native": o.native},
                     game={"fps_limit": "uncapped", "movies": "0", "autosave": "0"},
                     debug={"jump": "cf9051", "skip_events": "jump", "give_all": "1", "fast_until": "99999999", "scene_list": "1",
                            "timeout": "36000", "ui_size": "1280x720", "sound_log": "1"})
    g.hud = Hud(g)
    w.attach(g)
    scene = "-"
    try:
        with g:
            g.enter_room(pad="")
            p = P.Player(g, w, o)
            if not o.scenes:
                have = re.findall(r"\[room\] exists (ev\d+)", open(g.log, encoding="utf-8", errors="replace").read())
                i, n = map(int, o.slice.split("/"))
                o.scenes = have[i::n]
                w.say(len(o.scenes), "events")
            for scene in o.scenes:
                if scene in done:
                    continue
                if not to_field(g, p):
                    raise RuntimeError(f"no way back to the field from {g.scene}, mode {g.mode()}")
                done.add(scene)
                rec = {"scene": scene, "failed": "the game went down"}
                try:
                    rec = one(g, p, w, scene)
                    if "never started" in rec.get("failed", "") and scene not in again:
                        again.add(scene)        # the story had gone on by itself: once more, from a new game
                        done.discard(scene)
                        raise RuntimeError(rec["failed"])
                finally:
                    if scene in done:
                        with open(out, "a") as f:
                            f.write(json.dumps(rec) + "\n")
                    w.say(json.dumps(rec))
                if g.mode() == P.BATTLE:
                    raise RuntimeError("in a fight")
        return False
    except (EOFError, ConnectionError, TimeoutError) as e:
        P.crashed(g, w, e)
    except (P.Stop, RuntimeError, MemoryError) as e:
        w.say("again:", type(e).__name__, str(e)[:160].replace("\n", " "))
    return True


if __name__ == "__main__":
    main()
