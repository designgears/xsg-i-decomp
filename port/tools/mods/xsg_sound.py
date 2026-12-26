#!/usr/bin/env python3
"""The game's sounds as WAV files, from the player's disc image, for mods (port/docs/MODS.md, "Sound, music, voices
and films"), and a check of a mod's WAVs.

  xsg_sound.py list    ISO [PATTERN]          the banks and their sounds, the music, the voice streams and the scenes
                                              that play them
  xsg_sound.py export  ISO PATTERN OUTDIR     as WAV, in the folders a mod's files/ takes: a stream as NAME.wav, the
                                              sounds of a bank as FILE/NN NAME.wav, a loop in each WAV's smpl chunk
  xsg_sound.py convert IN OUT.wav [--rate HZ] [--mono] [--loop START END]
                                              any sound file the modder's ffmpeg reads (FLAC, Ogg, MP3, ...) as 16-bit
                                              PCM WAV; --loop writes a loop (frames of OUT) into it
  xsg_sound.py check   ISO MODDIR             the mod's WAVs as the game will take them

PATTERN is a shell-style pattern on the disc's path (case-insensitive), e.g. 'sound\\vda\\s191000.vds' or
'sound\\smd\\*'.  A bank's sound NN is replaced by files/<the bank's path>/NN.wav (NN as exported; what follows the
number is only for reading); a file with several banks (yamamoto\\snd\\sed\\*.bin) has B-NN.wav.  A stream is
replaced by files/<its path, .wav for .vds or .vdm>.

A bank's sound is written at the rate its tuning says the sound chip plays it at its own pitch; a WAV of another
rate is tuned to match.  A loop is taken from the WAV's smpl chunk, or from the mod's sound.txt.
Sequenced music (sound\\smd\\*.SMD with its bank) is notes on the bank's sounds: its sounds are exported, not the
piece.  Nothing here is written into the repository; OUTDIR goes where you say.  Python 3, nothing else; convert
needs ffmpeg in PATH.
"""
import fnmatch
import math
import os
import re
import shutil
import struct
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import xsg_files  # noqa: E402

F = ((0, 0), (60, 0), (115, -52), (98, -55), (122, -60))   # port/runtime/spu2.c adpcm_f
STREAM_RATE = 48000      # what the scenes play their streams at (Sound.streamPlay's rate)


# ---- PS2 ADPCM -----------------------------------------------------------------------------------------

def decode(data, start=0, stop=None, step=16, until_end=False):
    """16-byte blocks from start, step apart, to 16-bit samples; until_end: up to the block marked as the end."""
    out = []
    s1 = s2 = 0
    stop = len(data) if stop is None else stop
    p = start
    while p + 16 <= stop:
        hdr, flags = data[p], data[p + 1]
        sh, f = hdr & 15, min((hdr >> 4) & 7, 4)
        if sh > 12:
            sh = 9
        f0, f1 = F[f]
        for b in data[p + 2:p + 16]:
            for nib in (b & 15, b >> 4):
                v = ((nib << 12) - 0x10000 if nib & 8 else nib << 12) >> sh
                v += (s1 * f0 + s2 * f1 + 32) >> 6
                v = 32767 if v > 32767 else -32768 if v < -32768 else v
                s2, s1 = s1, v
                out.append(v)
        p += step
        if until_end and flags & 1:
            break
    return out


def blocks_of(data, start, stop):
    return [(p, data[p + 1]) for p in range(start, stop - 15, 16)]


# ---- WAV ---------------------------------------------------------------------------------------------------

def write_wav(path, rate, channels, samples, loop=None):
    """samples interleaved; loop (start, end): frames, end past the loop's last"""
    os.makedirs(os.path.dirname(os.path.abspath(path)), exist_ok=True)
    data = struct.pack("<%dh" % len(samples), *samples)
    chunks = [b"fmt " + struct.pack("<IHHIIHH", 16, 1, channels, rate, rate * 2 * channels, 2 * channels, 16),
              b"data" + struct.pack("<I", len(data)) + data + (b"\0" if len(data) & 1 else b"")]
    if loop:
        body = struct.pack("<9I", 0, 0, int(1e9 / rate), 60, 0, 0, 0, 1, 0)
        body += struct.pack("<6I", 0, 0, loop[0], loop[1] - 1, 0, 0)    # the smpl chunk's end is the loop's last frame
        chunks.append(b"smpl" + struct.pack("<I", len(body)) + body)
    riff = b"WAVE" + b"".join(chunks)
    with open(path, "wb") as f:
        f.write(b"RIFF" + struct.pack("<I", len(riff)) + riff)


