"""Party members' persistent stats (SaveData character records, 0x180 bytes each).

    python3 party.py            # level, HP and EP of the known members

Found by search (Shion 107/15, KOS-MOS 153/21 at Lv 2): a record holds max HP/EP at +0x00
(calc.h CalcUnitParam's maxHp/maxEp order), the level at +0x14 and current HP/EP at +0x34.
"""
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(__file__))

RECORD = 0x180
MEMBERS = {"KOS-MOS": 0x10584, "Shion": 0x10704}


def stats(ctl):
    sd = ctl(op="sym", name="SaveData")["addr"]
    out = {}
    for name, off in MEMBERS.items():
        b = bytes.fromhex(ctl(op="peek", addr=sd + off, n=0x38)["hex"])
        mhp, mep = struct.unpack_from("<hh", b, 0)
        lv = struct.unpack_from("<h", b, 0x14)[0]
        hp, ep = struct.unpack_from("<hh", b, 0x34)
        out[name] = {"lv": lv, "hp": hp, "max_hp": mhp, "ep": ep, "max_ep": mep}
    return out


def lowest(ctl):
    """The smallest HP fraction in the party."""
    return min(s["hp"] / max(1, s["max_hp"]) for s in stats(ctl).values())


if __name__ == "__main__":
    from autoplay import Ctl
    for n, s in stats(Ctl()).items():
        print(f"{n:8s} Lv {s['lv']}  HP {s['hp']}/{s['max_hp']}  EP {s['ep']}/{s['max_ep']}")
