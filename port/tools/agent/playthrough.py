"""Plays the game by itself, on Windows and Linux, and writes down what is wrong on the way.

    playthrough.py NAME new                          New Game, the opening and on from there
    playthrough.py NAME CARD:N                       from the Nth save of a memory card folder (sorted by date)
    playthrough.py NAME scene:cf2450                 a test jump into a scene with everything owned
    playthrough.py NAME save:FILE.xsgsave            from a save of this port, such as an earlier session left
    playthrough.py NAME newplus:FILE.xsgsave         New Game+ from a clear data, everything kept
      --minutes M (20)   of game time     --seed S (1)     --skip P (0.5)   how many of the events are skipped
      --native 0|1 (1)   --ui modern|original     --pace 60|uncapped (uncapped)     --movies 0|1 (1)
      --news M (8)       it is stuck when nothing new happened for this long     --set SECTION.KEY=VALUE ...
      --via way1,way2,event0     what to use first, one after another
      --go ev3560        into that scene first, with what the save has
      --free             with the third-person camera, 120 pictures a second and pages that turn by themselves
      --strong           every battle helped from the start (full HP, weak enemies): to get to the end of the story

It reads what a player sees from the block the game publishes for the interface (hudview.py) and presses what a player
would: text, choices (each answer in turn), events (some played, some skipped, some paused), battles by the battle
display's own lists (attacks, techs, healing, boosts, A.G.W.S.), results, shops, save points, and now and then the menu,
with something changed in it.  A lost battle goes on from the load screen, with help from then on (Player.help).
Where to go (Player.target): what it has not tried yet in the part of the room she can walk about in (people, things to
examine, boxes, places the script watches, then the ways out), else the nearest place it knows where something is left,
by the doors, lifts and trains that led there before.  When the story has moved on everything is worth another try.
Where it cannot walk to it puts itself there and says so ("jumped").  What it cannot do: hide from the Gnosis (cf0321,
cf0411), the minigames, riddles that want one certain thing done.

Under .work/play/NAME: play.log what it did, found.jsonl what was wrong, with the frame and the scene, presses.txt every
press (and poke) since the start, gaps.jsonl every step that took over a quarter of a second longer than it should, sheets
of small pictures.  What it looks for (Watch): crashes, hangs, errors in the log, texts that are missing or damaged or do
not go on by themselves (text_auto), parts of the interface that stay or are missing, gaps, memory; the third-person
camera too near, or looking at nothing.
"""
import argparse
import collections
import json
import math
import os
import random
import re
import shutil
import struct
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import nav
import procstat
import sneak
import hudview
from hudview import Hud, plain
from winctl import Ctl, place
from wingame import ROOT, RUNS, WIN, WinGame
from xsgagent import mask_of

WORK = os.path.join(ROOT, ".work", "play")
CAMP, SHOP, SAVE, LOAD, MAIL, NEWGAME = 1, 2, 3, 4, 5, 8
FIELD, EVENT, BATTLE = 2, 3, 5
MINUTE = 3600                                   # vblanks
BUSY = 0x1000 | 0x8000 | 0x400                  # GameLoopState.flags: a talk, the pad is not hers, caught
EXIT = 0x703E                                   # the map unit of the simulator's EXIT sign: CIRCLE leads out
BAD_LOG = re.compile(r"\[fatal\]|\[hang\]|assert|\bfailed\b|\berror\b|cannot|could not|corrupt|overflow|out of memory|"
                     r"no such|not found|unknown|refused|invalid|\bBAD\b|abort|exception|not on the disc", re.I)
GOOD_LOG = re.compile(r"\[pm\] vblank|0 errors|\[settings\]|\[agent\]|validation|no error|\[room\]|NOT FOUND|deferred effect|raws; refused|"
                      r"not rewritable|Unknown video format|no composite|"
                      r"error -(19|18|33)|function error : -(19|18|33)")       # sounds the disc has not, banks that do not fit: as on the PS2


class Stop(Exception):
    pass