def read_wav(path):
    """(rate, channels, bits, format, frames, loop or None), or a reason in plain words as a string"""
    try:
        d = open(path, "rb").read()
    except OSError as e:
        return "it cannot be read (%s)" % e.strerror
    if d[:4] != b"RIFF" or d[8:12] != b"WAVE":
        return "it is no WAV file (RIFF WAVE)"
    p, fmt, data, loop = 12, None, None, None
    while p + 8 <= len(d):
        cid, n = d[p:p + 4], struct.unpack_from("<I", d, p + 4)[0]
        n = min(n, len(d) - p - 8)
        if cid == b"fmt " and n >= 16:
            tag, ch, rate, _, _, bits = struct.unpack_from("<HHIIHH", d, p + 8)
            if tag == 0xFFFE and n >= 40:
                tag = struct.unpack_from("<H", d, p + 32)[0]
            fmt = (tag, ch, rate, bits)
        elif cid == b"data":
            data = n
        elif cid == b"smpl" and n >= 60 and struct.unpack_from("<I", d, p + 8 + 28)[0]:
            s, e = struct.unpack_from("<II", d, p + 8 + 36 + 8)
            loop = (s, e + 1)
        p += 8 + n + (n & 1)
    if not fmt:
        return "it has no format (fmt) chunk"
    tag, ch, rate, bits = fmt
    if tag != 1:
        return "it is not PCM but format %d%s; the game takes 16-bit PCM" % (tag, " (floating point)" if tag == 3 else "")
    if bits != 16:
        return "it is %d-bit; the game takes 16-bit PCM (xsg_sound.py convert makes one)" % bits
    if ch not in (1, 2):
        return "it has %d channels; the game takes mono or stereo" % ch
    if not 4000 <= rate <= 192000:
        return "its rate is %d Hz; the game takes 4000 to 192000" % rate
    if not data:
        return "it holds no sound (no data chunk)"
    return rate, ch, bits, tag, data // (2 * ch), loop


# ---- the disc's sounds ---------------------------------------------------------------------------------------

def rate_for(note):
    """The rate a bank's sound is at, from its tuning (1/256 semitones from 48000 Hz; port/runtime/mods_sound.c)"""
    return int(math.floor(48000 * 2 ** (note / 3072) + 0.5))


def banks_of(d):
    """offsets of the wave banks ("swdm") in a file: one at its start, or several in a container"""
    out, p = [], 0
    while p + 0x60 <= len(d):
        if d[p:p + 4] == b"swdm":
            n = struct.unpack_from("<I", d, p + 8)[0]
            if 0x60 <= n <= len(d) - p:
                out.append(p)
                p += (n - 16) & ~15
        p += 16
    return out


def sounds_of(d, at):
    """the sounds of the bank at `at`: dicts with name, rate, note, start, end (in the file), volume, pan"""
    count = d[at + 0x14]
    body_size, body = struct.unpack_from("<II", d, at + 0x24)
    c, table = at + 0x40, None
    while c + 16 <= at + body:
        t, n = struct.unpack_from("<HH", d, c)
        if t == 3:
            table = c + 16
        if t == 0 or n < 16:
            break
        c += n
    if table is None:
        return []
    ents = []
    for i in range(count):
        off, lp, vol, pan, note = struct.unpack_from("<IIBBh", d, table + 32 * i)
        name = d[table + 32 * i + 16:table + 32 * i + 32].split(b"\0")[0].decode("latin-1")
        ents.append(dict(index=i, name=name, off=off, note=note, rate=rate_for(note), volume=vol, pan=pan))
    starts = sorted({e["off"] for e in ents if e["off"] <= body_size} | {body_size})
    for e in ents:
        e["start"] = at + body + e["off"]
        nxt = [s for s in starts if s > e["off"]]
        e["end"] = at + body + (nxt[0] if nxt else body_size)
    return ents


