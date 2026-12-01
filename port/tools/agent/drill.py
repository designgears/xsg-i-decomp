"""The D2 debris drill (cf0140, Holgar's minigame): aim the head at each debris piece.

Holding SQUARE moves the strut along z (from the rest position towards -z); releasing fixes
it; holding SQUARE again moves the drill head along x; releasing drills there.  The head is
map unit 2 (id 63, y 4.5 at rest); the debris are the units with ids 28712..28714.
"""
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(__file__))
import nav  # noqa: E402

HEAD = 2


def _unit(ctl, i, off, fmt):
    base = ctl(op="sym", name="MapUnit")["addr"]
    n = struct.calcsize(fmt)
    return struct.unpack(fmt, bytes.fromhex(ctl(op="peek", addr=base + i * nav.MAPUNIT_SIZE + off, n=n)["hex"]))


def debris(ctl):
    out = []
    for i in range(16):
        ident = _unit(ctl, i, 0xA4, "<h")[0]
        if 28712 <= ident <= 28714:
            out.append((i, _unit(ctl, i, 0, "<I")[0], _unit(ctl, i, 0x10, "<3f")))
    return out


def head(ctl):
    return _unit(ctl, HEAD, 0x10, "<3f")


def hold_until(ctl, axis, target):
    """Hold SQUARE until the head's coordinate passes target (it moves away from its start)."""
    start = head(ctl)[axis]
    sign = 1 if target > start else -1
    for _ in range(400):
        p = head(ctl)[axis]
        if (target - p) * sign <= 0.08:
            break
        ctl(op="step", buttons="SQUARE", n=1)
    ctl(op="step", n=4)


def drill(ctl, x, z):
    for _ in range(200):   # the head back at rest (y 4.5, z -12.5)
        p = head(ctl)
        if p[1] > 4.4 and abs(p[2] + 12.5) < 0.2:
            break
        ctl(op="idle", n=5)
    hold_until(ctl, 2, z)
    hold_until(ctl, 0, x)
    ctl(op="idle", n=150)


def ready(ctl, tries=60):
    """The minigame takes the pad only after its intro: wait until a SQUARE moves the head."""
    for _ in range(tries):
        h0 = head(ctl)
        ctl(op="step", buttons="SQUARE", n=1)
        ctl(op="step", n=1)
        if any(abs(a - b) > 1e-3 for a, b in zip(head(ctl), h0)):
            return True
        ctl(op="press", buttons="CIRCLE", hold=2, gap=20)   # intro text
    return False


def run(ctl):
    if not ready(ctl):
        raise SystemExit("the drill minigame did not start")
    ctl(op="idle", n=150)   # that nudge dropped the drill: let it come back
    for i, flags, (x, y, z) in debris(ctl):
        print("piece", i, hex(flags), round(x, 2), round(z, 2), flush=True)
        drill(ctl, x, z)
        print("  after", hex(_unit(ctl, i, 0, "<I")[0]), flush=True)


if __name__ == "__main__":
    from autoplay import Ctl
    run(Ctl())