# ---- what is wrong -------------------------------------------------------------------------------------------------
class Watch:
    def __init__(self, name):
        self.dir = os.path.join(WORK, name)
        os.makedirs(self.dir, exist_ok=True)
        self.log = open(os.path.join(self.dir, "play.log"), "a", encoding="utf-8", buffering=1)
        self.found = open(os.path.join(self.dir, "found.jsonl"), "a", encoding="utf-8", buffering=1)
        self.seen = collections.Counter()
        self.pics, self.nsheet = [], len([f for f in os.listdir(self.dir) if f.startswith("sheet")])
        self.g = None
        self.off = 0

    def attach(self, g):
        self.g, self.off = g, 0
        g.watch = self
        self.next_shot = self.next_look = self.next_mem = g.frame
        self.mem = []
        self.child = self.cpu = None
        self.gaps = open(os.path.join(self.dir, "gaps.jsonl"), "a", buffering=1)
        self.moved = g.frame                    # when the scene or the mode changed last
        self.was = None
        self.presses = open(os.path.join(self.dir, "presses.txt"), "w", buffering=1 << 16)
        self.scene_at = g.frame
        self.scene = None
        self.no_hud = self.off_field = self.both = 0

    def say(self, *a):
        g = self.g
        line = f"{time.strftime('%H:%M:%S')} {g.frame if g else 0:7d} {g.scene if g else '-':6s} " + " ".join(str(x) for x in a)
        self.log.write(line + "\n")
        print(line, flush=True)

    def wrong(self, what, text, shot=True, limit=3, per=None):
        """A finding; the same one a few times only.  per: what makes it the same one, else the text"""
        g = self.g
        key = what + "|" + (per or re.sub(r"\d+", "#", text)[:80])
        self.seen[key] += 1
        if self.seen[key] > limit:
            return
        rec = {"what": what, "text": text, "frame": g.frame, "scene": g.scene, "map": g.map}
        self.say("WRONG", what, text)
        if shot:
            try:
                rec["shot"] = self.picture(f"{what}", keep=f"wrong_{len(self.seen):03d}_{re.sub(r'[^a-z]+', '_', what.lower())}")
            except (RuntimeError, OSError, EOFError):
                pass
        self.found.write(json.dumps(rec) + "\n")

    inside = False

    def tick(self, seconds, frames):
        """After every step of the game."""
        g = self.g
        if self.inside:
            return
        self.inside = True
        try:
            if g.scene != self.scene:
                self.scene, self.scene_at = g.scene, g.frame
            self.gap(seconds - (frames / 60 if self.paced else 0), frames)
            if g.frame >= self.next_look:
                self.next_look = g.frame + 60
                self.logs()
                self.shown()
            if g.frame >= self.next_mem:
                self.next_mem = g.frame + MINUTE
                self.memory()
        finally:
            self.inside = False
        if g.frame >= self.next_shot:
            self.next_shot = g.frame + self.every
            self.inside = True
            try:
                self.picture("")
            finally:
                self.inside = False

    every = 1500
    paced = False

    def gap(self, late, frames):
        """A step that took longer than it should: what did it, the disc, one of the two processes, or neither (another
        program, or a wait)?"""
        g = self.g
        try:
            cpu = procstat.cpu(g.proc.pid), procstat.cpu(self.child) if self.child else 0
        except OSError:
            return
        cpu += procstat.machine()
        was, self.cpu = self.cpu, cpu
        mode, off = g.mode(), self.off
        if (g.scene, mode) != self.was:
            self.was, self.moved = (g.scene, mode), g.frame
        if late <= 0.25 or not was:
            return
        self.logs()
        with open(g.log, "rb") as f:
            f.seek(off)
            text = f.read(self.off - off)
        rec = {"frame": g.frame, "scene": g.scene, "mode": mode, "late": round(late, 2), "frames": frames, "since": g.frame - self.moved,
               "cpu": round(cpu[0] - was[0], 2), "gpu": round(cpu[1] - was[1], 2), "disc": len(re.findall(rb"\[disc\]|\[file\]", text)),
               "movie": g.u32("xsg_mpeg_active"), "screen": g.pm_screen(), "at": time.strftime("%H:%M:%S"),
               "machine": round((cpu[2] - was[2]) / max(0.001, cpu[3] - was[3]), 2)}       # (its share that was busy)
        self.gaps.write(json.dumps(rec) + "\n")
        if late > 3 and not rec["disc"]:
            self.wrong("it stood still", f"{late:.1f} s at frame {g.frame}: {rec}")

    def logs(self):
        try:
            with open(self.g.log, "rb") as f:
                f.seek(self.off)
                raw = f.read()
        except OSError:
            return
        end = raw.rfind(b"\n") + 1
        self.off += end
        for line in raw[:end].decode("utf-8", "replace").splitlines():
            if BAD_LOG.search(line) and not GOOD_LOG.search(line):
                self.wrong("log", line.strip()[:300], shot=False)

    def shown(self):
        """What the interface shows, against what the game is doing"""
        g = self.g
        see = g.hud.read()
        mode = g.mode()
        if "battle" in see and mode != BATTLE:
            self.off_field += 1
            if self.off_field == 4:
                self.wrong("battle display left over", f"mode {mode}")
        else:
            self.off_field = 0
        if mode == BATTLE and not see and not g.pm_screen():
            self.no_hud += 1
            if self.no_hud == 25:
                self.wrong("nothing on the screen in a battle", "for 25 seconds")
        else:
            self.no_hud = 0
        for u in see.get("battle", {}).get("party", []) + see.get("battle", {}).get("enemy", []):
            if u["key"] and not u["name"].strip():
                self.wrong("somebody without a name", f"{'enemy' if u['enemy'] else 'member'} {u['id']}", limit=1)
        both = bool(see.get("battle", {}).get("menu") and see["battle"].get("list"))
        if both and self.both:
            self.wrong("two lists at once", "the battle menu and its list")
        self.both = both
        if see.get("text", {}).get("choice", {}).get("on"):
            c = see["text"]["choice"]
            if not c["n"] or not all(s.strip() for s in c["item"][:c["n"]]):
                self.wrong("a choice without text", str(c["item"][:c["n"]]))
            if see.get("battle", {}).get("menu"):
                self.wrong("two cursors", "a choice over the battle menu")
        # a window of the game's that waits for a button, and nothing of it on the screen
        raw = g.peek(g.addr("tcomponent"), 4 * 0x5B0)
        waits = [i for i in range(4) for f, s, k in [struct.unpack_from("<IHH", raw, i * 0x5B0 + 0x10)]
                 if f & 0x10 and k & 15 in (0, 1, 3, 4) and s in (8, 0x11)]
        if waits and "text" not in see and not g.pm_screen():
            self.blank = getattr(self, "blank", 0) + 1
            if self.blank == 5:
                self.wrong("a window that waits, and no text", f"components {waits}")
        else:
            self.blank = 0
        for s in texts(see):
            # (pm_text writes "?" for a character it does not know)
            if "\ufffd" in s or re.search(r"[\x00-\x08\x0b-\x1f]|\?\?\?\?|%[ds]|[A-Za-z]\?[A-Za-z]", s):
                self.wrong("damaged text", repr(s), limit=1)

    def memory(self):
        g = self.g
        try:
            if self.child is None:
                self.child = procstat.child(g.proc.pid, "xsg-gpu.exe")
            a, b = procstat.memory(g.proc.pid), procstat.memory(self.child)
        except (OSError, IndexError):
            return
        self.mem.append((g.frame, *(round(v) for v in a + b)))
        with open(os.path.join(self.dir, "memory.txt"), "a") as f:
            f.write("%d %s game %d private %d gpu %d private %d\n" % (g.frame, g.scene, *(round(v) for v in a + b)))

    def picture(self, caption, keep=None):
        try:
            from PIL import Image, ImageDraw
        except ImportError:     # (the Mac's Python: the pictures to keep, no sheets)
            Image = None
        g = self.g
        p = os.path.join(self.dir, "shot.png")
        was, self.inside = self.inside, True
        try:
            g.shot(p)
        finally:
            self.inside = was
        if Image is None:
            if keep:
                os.replace(p, os.path.join(self.dir, keep + ".png"))
            return keep and keep + ".png"
        im = Image.open(p).convert("RGB")
        if keep:
            im.save(os.path.join(self.dir, keep + ".png"))
        im = im.resize((480, round(480 * im.height / im.width)), Image.LANCZOS)
        d = ImageDraw.Draw(im)
        t = f"{g.frame} {g.scene} m{g.mode()} {caption}"
        d.rectangle((0, 0, 7 * len(t) + 6, 13), fill=(0, 0, 0))
        d.text((3, 1), t, fill=(255, 230, 0))
        self.pics.append(im)
        if len(self.pics) >= 20:
            self.sheet()
        return keep and keep + ".png"

    def sheet(self):
        from PIL import Image
        if not self.pics:
            return
        w, h = self.pics[0].size
        s = Image.new("RGB", (4 * w, (len(self.pics) + 3) // 4 * h))
        for i, im in enumerate(self.pics):
            s.paste(im, (i % 4 * w, i // 4 * h))
        s.save(os.path.join(self.dir, f"sheet{self.nsheet:03d}.jpg"), quality=88)
        self.say(f"sheet{self.nsheet:03d}")
        self.nsheet += 1
        self.pics = []


def texts(see):
    t = see.get("text", {})
    for w in t.get("win", []):
        if w["kind"]:
            yield w["name"]
            yield from w["line"][:w["n"]]
    c = t.get("choice", {})
    if c.get("on"):
        yield from c["query"][:c["nquery"]]
        yield from c["item"][:c["n"]]
    m = see.get("message", {})
    if m:
        yield m["title"]
        yield m["text"]
    b = see.get("battle", {})
    if b:
        yield b["help"]
        yield from (e["name"] for e in b["entry"][:b["list_n"]])
        yield from (u["name"] for u in b["party"] + b["enemy"] if u["key"])
        yield from (v["name"] for v in b["move"][:max(0, b["moves"])])


# ---- the game, watched -----------------------------------------------------------------------------------------------
class Game(WinGame):
    watch = None

    def step(self, buttons=0, lx=128, ly=128, rx=128, ry=128, n=1):
        while self.watch and n > 8:         # (Watch.gap: a long step would add up what is a little slow all the time)
            self.step(buttons, lx, ly, rx, ry, 8)
            n -= 8
        t, f = time.perf_counter(), self.frame
        super().step(buttons, lx, ly, rx, ry, n)
        w = self.watch
        if w:
            w.presses.write(f"{f} {mask_of(buttons):x} {lx} {ly} {n}" + (f" {rx} {ry}" if (rx, ry) != (128, 128) else "") + "\n")
            w.tick(time.perf_counter() - t, self.frame - f)

    def poke(self, addr, data):
        if self.watch:
            self.watch.presses.write(f"{self.frame} poke {addr:x} {data.hex()}\n")
        super().poke(addr, data)

    def ui(self, *names, gap=6):
        for n in names:
            if self.watch:
                self.watch.presses.write(f"{self.frame} ui {n}\n")
            super().ui(n, gap=gap)

    def notice(self):
        """(count, code, text) of the interface's last notice (PmCore)"""
        base = self.u32("xsg_pm_shared")
        if not base:
            return 0, 0, ""
        b = self.peek(base + self.CMD + self.RING * (self.CMD_SIZE + self.REP_SIZE) + 16, 8 + 256)
        n, code = struct.unpack_from("<Ii", b)
        return n, code, b[8:].split(b"\0")[0].decode("utf-8", "replace")


# ---- the player ------------------------------------------------------------------------------------------------------
class Player:
    def __init__(self, g, watch, opt):
        self.g, self.w, self.o = g, watch, opt
        self.c = Ctl(g)
        self.rng = random.Random(opt.seed)
        self.ever = collections.Counter()           # (scene, what) -> how often it was used
        self.tried = collections.Counter()          # ... since the story moved on
        self.failed = collections.Counter()         # ... could not be reached
        self.cut = collections.Counter()            # ... something came in between
        # a place is a part of a room: (scene, Floor.name)
        self.known = collections.defaultdict(dict)  # place -> {what: kind}
        self.links = collections.defaultdict(dict)  # place -> {(what, what was answered on the way): the place it led to}
        self.astray = collections.Counter()         # (place, link) -> how often it did not
        self.used = None                            # (place, what, how many scenes before): led where?
        self.using, self.said, self.follow, self.via = None, [], {}, None
        self.picked = collections.Counter()         # the answers of menus, by their words
        self.more = set()                           # (scene, what): a menu with answers nobody has heard yet
        self.switch = {}                            # scene -> (what, the answers) that changed something in the room
        self.rounds, self.stood = 0, None
        self.rooms = collections.Counter()
        self.scenes, self.answers = [], collections.Counter()
        self.news_at, self.flags = g.frame, set()
        self.count = collections.Counter()          # for the report
        self.notices = g.notice()[0]
        self.skip = {}
        self.turn, self.turn_at, self.battle_at = None, 0, 0
        self.helped, self.lost, self.quick, self.turns_at = 2 if getattr(opt, "strong", False) else 0, 0, False, 0
        self.menu_at = g.frame + 6 * MINUTE
        self.floors = {}
        self.blocked = collections.defaultdict(list)
        self.busy_since = None
        self.mode_was = self.film = self.pause_at = None
        self.auto = getattr(opt, "free", False)
        self.page_key, self.page_at, self.page_press = None, 0, False
        self.eye = random.Random(opt.seed + 1)      # (its own: the way through the rooms stays the same with and without the camera)
        self.look_until, self.looks, self.probe_at, self.near_since = 0, None, 0, None
        self.first = [n for n in getattr(opt, "via", "").split(",") if n]

    def say(self, *a): self.w.say(*a)

    def news(self, what):
        self.news_at = self.g.frame
        self.say("new:", what)

    # ---- one thing at a time ------------------------------------------------------------------------------------
    def play(self, minutes):
        g = self.g
        end = g.frame + int(minutes * MINUTE)
        look = 0
        while g.frame < end:
            if g.frame - self.news_at > self.o.news * MINUTE:
                return "stuck"
            if g.scene != (self.scenes or [None])[-1]:
                self.scenes.append(g.scene)
                self.rooms[g.scene] += 1
                if self.rooms[g.scene] == 1:
                    self.news(f"scene {g.scene} {g.map}")
            if g.frame >= look:
                look = g.frame + 600
                self.story()
            self.told()
            try:
                self.once()
            except MemoryError as e:        # a record of a room that is just going away
                self.gone = getattr(self, "gone", 0) + 1
                self.say(e)
                if self.gone > 20:
                    raise
                g.step(0, n=20)
        return "time"

    def told(self):
        n, code, text = self.g.notice()
        if n != self.notices:
            self.notices = n
            self.count["notice: " + re.sub(r"\d+", "#", text)] += 1
            self.say("notice", code, text)
            if code:
                self.w.wrong("refused", text)

    def story(self):
        """New story flags are news."""
        raw = self.c.raw("SaveData", 0x74 + 0x2000)[0x74:]
        was = getattr(self, "flag_bytes", None)
        self.flag_bytes = raw
        if was is None or was == raw:
            return
        new = [i * 8 + b for i, (x, y) in enumerate(zip(was, raw)) if x != y for b in range(8) if (y & ~x) >> b & 1]
        new = [f for f in new if f not in self.flags]
        if new:
            self.flags.update(new)
            self.news(f"flags {new[:12]}")
            if min(new) < 1000:                     # the story's own (the others are switches, mail, small talk)
                self.anew()

    def once(self):
        g = self.g
        see, mode, screen = g.hud.read(), g.mode(), g.pm_screen()
        if mode != self.mode_was:
            if self.mode_was == BATTLE:         # (a fight is no standstill)
                self.news_at += g.frame - self.battle_at
            if mode == BATTLE:
                self.battle_at, self.turn = g.frame, None
                self.count["battles"] += 1
                self.battle_name, self.turns_at = None, self.count["turns"]
            self.mode_was, self.busy_since = mode, None
        if screen:
            return self.screen(screen)
        if "title" in see:
            return self.title(see["title"])
        if "pause" in see:
            self.say("pause card")
            return g.press("START", 3, 20)
        if "result" in see:
            return self.result()
        if g.u32("xsg_mpeg_active"):
            return self.movie()
        self.film = None
        t = see.get("text", {})
        if t.get("choice", {}).get("on"):
            return self.choice(t["choice"])
        if any(w["wait"] and w["kind"] for w in t.get("win", [])):
            self.busy_since = None
            return self.page([s for w in t["win"] if w["kind"] for s in w["line"][:w["n"]]], t.get("turn", 0))
        if "message" not in see:
            self.page_key = None
        if mode == BATTLE:
            return self.battle(see)
        if mode == FIELD and self.free():
            self.busy_since = None
            return self.field()
        if mode == EVENT or "text" in see:
            return self.event(see)
        self.wait()

    def page(self, lines, turn):
        """A page waits for the button.  With text_auto it goes on by itself (hud.c turn): mostly she lets it."""
        g = self.g
        if lines != self.page_key:
            self.page_key, self.page_at = lines, g.frame
            self.page_press = not self.auto or self.rng.random() < 0.15
            self.count["pages of text"] += 1
        if self.page_press:
            return g.press("CIRCLE", 2, 4)
        if g.frame - self.page_at > 45 + 3 * sum(map(len, lines)) + 300:
            self.w.wrong("a page that does not go on by itself", f"{lines} turn {turn}")
            self.page_press = True
        g.step(0, n=6)

    def wait(self):
        """The game is at something: a room comes up, somebody walks where the script wants her."""
        g = self.g
        if self.busy_since is None:
            self.busy_since = g.frame
        g.step(0, n=4)
        long = g.frame - self.busy_since
        if long > 3600:
            self.busy_since = g.frame
            self.w.wrong("nothing goes on", f"mode {g.mode()} flags {g.u32('GameLoopState', 0x10):#x}, a minute without text, walking or a screen")
            for b in ("CIRCLE", "CROSS", "START", "START"):
                g.press(b, 3, 40)

    def free(self):
        """She walks where the pad says."""
        g = self.g
        return g.mode() == FIELD and g.player_pos() and not g.u32("GameLoopState", 0x10) & BUSY and not g.pm_screen()

    # ---- events -------------------------------------------------------------------------------------------------
    def event(self, see):
        g = self.g
        k = g.scene
        if k not in self.skip:
            self.skip[k] = self.rng.random() < self.o.skip
            self.count["events"] += 1
            self.pause_at = g.frame + self.rng.randint(200, 900) if self.rng.random() < 0.15 else None
            self.say("event", "skipped" if self.skip[k] else "played")
        if self.busy_since is None:
            self.busy_since = g.frame
        if self.skip[k] and g.frame - self.busy_since > 200:
            g.step("TRIANGLE", n=40)
            g.step(0, n=20)
        else:
            g.step(0, n=6)
        if self.pause_at and g.frame > self.pause_at and g.mode() == EVENT:
            self.pause_at = None
            g.press("START", 3, 30)
            see = g.hud.read()
            self.say("paused", sorted(see))
            if "pause" in see:
                self.w.picture("paused")
                g.press("START", 3, 30)
                if "pause" in g.hud.read():
                    self.w.wrong("the pause card stays", "after START")
            else:                           # it may stand still all the same
                self.w.wrong("no pause card", "after START in an event")
                g.press("START", 3, 30)
                if "pause" in g.hud.read():
                    g.press("START", 3, 30)
        # the events of one scene are one after the other: long ones have text or a new camera now and then
        if g.frame - self.busy_since > 12 * MINUTE:
            self.w.wrong("an event without an end", "12 minutes")
            self.busy_since = g.frame
            self.skip[k] = True

    def movie(self):
        g = self.g
        if self.film is None:
            self.film = self.rng.random() < self.o.skip
            self.count["movies"] += 1
            self.say("movie", "skipped" if self.film else "played")
            self.film_at = g.frame
        self.busy_since = None
        self.news_at = g.frame
        if self.film and g.frame - self.film_at > 200:
            g.step("TRIANGLE", n=40)
            g.step(0, n=20)
        else:
            g.step(0, n=12)
        if g.frame - self.film_at > 15 * MINUTE:
            self.w.wrong("a movie without an end", "15 minutes")
            self.film_at, self.film = g.frame, True

    def choice(self, c):
        g = self.g
        self.busy_since = None
        items = [plain(s) for s in c["item"][:c["n"]]]
        key = (g.scene, self.using, " ".join(c["query"][:c["nquery"]])[:60], tuple(items))
        self.w.picture("choice")
        away = re.compile(r"cancel|quit|never|nothing|leave|exit|back|stop|^no\b|not |n't ", re.I)
        # a menu with places in it is another one at each station: there the words count
        old = self.led(tuple(items))                # (the lift she has just come with asks again)
        no = [bool(away.search(x)) for x in items]
        # (of two answers the one that says no is worth a third of the times)
        often = lambda i: (i in old) + (self.picked[items[i]] if len(items) > 2 else self.answers[key + (i,)] // (1 if no[i] else 2))
        rank = lambda i: (often(i), no[i], (i - c["sel"]) % len(items))
        want = min(range(len(items)), key=rank) if items else 0
        want = self.follow.pop(tuple(items), want)
        self.answers[key + (want,)] += 1
        if items:
            self.picked[items[want]] += 1
            self.said.append((tuple(items), want))
            left = len(items) > 2 and any(not self.picked[x] and not n for x, n in zip(items, no))
            (self.more.add if left else self.more.discard)(self.using)
        if self.answers[key + (want,)] == 1:
            self.news_at = g.frame
        self.say("choice", items, "->", items[want] if items else "?", "|", " ".join(c["query"][:c["nquery"]]))
        self.count["choices"] += 1
        for _ in range(2 * len(items) + 2):
            see = g.hud.read().get("text", {}).get("choice", {})
            if not see.get("on"):
                return
            if see["sel"] == want:
                break
            g.press("DOWN" if want > see["sel"] else "UP", 2, 6)       # (it does not go round)
        else:
            self.w.wrong("the choice does not move", f"{items}: from {see['sel']} to {want}")
        for _ in range(8):                  # (while it opens, a third of a second, it takes no button)
            g.press("CIRCLE", 2, 16)
            see = g.hud.read().get("text", {}).get("choice", {})
            if not see.get("on") or see["id"] != c["id"]:
                return
        self.w.wrong("a choice that does not close", str(items))
        g.press("CROSS", 2, 20)

    # ---- screens ------------------------------------------------------------------------------------------------
    def leave(self, what, tries=14):
        g = self.g
        for _ in range(tries):
            if not g.pm_screen():
                break
            g.ui("back")
            g.step(0, n=10)
        else:
            self.w.wrong("a screen that does not close", f"{what} {g.pm_screen()}")
            g.pm(1)                         # PM_CORE_CLOSE
            g.step(0, n=20)
        g.step(0, n=20)

    def screen(self, s):
        g = self.g
        self.busy_since = None
        g.step(0, n=30)
        self.w.picture(f"screen {s}")
        self.count[f"screen {s}"] += 1
        if s == SAVE:
            n = self.saves()
            g.ui("ok")                      # "New save", where it opens
            g.step(0, n=60)
            now = self.saves()
            self.say("save screen:", n, "->", now, "saves", g.notice()[2])
            if now <= n:
                self.w.wrong("the save screen saved nothing", f"{n} saves before, {now} after")
            self.w.picture("saved")
            self.leave("save")
        elif s == LOAD:
            g.ui("ok")
            g.step(0, n=30)
            if g.pm_screen() == LOAD:
                self.w.wrong("the load screen loads nothing", "OK on its first row")
                self.leave("load")
        elif s == SHOP:
            self.shop()
        elif s == MAIL:
            for k in ("ok", "down", "alt"):
                g.ui(k)
                g.step(0, n=20)
            self.w.picture("mail")
            for again in range(4):
                if again or self.rng.random() < 0.3:    # an answer, and yes, send it (some mails want one before they let go)
                    for k in ("ok", "ok", "left", "ok"):
                        g.ui(k)
                        g.step(0, n=20)
                for _ in range(6):
                    if not g.pm_screen():
                        return
                    g.ui("back")
                    g.step(0, n=20)
            self.leave("mail", 6)
        elif s == CAMP:
            self.leave("menu")
        else:
            g.step(0, n=60)

    def saves(self):
        d = getattr(self.g, "saved", os.path.join(self.g.dir, "saves"))
        return len([f for f in os.listdir(d) if f.endswith(".xsgsave")]) if os.path.isdir(d) else 0

    def money(self): return struct.unpack("<q", self.g.peek(self.g.addr("moneyBox"), 8))[0]

    def shop(self):
        g = self.g
        a = self.money()
        g.ui(*["down"] * self.rng.randint(0, 3))
        g.ui("ok")
        g.step(0, n=16)
        self.w.picture("shop: how many")
        g.ui("ok")
        g.step(0, n=16)
        b = self.money()
        self.say("shop: money", a, "->", b)
        for _ in range(self.rng.randint(0, 3)):
            g.ui("nextsub")
            g.step(0, n=6)
        g.ui("next")
        g.step(0, n=16)
        self.w.picture("shop")
        self.leave("shop")

    def menu(self):
        """Open the menu, look at its pages, change something."""
        g = self.g
        self.menu_at = g.frame + int(self.rng.uniform(6, 14) * MINUTE)
        if not self.open_menu():
            return
        self.count["menu"] += 1
        what = self.rng.choice(["heal", "equip", "tech", "skill", "ether", "stats", "party", "save", "look"])
        self.say("menu:", what)
        press = {"heal": ["page=0", "alt2", "ok", "ok"], "equip": ["page=5", "down", "ok", "down", "ok"], "tech": ["page=3", "right", "ok"],
                 "skill": ["page=4", "alt2", "ok", "ok", "alt2", "right", "ok", "ok"], "ether": ["page=2", "alt2", "right", "ok", "ok", "alt2"],
                 "stats": ["page=5", "alt2", "ok", "ok"], "party": ["page=0", "right", "down", "ok", "right", "ok"], "save": ["page=11", "ok"],
                 "look": [f"page={i}" for i in range(13)]}[what]
        for k in press:
            g.ui(k)
            g.step(0, n=10)
            if what == "look":
                self.w.picture(f"menu {k}")
            if not g.pm_screen():
                self.w.wrong("the menu closed by itself", f"{what}: {k}")
                return
        self.w.picture(f"menu {what}")
        self.leave(f"menu {what}")
        self.told()

    def open_menu(self):
        g = self.g
        g.press("TRIANGLE", 3, 20)
        if g.pm_screen() != CAMP:
            g.step(0, n=30)
        if g.pm_screen() != CAMP:
            self.shut = getattr(self, "shut", 0) + 1
            self.say("the menu does not open")
            if self.shut == 8:
                self.w.wrong("the menu does not open", f"8 times while walking; flags {g.u32('GameLoopState', 0x10):#x}")
            return False
        self.shut = 0
        return True

    def title(self, t):
        g = self.g
        if t["over"]:
            self.lost += 1
            self.helped = min(2, self.helped + 1)
            self.count["lost"] += 1
            self.say("the game is lost", self.battle_name)
            g.step(0, n=60)
            self.w.picture("game over")
            if not t["have_save"]:
                raise Stop("lost, and no save")
            g.press("CIRCLE", 3, 60)
            if g.pm_screen() == LOAD:
                self.w.picture("load after a loss")
                g.ui("ok")
                g.step(0, n=30)
                g.until(lambda g: g.mode() == FIELD and self.free(), limit=3000, n=4)
                self.news_at = g.frame
                self.say("goes on in", g.scene)
                return
            g.step(0, n=30)
            return
        raise Stop("at the title")

    def result(self):
        g = self.g
        r = g.hud.read().get("result")
        if not getattr(self, "in_result", 0):
            self.in_result = g.frame
            g.step(0, n=60)
            self.w.picture("results")
            won = [f"{x['name']} {x['level']}{'+' + str(x['level_up']) if x['level_up'] else ''}" for x in (r or {}).get("gain", []) if x["id"]]
            self.say("won", self.battle_name, won, "money", (r or {}).get("money_gain"))
            self.count["won"] += 1
        g.press("CIRCLE", 2, 10)
        if "result" not in g.hud.read():
            g.step(0, n=20)
            if "result" not in g.hud.read():
                self.in_result = 0
                return
        if g.frame - self.in_result > 3600:
            self.w.wrong("the results do not close", "a minute of CIRCLE")
            self.in_result = g.frame

    # ---- battles ------------------------------------------------------------------------------------------------
    HEAL = re.compile(r"^(med kit|medica|rest)", re.I)
    REVIVE = re.compile(r"^(revive)", re.I)

    def battle(self, see):
        g = self.g
        self.busy_since = None
        m, b = see.get("message"), see.get("battle")
        if m and m["kind"] in (2, 3):
            if m["kind"] == 2 and m["wait"] and self.auto:
                return self.page([m["title"], m["text"]], m.get("turn", 0))
            return g.press("CIRCLE", 2, 8)
        if not b:
            if g.frame - self.battle_at > 40 * MINUTE:
                self.w.wrong("a battle without an end", "40 minutes")
                self.battle_at = g.frame
            return g.step(0, n=6)
        party = [u for u in b["party"] if u["key"]]
        foes = [u for u in b["enemy"] if u["key"] and not u["dead"]]
        if self.battle_name is None and foes:
            self.battle_name = "+".join(u["name"] for u in foes)
            self.say("battle:", self.battle_name, "party", [f"{u['name']} {u['hp']}/{u['hp_max']}" for u in party])
            if self.answers["battle " + self.battle_name] == 0:
                self.news("battle " + self.battle_name)
            self.answers["battle " + self.battle_name] += 1
            self.w.picture("battle")
            self.stand, self.stand_at = None, g.frame
        now = (tuple(u["hp"] for u in party), tuple(u["hp"] for u in b["enemy"]), b["turn"][0]["key"], b["menu"], b["list"], b["moves"], b["npressed"])
        if now != getattr(self, "stand", None):
            self.stand, self.stand_at = now, g.frame
        elif g.frame - self.stand_at > 2 * MINUTE:
            self.w.wrong("a battle stands still", f"two minutes: {now}")
            self.stand_at = g.frame
            for k in ("CROSS", "RIGHT", "CIRCLE"):
                g.press(k, 2, 20)
        me = next((u for u in party if u["key"] == b["turn"][0]["key"]), None)
        self.quick = self.answers["battle " + (self.battle_name or "")] > 1 or self.count["turns"] - self.turns_at > 25
        if self.helped or self.quick:
            self.help(b, party)
        if b["list"]:
            return self.pick(b, party)
        if b["menu"]:
            return self.command(b, party)
        if b["moves"] < 0 or not me:
            if self.rng.random() < 0.05:
                self.boost(b, party)
            return g.press("CIRCLE", 1, 5) if self.rng.random() < 0.1 else g.step(0, n=6)
        self.attack(b, party, foes, me)

    def help(self, b, party):
        """After a loss: full HP each turn, and after the next one weak enemies too, so that the story goes on.  Weak
        enemies as well where the same ones were beaten before, and after 25 turns: it is about what comes next."""
        g = self.g
        up = lambda u: g.u32(g.u32(u["key"] + 0x10) + 0x84)
        for u in party:
            if self.helped and 0 < u["hp"] < u["hp_max"] * 0.6:
                g.poke(up(u) + 0x34, struct.pack("<h", u["hp_max"]))
        if self.helped > 1 or self.quick:
            for u in b["enemy"]:
                if u["key"] and not u["dead"]:
                    a = up(u) + 0x34
                    if g.s16(a) > 60:
                        g.poke(a, struct.pack("<h", 60))

    def attack(self, b, party, foes, me):
        g = self.g
        turn = (me["key"], b["turn"][0]["boosted"], me["ap"] if b["npressed"] == 0 else None)
        if b["npressed"] == 0 and (self.turn is None or self.turn[0] != me["key"] or g.frame - self.turn_at > 900):
            self.turn, self.turn_at, self.plan, self.press_n, self.away = turn, g.frame, None, 0, 0
            self.count["turns"] += 1
            g.step(0, n=10)
            low = [u for u in party if not u["dead"] and u["hp"] < 0.45 * u["hp_max"]]
            dead = [u for u in party if u["dead"]]
            if dead and self.rng.random() < 0.8:
                self.plan = ("revive", party.index(dead[0]))
            elif low and self.rng.random() < 0.85:
                self.plan = ("heal", party.index(min(low, key=lambda u: u["hp"] / max(1, u["hp_max"]))))
            elif self.rng.random() < 0.06:
                self.plan = (self.rng.choice(["ether", "item", "board", "guard", "move"]), None)
            if self.rng.random() < 0.3:
                self.boost(b, party)
                return
            if self.plan:
                g.press("CROSS", 2, 16)     # the battle menu
                return
        self.press_n += 1
        if self.press_n > 40:
            self.say("ends the turn: nothing works", [(v["name"], v["can"], v["out_of_reach"]) for v in b["move"][:b["moves"]]])
            self.press_n = 0
            return g.press("CROSS", 2, 20)
        moves = [v for v in b["move"][:b["moves"]] if v["can"] and v["kind"] < 2]
        reach = [v for v in moves if not v["out_of_reach"]]
        if b["npressed"] == 0 and (not reach or b["aim"] and not b["aim_can"]):
            self.away += 1                  # somebody else, whom she can reach
            if self.away <= len(foes) + 1:
                return g.press("RIGHT", 2, 12)
            self.away = 0                   # nobody at all: another place, or the turn goes by
            self.plan = (self.rng.choice(["move", "guard"]), None)
            return g.press("CROSS", 2, 16)
        techs = [c for c in b["combo"][:b["ncombo"]] if c["ap"] <= me["ap"]]
        name = lambda gl: {0xE001: "CIRCLE", 0xE002: "CROSS", 0xE003: "SQUARE", 0xE004: "TRIANGLE"}[gl]
        if b["npressed"] == 0 and techs and self.rng.random() < 0.8:
            t = self.rng.choice(techs)
            self.say("tech", t["name"], [name(x) for x in t["glyph"][:t["n"]]], "ap", me["ap"])
            self.count["techs"] += 1
            for x in t["glyph"][:t["n"]]:
                g.press(name(x), 2, 14)
            return
        if b["npressed"] and me["ap"] < 6 and self.rng.random() < 0.3:
            return g.press("CROSS", 2, 16)  # keeps the points for a tech
        use = reach or moves
        if not use:
            return g.press("CROSS", 2, 16)
        g.press(name(self.rng.choice(use)["glyph"]), 2, 12)

    def boost(self, b, party):
        g = self.g
        for i, u in enumerate(party[:3]):
            if u["can_boost"] and u["key"] != b["turn"][0]["key"]:
                g.step("R1", n=4)
                shown = g.hud.read().get("battle", {}).get("boosting")
                g.step("R1+" + ("SQUARE", "TRIANGLE", "CIRCLE")[i], n=3)
                g.step(0, n=6)
                after = g.hud.read().get("battle", {})
                took = any(t["boosted"] and t["key"] == u["key"] for t in after.get("turn", [])[:after.get("nturn", 0)])
                self.count["boosts" if took else "boosts not taken"] += 1
                if not shown:
                    self.count["boost display not up"] += 1
                return

    def command(self, b, party):
        g = self.g
        const = g.hud.h.const
        want = self.plan[0] if getattr(self, "plan", None) else None
        rows = [(r["label"], r["can"]) for r in b["menu_row"]]
        label = {"heal": (const["HUD_CMD_ITEM"], const["HUD_CMD_ETHER"]), "revive": (const["HUD_CMD_ITEM"], const["HUD_CMD_ETHER"]),
                 "ether": (const["HUD_CMD_ETHER"],), "item": (const["HUD_CMD_ITEM"],), "board": (const["HUD_CMD_BOARD"], const["HUD_CMD_LEAVE"]),
                 "guard": (const["HUD_CMD_GUARD"],), "move": (const["HUD_CMD_MOVE"],)}.get(want, ())
        label = [x for x in label if x not in getattr(self, "not_row", ())]
        row = next((i for x in label for i, (l, can) in enumerate(rows) if l == x and can), None)
        if row is None:
            self.plan, self.not_row = None, ()
            return g.press("CROSS", 2, 16)
        if b["menu_sel"] != row:
            return g.press("DOWN", 2, 6)
        self.row = rows[row][0]
        self.count["command " + next(k for k, v in const.items() if k.startswith("HUD_CMD") and v == self.row)[8:].lower()] += 1
        g.press("CIRCLE", 2, 20)
        if self.row in (const["HUD_CMD_BOARD"], const["HUD_CMD_LEAVE"], const["HUD_CMD_MOVE"]):
            self.say("battle command", want)
            g.press("CIRCLE", 2, 30)        # the place
            self.plan = None
        elif self.row == const["HUD_CMD_GUARD"]:
            self.plan = None

    def pick(self, b, party):
        g = self.g
        names = [(e["name"], e["can"]) for e in b["entry"][:b["list_n"]]]
        want = self.plan[0] if self.plan else None
        ok = [i for i, (n, can) in enumerate(names) if can]
        hit = [i for i in ok if (self.REVIVE if want == "revive" else self.HEAL).search(names[i][0])] if want in ("heal", "revive") else ok
        if not hit:
            self.not_row = getattr(self, "not_row", ()) + (self.row,)
            g.press("CROSS", 2, 16)         # back to the menu, for the other list
            return
        i = hit[0] if want in ("heal", "revive") else self.rng.choice(hit)
        if getattr(self, "pick_i", None) is not None and self.pick_i in hit:
            i = self.pick_i
        self.pick_i = i
        cols = max(1, b["list_cols"])
        sel = b["list_sel"]
        if sel != i:
            self.pick_n = getattr(self, "pick_n", 0) + 1
            if self.pick_n > 60:
                self.w.wrong("the battle list does not move", f"{sel} to {i} of {len(names)}")
                self.pick_n, self.plan = 0, None
                return g.press("CROSS", 2, 16)
            if sel // cols != i // cols:
                return g.press("DOWN" if i // cols > sel // cols else "UP", 2, 4)
            return g.press("RIGHT" if i > sel else "LEFT", 2, 4)
        self.pick_n, self.pick_i = 0, None
        self.say("uses", names[i][0], "for", want, party[self.plan[1]]["name"] if self.plan and self.plan[1] is not None else "")
        self.count["ether or items used"] += 1
        g.press("CIRCLE", 2, 24)
        # whom?  the cursor names a unit; step until it is the one
        to = party[self.plan[1]]["key"] if self.plan and self.plan[1] is not None else None
        for _ in range(8):
            now = g.hud.read().get("battle", {})
            if not now or to is None or now.get("aim") == to or not now.get("aim"):
                break
            g.press("RIGHT", 2, 8)
        if self.rng.random() < 0.2:
            self.w.picture("whom")
        g.press("CIRCLE", 2, 30)
        self.plan, self.not_row = None, ()

    # ---- walking ------------------------------------------------------------------------------------------------
    def field(self):
        g = self.g
        if g.frame > self.menu_at:
            return self.menu()
        self.heal_party()
        self.settle()
        if not self.free():
            return
        self.arrived()
        t = self.target()
        if t is None:
            self.count["rooms with nothing left"] += 1
            self.say("nothing to do here")
            for b in ("CIRCLE", "CROSS"):
                g.press(b, 2, 20)
            self.wander(400)
            return
        kind, name, p = t
        key, sc = (g.scene, name), g.scene
        self.using, self.said = key, []
        self.used = (self.place(), name, len(self.scenes))
        ok = self.reach(kind, p)
        self.say("to", kind, name, "" if ok else "- something came in between" if ok is None else "- does not get there", self.via and "on the way" or "")
        if ok is None and not self.gone_in(kind, p, sc):
            self.cut[key] += 1                      # something else came in between
            if self.via:
                self.astray[self.via] += 1
            self.using = self.used = self.via = None
            ev = self.event_here()
            if ev:                                  # the train takes her before she has talked to it
                self.using, self.used = (sc, ev), (self.place(), ev, len(self.scenes))
                self.ever[self.using] += 1
                self.tried[self.using] += 1
                self.more.discard(self.using)
            if self.cut[key] <= (1 if ev else 3):
                return
        elif ok is False:
            self.failed[key] += 1 if kind != "break" else 2
            if self.failed[key] < 2 or not self.may_jump(kind, name) or not self.free():
                self.using = self.used = self.via = None
                return
            self.stood = sc, g.player_pos()
            self.jump(kind, name, p)
            self.used = (self.place(), name, len(self.scenes))
        self.tried[key] += 1
        self.ever[key] += 1
        self.more.discard(key)
        if self.free() and g.scene == sc:
            self.use(kind, name, p)
        g.step(0, n=6)

    def gone_in(self, kind, p, scene):
        """It was the thing itself that came in between: the way out takes her, the event under her feet begins."""
        g = self.g
        me = g.player_pos()
        if g.scene != scene or not me or kind == "way" and g.u32("GameLoopState", 0x10) & 0x400:
            return True
        return kind != "way" and self.gap(kind, p, me) <= 0

    def gap(self, kind, p, me):
        """How far she is from where it can begin"""
        d = math.hypot(me[0] - p["x"], me[2] - p["z"])
        if "type" not in p:
            return d - self.tol(kind, p) - 1
        if p["type"] < 3:                           # a line: she faces it, or steps over it
            return nav._to_edge((me[0], me[2]), p["a"], p["b"]) - 1.3
        return d - p["r"] * 1.5

    def event_here(self):
        """The script's place she stands at, when something of it has begun"""
        me = self.g.player_pos()
        at = me and "text" in self.g.hud.read() and min(((self.gap(k, p, me), n) for k, n, p in self.targets() if "type" in p), default=None)
        return at[1] if at and at[0] <= 0 else None

    def settle(self):
        """The room's script has not begun yet, or a lift is still on its way with her."""
        g, was, at = self.g, None, self.w.scene_at
        while self.free() and (g.frame < at + 40 or g.frame < at + 240 and self.on_lift()):
            g.step(0, n=4)
        for _ in range(60):
            now = nav.lift_heights(self.c)
            if now == was or not self.free():
                break
            was = now
            g.step(0, n=4)
        stood, self.stood = self.stood, None
        if stood and self.free() and g.scene == stood[0]:   # where she had put herself (jump) is no place to go on from
            place(g, *stood[1])
            g.step(0, n=6)

    def on_lift(self):
        f, me = nav.floor_of(self.mesh()), self.g.player_pos()
        at = me and f.near(me[0], me[2], me[1])
        return bool(at) and f.walk[at[1]][3] & 0xE000 == 0x4000

    def heal_party(self):
        """The menu's own "Heal party", when somebody is low"""
        g = self.g
        if g.frame < getattr(self, "healed_at", 0):
            return
        org = g.addr("orgData")
        ids = self.party()
        hp = [struct.unpack("<h", g.peek(org + (i - 1) * 0x180 + 0x34, 2))[0] / max(1, g.s16(org + (i - 1) * 0x180)) for i in ids]
        if not hp or min(hp) > 0.6:
            return
        self.healed_at = g.frame + 1500
        if not self.open_menu():
            return
        g.ui("page=0", "alt2")
        g.step(0, n=16)
        self.w.picture("heal party")
        g.ui("ok")
        g.step(0, n=16)
        now = [struct.unpack("<h", g.peek(org + (i - 1) * 0x180 + 0x34, 2))[0] / max(1, g.s16(org + (i - 1) * 0x180)) for i in ids]
        self.say("heal party", [round(x, 2) for x in hp], "->", [round(x, 2) for x in now])
        self.leave("menu, after healing")
        if min(now) < 0.5:                  # nothing left to heal with: some more, it is not about that
            box = g.addr("itmBox")
            g.poke(box, struct.pack("<H", 20))
            g.poke(box + 2 * 7, struct.pack("<H", 10))
            self.count["given items"] += 1

    def party(self):
        """The battle line: (id, row) x 3 (test_pm_chars.py)"""
        b = self.g.peek(self.g.addr("SaveData") + 0x10078 + 0x30, 12)
        return [i for i in (struct.unpack_from("<H", b, k * 4)[0] for k in range(3)) if 1 <= i <= 7]

    def mesh(self):
        """The floor of the room, with its lifts where they are now"""
        g = self.g
        head = g.u32("CurrentColiHead")
        key = (g.scene, g.map, head)
        if key not in self.floors:
            self.floors = {key: [nav.floor_mesh(self.c), None, None]}
        f = self.floors[key]
        now = nav.lift_heights(self.c)
        if now != f[1]:
            up = nav.with_lifts(f[0], now)
            f[1:] = now, up if f[2] is None or up != f[2] else f[2]
        return f[2]

    def part(self):
        """(the floor, the number of its part she stands on)"""
        f, me = nav.floor_of(self.mesh()), self.g.player_pos()
        at = me and f.near(me[0], me[2], me[1])
        return f, f.part[at[1]] if at else None

    def place(self):
        f, k = self.part()
        return self.g.scene, None if k is None else f.name(k)

    KIND = {"talk": 0, "touch": 0, "line": 0, "spot": 0, "walk over": 0, "save": 1, "shop": 1, "box": 1, "ladder": 2, "way": 2, "exit": 2, "break": 3}

    def targets(self):
        """What there is in this room: (kind, name, {x, y, z, ...})"""
        g, c = self.g, self.c
        out = []
        for k, v in nav.triggers(c).items():
            out.append(("way", f"way{k}", v))
        for s in nav.script_actors(c):
            if abs(s["x"]) < 90:
                out.append(("talk" if s["talk"] else "touch", f"actor{s['group']}", s))
        for u in nav.units(c):
            out.append(("box", f"unit{u['i']}", u))
        for u in nav.breakables(c):
            out.append(("exit", f"exit{u['i']}", u) if u["id"] == EXIT else ("break", f"break{u['i']}", u))
        ang = struct.unpack("<16f", g.peek(g.addr("LocaterAngle"), 64))
        for n, a, b in sneak.locators(c):
            typ = next((t for t in range(8) if ang[2 * t] < a[3] < ang[2 * t + 1]), 0)
            if not typ:
                continue
            r = math.dist(a[:3], b[:3])
            mid = {"x": (a[0] + b[0]) / 2, "y": (a[1] + b[1]) / 2, "z": (a[2] + b[2]) / 2, "a": a, "b": b, "type": typ, "r": r}
            if typ in (3, 4, 5, 6):
                mid.update(x=a[0], y=a[1], z=a[2])
            out.append(({1: "line", 2: "walk over", 3: "spot", 4: "spot", 5: "spot", 6: "walk over"}[typ], f"event{n}", mid))
        base = g.addr("MapUnit")
        for i in range(64):
            u = g.peek(base + i * nav.MAPUNIT_SIZE, 0x20)
            fl = struct.unpack_from("<I", u)[0]
            if not fl & 0x10000 or g.s16(base + i * nav.MAPUNIT_SIZE + 0xA4) == -1:
                continue
            x, y, z = struct.unpack_from("<3f", u, 0x10)
            if fl & 0x20000000:
                out.append(("save", f"save{i}", {"x": x, "y": y, "z": z}))
            elif fl & 0x40000000:
                out.append(("shop", f"shop{i}", {"x": x, "y": y, "z": z}))
        return out

    # how near she has to come for it
    TOL = {"way": 0.3, "touch": 0.3, "walk over": 0.3, "save": 0.45, "shop": 0.45, "spot": 0.6, "box": 1.0, "exit": 1.0, "break": 1.8, "talk": 0.95, "line": 0.7}

    def tol(self, kind, p):
        if kind == "box":
            return max(self.TOL[kind], p.get("reach", 0) + 0.7)
        return max(self.TOL[kind], p["r"] * 0.8) if kind == "spot" else self.TOL[kind]

    def within(self):
        """What there is in the part of the room she is in: {what: (kind, {x, y, z, ...}, how far)}"""
        f, k = self.part()
        me, out = self.g.player_pos(), {}
        if k is None or not me:
            return out
        for kind, name, p in self.targets():
            flat = name.startswith("event")         # the script's lines know no height
            at = f.near(p["x"], p["z"], me[1] if flat else p["y"], f.parts[k], self.tol(kind, p) + 0.3)
            if not at or not flat and abs(f.mid[at[1]][2] - p["y"]) > 2:
                continue
            if flat:
                p["y"], p["flat"] = f.mid[at[1]][2], True
            out[name] = kind, p, math.dist(me, (p["x"], p["y"], p["z"])) + abs(p["y"] - me[1]) * 5
        return out

    def arrived(self):
        """What she used last led to another place: that is how to get there, and mostly back again."""
        here = self.place()
        used, via, n = self.used, self.via, len(self.flags)
        self.story()
        if used and used[0] == here and self.said and len(self.flags) > n:
            self.switch[here[0]] = used[1], tuple(self.said)
        self.used, self.using, self.via, self.follow = None, None, None, {}
        if via and self.links[via[0]].get(via[1]) != here:
            self.astray[via] += 1
        if not used or used[0] == here:
            return
        there, name, n = used
        if any(x.startswith("ev") for x in self.scenes[n:]):
            return                                  # the story took her there
        new, said = here not in self.known, tuple(self.said)
        self.links[there][name, said] = here
        self.astray.pop((there, (name, said)), None)
        if not new:
            return
        self.say("place", *here, "by", name, "of", *there)
        around = sorted((d, n, kind) for n, (kind, _, d) in self.within().items())
        if there[0] == here[0]:                     # a lift: the same question at its other end
            back = [n for _, n, _ in around if n == name]
        elif said:                                  # the train she has come with: later
            back = [n for d, n, kind in around if n.startswith("event") and d < 5]
            self.more.update((here[0], n) for n in back)
        else:
            back = [n for d, n, kind in around if kind == "way" and d < 5][:1]
        for n in back:
            self.ever[(here[0], n)] += 1
            self.tried[(here[0], n)] += 1
        if back and (not said or there[0] == here[0]):
            self.links[here][back[0], said] = there

    def anew(self):
        """The story has moved on: people say something else, doors are open."""
        self.rounds = 0
        self.tried.clear()
        self.failed.clear()
        self.cut.clear()

    def led(self, items):
        """The answers to this question that took her from here to another place before"""
        me, links = self.g.player_pos(), self.used and self.links[self.used[0]]
        if not links or not me:
            return ()
        near = {n for _, n, p in self.targets() if math.hypot(me[0] - p["x"], me[2] - p["z"]) < 4}
        return {i for n, said in links if n in near for it, i in said if it == items}

    def fresh(self, scene, name, kind):
        """Never used, or a menu with answers nobody has heard"""
        return kind != "break" and (not self.ever[(scene, name)] or (scene, name) in self.more) and self.failed[(scene, name)] < 2

    def again(self, scene, name, kind): return kind not in ("save", "shop", "break") and not self.tried[(scene, name)] and self.failed[(scene, name)] < 2
    def crate(self, scene, name, kind): return kind == "break" and not self.ever[(scene, name)] and self.failed[(scene, name)] < 2

    def way_to(self, here, worth):
        """The first step to the nearest known place where something is worth it -> the link, or None"""
        seen, todo = {here}, [(here, None)]
        for at, first in todo:
            if first and any(worth(at[0], n, kind) for n, kind in self.known.get(at, {}).items()):
                return first
            for link, to in self.links[at].items():
                if to not in seen and self.failed[(at[0], link[0])] < 2 and self.astray[(at, link)] < 2:
                    seen.add(to)
                    todo.append((to, first or link))

    def may_jump(self, kind, name):
        """Not to a crate, not to what can be got at from another part of the room; and a way out has its door shut for a
        reason (what is behind it may have no way back): only when nothing else has helped."""
        scene, here = self.g.scene, self.place()
        return kind != "break" and (kind != "way" or self.rounds > 1) and not any(
            name in names for at, names in self.known.items() if at[0] == scene and at != here)

    def target(self):
        g = self.g
        here, around = self.place(), self.within()
        self.known[here] = {n: v[0] for n, v in around.items()}
        self.follow = {}
        if self.first and self.first[0] in around:
            n = self.first.pop(0)
            return around[n][0], n, around[n][1]
        sw = self.switch.get(g.scene)
        if sw and sw[0] in around and any(self.failed[(g.scene, n)] >= 2 for n in around):
            del self.switch[g.scene]                # it has shut the way: once more
            for n in around:
                self.failed[(g.scene, n)] = 0
            self.follow = dict(sw[1])
            return around[sw[0]][0], sw[0], around[sw[0]][1]
        for worth in (self.fresh, self.again, self.crate):
            rows = [(self.KIND[kind] + 9 * ((g.scene, n) in self.more), d, n) for n, (kind, p, d) in around.items() if worth(g.scene, n, kind)]
            if rows:
                n = min(rows)[2]
                return around[n][0], n, around[n][1]
            link = self.way_to(here, worth)
            if link and link[0] in around:
                self.follow, self.via = dict(link[1]), (here, link)
                return around[link[0]][0], link[0], around[link[0]][1]
            if link:
                self.astray[(here, link)] += 1
        # what nobody could walk to: beside it (jump), once
        for kind, name, p in self.targets():
            if not self.ever[(g.scene, name)] and self.may_jump(kind, name):
                self.failed[(g.scene, name)] += 1
                return kind, name, p
        if around:
            self.say("everything has been tried: once more")
            n = self.rounds + 1
            self.anew()
            self.rounds = n
            self.astray.clear()
            ways = [n for n, v in around.items() if v[0] == "way"] or list(around)
            n = self.rng.choice(ways)
            return around[n][0], n, around[n][1]

    def interrupted(self, scene):
        g = self.g
        return g.scene != scene or g.mode() != FIELD or g.pm_screen() or g.u32("GameLoopState", 0x10) & BUSY

    def third(self):
        """The third-person camera has the picture (freecam.c cam: on +4, yaw +8)."""
        return "xsg_freecam_info" in self.g.sym.addr and self.g.u32("cam", 4)

    def camera(self): return self.g.f32("cam", 8) if self.third() else self.g.f32("CfCameraDefine", 0x34)

    def push(self, a, n, buttons=0, slow=1.0):
        """Walk in the world's direction a (atan2(dx, dz)); look_at_player.c GameCfPlayerMove"""
        third = self.third()
        end = self.g.frame + n
        while True:
            s = a - self.camera()
            lx, ly = 128 + 127 * slow * math.sin(s), 128 + 127 * slow * math.cos(s)
            rx, ry = self.look() if third else (128, 128)
            k = min(4, end - self.g.frame) if third else n          # it turns while she walks
            self.g.step(buttons, lx=max(0, min(255, round(lx))), ly=max(0, min(255, round(ly))), rx=rx, ry=ry, n=k)
            if self.g.frame >= end or not third:
                return

    def look(self):
        """Now and then the camera gets a turn, as a player gives it; and is it where it should be?"""
        g = self.g
        if g.frame > self.look_until:
            self.looks = None if self.looks else (self.eye.choice((0, 40, 215, 255)), self.eye.choice((128, 128, 128, 30, 225)))
            self.look_until = g.frame + (self.eye.randint(10, 70) if self.looks else self.eye.randint(150, 900))
        if g.frame > self.probe_at:
            self.probe_at = g.frame + 90
            g.poke(g.addr("xsg_freecam_probe"), struct.pack("<i", 1))
        elif g.frame > self.probe_at - 86 and g.u32("xsg_freecam_probe"):
            g.poke(g.addr("xsg_freecam_probe"), struct.pack("<i", 0))
            yaw, pitch, want, far, what, open_, tris, none = struct.unpack("<8f", g.peek(g.addr("xsg_freecam_info"), 32))
            at = [round(v, 2) for v in g.player_pos() or ()]
            view = f"at {at} yaw {yaw:.2f} pitch {pitch:.2f} distance {far:.2f} of {want:.2f}"
            if none > 0.25:
                self.count["camera sees nothing"] += 1
                self.w.wrong("the camera looks at nothing", f"{none * 100:.0f} % of the picture, {g.map} {view}", limit=1, per=g.map)
            if far < 0.45:
                self.near_since = self.near_since or g.frame
                if g.frame - self.near_since > 240:
                    self.near_since = g.frame + 1200
                    self.w.wrong("the camera stays at her head", f"{g.map} {view}", limit=1, per=g.map)
            else:
                self.near_since = None
            if not (math.isfinite(yaw) and math.isfinite(far)) or tris < 1:
                self.w.wrong("the camera knows no room", f"{g.map} {view}, {tris:.0f} triangles", limit=1, per=g.map)
        return self.looks or (128, 128)

    def walk(self, x, z, tol, scene, limit=1200):
        """Straight there -> True, False (blocked), None (something else goes on)"""
        g = self.g
        me = g.player_pos()
        if me:                                      # (she runs 0.126 a frame)
            limit = min(limit, 100 + int(math.hypot(x - me[0], z - me[2]) / 0.126 * 1.6))
        still, end = 0, g.frame + limit
        while g.frame < end:
            if self.interrupted(scene):
                return None
            p = g.player_pos()
            d = math.hypot(x - p[0], z - p[2])
            if d < tol:
                return True
            a = math.atan2(x - p[0], z - p[2])
            self.push(a, max(1, min(8, int((d - tol) / 0.16) + 1)))
            q = g.player_pos()
            if not q or self.interrupted(scene):
                return None
            if math.hypot(x - q[0], z - q[2]) > d - 0.02:
                still += 1
                if still == 2:              # a door (the Elsa's lift takes 40 to open), something to shoot out of the way
                    self.push(a, 2)
                    g.press("CIRCLE", 2, 45)
                    if self.interrupted(scene) or "text" in g.hud.read():
                        return None
                elif still == 4 and self.rng.random() < 0.5:
                    self.push(a, 2)
                    g.press("SQUARE", 2, 30)
                elif still in (5, 7):       # around it
                    self.push(a + (1.2 if still == 5 else -1.2), 8)
                elif still > 8:
                    return False
            else:
                still = 0
        return False

    def reach(self, kind, p):
        g = self.g
        scene, tol = g.scene, self.tol(kind, p)
        high = lambda y: 0 if p.get("flat") else abs(y - p["y"])
        off = lambda q: nav._to_edge((q[0], q[2]), p["a"], p["b"]) if kind == "line" else math.hypot(q[0] - p["x"], q[2] - p["z"])
        end = g.frame + 2400
        for again in range(4):
            me = g.player_pos()
            if not me:
                return None
            if g.frame > end:
                return False
            if off(me) < tol and high(me[1]) < 1.5:
                return True
            nav.BLOCKED[:] = self.blocked[(scene, g.map)]
            path = nav.find_path(self.mesh(), (me[0], me[2], me[1]), (p["x"], p["z"]), p["y"])
            if not path and nav.BLOCKED:            # what was in the way may have moved
                self.blocked[(scene, g.map)] = nav.BLOCKED[:] = []
                path = nav.find_path(self.mesh(), (me[0], me[2], me[1]), (p["x"], p["z"]), p["y"])
            if not path:
                return self.walk(p["x"], p["z"], tol, scene, 400) if again == 0 and high(me[1]) < 1.5 else False
            for k, (x, z) in enumerate(path):
                last = k == len(path) - 1
                r = self.walk(x, z, tol if last else 0.45, scene, 1500)
                if r is None:
                    return None
                if not r:
                    q = g.player_pos()
                    d = max(1e-6, math.hypot(x - q[0], z - q[2]))
                    self.blocked[(scene, g.map)].append((q[0] + (x - q[0]) * min(1, 0.8 / d), q[2] + (z - q[2]) * min(1, 0.8 / d), q[1]))
                    self.blocked[(scene, g.map)] = self.blocked[(scene, g.map)][-12:]
                    break
            else:
                q = g.player_pos()
                return bool(q) and off(q) < tol + 0.4 and high(q[1]) < 2.0
        return False

    def jump(self, kind, name, p):
        """Could not walk there: put her beside it."""
        g = self.g
        me = g.player_pos()
        best = None
        for r in ((0.0,) if kind in ("way", "touch", "walk over", "save", "shop") else (0.8, 1.0, 0.6)):
            for k in range(12 if r else 1):
                x, z = p["x"] + r * math.sin(k * math.pi / 6), p["z"] + r * math.cos(k * math.pi / 6)
                for t in self.mesh():
                    if not t[3] & 7 and nav._inside((x, z), t) and abs(sum(v[1] for v in t[:3]) / 3 - p["y"]) < 1.0:
                        best = best or (x, sum(v[1] for v in t[:3]) / 3, z)
                        break
            if best:
                break
        if not best:
            return
        self.count["jumped"] += 1
        self.say("jumped to", kind, name, [round(v, 1) for v in best], "from", [round(v, 1) for v in me])
        place(g, *best)
        g.step(0, n=6)

    def use(self, kind, name, p):
        g = self.g
        scene = g.scene
        a = math.atan2(p["x"] - g.player_pos()[0], p["z"] - g.player_pos()[2])
        self.count["used " + kind] += 1
        if kind in ("way", "walk over", "touch"):
            if kind == "walk over":         # over the line, both ways
                q = p["b"]
                if p["type"] == 2:
                    a = math.atan2(p["b"][2] - p["a"][2], -(p["b"][0] - p["a"][0]))
                for s in (0, math.pi):
                    for _ in range(4):
                        if self.interrupted(scene):
                            return
                        self.push(a + s, 5)
            else:
                for _ in range(3):
                    if self.interrupted(scene):
                        return
                    self.push(a, 3)
            return
        if kind in ("save", "shop"):
            g.press("CIRCLE", 2, 40)
            if not g.pm_screen() and not g.hud.read():
                self.say(kind, "point does not answer at", [round(v, 2) for v in g.player_pos()])
            return
        tries = [a] if kind in ("talk", "box", "exit", "break") else [a, a + math.pi, a + math.pi / 2, a - math.pi / 2]
        if kind == "line":
            across = math.atan2(p["b"][2] - p["a"][2], -(p["b"][0] - p["a"][0]))
            tries = [across, across + math.pi]
        for d in tries:
            if self.interrupted(scene):
                return
            self.push(d, 2, slow=0.6)
            place(g, *g.player_pos(), angle=(d + math.pi) % (2 * math.pi) - math.pi)
            g.step(0, n=2)
            g.press("SQUARE" if kind == "break" else "CIRCLE", 2, 20)
            if "text" in g.hud.read() or g.pm_screen():
                return

    def wander(self, frames):
        g = self.g
        scene, end = g.scene, g.frame + frames
        while g.frame < end and not self.interrupted(scene):
            self.push(self.rng.uniform(-math.pi, math.pi), self.rng.randint(6, 30))


# ---- a session ---------------------------------------------------------------------------------------------------------
def card_saves(g):
    """The imported saves by date, as [file name]"""
    d = os.path.join(g.dir, "saves")
    return sorted(f for f in os.listdir(d) if f.startswith("ps2") and f.endswith(".xsgsave"))


def file_id(name):
    h = 2166136261                          # pm_save.c id_of
    for ch in name.encode():
        h = (h ^ ch) * 16777619 & 0xFFFFFFFF
    return h & 0x7FFFFFFF or 1


def boot(g):
    for v, b in ((300, "START"), (900, "START")):
        g.run_to(v)
        g.step(b, n=4)
    g.until(lambda g: "title" in g.hud.read() or g.pm_screen(), limit=3000, n=10)     # (with saves START goes on to them)
    g.step(0, n=60)


def begin(g, w, start):
    """To where the play begins."""
    boot(g)
    if start == "new" or start.startswith("newplus:"):
        for _ in range(6):                  # onto New Game
            t = g.hud.read().get("title")
            if not t or t["sel"] == 0:
                break
            g.press("UP", 2, 10)
        w.picture("title")
        g.press("CIRCLE", 3, 60)
        if g.until(lambda g: g.pm_screen() == NEWGAME, limit=300):    # the new game's screen: Start, as it is
            plus = file_id(os.path.basename(start[8:])) if start != "new" else 0
            code, val, msg = g.pm(1501, 2, plus, 127 if plus else 0)    # PM_NEWGAME_START, all kept (pm_newgame.h)
            if code:
                raise Stop(f"New Game+ refused: {msg}")
        return
    n = start.split(":", 1)[1]
    for _ in range(6):
        t = g.hud.read().get("title")
        if not t or t["sel"] == 1:
            break
        g.press("DOWN" if t["sel"] < 1 else "UP", 2, 10)
    if not g.pm_screen():
        g.press("CIRCLE", 3, 60)
    assert g.until(lambda g: g.pm_screen() == LOAD, limit=900), "no load screen"
    if start.startswith("card:"):
        g.until(lambda g: os.path.exists(os.path.join(g.dir, "saves", "imported.txt")), limit=3000)
    g.step(0, n=60)
    w.picture("load")
    name = os.path.basename(n) if start.startswith("save:") else card_saves(g)[int(n)]
    code, val, msg = g.pm(903, file_id(name), 1)            # PM_SAVE_LOAD, where it was made
    if code:
        raise Stop(f"save {n} refused: {msg}")
    g.step(0, n=120)
    w.say("save", n, name)


def symbols(g, text):
    import bisect
    syms = sorted((a, n) for n, a in g.sym.addr.items())
    out = []
    for a in re.findall(r"(?:eip |^\s+)(0x40[0-9a-f]{6})", text, re.M)[:30]:
        i = bisect.bisect(syms, (int(a, 16), "~")) - 1
        out.append(f"{a} {syms[i][1]}+{int(a, 16) - syms[i][0]:#x}")
    return out


def crashed(g, w, e):
    """The game is gone (or has not answered for two minutes): what its log says, and all of it kept."""
    time.sleep(1)
    tail = g.tail(400)
    where = symbols(g, tail)
    why = f"the game went down: {type(e).__name__}"
    w.wrong("crash", why + " " + " | ".join(where[:12]), shot=False)
    keep = os.path.join(w.dir, f"crash_{g.scene}_{g.frame}")
    w.presses.flush()
    shutil.copy(g.log, keep + ".xsg.log")
    shutil.copy(w.presses.name, keep + ".presses.txt")
    with open(keep + ".txt", "w", encoding="utf-8") as f:
        f.write("\n".join(where) + "\n")
    return why


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("name")
    ap.add_argument("start")
    ap.add_argument("--minutes", type=float, default=20)
    ap.add_argument("--news", type=float, default=8)
    ap.add_argument("--seed", type=int, default=1)
    ap.add_argument("--skip", type=float, default=0.5)
    ap.add_argument("--native", default="1")
    ap.add_argument("--ui", default="modern")
    ap.add_argument("--pace", default="uncapped")
    ap.add_argument("--movies", default="1")
    ap.add_argument("--card", default=os.path.join(RUNS, "realcard_mc0"))
    ap.add_argument("--free", action="store_true")
    ap.add_argument("--strong", action="store_true")
    ap.add_argument("--via", default="")
    ap.add_argument("--go", default="")
    ap.add_argument("--set", action="append", default=[])
    ap.add_argument("--every", type=int, default=1500)
    o = ap.parse_args()
    w = Watch(o.name)
    w.every = o.every
    sec = {"display": {"ui": o.ui, "widescreen": "auto"}, "renderer": {"native": o.native},
           "game": {"fps_limit": o.pace, "movies": o.movies},
           "debug": {"ui_size": "1280x720", "timeout": "36000", "sound_log": "1", **({"fast_until": "99999999"} if o.pace == "uncapped" else {})}}
    if o.free:
        sec["game"].update(camera="free", text_auto="1", text_speed="instant")
        sec["display"]["frame_rate"] = "120"
    if o.start.startswith(("save:", "newplus:")):
        saves = os.path.join(RUNS, "play_" + o.name, "from")
        shutil.rmtree(saves, ignore_errors=True)
        os.makedirs(saves)
        shutil.copy(o.start.split(":", 1)[1], saves)
        sec["game"]["save_dir"] = saves
    w.paced = o.pace != "uncapped"
    if o.start.startswith("scene:"):
        sec["debug"].update(jump=o.start[6:], give_all="1", skip_events="jump")
    for kv in o.set:
        k, v = kv.split("=", 1)
        s, k = k.split(".", 1)
        sec.setdefault(s, {})[k] = v
    g = Game.start("play_" + o.name, mc=o.card if o.start.startswith("card:") else None, **sec)
    if o.start.startswith(("save:", "newplus:")):
        g.saved = saves
    g.hud = Hud(g)
    w.attach(g)
    late = os.path.getmtime(os.path.join(WIN, "xsg.dll" if os.name == "nt" else "xsg"))
    if os.path.getmtime(hudview.BUILT) < late - 3600 if os.path.exists(hudview.BUILT) else os.path.getmtime(hudview.HEADER) > late:
        # with another layout it sees only half of what is on the screen (a Victory it never closed, a pause card)
        w.say("CAREFUL: is hud_shared.h, beside the build or the checkout's, the one this build was made with?")
    why, p, t0 = "?", None, time.time()
    try:
        with g:
            if o.start.startswith("scene:"):
                g.enter_room(pad="")
            else:
                begin(g, w, o.start)
            if o.go:
                g.until(lambda g: g.mode() == FIELD and g.player_pos() and not g.u32("GameLoopState", 0x10) & BUSY, limit=6000)
                g.poke(g.addr("xsg_room_go_in"), struct.pack("<i", 1 if o.go.startswith("cf") else -1))
                g.poke(g.addr("xsg_room_go"), struct.pack("<i", int(o.go[2:]) + (0x10000000 if o.go.startswith("ev") else 0)))
                g.until(lambda g: g.scene == o.go, limit=3000)
                w.say("went to", o.go, "is in", g.scene)
            p = Player(g, w, o)
            f0 = g.frame
            why = p.play(o.minutes)
    except Stop as e:
        why = str(e)
    except (EOFError, ConnectionError, TimeoutError) as e:
        why = crashed(g, w, e)
    w.logs()
    if w.pics:
        w.sheet()
    w.presses.close()
    out = {"name": o.name, "start": o.start, "end": why, "frames": g.frame, "last": g.scene, "wall_s": round(time.time() - t0),
           "scenes": list(dict.fromkeys(p.scenes)) if p else [], "count": dict(p.count) if p else {}, "memory": w.mem[:1] + w.mem[-1:],
           "found": {k: n for k, n in w.seen.items()}}
    with open(os.path.join(WORK, "sessions.jsonl"), "a") as f:
        f.write(json.dumps(out) + "\n")
    w.say("END", json.dumps(out, indent=1))


if __name__ == "__main__":
    main()