def sound_blocks(d, e):
    """a bank's sound: its blocks, the first that is heard (past the silent one), the one marked as the end, the loop's
    first (None: it plays once)"""
    blk = blocks_of(d, e["start"], e["end"])
    first = 1 if blk and not any(d[blk[0][0]:blk[0][0] + 16]) else 0
    loop_at, end = None, None
    for k, (p, fl) in enumerate(blk):
        if fl & 4 and fl & 2 and loop_at is None:
            loop_at = k
        if fl & 1:
            end = k
            break
    if end is None:
        end = len(blk) - 1
    looped = blk and loop_at is not None and blk[end][1] & 2 and loop_at >= first
    return blk, first, end, loop_at if looped else None


def sound_pcm(d, e):
    """the samples of a bank's sound and its loop (frames) or None, from the first block after the silent one"""
    blk, first, end, loop_at = sound_blocks(d, e)
    pcm = decode(d, blk[first][0], blk[end][0] + 16) if blk else []
    loop = ((loop_at - first) * 28, (end + 1 - first) * 28) if loop_at is not None else None
    return pcm, loop


def stream_pcm(d, stereo):
    """a voice stream's samples (interleaved when stereo), up to its end block, and its rate"""
    if not stereo:
        return decode(d, until_end=True), 1
    sides = []
    for c in range(2):
        out = []
        s1 = s2 = 0
        for run in range(c * 0x400, len(d), 0x800):
            part = d[run:run + 0x400]
            pcm = decode_cont(part, s1, s2)
            out.extend(pcm[0])
            s1, s2 = pcm[1], pcm[2]
            if pcm[3]:
                break
        sides.append(out)
    n = min(len(sides[0]), len(sides[1]))
    inter = [0] * (2 * n)
    inter[0::2] = sides[0][:n]
    inter[1::2] = sides[1][:n]
    return inter, 2


def decode_cont(data, s1, s2):
    out = []
    ended = False
    for p in range(0, len(data) - 15, 16):
        hdr, flags = data[p], data[p + 1]
        sh, f = hdr & 15, min((hdr >> 4) & 7, 4)
        if sh > 12:
            sh = 9
        f0, f1 = F[f]
        for b in data[p + 2:p + 16]:
            for nib in (b & 15, b >> 4):
                v = ((nib << 12) - 0x10000 if nib & 8 else nib << 12) >> sh
                v += (s1 * f0 + s2 * f1 + 32) >> 6
                v = 32767 if v > 32767 else -32768 if v < -32768 else v
                s2, s1 = s1, v
                out.append(v)
        if flags & 1:
            ended = True
            break
    return out, s1, s2, ended


def smd_title(d):
    if d[:4] != b"smdm" or len(d) < 0x40:
        return ""
    names = d[0x2c:0x2c + 160].split(b"\0")
    return names[0].decode("latin-1") if names and all(0x20 <= c < 0x7f for c in names[0]) else ""


def scenes_of_streams(disc):
    """stream name ('s191000.vds') -> the scenes (scene\\*.evt) whose classes start it (Sound.streamPlay's id is
    1000000 + n for a stereo .vds, n for a mono .vdm)"""
    out = {}
    for path in disc.files:
        if not (path.lower().startswith("scene\\") and path.lower().endswith(".evt")):
            continue
        b = disc.get(path)
        if b[:4] != b"FL00":
            continue
        for i in range(struct.unpack_from("<H", b, 0x12)[0]):
            _, _, do, dl = struct.unpack_from("<4I", b, 0x14 + i * 16)
            ints, utf = pool(b[do:do + dl])
            if not any(u.startswith(b"streamPlay") for u in utf):
                continue
            for v in ints:
                n = v % 1000000
                if 100000 <= n < 1000000 and v // 1000000 in (0, 1):
                    name = "s%06d.%s" % (n, "vds" if v >= 1000000 else "vdm")
                    out.setdefault(name, set()).add(path.split("\\")[-1].rsplit(".", 1)[0])
    return out


