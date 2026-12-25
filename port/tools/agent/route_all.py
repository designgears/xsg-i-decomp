"""The whole story's legs in one pass, for a last look at a build: every leg of route.py, route_hunt.py, route_ship.py,
route_middle.py and route_end.py (the files that are there; before route_end.py, .work/tools/ending/route_ending.py), each
from the save the leg before it left in an earlier pass, so that none waits for another.

    python3 route_all.py                         the legs, in the story's order (SOURCE:LEG)
    python3 route_all.py --all                   play them all
    python3 route_all.py LEG|SOURCE:LEG ...      play these
    python3 route_all.py --from LEG [--to LEG]   play these and the ones between
      -j N        N legs at a time (6; wingame.py queues the games beyond its own slots in the order they come)
      --out DIR   where the pass works (.work/route_all/<time>)

Each leg runs as its own file would run it (`python3 route_middle.py m_talk`), in a folder of its own under --out that is its
XSG_ROUTE_DIR and holds a copy of the one save it starts from: the saves in .work/route and .work/ending stay as they are, and
two legs never meet in one.  The save a leg leaves is in its folder.  A leg that fails is played once more from the same
save.  At the end: one line per leg that failed both times (the step, the message, the picture), the legs that passed only
the second time, every disc race ([race], DISC_RACES.md) and every line of a game's log that looks like a fault (route.py
log_faults).  The saves stay under .work: game data, not for the repository.
"""
import argparse
import concurrent.futures
import json
import os
import re
import runpy
import shutil
import subprocess
import sys
import threading
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from wingame import ROOT, RUNS  # noqa: E402

ROUTE = os.path.join(ROOT, ".work", "route")
ENDING = os.path.join(ROOT, ".work", "ending")
# (name, file, the saves its legs start from), in the story's order; a file that is not there is left out
SOURCES = [
    ("route", os.path.join(HERE, "route.py"), ROUTE),
    ("hunt", os.path.join(HERE, "route_hunt.py"), ROUTE),
    ("ship", os.path.join(HERE, "route_ship.py"), ROUTE),
    ("middle", os.path.join(HERE, "route_middle.py"), ROUTE),
    ("end", os.path.join(HERE, "route_end.py"), ROUTE),
    # (the end of the story as it was played before route_end.py: only while that is not there)
    ("ending", os.path.join(ROOT, ".work", "tools", "ending", "route_ending.py"), ENDING),
]
LEG_SECONDS = 900   # a leg ends itself 120 s after its game started (wingame.py); this only catches a run that hangs before
RACE = re.compile(r"^\[race\] (?!disc race check on).*", re.M)   # (wingame.WinGame.RACE)


def legs_of(path):
    """The legs a file plays, [(leg, the leg it starts from or None, its steps' names)], read in a process of its own: the
    files set route.LEGS and XSG_ROUTE_DIR when they are loaded.  A leg starts from the one before it, or from the leg its
    checks name as "from" (route_end.py: the optional towers start from tw_1e's save)."""
    code = ("import runpy, sys, json; sys.path.insert(0, %r); import route\n"
            "m = runpy.run_path(%r, run_name='route_all')\n"
            "print(json.dumps([(n, [f.__name__ for f in s], w.get('from')) for n, s, w in m['LEGS']]))" % (HERE, path))
    out = subprocess.run([sys.executable, "-c", code], capture_output=True, text=True, timeout=60, cwd=ROOT)
    if out.returncode:
        raise SystemExit(f"{path}: its legs could not be read\n{out.stderr[-2000:]}")
    legs = json.loads(out.stdout.strip().splitlines()[-1])
    return [(n, start or (legs[i - 1][0] if i else None), steps) for i, (n, steps, start) in enumerate(legs)]


def all_legs():
    """Every leg to play, in order: [(source, leg, the leg before, steps, file, saves)].  Not played: a file's start (no
    steps, or only `nothing`: a card's save, or one legs.py made), which is only the save the next leg starts from."""
    out = []
    for src, path, saves in SOURCES:
        if not os.path.exists(path) or src == "ending" and os.path.exists(os.path.join(HERE, "route_end.py")):
            continue
        for leg, before, steps in legs_of(path):
            if steps and any(s != "nothing" for s in steps):
                out.append((src, leg, before, steps, path, saves))
    return out


def one(path, leg):
    """In the leg's process: route.py loaded first with this leg's folder as its ROUTE, then the file as `python3 FILE
    LEG` (route_ending.py points XSG_ROUTE_DIR at .work/ending before it loads route.py, which is then already loaded)."""
    import route  # noqa: F401
    sys.argv = [path, leg]
    runpy.run_path(path, run_name="__main__")


