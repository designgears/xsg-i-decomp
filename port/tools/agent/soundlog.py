"""What the game asked its sound driver for, and what came of it, from a run's log ([debug] sound_log = 1 or 2,
port/runtime/iop_sound_log.c); and, with the recording ([debug] wav) and the disc, whether a stream was heard
when its picture was seen.

    python soundlog.py requests RUN.log           every kind of request with its outcomes; what went wrong
    python soundlog.py sync RUN.log               a stream's distance from the picture, by the driver's own count
    python soundlog.py heard RUN.log MIX.wav ISO  the same, measured: pieces of the recording are found again in
                                                  the stream's file on the disc
    python soundlog.py clicks MIX.wav             steps in the waveform that its surroundings do not explain
"""
import collections
import os
import re
import sys

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, ".."))
RATE = 48000
NAMES = {0x34: "start music", 0x36: "stop music", 0x37: "fade music", 0x31: "add music", 0x32: "drop music",
         0x20: "add waves", 0x22: "drop waves", 0x60: "add effects", 0x61: "drop effects", 0x70: "play", 0x71: "play (vol, pan)",
         0x7c: "play / move", 0x79: "stop", 0x7a: "stop bank", 0x7e: "fade", 0x7f: "fade bank", 0xb0: "open stream",
         0xb3: "start stream", 0xb4: "stop stream", 0xb2: "close stream"}


def fields(line):
    return dict(p.split("=", 1) for p in line.split() if "=" in p)


class Log:
    def __init__(self, path):
        self.req, self.key, self.end, self.streams, self.other = [], [], [], [], []
        lsn = None
        for line in open(path, errors="replace"):
            at = line.find("[snd] ")
            if at < 0:
                if "StStart lsn=" in line:
                    lsn = int(line.split("StStart lsn=")[1].split()[0])
                continue
            w = line[at + 6:].split(None, 2)
            # (two processes write this file; now and then a line is lost or cut)
            if len(w) < 3 or w[0] == "req" and " -> " not in line:
                continue
            if w[0] == "sync" and not self.streams:
                self.streams.append({"lsn": lsn, "movie": False, "data": True, "sync": []})
            if w[0] == "req":
                f = fields(w[2].split(" -> ")[0])
                f.update(n=w[1], t=float(f["t"]), cmd=int(f["cmd"], 16), out=line.rstrip().split(" -> ")[1])
                self.req.append(f)
            elif w[0] in ("key", "end"):
                f = fields(w[2])
                f.update(who=w[1], t=float(f["t"]), voice=" ".join(w[2].split()[1:3]))
                (self.key if w[0] == "key" else self.end).append(f)
            elif w[0] == "sync":
                self.streams[-1]["sync"].append({k: float(v) for k, v in fields(line[at + 11:]).items()})
            else:
                if line[at + 6:].startswith("stream start"):
                    self.streams.append({"lsn": lsn, "movie": "movie" in line, "data": True, "sync": []})
                elif line[at + 6:].startswith("stream first"):
                    self.streams[-1]["data"] = "data" in line
                self.other.append(line[at + 6:].rstrip())