def pool(c):
    """the Integer constants and Utf8 strings of a Java class"""
    if c[:4] != b"\xca\xfe\xba\xbe":
        return [], []
    n = struct.unpack_from(">H", c, 8)[0]
    p, i, ints, utf = 10, 1, [], []
    while i < n:
        t = c[p]
        if t == 1:
            ln = struct.unpack_from(">H", c, p + 1)[0]
            utf.append(c[p + 3:p + 3 + ln])
            p += 3 + ln
        elif t == 3:
            ints.append(struct.unpack_from(">i", c, p + 1)[0])
            p += 5
        elif t in (4, 9, 10, 11, 12):
            p += 5
        elif t in (5, 6):
            p += 9
            i += 1
        elif t in (7, 8):
            p += 3
        else:
            return ints, utf
        i += 1
    return ints, utf


def matches(disc, pat):
    pat = pat.replace("/", "\\").upper()
    return [p for p in sorted(disc.files) if fnmatch.fnmatchcase(p.upper(), pat)]


def safe(name):
    return re.sub(r'[\\/:*?"<>|\x00-\x1f]', "_", name).strip(" .") or "sound"


# ---- the commands ------------------------------------------------------------------------------------------

def cmd_list(disc, pat):
    scenes = None
    for path in matches(disc, pat):
        low = path.lower()
        if low.endswith((".vds", ".vdm")):
            if scenes is None:
                scenes = scenes_of_streams(disc)
            stereo = low.endswith(".vds")
            n = disc.files[path][2] or disc.files[path][1]
            secs = n / (2 if stereo else 1) / 16 * 28 / STREAM_RATE
            who = sorted(scenes.get(path.split("\\")[-1].lower(), ()))
            print("%-40s stream, %s, about %.1f s%s" % (path, "stereo" if stereo else "mono", secs,
                                                       ", played by " + " ".join(who) if who else ""))
            continue
        if not low.endswith((".swd", ".bin", ".smd")):
            continue
        d = disc.get(path)
        if low.endswith(".smd"):
            t = smd_title(d)
            print("%-40s music%s; its sounds are in the bank of the same name (sound\\sed or sound\\smd)" %
                  (path, ' "%s"' % t if t else ""))
            continue
        at = banks_of(d)
        if not at:
            continue
        for b, a in enumerate(at):
            ents = sounds_of(d, a)
            room = struct.unpack_from("<I", d, a + 0x24)[0]
            print("%-40s bank%s, %d sounds, %d bytes of sound" % (path, " %d" % b if len(at) > 1 else "", len(ents), room))
            for e in ents:
                blk, first, end, loop_at = sound_blocks(d, e)
                print("    %s%02d %-16s %6d Hz %7.3f s%s" % ("%d-" % b if len(at) > 1 else "", e["index"], e["name"],
                                                         e["rate"], (end + 1 - first) * 28 / e["rate"],
                                                         ", looped" if loop_at is not None else ""))


def cmd_export(disc, pat, outdir):
    n = 0
    for path in matches(disc, pat):
        low = path.lower()
        parts = path.split("\\")
        if low.endswith((".vds", ".vdm")):
            pcm, ch = stream_pcm(disc.get(path), low.endswith(".vds"))
            out = os.path.join(outdir, *parts[:-1], parts[-1].rsplit(".", 1)[0] + ".wav")
            write_wav(out, STREAM_RATE, ch, pcm)
            print("%s  %.1f s" % (out, len(pcm) / ch / STREAM_RATE))
            n += 1
            continue
        d = disc.get(path)
        at = banks_of(d)
        for b, a in enumerate(at):
            for e in sounds_of(d, a):
                pcm, loop = sound_pcm(d, e)
                if not pcm:
                    continue
                name = "%s%02d %s.wav" % ("%d-" % b if len(at) > 1 else "", e["index"], safe(e["name"]))
                out = os.path.join(outdir, *parts, name)
                write_wav(out, e["rate"], 1, pcm, loop)
                print("%s  %d Hz %.2f s%s" % (out, e["rate"], len(pcm) / e["rate"],
                                             ", loop %d-%d" % loop if loop else ""))
                n += 1
    if not n:
        sys.exit("nothing to export: the pattern matches no stream or bank (try list)")


