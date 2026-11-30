"""Story flags (xgl_flags.c xglFlagsGet: SaveData + 0x74, bit-addressed)."""
import sys, os
sys.path.insert(0, os.path.dirname(__file__))


def get(ctl, bit, count=1):
    base = ctl(op="sym", name="SaveData")["addr"] + 0x74 + (bit >> 3)
    n = (count + (bit & 7) + 7) >> 3
    v = int.from_bytes(bytes.fromhex(ctl(op="peek", addr=base, n=n)["hex"]), "little")
    return (v >> (bit & 7)) & ((1 << count) - 1)


if __name__ == "__main__":
    from autoplay import Ctl
    c = Ctl()
    for a in sys.argv[1:]:
        print(a, get(c, int(a, 0)))
