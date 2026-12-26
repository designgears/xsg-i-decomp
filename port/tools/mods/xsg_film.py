#!/usr/bin/env python3
"""Any video as a film the game plays, for mods (port/docs/MODS.md, "Films"), with the modder's own ffmpeg.

  xsg_film.py make IN OUT.pss [--fill] [--bitrate RATE] [--sound FILE] [--start S] [--length S]
                     IN: any video ffmpeg reads (MKV, MP4, AVI, ...), its first sound track with it (or --sound FILE's,
                     or silence); --start and --length take a part of it, in seconds.  The picture is fitted into the
                     film's 4:3 with black bars (--fill: cut to fill it instead).  RATE: ffmpeg's -b:v (default 6M).
  xsg_film.py info FILE.pss    a film's size, rate, pictures, length and sound, the disc's (xsg_files.py get) or a made one

What the game takes (MODS.md): MPEG-2 at 512 x 448, shown as 4:3, 29.97 pictures a second, and its sound as the PS2
sound chip's ADPCM, 48000 Hz stereo, in the disc's packing.  ffmpeg makes the picture and reads the sound; the sound
is encoded and the film packed here.  The sound is made exactly as long as the picture.  Python 3, nothing else; ffmpeg
must be in PATH (it is not part of the port).
"""
import argparse
import os
import shutil
import struct
import subprocess
import sys

WIDTH, HEIGHT = 512, 448                 # all the disc's films, and what the game's picture buffer holds (MODS.md)
RATE_NUM, RATE_DEN = 30000, 1001
SOUND_RATE = 48000
RUN = 0x400                              # bytes of one side before the other's (the SShd header's interleave)
PACK = 0x4000                            # the disc's packs, as the game reads them (xgl_1.c fileRead)
PACKET = 0x1000                          # the disc's packets' size, header and all
F = ((0, 0), (60, 0), (115, -52), (98, -55), (122, -60))   # port/runtime/spu2.c adpcm_f


def ffmpeg():
    exe = shutil.which("ffmpeg")
    if not exe:
        sys.exit("xsg_film.py needs ffmpeg and finds none in PATH. Install ffmpeg (ffmpeg.org; on Windows, add the "
                 "folder of ffmpeg.exe to PATH) and run this again. The port does not come with one.")
    return exe