def cmd_convert(args):
    import argparse
    ap = argparse.ArgumentParser(prog="xsg_sound.py convert")
    ap.add_argument("src")
    ap.add_argument("out")
    ap.add_argument("--rate", type=int)
    ap.add_argument("--mono", action="store_true")
    ap.add_argument("--loop", type=int, nargs=2, metavar=("START", "END"))
    o = ap.parse_args(args)
    ff = shutil.which("ffmpeg")
    if not ff:
        sys.exit("ffmpeg is not installed, or not in PATH: install it (ffmpeg.org; on Linux from your distribution) and "
                 "run this again.  It is not part of the game.")
    cmd = [ff, "-v", "error", "-y", "-i", o.src, "-vn", "-map_metadata", "-1", "-c:a", "pcm_s16le"]
    if o.rate:
        cmd += ["-ar", str(o.rate)]
    cmd += ["-ac", "1" if o.mono else "2"]
    tmp = o.out + ".part.wav"
    cmd += ["-f", "wav", tmp]
    r = subprocess.run(cmd)
    if r.returncode:
        sys.exit("ffmpeg could not convert %s (above, what it said)" % o.src)
    info = read_wav(tmp)
    if isinstance(info, str):
        os.remove(tmp)
        sys.exit("ffmpeg wrote no WAV the game takes: " + info)
    rate, ch, _, _, frames, _ = info
    d = open(tmp, "rb").read()
    os.remove(tmp)
    p, data = 12, b""
    while p + 8 <= len(d):
        n = min(struct.unpack_from("<I", d, p + 4)[0], len(d) - p - 8)
        if d[p:p + 4] == b"data":
            data = d[p + 8:p + 8 + n]
        p += 8 + n + (n & 1)
    loop = None
    if o.loop:
        if not 0 <= o.loop[0] < o.loop[1] <= frames:
            sys.exit("the loop must lie in the sound: 0 <= START < END <= %d (frames at %d Hz)" % (frames, rate))
        loop = tuple(o.loop)
    write_wav(o.out, rate, ch, list(struct.unpack("<%dh" % (len(data) // 2), data[:len(data) // 2 * 2])), loop)
    print("%s  %d Hz %s %.2f s%s" % (o.out, rate, "stereo" if ch == 2 else "mono", frames / rate,
                                     ", loop %d-%d" % loop if loop else ""))


def sound_txt(moddir):
    loops = {}
    try:
        lines = open(os.path.join(moddir, "sound.txt"), encoding="utf-8").read().splitlines()
    except OSError:
        return loops
    for n, line in enumerate(lines, 1):
        if line.startswith("#") or "=" not in line:
            continue
        name, what = line.rsplit("=", 1)
        w = what.split()
        key = name.strip().replace("\\", "/").lower()
        if w and w[0].lower() == "noloop":
            loops[key] = None
        elif len(w) in (2, 3) and w[0].lower() == "loop" and all(x.isdigit() for x in w[1:]):
            loops[key] = (int(w[1]), int(w[2]) if len(w) == 3 else -1)
        else:
            print("sound.txt, line %d: \"loop START END\" (frames of the WAV) or \"noloop\" after the '='" % n)
    return loops


def cmd_check(disc, moddir):
    files = os.path.join(moddir, "files")
    loops = sound_txt(moddir)
    lower = {p.lower().replace("\\", "/"): p for p in disc.files}
    bad = 0
    banks = {}
    for root, _, names in os.walk(files):
        for nm in sorted(names):
            if not nm.lower().endswith(".wav"):
                continue
            full = os.path.join(root, nm)
            rel = os.path.relpath(full, files).replace(os.sep, "/")
            info = read_wav(full)
            if isinstance(info, str):
                print("%s: %s; the game plays the disc's" % (rel, info))
                bad += 1
                continue
            rate, ch, _, _, frames, loop = info
            if rel.lower() in loops:
                loop = loops[rel.lower()]
            stem = rel[:-4].lower()
            m = re.match(r"(\d+)(?:-(\d+))?[ ._]", nm)
            parent = rel.rsplit("/", 1)[0].lower() if "/" in rel else ""
            if stem + ".vds" in lower or stem + ".vdm" in lower:
                disc_path = lower.get(stem + ".vds") or lower.get(stem + ".vdm")
                stereo = disc_path.lower().endswith(".vds")
                n = disc.files[disc_path][2] or disc.files[disc_path][1]
                dsecs = n / (2 if stereo else 1) / 16 * 28 / STREAM_RATE
                secs = frames / rate
                say = "%.2f s, the disc's %.2f s" % (secs, dsecs)
                if secs < dsecs - 0.05:
                    say += ": silence after it up to the disc's length"
                elif secs > dsecs + 0.05:
                    say += ": longer; what the scene does after the disc's length decides whether its end is heard"
                print("%s: stream %s, %d Hz %s, %s%s" % (rel, disc_path, rate, "stereo" if ch == 2 else "mono", say,
                                                       "; its loop is left out, a stream plays once" if loop else ""))
            elif stem + ".smd" in lower:
                t = smd_title(disc.get(lower[stem + ".smd"]))
                print("%s: the music of %s%s, %d Hz %s, %.2f s, %s" % (
                    rel, lower[stem + ".smd"], ' "%s"' % t if t else "", rate, "stereo" if ch == 2 else "mono",
                    frames / rate, "looped from %.2f s to %.2f s" % (loop[0] / rate, (loop[1] if loop[1] >= 0 else frames) / rate)
                    if loop else "once, then silence while the piece goes on"))
            elif m and parent in lower:
                b, s = (int(m.group(1)), int(m.group(2))) if m.group(2) else (0, int(m.group(1)))
                banks.setdefault(parent, []).append((b, s, rel, min(rate, 48000), frames * min(rate, 48000) // rate, loop))
            else:
                print("%s: no file of the disc is named so (a stream's .vds / .vdm, or a bank's folder with NN.wav); "
                      "the game does not take it" % rel)
                bad += 1
    for parent, reps in sorted(banks.items()):
        path = lower[parent]
        d = disc.get(path)
        at = banks_of(d)
        for b in sorted({r[0] for r in reps}):
            mine = [r for r in reps if r[0] == b]
            if b >= len(at):
                for r in mine:
                    print("%s: the file has %d banks, 0 to %d; it is left out" % (r[2], len(at), len(at) - 1))
                bad += len(mine)
                continue
            ents = sounds_of(d, at[b])
            room = struct.unpack_from("<I", d, at[b] + 0x24)[0]
            gone = sum(e["end"] - e["start"] for e in {e["off"]: e for e in ents if e["index"] in {r[1] for r in mine}}.values())
            need = 0
            for _, s, rel, rate, frames, loop in mine:
                if s >= len(ents):
                    print("%s: the bank has %d sounds, 0 to %d; it is left out" % (rel, len(ents), len(ents) - 1))
                    bad += 1
                    continue
                need += 16 * (2 + (frames + 27) // 28)
                print("%s: sound %d (%s) of %s, %d Hz, %.2f s, %s" % (rel, s, ents[s]["name"], path, rate, frames / rate,
                                                                     "looped" if loop else "once"))
            have = room - (sum(e["end"] - e["start"] for e in {e["off"]: e for e in ents}.values()) - gone)
            if need > have:
                print("  %s%s: the new sounds need about %d bytes, the bank has room for %d: the game makes them at about "
                      "%.0f %% of their rate" % (path, ", bank %d" % b if len(at) > 1 else "", need, have, 100 * have / need))
    print("%s" % ("all is well" if not bad else "%d WAV(s) the game will not take" % bad))


def main(argv):
    if len(argv) < 2:
        sys.exit(__doc__)
    cmd = argv[1]
    if cmd == "convert" and len(argv) >= 4:
        return cmd_convert(argv[2:])
    if len(argv) < 3:
        sys.exit(__doc__)
    disc = xsg_files.Disc(argv[2])
    if cmd == "list":
        cmd_list(disc, argv[3] if len(argv) > 3 else "*")
    elif cmd == "export" and len(argv) == 5:
        cmd_export(disc, argv[3], argv[4])
    elif cmd == "check" and len(argv) == 4:
        cmd_check(disc, argv[3])
    else:
        sys.exit(__doc__)


if __name__ == "__main__":
    main(sys.argv)