class Pass:
    def __init__(self, out, jobs):
        self.out, self.jobs = out, jobs
        self.locks = {}            # route_<leg>: two legs of one name share wingame's run folder
        self.lock = threading.Lock()
        self.results = []
        os.makedirs(out, exist_ok=True)

    def run_lock(self, leg):
        with self.lock:
            return self.locks.setdefault(leg, threading.Lock())

    def attempt(self, src, leg, before, path, saves, n):
        d = os.path.join(self.out, f"{src}_{leg}", f"try{n}")
        shutil.rmtree(d, ignore_errors=True)
        os.makedirs(d)
        if before:
            start = os.path.join(saves, before + ".xsgsave")
            if not os.path.exists(start):
                return dict(read(d), rc=None, why=f"no save to start from: {start}", dir=d)
            shutil.copy(start, d)
        log = os.path.join(d, "leg.out")
        env = dict(os.environ, XSG_ROUTE_DIR=d)
        t0 = time.time()
        with self.run_lock(leg), open(log, "w") as f:
            try:
                rc = subprocess.run([sys.executable, os.path.abspath(__file__), "--one", path, leg], stdout=f,
                                    stderr=subprocess.STDOUT, env=env, cwd=ROOT, timeout=LEG_SECONDS).returncode
            except subprocess.TimeoutExpired:
                rc = "timeout"
            game_log = os.path.join(RUNS, "route_" + leg, "stdout.txt")
            if os.path.exists(game_log) and os.path.getmtime(game_log) >= t0:
                shutil.copy(game_log, os.path.join(d, "game.log"))
        return dict(read(d), rc=rc, seconds=time.time() - t0, dir=d)

    def play(self, item):
        src, leg, before, _, path, saves = item
        tries = [self.attempt(src, leg, before, path, saves, 1)]
        if tries[0]["rc"] != 0:
            tries.append(self.attempt(src, leg, before, path, saves, 2))
        r = {"src": src, "leg": leg, "tries": tries}
        print(time.strftime("%H:%M:%S"), f"{src}:{leg}", " ".join(verdict(t) for t in tries), flush=True)
        return r

    def run(self, items):
        with concurrent.futures.ThreadPoolExecutor(self.jobs) as pool:
            self.results = list(pool.map(self.play, items))   # (map hands them out in order, and keeps it)


def verdict(t):
    return "ok" if t["rc"] == 0 else f"FAILED({t['rc']})"


def read(d):
    """What a leg's output says: the step it was in, the failure and its picture, races and log faults."""
    def text(name):
        try:
            return open(os.path.join(d, name), errors="replace").read()
        except OSError:
            return ""
    out, game = text("leg.out"), text("game.log")
    step, fail, shot = None, None, None
    for line in out.splitlines():
        m = re.match(r"\d\d:\d\d:\d\d step (\S+)$", line)
        if m:
            step = m.group(1)
        if line.startswith("FAILED: "):
            fail = line[8:]
            shot = fail.rsplit("; ", 1)[-1] if fail.endswith(".png") else None
            fail = re.sub(r"; state \{.*\}; \S+\.png$", "", fail)
    if fail is None:
        tail = [l for l in out.splitlines() if l.strip()]
        fail = tail[-1][:300] if tail else "no output"
    races = list(dict.fromkeys(RACE.findall(game) + re.findall(r"\*\*\* DISC RACE \([^)]*\): (.*)", out)))
    faults = list(dict.fromkeys(m.group(1) for m in re.finditer(r"^\d\d:\d\d:\d\d   LOG (.*)$", out, re.M)))
    return {"step": step, "why": fail, "shot": shot, "races": races, "faults": faults}


def report(results):
    failed = [r for r in results if r["tries"][-1]["rc"] != 0]
    second = [r for r in results if len(r["tries"]) > 1 and r["tries"][-1]["rc"] == 0]
    print(f"\n{len(results)} legs: {len(results) - len(failed)} passed ({len(second)} only the second time), "
          f"{len(failed)} failed")
    for r in failed:
        t = r["tries"][-1]
        print(f"FAILED {r['src']}:{r['leg']}  step {t['step']}: {t['why']}  {t['shot'] or t['dir']}")
    for r in second:
        t = r["tries"][0]
        print(f"second time {r['src']}:{r['leg']}  the first: step {t['step']}: {t['why']}  {t['shot'] or t['dir']}")
    for kind in ("races", "faults"):
        seen = {}
        for r in results:
            for t in r["tries"]:
                for line in t.get(kind, []):
                    seen.setdefault(line, []).append(f"{r['src']}:{r['leg']}")
        for line, where in seen.items():
            print(f"{'[race]' if kind == 'races' else 'LOG'} {', '.join(dict.fromkeys(where))}: {line.removeprefix('[race] ')}")
    return failed


def main():
    if sys.argv[1:2] == ["--one"]:
        one(sys.argv[2], sys.argv[3])
        return
    a = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    a.add_argument("legs", nargs="*")
    a.add_argument("--all", action="store_true")
    a.add_argument("--from", dest="first")
    a.add_argument("--to", dest="last")
    a.add_argument("-j", type=int, default=6)
    a.add_argument("--out", default=os.path.join(ROOT, ".work", "route_all", time.strftime("%Y%m%d-%H%M%S")))
    o = a.parse_args()
    items = all_legs()
    names = [f"{s}:{l}" for s, l, *_ in items]

    def index(name):
        hits = [i for i, n in enumerate(names) if n == name or n.split(":", 1)[1] == name]
        if len(hits) != 1:
            raise SystemExit(f"{name}: {'no such leg' if not hits else 'in more than one file: ' + ', '.join(names[i] for i in hits)}")
        return hits[0]
    if o.all:
        todo = items
    elif o.first or o.last:
        todo = items[index(o.first) if o.first else 0:index(o.last) + 1 if o.last else len(items)]
    elif o.legs:
        todo = [items[i] for i in sorted(index(n) for n in o.legs)]
    else:
        for (s, leg, before, steps, *_), n in zip(items, names):
            print(f"{n:24} from {before or 'the title':16} {' '.join(steps)}")
        return
    p = Pass(o.out, max(1, o.j))
    print(f"{len(todo)} legs, {p.jobs} at a time, in {o.out}", flush=True)
    p.run(todo)
    raise SystemExit(1 if report(p.results) else 0)


if __name__ == "__main__":
    main()