def requests(path, quiet=40):
    g = Log(path)
    keys, ends = collections.defaultdict(list), collections.defaultdict(list)
    for k in g.key:
        keys[k["who"]].append(k)
    for e in g.end:
        ends[e["who"]].append(e)
    last = max([r["t"] for r in g.req] + [k["t"] for k in g.key] + [0])
    rows, bad = collections.OrderedDict(), []
    stopped = collections.defaultdict(list)
    for r in g.req:
        if r["cmd"] in (0x79, 0x7a, 0x7e, 0x7f):
            stopped[r["id"] if r["cmd"] in (0x79, 0x7e) else r["id"][4:]].append(r["t"])
    for r in g.req:
        out, play = re.sub(r"\d+\.\.\d+|value \w+|(stops|moved) \d+", lambda m: m[0].split()[0] if " " in m[0] else "n", r["out"]), \
            r["cmd"] in (0x70, 0x71, 0x7c)
        what = f"{NAMES.get(r['cmd'], '')} {r['cmd']:02x}".strip()
        verdict = out
        if play and out.startswith("tracks"):
            k, e = keys.get(r["n"], []), ends.get(r["n"], [])
            cut = [t for t in stopped[r["id"]] + stopped[r["id"][:4]] if r["t"] <= t <= r["t"] + 0.06]
            peak = max([int(x["peak"]) for x in e], default=None)
            if not k:
                again = [x for x in g.req if x is not r and x["id"] == r["id"] and r["t"] <= x["t"] < r["t"] + 0.005]
                verdict = "stopped at once" if cut else "asked for twice" if again else "NO NOTE"
            elif peak is None:
                verdict = "still sounding"
            elif peak < quiet:
                verdict = "stopped at once" if cut else "silent on the disc" if "mute" in out else "INAUDIBLE"
            else:
                verdict = "heard"
            r.update(delay=k[0]["t"] - r["t"] if k else None, peak=peak,
                     long=max([float(x["ms"]) for x in e], default=(last - k[0]["t"]) * 1000 if k else 0))
        key = (what, r["id"] if play else r["id"][:4] + "...." if r["cmd"] < 0xa0 else "")
        rows.setdefault(key, collections.Counter())[verdict] += 1
        r["verdict"] = verdict
        if "error" in out or verdict in ("nothing", "NO NOTE", "INAUDIBLE"):
            bad.append(r)
    print(f"{len(g.req)} requests, {len(g.key)} notes, {last:.0f} s")
    for (what, ident), c in rows.items():
        ex = [r for r in g.req if r.get("peak") is not None and r["id"] == ident]
        more = ""
        if ex:
            d = [r["delay"] * 1000 for r in ex if r["delay"] is not None]
            more = (f"   note after {min(d):.0f}..{max(d):.0f} ms, peak {min(r['peak'] for r in ex)}..{max(r['peak'] for r in ex)}, "
                    f"up to {max(r['long'] for r in ex):.0f} ms long")
        print(f"  {what:20} {ident:9} " + ", ".join(f"{k} x{n}" for k, n in c.items()) + more)
    print("what went wrong:" if bad else "nothing went wrong")
    for r in bad[:60]:
        print(f"  t={r['t']:.2f} f={r['f']} {r['cmd']:02x} {r['id']} {r['args']}: {r['out']} / {r['verdict']}")
    still = [k for w in keys for k in keys[w] if len(keys[w]) > len(ends.get(w, [])) and w.isdigit()]
    for k in still[:20]:
        print(f"  still on at the end: request {k['who']} from t={k['t']:.2f}, {k['voice']}")
    for o in g.other:
        print("  " + o)
    return g


def sync(path, every=1.0, which=-1):
    g = Log(path)
    if not g.streams:
        return print("no stream")
    points = g.streams[which]["sync"]
    rows = [s for s in points if s["quiet"] == 0 and s["silent"] == 0]
    e = np.array([s["at"] - s["want"] for s in rows])
    print(f"{len(points)} points over {points[-1]['t'] - points[0]['t']:.1f} s, heard at {len(rows)}: off by {e.mean():+.1f} ms on average, "
          f"95 % within {np.percentile(abs(e), 95):.1f}, worst {e[abs(e).argmax()]:+.1f}")
    t0, nxt = points[0]["t"], 0
    for s in points:
        if s["t"] - t0 >= nxt:
            nxt += every
            print(f"  {s['t'] - t0:7.2f} s f={s['f']:.0f} picture {s['game'] / 1000:8.3f} sound {(s['at'] - s['want']):+7.1f} ms  pace {s['pace']:.2f}"
                  + (" SILENT" if s["silent"] else "") + (f" splices {s['splices']:.0f}" if s["splices"] else ""))
    return g


# ---- measured in the recording -----------------------------------------------------------------------------
F0, F1 = np.array([0, 60, 115, 98, 122]) / 64, np.array([0, 0, -52, -55, -60]) / 64