def run(args):
    p = subprocess.run(args, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    if p.returncode:
        sys.exit("ffmpeg could not do it:\n" + p.stderr.decode(errors="replace").strip())
    return p.stdout


# ---- the picture -------------------------------------------------------------------------------------------------

def picture_filter(fill):
    """512 x 448 shown as 4:3: its pixels are 7:6.  dar is the source's shape as shown."""
    if fill:
        return ("scale=w='if(gt(dar,4/3),trunc(%d*dar*3/4/2)*2,%d)':h='if(gt(dar,4/3),%d,trunc(%d*4/3/dar/2)*2)',"
                "crop=%d:%d,setsar=7/6" % (WIDTH, WIDTH, HEIGHT, HEIGHT, WIDTH, HEIGHT))
    return ("scale=w='if(gt(dar,4/3),%d,trunc(%d*dar*3/4/2)*2)':h='if(gt(dar,4/3),trunc(%d*4/3/dar/2)*2,%d)',"
            "pad=%d:%d:(ow-iw)/2:(oh-ih)/2:black,setsar=7/6" % (WIDTH, WIDTH, HEIGHT, HEIGHT, WIDTH, HEIGHT))


def make_video(exe, src, part, fill, bitrate, tmp):
    """MPEG-2 as the game's decoder (port/runtime/mpeg2dec.c) and its player take it: frame pictures, closed GOPs of
    15 as the disc's, an I picture first, the sequence's end code last (the game stops feeding at it, mpeg.c)."""
    run([exe, "-v", "error", "-y"] + part + ["-i", src, "-map", "0:v:0", "-an", "-sn",
         "-vf", picture_filter(fill) + ",fps=%d/%d" % (RATE_NUM, RATE_DEN),
         "-c:v", "mpeg2video", "-pix_fmt", "yuv420p", "-b:v", bitrate, "-maxrate", "15M", "-bufsize", "1835008",
         "-g", "15", "-bf", "2", "-flags", "+cgop", "-sc_threshold", "1000000000", "-aspect", "4:3", "-f", "mpeg2video", tmp])
    with open(tmp, "rb") as f:
        es = f.read()
    os.remove(tmp)
    if not es.endswith(b"\0\0\1\xb7"):
        es += b"\0\0\1\xb7"
    return es


def picture_starts(es):
    """Offsets of the pictures (picture_start_code) in decoding order."""
    out, i = [], es.find(b"\0\0\1\0")
    while i >= 0:
        out.append(i)
        i = es.find(b"\0\0\1\0", i + 4)
    return out


# ---- the sound ---------------------------------------------------------------------------------------------------

def read_sound(exe, src, part, frames):
    """Both sides as 16-bit samples at 48000 Hz, exactly `frames` long: cut, or made up with silence."""
    raw = run([exe, "-v", "error"] + part + ["-i", src, "-map", "0:a:0?", "-vn", "-sn", "-ac", "2",
              "-ar", str(SOUND_RATE), "-f", "s16le", "-c:a", "pcm_s16le", "pipe:1"])
    have = len(raw) // 4
    raw = raw[:frames * 4] + bytes(max(0, frames - have) * 4)
    s = struct.unpack("<%dh" % (frames * 2), raw)
    return list(s[0::2]), list(s[1::2]), have


def encode(x):
    """One side as SPU ADPCM blocks (16 bytes, 28 samples; flags 0, as the disc's films have them until their end).
    Per block: the filter whose exact prediction leaves the smallest peak, then the better of two shifts."""
    out = bytearray()
    s1 = s2 = 0
    x = x + [0] * (-len(x) % 28)
    for b in range(0, len(x), 28):
        blk = x[b:b + 28]
        best_f, best_peak = 0, None
        for f, (c0, c1) in enumerate(F):
            p1, p2, peak = s1, s2, 0
            for v in blk:
                r = v - ((p1 * c0 + p2 * c1 + 32) >> 6)
                if r < 0:
                    r = -r
                if r > peak:
                    peak = r
                p2, p1 = p1, v
            if best_peak is None or peak < best_peak:
                best_f, best_peak = f, peak
        c0, c1 = F[best_f]
        sh = 12
        while sh > 0 and (best_peak >> (12 - sh)) > 7:
            sh -= 1
        best = None
        for s0 in (sh, sh - 1) if sh > 0 else (sh,):
            unit = 1 << (12 - s0)
            half = unit >> 1
            a1, a2, err, nib = s1, s2, 0, []
            for v in blk:
                pred = (a1 * c0 + a2 * c1 + 32) >> 6
                r = v - pred
                q = (r + half) // unit
                q = 7 if q > 7 else -8 if q < -8 else q
                d = ((q << 12) >> s0) + pred
                d = 32767 if d > 32767 else -32768 if d < -32768 else d
                err += (d - v) * (d - v)
                nib.append(q & 15)
                a2, a1 = a1, d
            if best is None or err < best[0]:
                best = (err, s0, nib, a1, a2)
        _, s0, nib, s1, s2 = best
        out.append(best_f << 4 | s0)
        out.append(0)
        out += bytes(nib[i] | nib[i + 1] << 4 for i in range(0, 28, 2))
    return out


def sound_stream(left, right):
    """The two sides in runs of 0x400 each, ended as the disc's films are: the last block marked 1, then the block
    that follows a sound's end, then silence to a whole run."""
    sides = []
    for x in (left, right):
        a = encode(x)
        a[-15] = 1
        a += bytes([0, 7]) + b"\x77" * 14
        a += bytes(-len(a) % RUN)
        sides.append(a)
    out = bytearray()
    for i in range(0, len(sides[0]), RUN):
        out += sides[0][i:i + RUN] + sides[1][i:i + RUN]
    return bytes(out)


# ---- the packing -------------------------------------------------------------------------------------------------

def pack_header(t):
    """An MPEG-2 pack header; the game reads none of it, other players use the clock."""
    scr = int(t * 90000)
    b = bytearray(14)
    b[0:4] = b"\0\0\1\xba"
    b[4] = 0x44 | (scr >> 27 & 0x38) | (scr >> 28 & 3)
    b[5] = scr >> 20 & 0xff
    b[6] = (scr >> 12 & 0xf8) | 4 | (scr >> 13 & 3)
    b[7] = scr >> 5 & 0xff
    b[8] = (scr << 3 & 0xf8) | 4
    b[9] = 1
    b[10:13] = bytes([0x01, 0x86, 0xa3])       # 10 Mbit/s (25000 units of 50 bytes) and its markers
    b[13] = 0xf8
    return bytes(b)


def pts_bytes(t):
    p = int(t * 90000)
    return bytes([0x21 | (p >> 29 & 0x0e), p >> 22 & 0xff, (p >> 14 & 0xfe) | 1, p >> 7 & 0xff, (p << 1 & 0xfe) | 1])


def pes(sid, payload, t=None):
    head = pts_bytes(t) if t is not None else b""
    return b"\0\0\1" + bytes([sid]) + struct.pack(">H", 3 + len(head) + len(payload)) + \
        bytes([0x81, 0x80 if head else 0, len(head)]) + head + payload


def mux(es, sound, pictures):
    """Packs of 0x4000 as the disc's: packets of 0x1000, the picture's and the sound's in the order of their time, so
    that neither of the game's rings waits on the other (the sound's packets start FF A1 00 00; the first one carries
    the SShd and SSbd headers, xgl_1.c audioCallback)."""
    starts = picture_starts(es)
    spf = RATE_DEN / RATE_NUM
    head = b"SShd" + struct.pack("<7I", 0x18, 0x10, SOUND_RATE, 2, RUN, 0xffffffff, 0xffffffff) + \
        b"SSbd" + struct.pack("<I", len(sound))
    sound_rate = SOUND_RATE * 2 * 16 / 28      # bytes a second
    out = bytearray()
    vpos = apos = 0
    pk = 0                                     # the next picture start not yet passed
    first_sound = True
    while vpos < len(es) or apos < len(sound):
        t_pack = len(out) // PACK * PACK
        out += pack_header(min(vpos / max(len(es), 1), 1.0) * len(starts) * spf)
        while len(out) - t_pack < PACK:
            room = PACK - (len(out) - t_pack)
            size = min(room, PACKET - (14 if room == PACK - 14 else 0))
            if room < 32 or (vpos >= len(es) and apos >= len(sound)):
                out += b"\0\0\1\xbe" + struct.pack(">H", room - 6) + b"\xff" * (room - 6)
                break
            while pk < len(starts) and starts[pk] < vpos:
                pk += 1
            t_video = pk * spf
            t_sound = apos / sound_rate
            if apos < len(sound) and (vpos >= len(es) or t_sound <= t_video):
                pre = b"\xff\xa1\0\0" + (head if first_sound else b"")
                n = min(size - 14 - len(pre), len(sound) - apos)
                out += pes(0xbd, pre + sound[apos:apos + n], t_sound)
                first_sound = False
                apos += n
            else:
                n = min(size - 9, len(es) - vpos)
                out += pes(0xe0, es[vpos:vpos + n])
                vpos += n
    return bytes(out) + b"\0\0\1\xb9"


# ---- a film's facts ----------------------------------------------------------------------------------------------

def packets(d):
    i = 0
    while i + 6 <= len(d):
        if d[i:i + 3] != b"\0\0\1":
            i += 1
            continue
        c = d[i + 3]
        if c == 0xba:
            i += 14 + (d[i + 13] & 7) if d[i + 4] & 0xc0 == 0x40 else 12
            continue
        if c < 0xbb:
            i += 4
            continue
        n = 6 + (d[i + 4] << 8 | d[i + 5])
        yield c, d[i + 9 + d[i + 8]:i + n]
        i += n


def facts(d):
    es, sound, head = bytearray(), 0, None
    for c, p in packets(d):
        if 0xe0 <= c <= 0xef:
            es += p
        elif c == 0xbd and len(p) >= 4 and p[0] == 0xff and p[1] & 0xf0 == 0xa0:
            if head is None and p[4:8] == b"SShd":
                head = struct.unpack("<5I", p[12:32])
                sound += len(p) - 0x2c
            else:
                sound += len(p) - 4
    w = h = num = den = None
    q = es.find(b"\0\0\1\xb3")
    if q >= 0:
        w = es[q + 4] << 4 | es[q + 5] >> 4
        h = (es[q + 5] & 15) << 8 | es[q + 6]
        num, den = {1: (24000, 1001), 2: (24, 1), 3: (25, 1), 4: (30000, 1001), 5: (30, 1), 6: (50, 1),
                    7: (60000, 1001), 8: (60, 1)}.get(es[q + 7] & 15, (0, 1))
    return {"width": w, "height": h, "num": num, "den": den, "pictures": len(picture_starts(bytes(es))),
            "video": len(es), "sound": sound, "sound_head": head}


def cmd_info(path):
    with open(path, "rb") as f:
        d = f.read()
    x = facts(d)
    if not x["width"]:
        sys.exit("%s: no MPEG video in it: not a film the game plays" % path)
    secs = x["pictures"] * x["den"] / x["num"] if x["num"] else 0
    print("%s: %d bytes, %d x %d at %.3f pictures a second, %d pictures (%.2f s), picture %.1f Mbit/s"
          % (path, len(d), x["width"], x["height"], x["num"] / x["den"], x["pictures"], secs,
             x["video"] * 8 / secs / 1e6 if secs else 0))
    h = x["sound_head"]
    if h:
        _, rate, ch, il, _ = h
        frames = x["sound"] // (16 * ch) * 28
        print("  sound: %d Hz, %d sides in runs of 0x%x, %d bytes, %.2f s" % (rate, ch, il, x["sound"], frames / rate))
    else:
        print("  no sound")
    if (x["width"], x["height"]) != (WIDTH, HEIGHT) or (x["num"], x["den"]) != (RATE_NUM, RATE_DEN):
        print("  not as the game's films are (%d x %d at 29.97): the game fits the picture into that size and plays it at that rate (MODS.md, Films)"
              % (WIDTH, HEIGHT))


def cmd_make(o):
    exe = ffmpeg()
    if not os.path.isfile(o.input):
        sys.exit("%s: no such file" % o.input)
    if o.sound and not os.path.isfile(o.sound):
        sys.exit("%s: no such file" % o.sound)
    part = (["-ss", str(o.start)] if o.start else []) + (["-t", str(o.length)] if o.length else [])
    out_dir = os.path.dirname(os.path.abspath(o.output))
    os.makedirs(out_dir, exist_ok=True)
    print("the picture (ffmpeg)...", flush=True)
    es = make_video(exe, o.input, part, o.fill, o.bitrate, os.path.join(out_dir, ".xsg_film_%d.m2v" % os.getpid()))
    pictures = len(picture_starts(es))
    if not pictures:
        sys.exit("%s: ffmpeg made no picture of it" % o.input)
    frames = pictures * RATE_DEN * SOUND_RATE // RATE_NUM
    print("the sound...", flush=True)
    left, right, had = read_sound(exe, o.sound or o.input, part, frames)
    sound = sound_stream(left, right)
    film = mux(es, sound, pictures)
    with open(o.output, "wb") as f:
        f.write(film)
    secs = frames / SOUND_RATE
    print("%s: %d pictures (%.2f s), %d bytes" % (o.output, pictures, secs, len(film)))
    if had == 0:
        print("  no sound in it: the film is silent")
    elif had < frames - SOUND_RATE // 10:      # (a sound track and its picture differ by a few ms as a rule)
        print("  its sound is %.2f s shorter than its picture: silence after it" % ((frames - had) / SOUND_RATE))
    elif had > frames + SOUND_RATE // 10:
        print("  its sound is %.2f s longer than its picture: cut at the picture's end" % ((had - frames) / SOUND_RATE))


def main(argv):
    ap = argparse.ArgumentParser(prog="xsg_film.py", description=__doc__.split("\n\n")[0])
    sub = ap.add_subparsers(dest="cmd", required=True)
    m = sub.add_parser("make", help="any video as a film the game plays")
    m.add_argument("input")
    m.add_argument("output")
    m.add_argument("--fill", action="store_true", help="cut the picture to fill 4:3 instead of black bars")
    m.add_argument("--bitrate", default="6M", help="the picture's, as ffmpeg's -b:v (default 6M)")
    m.add_argument("--sound", help="the sound from this file instead of the video's")
    m.add_argument("--start", type=float, help="from this second of the video")
    m.add_argument("--length", type=float, help="this many seconds of it")
    i = sub.add_parser("info", help="a film's size, rate, length and sound")
    i.add_argument("film")
    o = ap.parse_args(argv[1:])
    if o.cmd == "make":
        cmd_make(o)
    else:
        cmd_info(o.film)


if __name__ == "__main__":
    main(sys.argv)