def adpcm(data):
    """One channel's SPU ADPCM blocks -> float samples."""
    b = np.frombuffer(data[:len(data) // 16 * 16], np.uint8).reshape(-1, 16)
    n = np.stack([b[:, 2:] & 15, b[:, 2:] >> 4], 2).reshape(-1, 28).astype(np.int32)
    n = np.where(n > 7, n - 16, n)
    sh = (b[:, 0] & 15).astype(np.int32)
    n = n * (4096.0 / (1 << np.where(sh > 12, 9, sh)))[:, None]
    out, h1, h2 = np.zeros(n.size), 0.0, 0.0
    f = np.minimum(b[:, 0] >> 4 & 7, 4)
    i = 0
    for blk, k in zip(n.tolist(), f.tolist()):
        a, c = F0[k], F1[k]
        for x in blk:
            v = x + h1 * a + h2 * c
            v = 32767.0 if v > 32767 else -32768.0 if v < -32768 else v
            out[i] = v
            h2, h1 = h1, v
            i += 1
    return out


def movie_sound(f, size):
    """The sound of the .pss at the file's position: private stream 1 (xgl_1.c audioCallback)."""
    out, b, at = bytearray(), b"", 0
    while len(out) < size:
        if len(b) - at < 1 << 17:
            b, at = b[at:] + f.read(1 << 22), 0
        if b[at:at + 3] != b"\0\0\1" or b[at + 3] == 0xB9:
            break
        kind = b[at + 3]
        if kind == 0xBA:
            at += 14 + (b[at + 13] & 7)
            continue
        n = 6 + (b[at + 4] << 8 | b[at + 5])
        if kind == 0xBD:
            body = b[at + 9 + b[at + 8]:at + n]
            out += body[4:] if out or body[4:8] != b"SShd" else body[0x2C:]
        at += n
    return bytes(out)


def stream_file(iso, lsn, seconds):
    """The first seconds of a stereo stream (or of the movie) at that sector, as mono (L + R)."""
    size = int(seconds * RATE / 28 * 16 * 2) // 4096 * 4096 + 4096
    with open(iso, "rb") as f:
        f.seek(lsn * 2048)
        movie = f.read(4) == b"\0\0\1\xba"
        f.seek(lsn * 2048)
        raw = movie_sound(f, size) if movie else f.read(size)
    raw = raw[:len(raw) // 2048 * 2048]
    L = b"".join(raw[i:i + 1024] for i in range(0, len(raw), 2048))
    R = b"".join(raw[i + 1024:i + 2048] for i in range(0, len(raw), 2048))
    return (adpcm(L) + adpcm(R)) / 2


def wav(path):
    from wav_report import read_wav
    rate, x = read_wav(path)
    return x * 32768


def heard(path, wavfile, iso, which=-1, step=0.5, win=0.25, reach=0.6, show=True):
    """Every `step` s: which moment of the stream's file the recording holds, against the one its picture calls
    for."""
    st = Log(path).streams[which]
    lsn, s = st["lsn"], st["sync"]
    # the half buffers (74.7 ms) of silence before the file begins: the driver's first refill found data or not
    first = 1 if st["data"] else 2
    x = wav(wavfile).mean(1)
    dur = (s[-1]["game"] - s[0]["game"]) / 1000 + 2
    src = stream_file(iso, lsn, dur)
    t = np.array([a["t"] for a in s])
    want = np.array([a["want"] for a in s]) / 1000
    n = int(win * RATE)
    out = []
    for c in np.arange(t[0] + 0.3, t[-1] - win, step):
        i = int(c * RATE)
        piece = x[i:i + n]
        if len(piece) < n or np.sqrt((piece ** 2).mean()) < 60:
            continue
        middle = np.interp(c + win / 2, t, want) - first * 3584 / RATE - win / 2
        lo = int((middle - reach) * RATE)
        ref = src[max(lo, 0):lo + n + int(2 * reach * RATE)]
        if len(ref) < n:
            continue
        m = len(piece) + len(ref)
        cc = np.fft.irfft(np.fft.rfft(ref, m) * np.conj(np.fft.rfft(piece, m)), m)[:len(ref) - n + 1]
        e = np.cumsum(np.concatenate([[0], ref ** 2]))
        norm = np.sqrt((e[n:] - e[:-n]) * (piece ** 2).sum()) + 1e-9
        k = int((cc / norm).argmax())
        out.append((c, (max(lo, 0) + k) / RATE * 1000 - middle * 1000, float((cc / norm)[k])))
    good = [o for o in out if o[2] > 0.6]
    d = np.array([o[1] for o in good])
    if show and len(d):
        print(f"{'movie' if st['movie'] else 'stream'} at sector {lsn}: {len(good)} of {len(out)} pieces found again; the sound is {d.mean():+.1f} ms early on average, "
              f"95 % within {np.percentile(abs(d), 95):.1f}, worst {d[abs(d).argmax()]:+.1f}")
    return out


def clicks(path, limit=6.0):
    """Samples whose second difference stands out of the 5 ms around them."""
    x = wav(path)
    found = []
    for c in range(x.shape[1]):
        d = np.abs(np.diff(x[:, c], 2))
        k = 240
        m = len(d) // k * k
        b = d[:m].reshape(-1, k)
        near = np.sort(b, 1)[:, int(k * 0.98)] + 30
        near = np.maximum(near, np.maximum(np.roll(near, 1), np.roll(near, -1)))
        hot = b.max(1) / near
        for i in np.nonzero(hot > limit)[0]:
            at = i * k + int(b[i].argmax())
            found.append((at / RATE, c, float(b[i].max()), float(hot[i])))
    return sorted(found)


if __name__ == "__main__":
    cmd, a = sys.argv[1], sys.argv[2:]
    if cmd == "requests":
        requests(a[0])
    elif cmd == "sync":
        sync(a[0])
    elif cmd == "heard":
        for c, d, q in heard(a[0], a[1], a[2]):
            print(f"  {c:8.2f} s  {d:+7.1f} ms  likeness {q:.2f}")
    elif cmd == "clicks":
        f = clicks(a[0])
        print(f"{len(f)} steps")
        for t, c, d, h in f[:60]:
            print(f"  {t:9.4f} s {'LR'[c]} step {d:.0f}, {h:.0f} x its surroundings")
